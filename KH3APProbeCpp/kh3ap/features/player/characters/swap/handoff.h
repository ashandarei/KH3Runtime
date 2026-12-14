#pragma once
#include <chrono>

namespace kh3ap::character_swap::detail
{
    inline constexpr auto character_swap_handoff_timeout = std::chrono::seconds(10);

    // Travel rebind and return intent can outlive a single possession change.
    class SwapHandoff
    {
        using Time = std::chrono::steady_clock::time_point;
        enum class Phase
        {
            Idle,
            Gameplay,
            Cinematic
        };
        Phase phase{Phase::Idle};
        Time deadline{};

    public:
        bool pending() const
        {
            return phase != Phase::Idle;
        }
        bool cinematic() const
        {
            return phase == Phase::Cinematic;
        }
        void start_gameplay()
        {
            phase = Phase::Gameplay;
        }
        void start_cinematic(Time now)
        {
            phase = Phase::Cinematic;
            deadline = now + character_swap_handoff_timeout;
        }
        void cinematic_started(Time now)
        {
            // Duplicate scene callbacks must not renew the timeout.
            if (phase == Phase::Gameplay)
            {
                start_cinematic(now);
            }
        }
        bool expired(Time now) const
        {
            return cinematic() && now > deadline;
        }
        void reset()
        {
            phase = Phase::Idle;
        }
    };
} // namespace kh3ap::character_swap::detail
