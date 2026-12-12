#include "kh3ap/features/world/ui_control/ui_probes.h"
#include "kh3ap/core/input/controller_input_profile.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/bridge/utilities.h"
#include "kh3ap/core/gfx/gfx_reflection_helpers.h"
#include <Unreal/UObject.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/FProperty.hpp>
#include <array>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <Unreal/FWeakObjectPtr.hpp>

namespace kh3ap::ui_control_detail
{
    using namespace RC::Unreal;
    using namespace controller_input;

    std::wstring command_pawn_identity(UObject* pawn)
    {
        if (!is_uobject_valid_fast(pawn))
        {
            throw std::runtime_error("command_pawn_unavailable");
        }
        FWeakObjectPtr weak{};
        weak = pawn;
        if (weak.Get() != pawn)
        {
            throw std::runtime_error("command_pawn_identity_unavailable");
        }
        static_assert(sizeof(weak) == 8);
        std::array<int32_t, 2> identity{};
        std::memcpy(identity.data(), &weak, sizeof(weak));
        return std::to_wstring(identity[0]) + L":" + std::to_wstring(identity[1]);
    }
    std::string command_snapshot(UObject* manager, UObject* pawn)
    {
        auto* hud = unique(L"TresUIP_HudCommand");
        if (!is_uobject_valid_fast(hud) ||
            try_read_reflected_object_property_value(hud, L"m_pUIManager") != manager)
        {
            throw std::runtime_error("command_hud_unavailable");
        }
        offset(hud, L"m_pGFxMainCmdList", hud_main_command_list_offset);
        offset(hud, L"m_pGFxSubCmdName", hud_subcommand_names_offset);
        const GfxProbeFunctionPaths paths{L"/Script/ScaleformUI.GFxObject:GetMemberValue",
                                          L"/Script/ScaleformUI.GFxObject:Invoke",
                                          L"/Script/ScaleformUI.GFxObject:SetMemberValue"};
        std::ostringstream out;
        out << "{\"nodes\":[";
        bool first = true;
        size_t node_count = 0;
        const auto emit = [&](UObject* object, std::wstring label)
        {
            if (!is_uobject_valid_fast(object))
            {
                return;
            }
            if (++node_count > max_command_tree_nodes)
            {
                throw std::runtime_error("command_tree_exceeds_bound");
            }
            if (!first)
            {
                out << ',';
            }
            first = false;
            out << "{\"name\":\"" << json_escape(label) << "\",\"members\":{";
            bool member_first = true;
            for (auto key :
                 {L"text", L"htmlText", L"currentFrame", L"currentLabel", L"selectedIndex",
                  L"visible", L"enabled", L"alpha", L"name", L"numChildren"})
            {
                const auto value = try_gfx_get_member_value(paths, object, key);
                if (!member_first)
                {
                    out << ',';
                }
                member_first = false;
                out << '"' << json_escape(key) << "\":\"" << json_escape(value) << '"';
            }
            out << "}}";
        };
        const auto tree = [&](auto&& self, UObject* object, std::wstring label, int depth) -> void
        {
            if (!is_uobject_valid_fast(object))
            {
                return;
            }
            emit(object, label);
            if (depth >= max_gfx_diagnostic_depth)
            {
                return;
            }
            const auto count = try_gfx_get_member_value_number(paths, object, L"numChildren");
            if (!count || *count < 0 || *count > max_gfx_diagnostic_children)
            {
                return;
            }
            for (int i = 0; i < static_cast<int>(*count); ++i)
            {
                auto* child = try_gfx_invoke_get_child_at(paths, object, i);
                self(self, child, label + L"/" + std::to_wstring(i), depth + 1);
            }
        };
        for (int i = 0; i < hud_main_command_count; ++i)
        {
            tree(tree, field<UObject*>(hud, hud_main_command_list_offset + i * sizeof(UObject*)),
                 L"main_" + std::to_wstring(i), 0);
        }
        for (int i = 0; i < hud_subcommand_count; ++i)
        {
            tree(tree, field<UObject*>(hud, hud_subcommand_names_offset + i * sizeof(UObject*)),
                 L"sub_" + std::to_wstring(i), 0);
            emit(field<UObject*>(hud, hud_subcommand_rows_offset + i * sizeof(UObject*)),
                 L"sub_row_" + std::to_wstring(i));
        }
        emit(field<UObject*>(hud, hud_root_offset), L"root");
        emit(field<UObject*>(hud, hud_subcommand_rows_offset), L"sub_list");
        auto* state_comp = try_read_reflected_object_property_value(pawn, L"MyStateComp");
        auto* state = is_uobject_valid_fast(state_comp)
                          ? try_read_reflected_object_property_value(state_comp, L"m_pCurrentState")
                          : nullptr;
        offset(pawn, L"m_MagicPoint", sora_magic_point_offset);
        out << "],\"pawn_identity\":\"" << json_escape(command_pawn_identity(pawn))
            << "\",\"mp\":" << field<int32_t>(pawn, sora_magic_point_offset) << ",\"sora_state\":\""
            << json_escape(is_uobject_valid_fast(state) ? state->GetFullName() : L"") << "\"}";
        return out.str();
    }
} // namespace kh3ap::ui_control_detail
