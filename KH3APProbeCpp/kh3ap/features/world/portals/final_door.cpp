#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "kh3ap/features/world/portals/portal_reflection.h"
#include "kh3ap/features/world/portals/final_door.h"
#include "kh3ap/features/world/portals/final_door_policy.h"
#include "kh3ap/features/world/space/space_access.h"
#include "kh3ap/core/objects/asset_load_helpers.h"
#include "kh3ap/bridge/rewards/reconciliation/reconciliation.h"
#include <Unreal/AActor.hpp>
#include <Unreal/World.hpp>
#include <Unreal/FFrame.hpp>
#include <Unreal/GameplayStatics.hpp>
#include <Unreal/TArray.hpp>
#include <Unreal/Property/FBoolProperty.hpp>
#include <Unreal/Property/FArrayProperty.hpp>
#include <set>

namespace kh3ap::portals
{
    using namespace RC::Unreal;

    namespace
    {
        constexpr auto twilight_comparison_parameter_bytes = 17;
        constexpr auto twilight_comparison_label_offset = 8;
    } // namespace

    FinalDoor::~FinalDoor()
    {
        unsubscribe_game_flags(final_flags);
    }

    void FinalDoor::clear(bool restore_materials)
    {
        if (restore_materials && marked_material.Get())
        {
            restore_heart_surface(final_actor.Get());
        }
        shown_mark = {};
        marked_material = {};
        final_actor = FWeakObjectPtr{};
        desired_worlds.reset();
        displayed_worlds.reset();
        counter_next_check = {};
        counter_load_deadline = {};
        final_enabled.reset();
        final_pending = true;
    }

    void FinalDoor::tick(Clock::time_point now, const RuntimeSpaceAccess& access,
                         const FWeakObjectPtr& observed_pawn, bool active)
    {
        update_final_door(access, observed_pawn, active);
        if (active)
        {
            update_world_counter(now);
        }
    }

    void FinalDoor::update_world_counter(Clock::time_point now)
    {
        if (desired_worlds == displayed_worlds || now < counter_next_check)
        {
            return;
        }
        auto* actor = final_actor.Get();
        auto* counter = actor ? object_property(actor, L"APWorldsCounter") : nullptr;
        if (!counter)
        {
            counter_next_check = Clock::time_point::max();
            throw std::runtime_error("final_door_counter_component");
        }
        if (!desired_worlds)
        {
            Call hide(counter, L"SetTemplate");
            hide.object_arg(L"NewTemplate", nullptr);
            hide.run();
            counter_load_deadline = {};
            displayed_worlds.reset();
            return;
        }

        // Use the same Cascade effect and digit parameter as Sora's Death Sentence.
        constexpr auto effect_path =
            L"/Game/Effects/dlc02/enemy/e_ex357/par/ve_ex357_dth_num.ve_ex357_dth_num";
        if (!object_property(counter, L"Template"))
        {
            auto* effect = find_loaded_runtime_asset(effect_path);
            if (!effect)
            {
                if (counter_load_deadline == Clock::time_point{})
                {
                    if (!request_runtime_asset_load(actor, effect_path, nullptr, 0x504f52d0))
                    {
                        counter_next_check = Clock::time_point::max();
                        throw std::runtime_error("final_door_counter_load_request");
                    }
                    counter_load_deadline = now + std::chrono::seconds(20);
                }
                if (now >= counter_load_deadline)
                {
                    counter_next_check = Clock::time_point::max();
                    throw std::runtime_error("final_door_counter_load_timeout");
                }
                counter_next_check = now + std::chrono::milliseconds(100);
                return;
            }
            Call assign(counter, L"SetTemplate");
            assign.object_arg(L"NewTemplate", effect);
            assign.run();
        }

        const auto parameter = [counter](const wchar_t* name, float value)
        {
            Call set(counter, L"SetFloatParameter");
            if (!write_name_or_string_function_param(set.field(L"ParameterName"), set.data.data(),
                                                     name) ||
                !write_float_function_param(set.field(L"Param"), set.data.data(), value))
            {
                throw std::runtime_error("final_door_counter_parameter");
            }
            set.run();
        };
        parameter(L"num", static_cast<float>(*desired_worlds));
        parameter(L"num_col", *desired_worlds > 0 ? 1.f : 0.f);
        if (!displayed_worlds)
        {
            Call activate(counter, L"ActivateSystem");
            activate.run();
        }
        displayed_worlds = desired_worlds;
    }

    void FinalDoor::restore_heart_surface(UObject* actor)
    {
        if (is_uobject_valid_fast(actor))
        {
            auto* stock = object_property(actor, L"APOriginalHeartSurface");
            auto* mesh = object_property(actor, L"MyMesh");
            if (stock && mesh)
            {
                set_material(mesh, stock);
                auto* saved = actor->GetPropertyByNameInChain(L"APOriginalHeartSurface");
                *saved->ContainerPtrToValuePtr<UObject*>(actor) = nullptr;
            }
        }
        shown_mark = {};
        marked_material = {};
    }

