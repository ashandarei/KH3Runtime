#pragma once
#include <chrono>
#include <optional>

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
        std::optional<Time> blocked_since;

    public:
        bool pending() const
        {
            return phase != Phase::Idle;
        }
        bool cinematic() const
        {
            return phase == Phase::Cinematic;
        }
        void start_gameplay(Time now)
        {
            phase = Phase::Gameplay;
            deadline = now + character_swap_handoff_timeout;
            blocked_since.reset();
        }
        void set_blocked(Time now, bool blocked)
        {
            if (phase != Phase::Gameplay)
            {
                return;
            }
            if (blocked && !blocked_since)
            {
                blocked_since = now;
            }
            else if (!blocked && blocked_since)
            {
                deadline += now - *blocked_since;
                blocked_since.reset();
            }
        }
        void start_cinematic(Time now)
        {
            phase = Phase::Cinematic;
            blocked_since.reset();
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
            return pending() && !blocked_since && now > deadline;
        }
        void reset()
        {
            phase = Phase::Idle;
            blocked_since.reset();
        }
    };
} // namespace kh3ap::character_swap::detail
