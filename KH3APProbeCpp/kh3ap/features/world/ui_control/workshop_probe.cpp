#include "kh3ap/features/world/ui_control/ui_probes.h"
#include "kh3ap/core/input/controller_input_profile.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/bridge/utilities.h"
#include "kh3ap/features/grants/keyblades/progressive_keyblade_level_helpers.h"
#include <Unreal/UObject.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UScriptStruct.hpp>
#include <cstring>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace kh3ap::ui_control_detail
{
    using namespace RC::Unreal;
    using namespace controller_input;

    std::string workshop_probe(uintptr_t base, bool craft, bool deposit)
    {
        NativeWorkshopSnapshot before, after;
        if (!try_query_native_workshop(before, nullptr))
        {
            throw std::runtime_error("workshop_snapshot_unavailable");
        }
        auto* table = UObjectGlobals::StaticFindObject<UObject*>(
            nullptr, nullptr,
            L"/Game/Load/Tres/ItemSynthesis/TresItemSynthesisData.TresItemSynthesisData");
        if (!is_uobject_valid_fast(table))
        {
            throw std::runtime_error("synthesis_table_unavailable");
        }
        auto* structure = field<UScriptStruct*>(table, data_table_row_struct_offset);
        if (!is_uobject_valid_fast(structure) ||
            structure->GetName() != L"TresItemSynthesisDataTable")
        {
            throw std::runtime_error("synthesis_structure_mismatch");
        }
        for (auto [name, expected] :
             {std::pair{L"m_RewardItem", 0x70}, {L"m_Condition", 0x78}, {L"m_FlagIndex", 0x68}})
        {
            auto* prop = find_struct_field_by_name(structure, name);
            if (!prop || prop->GetOffset_Internal() != expected)
            {
                throw std::runtime_error("synthesis_layout_mismatch");
            }
        }
        const auto data = field<uintptr_t>(table, 0x48);
        const auto count = field<int>(table, 0x50);
        if (!data || count < 1 || count > max_synthesis_selection_rows)
        {
            throw std::runtime_error("synthesis_rows_invalid");
        }
        uintptr_t row{};
        FName recipe{L"IS_0"};
        for (int i = 0; i < count; ++i)
        {
            if (field<FName>(reinterpret_cast<void*>(data), i * data_table_row_map_entry_bytes)
                    .ToString() == L"IS_0")
            {
                row = field<uintptr_t>(reinterpret_cast<void*>(data),
                                       i * data_table_row_map_entry_bytes +
                                           data_table_row_pointer_offset);
            }
        }
        if (!row ||
            field<uint8_t>(reinterpret_cast<void*>(row), synthesis_requirement_flag_offset) != 0 ||
            field<int>(reinterpret_cast<void*>(row), synthesis_requirement_count_offset) != 0)
        {
            throw std::runtime_error("ether_recipe_not_unconditionally_unlocked");
        }
        const auto owner = before.save_data - 0x870;
        auto* itemman =
            field<UObject*>(reinterpret_cast<void*>(owner), game_instance_item_manager_offset);
        if (!is_uobject_valid_fast(itemman) ||
            itemman->GetClassPrivate()->GetName() != L"TresItemMan")
        {
            throw std::runtime_error("workshop_item_manager_unavailable");
        }
        if (!signature(base + egs_synthesis_craft_rva,
                       {0x40, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57})
            // The AP item converter owns a six-byte detour at the entry.
            // Guard its unchanged tail; call the hooked entry so seeded
            // numeric AP markers retain the normal runtime mapping.
            || !signature(base + egs_item_convert_category_check_rva,
                          {0x8b, 0xd1, 0x0f, 0x84, 0x98, 0x00, 0x00, 0x00}))
        {
            throw std::runtime_error("synthesis_transaction_build_mismatch");
        }
        using Convert = int (*)(UObject*, FName);
        bool deposited;
        if (deposit)
        {
            if (!signature(base + egs_synthesis_deposit_rva,
                           {0x40, 0x55, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xe9}))
            {
                throw std::runtime_error("synthesis_deposit_build_mismatch");
            }
            using Deposit = bool (*)(void*);
            deposited = reinterpret_cast<Deposit>(base + egs_synthesis_deposit_rva)(
                reinterpret_cast<void*>(before.save_data));
        }
        std::array<int, synthesis_material_slot_count> material_ids{}, costs{}, stock_before{},
            stock_after{};
        for (int i = 0; i < synthesis_material_slot_count; ++i)
        {
            costs[i] =
                field<int>(reinterpret_cast<void*>(row),
                           synthesis_material_cost_offset + i * synthesis_material_slot_bytes);
            if (costs[i] == 0)
            {
                continue;
            }
            auto token =
                field<FName>(reinterpret_cast<void*>(row),
                             synthesis_material_token_offset + i * synthesis_material_slot_bytes);
            material_ids[i] =
                reinterpret_cast<Convert>(base + egs_item_token_conversion_rva)(itemman, token);
            if (material_ids[i] >> std::numeric_limits<uint8_t>::digits !=
                synthesis_material_item_category)
            {
                throw std::runtime_error("synthesis_material_category_mismatch");
            }
            stock_before[i] = field<int16_t>(
                reinterpret_cast<void*>(before.save_data),
                synthesis_stock_offset +
                    (material_ids[i] & std::numeric_limits<uint8_t>::max()) * sizeof(uint16_t));
        }
        const auto reward = field<FName>(reinterpret_cast<void*>(row), 0x70).ToString();
        bool success;
        if (craft)
        {
            using Craft = bool (*)(FName, void*, int, void*, UObject*);
            success = reinterpret_cast<Craft>(base + egs_synthesis_craft_rva)(
                recipe, reinterpret_cast<void*>(row), 1, reinterpret_cast<void*>(before.save_data),
                itemman);
        }
        if (!try_query_native_workshop(after, nullptr) || after.save_data != before.save_data)
        {
            throw std::runtime_error("workshop_context_changed");
        }
        bool consumed = success;
        for (int i = 0; i < synthesis_material_slot_count; ++i)
        {
            if (costs[i])
            {
                stock_after[i] = field<int16_t>(
                    reinterpret_cast<void*>(after.save_data),
                    synthesis_stock_offset +
                        (material_ids[i] & std::numeric_limits<uint8_t>::max()) * sizeof(uint16_t));
                consumed = consumed && stock_before[i] - stock_after[i] == costs[i];
            }
        }
        std::ostringstream json;
        json << std::boolalpha << "{\"recipe\":\"IS_0\",\"reward_token\":\"" << json_escape(reward)
             << "\",\"deposit_requested\":" << deposit << ",\"deposit_success\":" << deposited
             << ",\"craft_requested\":" << craft << ",\"native_success\":" << success
             << ",\"materials_consumed\":" << consumed
             << ",\"flag_before\":" << bool(before.synthesis[0] & 1)
             << ",\"flag_after\":" << bool(after.synthesis[0] & 1) << ",\"materials\":[";
        bool first = true;
        for (int i = 0; i < synthesis_material_slot_count; ++i)
        {
            if (costs[i])
            {
                if (!first)
                {
                    json << ',';
                }
                first = false;
                json << "{\"native_id\":" << material_ids[i] << ",\"cost\":" << costs[i]
                     << ",\"before\":" << stock_before[i] << ",\"after\":" << stock_after[i] << '}';
            }
        }
        json << "]}";
        return json.str();
    }
} // namespace kh3ap::ui_control_detail
