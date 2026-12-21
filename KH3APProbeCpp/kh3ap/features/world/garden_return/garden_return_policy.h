#pragma once

#include "kh3ap/features/kh02/core/kh02_host_world.h"
#include "kh3ap/features/player/player_state_ids.h"
#include "kh3ap/features/world/space/space_policy.h"
#include <optional>
#include <string_view>

namespace kh3ap
{
    constexpr bool camp_return_state_allowed(std::optional<uint8_t> state)
    {
        return state && *state != player_state_ids::game_over &&
               *state != player_state_ids::die && *state != player_state_ids::vanish_die;
    }

    struct CampReturnLanding
    {
        std::wstring_view flag;
        std::wstring_view label;
    };

    constexpr std::optional<CampReturnLanding> camp_return_landing(std::wstring_view world)
    {
        // Match the first force-open landing in the Garden portal. Prepare &
        // Retry can open camp before any destination is selectable.
        if (world.starts_with(L"World /Game/Levels/ra/"))
        {
            return CampReturnLanding{L"gameflow_RA", L"RA_FOREST_EVENT4"};
        }
        // Dark Inferno χ, Anti-Aqua and Terra-Xehanort precede KG_RE_SAVE01.
        if (world.starts_with(L"World /Game/Levels/kg_DLC/kg_04/") ||
            world.starts_with(L"World /Game/Levels/dw_DLC/dw_22/") ||
            world.starts_with(L"World /Game/Levels/kg_DLC/kg_08/"))
        {
            return CampReturnLanding{L"gameflow_KG_DLC", L"KG_DLC_04_EVENT_07"};
        }
        return std::nullopt;
    }

    constexpr bool camp_is_kh02_world(std::wstring_view world)
    {
        return is_kh02_host_world(world);
    }
    constexpr bool camp_return_world_allowed(std::wstring_view world)
    {
        // Prepare & Retry opens camp in the opening Darkside arena. Leaving
        // here would bypass the encounter and its normal transition to Garden.
        if (world == L"World /Game/Levels/ew_DLC/ew_04/ew_04.ew_04") return false;
        return camp_is_kh02_world(world) || space::camp_returns_to_space(world) || world.find(L"/Game/Levels/") != world.npos;
    }
}