    void FinalDoor::show_portal_mark(UObject* actor, int remaining)
    {
        if (!remaining)
        {
            restore_heart_surface(actor);
            return;
        }
        auto* defaults = actor->GetClassPrivate()->GetClassDefaultObject();
        auto* property = defaults->GetPropertyByNameInChain(L"APHeartMarks");
        if (!property || !property->IsA<FArrayProperty>() ||
            static_cast<FArrayProperty*>(property)->GetInner()->GetElementSize() !=
                sizeof(UObject*))
        {
            return;
        }
        const auto& marks = *property->ContainerPtrToValuePtr<TArray<UObject*>>(defaults);
        if (remaining > marks.Num() || !is_uobject_valid_fast(marks[remaining - 1]))
        {
            return;
        }
        auto* mesh = object_property(actor, L"MyMesh");
        auto* mid = marked_material.Get();
        if (!is_uobject_valid_fast(mid))
        {
            auto* surface = object_property(defaults, L"APHeartSurfaceMaterial");
            auto* saved = actor->GetPropertyByNameInChain(L"APOriginalHeartSurface");
            if (!surface || !mesh || !saved || saved->GetClass().GetName() != L"ObjectProperty" ||
                saved->GetElementSize() != sizeof(UObject*))
            {
                return;
            }

            Call current(mesh, L"GetMaterial");
            current.index();
            current.run();
            auto* applied = try_read_function_object_param(current.function, current.data.data(),
                                                           L"ReturnValue");
            if (!is_uobject_valid_fast(applied))
            {
                return;
            }
            if (object_property(applied, L"Parent") == surface)
            {
                // The same actor can survive a canceled map transition.
                mid = applied;
            }
            else
            {
                // The actor retains its original MID through GC and canceled
                // travel, and releases it naturally when its level unloads.
                auto* stock = saved->ContainerPtrToValuePtr<UObject*>(actor);
                *stock = applied;
                Call create(mesh, L"CreateDynamicMaterialInstance");
                create.index();
                create.object_arg(L"SourceMaterial", surface);
                create.run();
                mid = try_read_function_object_param(create.function, create.data.data(),
                                                     L"ReturnValue");
                if (!is_uobject_valid_fast(mid) || object_property(mid, L"Parent") != surface)
                {
                    restore_heart_surface(actor);
                    throw std::runtime_error("final_door_heart_surface");
                }
            }
            marked_material = make_uobject_weak(mid);
        }
        auto* mark = marks[remaining - 1];
        if (shown_mark.Get() == mark)
        {
            return;
        }
        texture(mid, L"Mark_Texture", mark);
        shown_mark = make_uobject_weak(mark);
    }

    bool FinalDoor::refresh_clears(bool force)
    {
        if (!final_subscribed)
        {
            std::set<uint64_t> watched;
            for (const auto& flag : garden_worlds)
            {
                FName name(std::wstring{flag.name}, FNAME_Add);
                uint64_t raw{};
                static_assert(sizeof(name) == sizeof(raw));
                std::memcpy(&raw, &name, sizeof(raw));
                watched.insert(raw);
            }
            FName twilight_clear(L"gameflow_WM_WORLD_TT", FNAME_Add);
            uint64_t twilight_raw{};
            std::memcpy(&twilight_raw, &twilight_clear, sizeof(twilight_raw));
            watched.insert(twilight_raw);
            final_flags.configure(std::move(watched));
            subscribe_game_flags(final_flags);
            subscribe_game_flags(final_flags, true);
            final_subscribed = true;
        }
        if (!force && !final_flags.pending())
        {
            return false;
        }
        final_flags.take();
        auto* owner = library(L"/Script/TresGame.Default__TresGameBlueprintLibrary");
        GardenClears current;
        size_t index = 0;
        for (const auto& flag : garden_worlds)
        {
            Call query(owner, flag.boolean ? L"GetGameFlagBoolean" : L"GetGameFlag");
            if (!write_name_or_string_function_param(query.field(L"FlagName"), query.data.data(),
                                                     std::wstring{flag.name}))
            {
                throw std::runtime_error("final_door_flag_name");
            }
            query.run();
            auto* result = query.field(L"ReturnValue");
            if (flag.boolean)
            {
                if (!result->IsA<FBoolProperty>())
                {
                    throw std::runtime_error("final_door_boolean_flag");
                }
                current.worlds[index++] =
                    static_cast<FBoolProperty*>(result)->GetPropertyValueInContainer(
                        query.data.data());
            }
            else
            {
                if (result->GetClass().GetName() != L"IntProperty" ||
                    result->GetElementSize() != sizeof(int32_t))
                {
                    throw std::runtime_error("final_door_integer_flag");
                }
                bool cleared =
                    *result->ContainerPtrToValuePtr<int>(query.data.data()) >= flag.threshold;
                if (cleared && flag.name == L"gameflow_TT")
                {
                    Call twilight(owner, L"GreaterEqual_FlagLabel");
                    FName flag_name(L"gameflow_WM_WORLD_TT", FNAME_Add);
                    FName label(L"WM_WORLD_TT_CLEARED", FNAME_Add);
                    if (twilight.function->GetParmsSize() != twilight_comparison_parameter_bytes)
                    {
                        throw std::runtime_error("final_door_twilight_signature");
                    }
                    std::memcpy(twilight.data.data(), &flag_name, sizeof(flag_name));
                    std::memcpy(twilight.data.data() + twilight_comparison_label_offset, &label,
                                sizeof(label));
                    twilight.run();
                    auto* out = twilight.field(L"ReturnValue");
                    if (!out->IsA<FBoolProperty>())
                    {
                        throw std::runtime_error("final_door_twilight_result");
                    }
                    cleared = static_cast<FBoolProperty*>(out)->GetPropertyValueInContainer(
                        twilight.data.data());
                }
                current.worlds[index++] = cleared;
            }
        }
        clears = current;
        invalidate();
        return true;
    }

