#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace kh3ap
{
    // The game thread owns these deadlines. Notifications bypass the retry delay.
    class BridgeCommandSchedule
    {
        using Clock = std::chrono::steady_clock;

    public:
        explicit BridgeCommandSchedule(Clock::duration retry_interval)
            : retry_interval_(retry_interval)
        {
        }

        [[nodiscard]] auto retry_due(Clock::time_point now) const -> bool
        {
            return now >= next_retry_;
        }

        [[nodiscard]] auto should_dispatch(Clock::time_point now, bool notified,
                                           bool message_queued) const -> bool
        {
            return notified || (retry_due(now) && (pending_ || message_queued));
        }

        auto observe_game_state(std::optional<std::uint64_t> revision, bool lifecycle_refresh)
            -> bool
        {
            const bool changed = lifecycle_refresh || revision != revision_;
            revision_ = revision;
            return changed;
        }

        void finish(Clock::time_point now, bool pending)
        {
            pending_ = pending;
            next_retry_ = now + retry_interval_;
        }

    private:
        Clock::duration retry_interval_;
        Clock::time_point next_retry_{};
        std::optional<std::uint64_t> revision_;
        bool pending_{};
    };
} // namespace kh3ap
