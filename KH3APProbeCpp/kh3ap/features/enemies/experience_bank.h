#pragma once

#include <algorithm>
#include <cstdint>

namespace kh3ap::experience_bank
{
    inline constexpr int maximum_experience = 9'999'999;
    inline constexpr int maximum_level = 99;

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
