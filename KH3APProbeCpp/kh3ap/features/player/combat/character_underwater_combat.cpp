#include "kh3ap/features/player/combat/character_underwater_combat.h"
#include "kh3ap/features/player/characters/swap/swap.h"
#include "kh3ap/features/player/player_animation_support.h"
#include "kh3ap/core/objects/asset_load_helpers.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/features/kh02/core/kh02_data_table.h"
#include <Unreal/FMemory.hpp>
#include <Unreal/Property/FArrayProperty.hpp>
#include <Unreal/TArray.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace kh3ap::character_underwater_combat
{
    using namespace RC::Unreal;
    namespace
    {
        constexpr int maximum_attack_row_bytes = 4096;
        constexpr std::array damage_rows{L"SEA_VERTICAL", L"SEA_PULSE", L"SEA_SPIRAL", L"SEA_FINISH"};
        UObject* object(UObject* owner, const wchar_t* name)
        {
            auto* result = is_uobject_valid_fast(owner)
                               ? try_read_reflected_object_property_value(owner, name)
                               : nullptr;
            return is_uobject_valid_fast(result) ? result : nullptr;
        }

        void prepare_damage(UObject* source, UObject* destination)
        {
            constexpr auto schema_path = L"/Script/TresGame.TresAttackDataTable";
            Kh02DataTableView sora(source, schema_path, "underwater_source_damage_layout");
            Kh02DataTableView alternate(destination, schema_path, "underwater_destination_damage_layout");
            const auto bytes = sora.schema->GetStructureSize();
            if (sora.schema != alternate.schema || bytes < 1 || bytes > maximum_attack_row_bytes)
            {
                throw std::runtime_error("underwater_damage_schema");
            }
            for (const auto* name : damage_rows)
            {
                if (alternate.find(name))
                {
                    continue;
                }
                auto* original = sora.find(name);
                if (!original)
                {
                    throw std::runtime_error("underwater_damage_row_missing");
                }
                auto* copy = FMemory::Malloc(bytes);
                if (!copy)
                {
                    throw std::bad_alloc();
                }
                sora.schema->InitializeStruct(copy);
                sora.schema->CopyScriptStruct(copy, original);
                // Preserve native physical damage coefficients, hit reactions,
                // target/team checks and finisher behavior.
                if (!alternate.insert(name, copy))
                {
                    sora.schema->DestroyStruct(copy);
                    FMemory::Free(copy);
                    throw std::runtime_error("underwater_damage_row_insert");
                }
            }
        }

        void prepare_projectiles(UObject* equipment, UObject* source, UClass* vertical, UClass* pulse)
        {
            struct Entry
            {
                FName name;
                UClass* type;
            };
            static_assert(sizeof(Entry) == 16);
            auto* list_field = source->GetPropertyByNameInChain(L"Projectiles");
            auto* set_field = equipment->GetPropertyByNameInChain(L"m_ProjectileSet");
            if (!list_field || !list_field->IsA<FArrayProperty>() ||
                static_cast<FArrayProperty*>(list_field)->GetInner()->GetElementSize() != sizeof(Entry) ||
                !set_field || set_field->GetClass().GetName() != L"ObjectProperty" ||
                set_field->GetElementSize() != sizeof(UObject*))
            {
                throw std::runtime_error("underwater_projectile_set_layout");
            }
            auto* original = list_field->ContainerPtrToValuePtr<TArray<Entry>>(source);
            const std::array required{Entry{FName(L"SEA_VERTICAL", FNAME_Add), vertical},
                                      Entry{FName(L"SEA_PULSE", FNAME_Add), pulse}};
            std::vector<Entry> missing;
            for (const auto& entry : required)
            {
                bool authored = false;
                for (const auto& current : *original)
                {
                    authored =
                        authored || (current.name == entry.name && is_uobject_valid_fast(current.type));
                }
                if (!authored)
                {
                    missing.push_back(entry);
                }
            }
            if (missing.empty())
            {
                return;
            }
            FStaticConstructObjectParameters parameters(source->GetClassPrivate(), equipment);
            parameters.SetFlags = RF_Transient;
            auto* private_set = UObjectGlobals::StaticConstructObject(parameters);
            if (!is_uobject_valid_fast(private_set))
            {
                throw std::runtime_error("underwater_projectile_set_create");
            }
            auto* entries = list_field->ContainerPtrToValuePtr<TArray<Entry>>(private_set);
            for (const auto& entry : *original)
            {
                entries->Add(entry);
            }
            for (const auto& entry : missing)
            {
                entries->Add(entry);
            }
            *set_field->ContainerPtrToValuePtr<UObject*>(equipment) = private_set;
        }
    } // namespace

    bool prepare(UObject* pawn)
    {
        if (!character_swap::owns_swap_pawn(pawn))
        {
            return true;
        }
        auto* source = find_loaded_runtime_asset(player_animation_support::sora_attack_data_path);
        auto* destination =
            object(object(object(pawn, L"MyAtkColl"), L"m_pOwnerDataTableSet"), L"m_AttackData");
        auto* equipment = object(pawn, L"MyEquipment");
        auto* projectiles = object(equipment, L"m_ProjectileSet");
        auto* vertical = find_loaded_runtime_asset_class(vertical_projectile_path);
        auto* pulse = find_loaded_runtime_asset_class(pulse_projectile_path);
        if (!source || !destination || !projectiles || !vertical || !pulse)
        {
            return false;
        }
        prepare_damage(source, destination);
        prepare_projectiles(equipment, projectiles, vertical, pulse);
        return true;
    }
} // namespace kh3ap::character_underwater_combat
