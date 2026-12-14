#pragma once
#include <array>
#include <cmath>

namespace kh3ap::combat_swap_detail
{
    using SwapPosition = std::array<float, 3>;

    inline float separation_squared(const SwapPosition& a, const SwapPosition& b)
    {
        float result{};
        for (size_t axis = 0; axis < a.size(); ++axis)
        {
            const float delta = a[axis] - b[axis];
            result += delta * delta;
        }
        return result;
    }

    inline bool position_changed_during_setup(const SwapPosition& source, const SwapPosition& current)
    {
        const float distance = separation_squared(source, current);
        return std::isfinite(distance) && distance > 0.01f * 0.01f;
    }

    // After simulation resumes, allow ordinary movement. Only intercept a
    // return to the old pawn's distant parking spot on the first camera tick.
    inline bool returned_to_parked_position(const SwapPosition& source, const SwapPosition& current,
                                            const SwapPosition& parked)
    {
        constexpr float minimum_jump_cm = 100.0f;
        constexpr float parking_radius_cm = 25.0f;
        const float distance = separation_squared(source, current);
        return std::isfinite(distance) && distance > minimum_jump_cm * minimum_jump_cm &&
               separation_squared(current, parked) <= parking_radius_cm * parking_radius_cm;
    }
}
