#pragma once
#include "kh3ap/features/world/portals/final_door_policy.h"
#include <algorithm>

namespace kh3ap::portals
{
    // Same nine milestones as the goal plus the Roxas and Kairi story milestones.
    inline constexpr auto garden_worlds = []
    {
        std::array<final_door::WorldFlag, 11> flags{};
        std::copy(final_door::worlds.begin(), final_door::worlds.end(), flags.begin());
        flags[9] = {L"gameflow_VBONUS_075_kg_007", 1, true};
        flags[10] = {L"gameflow_VBONUS_DLC_015_kg_012", 1, true};
        return flags;
    }();

    // Indexes correspond to garden_worlds. Values are RG03's original symbol numbers.
    inline constexpr std::array<int, 11> data_symbols{4, 3, 12, 7, 11, 6, 5, 10, 2, 9, 1};
    inline constexpr int saix = 8, xion = 13;
    inline constexpr int saix_required_worlds = 3;

    struct GardenClears
    {
        std::array<bool, garden_worlds.size()> worlds{};
        int count(bool goal_only = false) const
        {
            return static_cast<int>(std::count(
                worlds.begin(),
                goal_only ? worlds.begin() + final_door::worlds.size() : worlds.end(), true));
        }
        bool unlocked(int symbol, bool oathkeeper, bool oblivion) const
        {
            if (symbol == xion)
            {
                return oathkeeper && oblivion;
            }
            if (symbol == saix)
            {
                return count() >= saix_required_worlds;
            }
            for (size_t i = 0; i < data_symbols.size(); ++i)
            {
                if (symbol == data_symbols[i])
                {
                    return worlds[i];
                }
            }
            return false;
        }
    };
} // namespace kh3ap::portals