    void FinalDoor::bind(UObject* context)
    {
        invalidate();
        if (is_uobject_valid_fast(final_actor.Get()))
        {
            return;
        }
        auto* klass = find_loaded_runtime_asset_class(
            L"/Game/Maps/GardenOfAssemblage/uasset/Actors/g_rg_symbol_01/Portal01.Portal01_C");
        if (!klass)
        {
            return;
        }
        TArray<AActor*> actors;
        UGameplayStatics::GetAllActorsOfClass(context, klass, actors);
        if (actors.Num() != 1 || !is_uobject_valid_fast(actors[0]))
        {
            return;
        }
        final_actor = make_uobject_weak(actors[0]);
        desired_worlds.reset();
        displayed_worlds.reset();
        counter_next_check = {};
        counter_load_deadline = {};
        final_enabled.reset();
        final_pending = true;
    }
    void FinalDoor::update_final_door(const RuntimeSpaceAccess& access,
                                      const FWeakObjectPtr& observed_pawn, bool active)
    {
        const auto view = reconciliation::view();
        if (view != final_view)
        {
            final_view = view;
            final_pending = true;
        }
        if (!final_pending || !active)
        {
            return;
        }
        auto* actor = final_actor.Get();
        auto* context = observed_pawn.Get();
        if (!is_uobject_valid_fast(actor) || !is_uobject_valid_fast(context))
        {
            return;
        }
        auto* gate = actor->GetPropertyByNameInChain(L"APFinalDoorEnabled");
        auto* reactor = object_property(actor, L"TresReactor");
        if (!gate || !gate->IsA<FBoolProperty>() || !reactor)
        {
            throw std::runtime_error("final_door_asset_contract");
        }
        auto* owner = library(L"/Script/TresGame.Default__TresGameBlueprintLibrary");
        const int completed = clears.count(true);
        Call stock(owner, L"BP_TresGetBackyardItemNum");
        stock.object_arg(L"WorldContextObject", context);
        if (!write_name_or_string_function_param(stock.field(L"InItemKeyName"), stock.data.data(),
                                                 L"KEY_ITEM17"))
        {
            throw std::runtime_error("final_door_heart_token");
        }
        stock.run();
        auto* count = stock.field(L"ReturnValue");
        if (count->GetClass().GetName() != L"IntProperty" ||
            count->GetElementSize() != sizeof(int32_t))
        {
            throw std::runtime_error("final_door_heart_count");
        }
        const int hearts = *count->ContainerPtrToValuePtr<int>(stock.data.data());
        const bool ready = access.access_ready && view->ready && view->seed == access.seed &&
                           view->slot == access.ap_slot;
        const bool enabled = final_door::enabled(ready, hearts, access.heart_piece_count, completed,
                                                 access.worlds_required);
        static_cast<FBoolProperty*>(gate)->SetPropertyValueInContainer(actor, enabled);
        if (!final_enabled || *final_enabled != enabled)
        {
            restore_heart_surface(actor);
            Call change(actor, L"IsEnabled");
            change.run();
            final_enabled = enabled;
        }
        Call reactor_active(reactor, L"BP_IsGimmickComponentActive");
        reactor_active.run();
        auto* actual = reactor_active.field(L"ReturnValue");
        if (!actual->IsA<FBoolProperty>() ||
            static_cast<FBoolProperty*>(actual)->GetPropertyValueInContainer(
                reactor_active.data.data()) != enabled)
        {
            throw std::runtime_error("final_door_reactor_readback");
        }
        final_pending = false;
        const bool show = ready && final_door::valid_requirements(access.heart_piece_count,
                                                                  access.worlds_required);
        const int remaining = show ? final_door::remaining(hearts, access.heart_piece_count) : 0;
        desired_worlds =
            show && !enabled
                ? std::optional{final_door::remaining(completed, access.worlds_required)}
                : std::nullopt;
        show_portal_mark(actor, remaining);
    }
} // namespace kh3ap::portals
