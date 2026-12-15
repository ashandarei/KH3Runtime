#include "kh3ap/features/player/characters/character_profile.h"
#include "kh3ap/features/player/combat/character_weapon_collisions.h"
#include "kh3ap/features/player/characters/swap/assets.h"
#include "kh3ap/features/player/player_animation_support.h"
#include "kh3ap/core/objects/asset_load_helpers.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include <Unreal/Property/FArrayProperty.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <Unreal/TArray.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UScriptStruct.hpp>
#include <array>
#include <stdexcept>
#include <type_traits>
#include <vector>
#define NOMINMAX
#include <Windows.h>

namespace kh3ap::character_weapon_collisions
{
    using namespace RC::Unreal;
    namespace
    {
        // EGS CL1065258: native BeginPlay's individual collision constructor.
        // It copies the shape parameters into a registered primitive and adds
        // that primitive to the component's collision/name lookup arrays.
        const uintptr_t create_collision_rva = character_native::rva(character_native::Site::underwater_collision_create);
        constexpr size_t collision_shape_bytes = 0x100;
        constexpr int maximum_weapon_shapes = 64;
        // Borrowed weapon attacks use their authored notify groups. SphereM
        // provides the dive finisher's 550-unit landing hitbox.
        constexpr std::array collision_groups{L"KB_StickM", L"KB_SphereS", L"ScrewL", L"SphereM"};
        FWeakObjectPtr sora_collision_template;
        struct CollisionShape
        {
            FName group;
            FName default_attack;
            std::array<std::byte, collision_shape_bytes - sizeof(FName) * 2> parameters;
        };
        static_assert(sizeof(CollisionShape) == collision_shape_bytes);

        UObject* object(UObject* owner, const wchar_t* name)
        {
            auto* result = is_uobject_valid_fast(owner)
                               ? try_read_reflected_object_property_value(owner, name)
                               : nullptr;
            return is_uobject_valid_fast(result) ? result : nullptr;
        }

        template <typename T> TArray<T>* array(UObject* owner, const wchar_t* name)
        {
            auto* field = is_uobject_valid_fast(owner) ? owner->GetPropertyByNameInChain(name) : nullptr;
            if (!field || !field->IsA<FArrayProperty>() ||
                static_cast<FArrayProperty*>(field)->GetInner()->GetElementSize() != sizeof(T))
            {
                throw std::runtime_error("weapon_array_layout");
            }
            if constexpr (std::is_same_v<T, CollisionShape>)
            {
                auto* inner = static_cast<FArrayProperty*>(field)->GetInner();
                auto* schema = inner->IsA<FStructProperty>()
                                   ? static_cast<FStructProperty*>(inner)->GetStruct()
                                   : nullptr;
                if (!is_uobject_valid_fast(schema) || schema->GetName() != L"TresAtkCollShapeAssetUnit" ||
                    schema->GetStructureSize() != sizeof(CollisionShape))
                {
                    throw std::runtime_error("weapon_collision_schema");
                }
            }
            auto* values = field->ContainerPtrToValuePtr<TArray<T>>(owner);
            if (values->Num() < 0 || values->Num() > maximum_weapon_shapes)
            {
                throw std::runtime_error("weapon_array_range");
            }
            return values;
        }

        bool has_shape(UObject* component, const FName& name)
        {
            for (const auto& shape : *array<CollisionShape>(component, L"CollisionShapesSrc"))
            {
                if (shape.group == name)
                {
                    return true;
                }
            }
            return false;
        }

        bool capture_template(UClass* type)
        {
            if (!is_uobject_valid_fast(type))
            {
                return false;
            }
            auto* component = object(type->GetClassDefaultObject(), L"MyAtkColl");
            if (!component)
            {
                return false;
            }
            for (const auto* group : collision_groups)
            {
                if (!has_shape(component, FName(group, FNAME_Add)))
                {
                    return false;
                }
            }
            character_swap_assets::retain_return_dependency(type);
            sora_collision_template = make_uobject_weak(component);
            return sora_collision_template.Get() == component;
        }
    } // namespace

    bool capture_sora(UObject* pawn)
    {
        sora_collision_template = {};
        for (auto* weapon : *array<UObject*>(object(pawn, L"MyEquipment"), L"m_WeaponEquips"))
        {
            if (!is_uobject_valid_fast(weapon))
            {
                continue;
            }
            for (auto* type = weapon->GetClassPrivate(); is_uobject_valid_fast(type);
                 type = type->GetSuperClass())
            {
                if (capture_template(type))
                {
                    return true;
                }
            }
        }
        // Agile Claws and Twin Yo-Yos replace both weapons with unrelated
        // classes. Resolve the preloaded base before suspending combat.
        return capture_template(find_loaded_runtime_asset_class(base_weapon_path));
    }

    bool prepare(UObject* pawn)
    {
        auto* weapons = array<UObject*>(object(pawn, L"MyEquipment"), L"m_WeaponEquips");
        UObject* primary{};
        std::vector<FName> missing;
        for (const auto* group : collision_groups)
        {
            const FName name(group, FNAME_Add);
            bool present = false;
            for (auto* weapon : *weapons)
            {
                if (auto* component = object(weapon, L"MyAtkColl"))
                {
                    if (!primary)
                    {
                        primary = component;
                    }
                    present = present || has_shape(component, name);
                }
            }
            if (!present)
            {
                missing.push_back(name);
            }
        }
        if (missing.empty())
        {
            return true;
        }
        auto* source = sora_collision_template.Get();
        if (!source)
        {
            throw std::runtime_error("weapon_collision_template_lost");
        }
        if (!primary)
        {
            return false;
        }
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        if (!player_animation_support::supported_skeleton_layout() || !character_native::verify_sites({character_native::Site::underwater_collision_create}))
        {
            throw std::runtime_error("weapon_collision_native_profile");
        }
        auto* destination = array<CollisionShape>(primary, L"CollisionShapesSrc");
        const auto first_new = destination->Num();
        for (const auto& name : missing)
        {
            bool found = false;
            for (const auto& shape : *array<CollisionShape>(source, L"CollisionShapesSrc"))
            {
                if (shape.group == name)
                {
                    destination->Add(shape);
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                throw std::runtime_error("weapon_sora_collision_missing");
            }
        }
        // Add only globally missing groups to the primary weapon. Giving
        // both Roxas weapons the same groups would duplicate contact hits.
        // The fixed-size native descriptor owns no dynamic arrays; its
        // UObject/curve references remain traced by the reflected array.
        // Append all descriptors before creating their native primitives.
        auto* primitives = array<UObject*>(primary, L"m_AtkColls");
        const auto before = primitives->Num();
        for (int index = first_new; index < destination->Num(); ++index)
        {
            reinterpret_cast<void (*)(UObject*, const CollisionShape*)>(base + create_collision_rva)(
                primary, &(*destination)[index]);
        }
        if (primitives->Num() != before + static_cast<int>(missing.size()))
        {
            throw std::runtime_error("weapon_collision_creation_failed");
        }
        return true;
    }
} // namespace kh3ap::character_weapon_collisions
