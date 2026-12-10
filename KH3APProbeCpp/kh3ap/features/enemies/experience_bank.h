#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

namespace kh3ap::experience_bank
{
    inline constexpr int maximum_experience = 9'999'999;
    inline constexpr int maximum_level = 99;
    inline constexpr int levels_per_world = 7;
    inline constexpr std::array farming_worlds{L"ca", L"fz", L"ra", L"bx", L"mi", L"ts"};

    constexpr auto level_cap(int unlocked_worlds) -> int
    {
        return unlocked_worlds >= static_cast<int>(farming_worlds.size())
            ? maximum_level : 1 + levels_per_world * std::max(0, unlocked_worlds);
    }

    // The journal stores total earned EXP. KH3 itself saves the amount already
    // applied, so a restored save carries the matching unspent difference.
    constexpr auto record_award(int previous_total, int native_experience, int earned) -> int
    {
        return static_cast<int>(std::min<int64_t>(maximum_experience,
            static_cast<int64_t>(std::max(previous_total, native_experience)) + earned));
    }

    constexpr auto spendable(int total_earned, int native_experience, int ceiling) -> int
    {
        return std::max(0, std::min(total_earned, ceiling) - native_experience);
    }
}
