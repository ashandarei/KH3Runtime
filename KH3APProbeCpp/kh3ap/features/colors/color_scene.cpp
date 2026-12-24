#include "kh3ap/features/colors/color_scene.h"

#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/features/colors/color_material_ops.h"
#include "kh3ap/features/colors/color_scene_palette.h"
#include "kh3ap/features/colors/service/character.h"

#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/Property/FBoolProperty.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UScriptStruct.hpp>
#include <UnrealDef.hpp>

#include <chrono>
#include <cstring>

namespace kh3ap
{
    using namespace RC;
    using namespace RC::Unreal;

    namespace
    {
        constexpr auto loading =
            static_cast<EObjectFlags>(RF_NeedLoad | RF_NeedPostLoad | RF_NeedPostLoadSubobjects |
                                      RF_ClassDefaultObject | RF_ArchetypeObject);

        struct GradeField
        {
            void* settings;
            FBoolProperty* flag;
            void* value;

            auto read() const -> scene_palette::Vector
            {
                scene_palette::Vector result{};
                std::memcpy(result.data(), value, sizeof(result));
                return result;
            }

            void write(const scene_palette::Vector& vector, bool enabled) const
            {
                std::memcpy(value, vector.data(), sizeof(vector));
                flag->SetPropertyValueInContainer(settings, enabled);
            }
        };

        auto grade_field(UObject* volume, std::wstring_view name) -> std::optional<GradeField>
        {
            auto* property = volume->GetPropertyByNameInChain(L"Settings");
            if (!property || property->GetClass().GetName() != L"StructProperty")
            {
                return std::nullopt;
            }
            auto* type = static_cast<FStructProperty*>(property)->GetStruct();
            if (!type || type->GetName() != L"PostProcessSettings")
            {
                return std::nullopt;
            }
            auto* flag = find_struct_field_by_name(type, L"bOverride_" + std::wstring{name});
            auto* value = find_struct_field_by_name(type, name);
            if (!flag || flag->GetClass().GetName() != L"BoolProperty" || !value ||
                value->GetClass().GetName() != L"StructProperty" ||
                value->GetElementSize() != sizeof(scene_palette::Vector))
            {
                return std::nullopt;
            }
            auto* settings = property->ContainerPtrToValuePtr<void>(volume);
            return GradeField{settings, static_cast<FBoolProperty*>(flag),
                              value->ContainerPtrToValuePtr<void>(settings)};
        }

        auto separate_palette(UObject* owner) -> bool
        {
            for (auto* type = owner->GetClassPrivate(); is_uobject_valid_fast(type);
                 type = static_cast<UClass*>(type->GetSuperStruct()))
            {
                const auto name = type->GetName();
                if (name == L"TresWeaponBase" || name == L"TresCreateGummiShipActor")
                {
                    return true;
                }
                if (name == L"Pawn")
                {
                    return color_service_detail::resolve_supported_character_key(owner).has_value();
                }
                if (name == L"Actor")
                {
                    break;
                }
            }
            return false;
        }
    } // namespace

    auto RuntimeColorScene::needs_world() const -> bool
    {
        return !world_.Get();
    }

    void RuntimeColorScene::start(UObject* pawn, std::wstring seed, bool christmas)
    {
        auto* level = pawn->GetOuterPrivate();
        if (!is_uobject_valid_fast(level))
        {
            return;
        }
        auto* world = read_strong_object_property(level, L"OwningWorld");
        if (!world || read_strong_object_property(world, L"PersistentLevel") != level)
        {
            return;
        }
        world_ = make_uobject_weak(world);
        if (world_.Get() != world)
        {
            return;
        }
        seed_ = std::move(seed);
        christmas_ = christmas;
        replay_ = true;
    }

