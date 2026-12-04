#include "alternate_abilities.h"
#include "character_swap.h"
#include "character_loadout_state.h"
#include "kh3ap/app/enums.h"
#include "kh3ap/bridge/utilities.h"
#include "kh3ap/features/grants/vbonus/vbonus_grant_internal.h"
#include "kh3ap/features/player/movement/kairi_glide.h"
#include "kh3ap/features/player/player_ids.h"
#include <Unreal/UClass.hpp>
#include <Unreal/UObject.hpp>
#include <format>

namespace kh3ap::alternate_abilities
{
    using namespace vbonus_detail;
    namespace
    {
        bool sync_entry(uint64_t record, std::wstring_view token, NormalizeAbilityEntry normalize,
                        std::optional<uint64_t> sora_record, std::wstring* failure)
        {
            const auto ability = try_resolve_runtime_enum_value(token);
            if (!ability || *ability == 0 || *ability > UINT8_MAX)
            {
                return fail_vanilla_ability_bank(std::format(L"alternate_ability_unknown:{}", token), failure);
            }
            const auto before = try_read_vanilla_ability_entry(record, *ability);
            if (!before)
            {
                return fail_vanilla_ability_bank(std::format(L"alternate_ability_unreadable:{}", token), failure);
            }
            // Chapter Aqua owns these three natively. Only KH3 swaps mirror Sora.
            bool owned = true;
            if (sora_record)
            {
                const auto source = try_read_vanilla_ability_entry(*sora_record, *ability);
                if (!source)
                {
                    return fail_vanilla_ability_bank(std::format(L"alternate_ability_unreadable:{}", token), failure);
                }
                owned = (*source & s_ability_owned_flag) != 0;
            }
            // Glide is an additional unlock for Kairi. Only the three shared abilities
            // lose their native sources when Sora lacks them.
            if (!owned && (token == kairi_glide_token || *before == 0))
            {
                return true;
            }
            // A player may have unequipped an owned ability in the alternate's menu.
            if (owned && (*before & s_ability_owned_flag))
            {
                return true;
            }
            uint32_t target = 0;
            if (owned)
            {
                const auto added = add_durable_ability_sources(*before | s_ability_equipped_flag, 1);
                if (!added)
                {
                    return fail_vanilla_ability_bank(std::format(L"alternate_ability_sources_full:{}", token), failure);
                }
                target = *added;
            }
            const auto address = record + s_sora_ability_table_offset + *ability * sizeof(uint32_t);
            const auto after = try_write_and_normalize_ability_entry(address, target, normalize);
            constexpr auto enabled = s_ability_owned_flag | s_ability_equipped_flag;
            if (after && (owned ? ((*after & enabled) == enabled &&
                                  durable_ability_source_count(*after) == durable_ability_source_count(*before) + 1)
                                : *after == 0))
            {
                return true;
            }
            const bool restored = try_write_process_bytes(address, &*before, sizeof(*before));
            return fail_vanilla_ability_bank(std::format(L"alternate_ability_{}_failed:{}",
                restored ? L"readback" : L"rollback", token), failure);
        }
    }

    void restore_chapter_aqua_defaults(RC::Unreal::UObject* parameter)
    {
        // Castle Town and KH3 swaps use the same supplemental Aqua record.
        // Chapter binding has already validated the possessed Aqua and her base parameter.
        const auto& functions = native_vbonus_bank_function_cache();
        if (!functions.ready)
        {
            throw std::runtime_error("chapter_aqua_ability_functions_unavailable");
        }
        auto* owner = static_cast<RC::Unreal::UObject*>(functions.get_save_owner());
        const auto record = try_read_process_value<uint64_t>(
            reinterpret_cast<uint64_t>(parameter) + s_sora_record_from_equipment_offset);
        static_assert(character_loadouts::identities.front()[1] == player_id_value(PlayerId::Aqua));
        if (!is_uobject_valid_fast(owner) || owner->GetClassPrivate()->GetName() != L"TresGameInstance" ||
            !record || *record != reinterpret_cast<uint64_t>(owner) + s_active_save_data_offset +
                                  character_loadouts::supplemental_offset)
        {
            throw std::runtime_error("chapter_aqua_ability_record_mismatch");
        }
        for (const auto token : shared)
        {
            std::wstring failure;
            if (!sync_entry(*record, token, functions.normalize_ability_entry, std::nullopt, &failure))
            {
                throw std::runtime_error(to_utf8(failure));
            }
        }
    }

    bool refresh(RC::Unreal::UObject* pawn, std::wstring* failure)
    {
        const int player_id = character_swap::owned_player_id(pawn);
        if (player_id < 0 || is_standard_sora_player_id(player_id))
        {
            return true;
        }
        VanillaSoraAbilityBanks sora{};
        if (!try_resolve_vanilla_sora_ability_banks(pawn, &sora, failure) || !sora.persistent_only)
        {
            return false;
        }
        auto* parameter = try_read_reflected_object_property_value(pawn, L"m_pBaseParam");
        if (!is_uobject_valid_fast(parameter) || parameter->GetClassPrivate()->GetName() != L"TresChrBaseParam")
        {
            return fail_vanilla_ability_bank(L"alternate_ability_parameter_unavailable", failure);
        }
        const auto record = try_read_process_value<uint64_t>(
            reinterpret_cast<uint64_t>(parameter) + s_sora_record_from_equipment_offset);
        if (!record || *record == sora.active_record || *record == sora.staging_record)
        {
            return fail_vanilla_ability_bank(L"alternate_ability_requires_own_record", failure);
        }
        for (const auto token : shared)
        {
            if (!sync_entry(*record, token, sora.normalize_ability_entry, sora.active_record, failure))
            {
                return false;
            }
        }
        if (player_id == player_id_value(PlayerId::Kairi))
        {
            if (!kairi_glide::prepare_jump_priority())
            {
                return fail_vanilla_ability_bank(L"kairi_jump_priority_unavailable", failure);
            }
            return sync_entry(*record, kairi_glide_token, sora.normalize_ability_entry, sora.active_record, failure);
        }
        return true;
    }
}
