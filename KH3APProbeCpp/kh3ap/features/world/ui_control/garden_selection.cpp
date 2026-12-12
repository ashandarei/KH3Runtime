#include "kh3ap/features/world/ui_control/ui_probes.h"
#include "kh3ap/core/input/controller_input_profile.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include <Unreal/UObject.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UScriptStruct.hpp>
#include <Unreal/Property/FBoolProperty.hpp>
#include <Unreal/Property/FArrayProperty.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <cstring>
#include <stdexcept>

namespace kh3ap::ui_control_detail
{
    using namespace RC::Unreal;
    using namespace controller_input;

    UObject* frozen_garden_portal(const wchar_t* story_flag)
    {
        std::vector<UObject*> objects;
        UObjectGlobals::FindAllOf(L"Portal_Base_C", objects);
        UObject* found = nullptr;
        for (auto* object : objects)
        {
            if (!is_uobject_valid_fast(object) ||
                object->GetPathName().find(L"GoA_01:PersistentLevel.") == std::wstring::npos)
            {
                continue;
            }
            const bool dark_world = _wcsicmp(story_flag, L"gameflow_DW") == 0;
            const auto flag = try_read_object_name_property(
                object, dark_world ? L"LockedKeyItem" : L"FinishedFlagName");
            if (!flag || _wcsicmp(flag->c_str(), dark_world ? L"WEP_KEYBLADE_SO_014" : story_flag))
            {
                continue;
            }
            if (found)
            {
                throw std::runtime_error("garden_frozen_portal_ambiguous");
            }
            found = object;
        }
        if (!found)
        {
            throw std::runtime_error("garden_frozen_portal_missing");
        }
        return found;
    }
    UObject* frozen_menu_widget()
    {
        std::vector<UObject*> objects;
        UObjectGlobals::FindAllOf(L"W_SaveChoiceUI_C", objects);
        UObject* found = nullptr;
        for (auto* object : objects)
        {
            if (!is_uobject_valid_fast(object) ||
                object->GetPathName().find(L"Default__") != std::wstring::npos)
            {
                continue;
            }
            UiProbeCall visible(object, L"IsInViewport");
            visible.run();
            auto* result = find_function_param_by_name(visible.function, L"ReturnValue");
            if (!result || !result->IsA<FBoolProperty>())
            {
                throw std::runtime_error("garden_widget_visibility_layout");
            }
            if (!static_cast<FBoolProperty*>(result)->GetPropertyValueInContainer(
                    visible.params.data()))
            {
                continue;
            }
            if (found)
            {
                throw std::runtime_error("garden_frozen_menu_ambiguous");
            }
            found = object;
        }
        return found;
    }
    std::vector<GardenAreaRow> displayed_garden_areas(UObject* widget)
    {
        // FilteredList is the world's candidate catalog, including rows the
        // evaluator rejects. Only Save Items contains displayed buttons.
        auto* property = widget->GetPropertyByNameInChain(L"Save Items");
        if (!property || !property->IsA<FArrayProperty>())
        {
            throw std::runtime_error("garden_filtered_list_layout");
        }
        struct Array
        {
            UObject** data;
            int32_t num, max;
        };
        const auto values = *property->ContainerPtrToValuePtr<Array>(widget);
        if (values.num < 0 || values.num > max_ui_value_entries || values.max < values.num ||
            (values.num && !values.data))
        {
            throw std::runtime_error("garden_filtered_list_bounds");
        }
        std::vector<GardenAreaRow> result;
        for (int i = 0; i < values.num; ++i)
        {
            auto* entry = values.data[i];
            auto* row = is_uobject_valid_fast(entry) ? entry->GetPropertyByNameInChain(L"AreaRow")
                                                     : nullptr;
            if (!row || !row->IsA<FStructProperty>() ||
                row->GetElementSize() != garden_selection_row_bytes)
            {
                throw std::runtime_error("garden_displayed_row_layout");
            }
            auto* type = static_cast<FStructProperty*>(row)->GetStruct();
            auto* map = find_struct_field_by_name(type, L"MapName");
            auto* tag = find_struct_field_by_name(type, L"SavePointName");
            if (!map || !tag || map->GetClass().GetName() != L"NameProperty" ||
                tag->GetClass().GetName() != L"NameProperty" || map->GetElementSize() != sizeof(FName) ||
                tag->GetElementSize() != sizeof(FName))
            {
                throw std::runtime_error("garden_area_identity_layout");
            }
            auto* data = row->ContainerPtrToValuePtr<void>(entry);
            result.push_back({map->ContainerPtrToValuePtr<FName>(data)->ToString(),
                              tag->ContainerPtrToValuePtr<FName>(data)->ToString(), data});
        }
        return result;
    }

    std::vector<FName> frozen_menu_rows(UObject* widget)
    {
        std::vector<FName> result;
        for (const auto& row : displayed_garden_areas(widget))
        {
            result.emplace_back(row.player_start == L"fz_02_Lv_AP_Save_01" ? L"FZ_SAVE08" :
                                row.player_start.c_str());
        }
        return result;
    }

    void select_displayed_garden_area(UObject* widget, const void* row)
    {
        UiProbeCall select(widget, L"Entry Button Selected");
        auto* parameter = find_function_param_by_name(select.function, L"AreaRow");
        if (!parameter || !parameter->IsA<FStructProperty>() ||
            parameter->GetElementSize() != garden_selection_row_bytes ||
            parameter->GetOffset_Internal() + parameter->GetElementSize() > select.params.size())
        {
            throw std::runtime_error("garden_selection_row_layout");
        }
        std::memcpy(parameter->ContainerPtrToValuePtr<void>(select.params.data()), row,
                    garden_selection_row_bytes);
        select.run();
    }
    void select_frozen_menu_row(UObject* widget, const wchar_t* row_name,
                                const wchar_t* player_start)
    {
        auto* table = UObjectGlobals::StaticFindObject<UObject*>(
            nullptr, nullptr,
            L"/Game/Blueprints/GoA/Data/KH3AreaSelectData_DT.KH3AreaSelectData_DT");
        if (!is_uobject_valid_fast(table))
        {
            throw std::runtime_error("garden_table_missing");
        }
        struct Entry
        {
            FName name;
            const void* row;
            uint64_t hash;
        };
        const auto data = field<Entry*>(table, 0x48);
        const int count = field<int32_t>(table, 0x50);
        if (!data || count < 1 || count > max_garden_selection_rows)
        {
            throw std::runtime_error("garden_table_bounds");
        }
        const void* row = nullptr;
        for (int i = 0; i < count; ++i)
        {
            if (data[i].name.ToString() == row_name)
            {
                row = data[i].row;
            }
        }
        if (!row ||
            field<FName>(row, garden_selection_player_start_offset).ToString() != player_start)
        {
            throw std::runtime_error("garden_frozen_player_start_changed");
        }
        select_displayed_garden_area(widget, row);
    }
} // namespace kh3ap::ui_control_detail