    void RuntimeColorScene::tick()
    {
        if ((!replay_ && deferred_.empty() && !color_objects::scene_pending()) || !world_.Get())
        {
            return;
        }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        const auto started = std::chrono::steady_clock::now();
        const auto previous_slots = slots_.size();
        const auto previous_grades = grades_.size();
#endif
        // One game-thread pass for the whole loaded room, including its grade.
        // Only still-loading components can come back on a subsequent frame.
        std::vector<color_objects::SceneObject> pending;
        pending.swap(deferred_);
        if (replay_ || color_objects::scene_pending())
        {
            auto added = color_objects::take_scene_objects(replay_);
            replay_ = false;
            if (pending.empty())
            {
                pending.swap(added);
            }
            else
            {
                pending.insert(pending.end(), added.begin(), added.end());
            }
            slots_.reserve(slots_.size() + pending.size());
        }
        for (auto entry : pending)
        {
            if (!paint(entry) && ++entry.attempts < 120)
            {
                deferred_.push_back(entry);
            }
        }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        if (slots_.size() != previous_slots || grades_.size() != previous_grades)
        {
            Output::send<LogLevel::Normal>(
                STR("[KH3APProbeCpp] Chaos scene applied={} total_slots={} sources={} "
                    "grade_fields={} elapsed_ms={}\n"),
                slots_.size() - previous_slots, slots_.size(), plans_.size(), grades_.size(),
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                          started)
                    .count());
        }
#endif
    }

    // False only while a newly constructed component is still being populated.
    auto RuntimeColorScene::paint(color_objects::SceneObject entry) -> bool
    {
        auto* object = entry.weak.Get();
        if (!is_uobject_valid_fast(object))
        {
            return true;
        }
        if (object->HasAnyFlags(loading))
        {
            return false;
        }
        auto* owner = entry.volume ? object : object->GetOuterPrivate();
        if (!is_uobject_valid_fast(owner) || owner->HasAnyFlags(loading))
        {
            return false;
        }
        auto* level = owner->GetOuterPrivate();
        if (!is_uobject_valid_fast(level) || level->GetName() != L"PersistentLevel")
        {
            return true;
        }
        // A streamed level's outer can be an asset world. OwningWorld links it
        // to the current playable world only once it has been added.
        auto* world = read_strong_object_property(level, L"OwningWorld");
        if (world != world_.Get())
        {
            return world != nullptr || entry.attempts >= 8;
        }
        if (entry.volume)
        {
            // Preserve the authored grade. Independent colour gains for
            // shadows, midtones and highlights tint every festive surface twice.
            if (!christmas_)
            {
                grade(object);
            }
            return true;
        }
        if (separate_palette(owner))
        {
            return true;
        }
        if (!read_bool_property(object, L"bRegistered").value_or(true) ||
            !read_bool_property(object, L"bRenderStateCreated").value_or(true))
        {
            return false;
        }
        // Plain scenery can share one tint per source within a streamed level.
        // Blueprint actors and animated meshes always get their own instance.
        auto* static_level = owner->GetClassPrivate()->GetName() == L"StaticMeshActor" &&
                                     object->GetClassPrivate()->GetName() == L"StaticMeshComponent"
                                 ? level
                                 : nullptr;
        const int count = std::min(32, read_num_materials(object).value_or(0));
        for (int index = 0; index < count; ++index)
        {
            paint_slot(object, index, static_level);
        }
        return true;
    }

    void RuntimeColorScene::paint_slot(UObject* mesh, int index, UObject* static_level)
    {
        auto* source = read_material_at(mesh, index);
        // Never mutate a game-owned dynamic instance or a shared asset.
        if (!is_uobject_valid_fast(source) || source->HasAnyFlags(loading) ||
            source->GetClassPrivate()->GetName() == L"MaterialInstanceDynamic")
        {
            return;
        }
        auto& plan = plans_[source->GetInternalIndex()];
        const bool discover = plan.source.Get() != source;
        if (!discover && plan.parameters.empty())
        {
            return;
        }
        const auto component = make_uobject_weak(mesh);
        if (component.Get() != mesh)
        {
            return;
        }
        if (discover)
        {
            plan = MaterialPlan{make_uobject_weak(source), {}, {}};
            if (plan.source.Get() != source)
            {
                return;
            }
        }
        else if (static_level)
        {
            const auto found = plan.static_tints.find(static_level->GetInternalIndex());
            if (found != plan.static_tints.end() && found->second.level.Get() == static_level)
            {
                auto* shared = found->second.material.Get();
                if (is_uobject_valid_fast(shared) && set_material_at(mesh, index, shared))
                {
                    slots_.push_back({component, found->second.material, plan.source, index});
                    return;
                }
            }
        }
        auto* mid = create_dynamic_material_instance(mesh, index);
        if (!is_uobject_valid_fast(mid) || mid == source ||
            read_strong_object_property(mid, L"Parent") != source)
        {
            return;
        }
        const auto dynamic = make_uobject_weak(mid);
        if (discover)
        {
            // Probe inherited defaults once per source, even if thousands of
            // wall segments share it. Include explicit controls up the chain.
            std::vector<std::wstring> names{
                L"BaseColor",        L"Base Color",      L"BaseColorMulti",
                L"ColorMulti",       L"Color",           L"TintColor",
                L"0_Diffuse_Hue",    L"1_Diffuse_HSB",   L"Diffuse_Color",
                L"NunoColorMulti",   L"MetalColorMulti", L"LeatherColorMulti",
                L"CustomColorMulti", L"HairColor",       L"SkinColorMulti",
                L"BodyPaintColor",   L"Emissive Color"};
            auto* parent = source;
            for (int depth = 0; parent && depth < 8; ++depth)
            {
                for (const auto& name : material_parameter_names(parent))
                {
                    if (scene_palette::color_parameter(name) &&
                        std::ranges::find(names, name) == names.end())
                    {
                        names.push_back(name);
                    }
                }
                parent = read_strong_object_property(parent, L"Parent");
            }
            const auto key = source->GetPathName();
            for (const auto& name : names)
            {
                if (const auto original = read_vector_parameter_from_mid(mid, name))
                {
                    if (const auto color = scene_palette::recolor(seed_, key, name, *original, christmas_))
                    {
                        plan.parameters.push_back({name, *color});
                    }
                }
            }
        }
        if (plan.parameters.empty() || dynamic.Get() != mid)
        {
            (void)set_material_at(mesh, index, source);
            return;
        }
        if (static_level)
        {
            plan.static_tints[static_level->GetInternalIndex()] = {make_uobject_weak(static_level),
                                                                   dynamic};
        }
        slots_.push_back({component, dynamic, plan.source, index});
        for (const auto& [name, value] : plan.parameters)
        {
            set_vector_parameter_on_mid(mid, name, {value[0], value[1], value[2]}, L"Chaos",
                                        value[3]);
        }
    }

    void RuntimeColorScene::grade(UObject* volume)
    {
        if (!read_bool_property(volume, L"bUnbound").value_or(false) ||
            !read_bool_property(volume, L"bEnabled").value_or(false))
        {
            return;
        }
        const auto weak = make_uobject_weak(volume);
        if (weak.Get() != volume)
        {
            return;
        }
        for (const auto name : {L"ColorGainShadows", L"ColorGainMidtones", L"ColorGainHighlights"})
        {
            if (auto field = grade_field(volume, name))
            {
                const auto applied = scene_palette::gain(seed_, world_.Get()->GetName(), name);
                grades_.push_back({weak, name, field->read(), applied,
                                   field->flag->GetPropertyValueInContainer(field->settings)});
                field->write(applied, true);
            }
        }
    }

    void RuntimeColorScene::reset()
    {
        // Gameplay can replace slots and animate volume settings independently.
        // Only undo overrides still owned by this pass.
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        const auto started = std::chrono::steady_clock::now();
#endif
        size_t restored = 0;
        for (const auto& slot : slots_)
        {
            auto* mesh = slot.component.Get();
            auto* mid = slot.material.Get();
            auto* original = slot.original.Get();
            if (is_uobject_valid_fast(mesh) && is_uobject_valid_fast(mid) &&
                is_uobject_valid_fast(original) && read_material_at(mesh, slot.index) == mid &&
                set_material_at(mesh, slot.index, original))
            {
                ++restored;
            }
        }
        for (const auto& grade : grades_)
        {
            auto* volume = grade.volume.Get();
            if (is_uobject_valid_fast(volume))
            {
                if (auto field = grade_field(volume, grade.field);
                    field && field->read() == grade.applied &&
                    field->flag->GetPropertyValueInContainer(field->settings))
                {
                    field->write(grade.original, grade.overridden);
                }
            }
        }
        if (!slots_.empty() || !grades_.empty())
        {
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            Output::send<LogLevel::Normal>(
                STR("[KH3APProbeCpp] Chaos scene restored slots={}/{} elapsed_ms={}\n"), restored,
                slots_.size(),
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                          started)
                    .count());
#else
            Output::send<LogLevel::Normal>(
                STR("[KH3APProbeCpp] Chaos scene restored slots={}/{}\n"), restored, slots_.size());
#endif
        }
        *this = RuntimeColorScene{};
    }
} // namespace kh3ap
