#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <ranges>
#include <vector>

namespace kh3ap
{
    // Publish under the queue lock after every mutation. The consumer can
    // check readiness without locking or scanning the queue between deadlines.
    class DeferredQueueDeadline
    {
    public:
        using TimePoint = std::chrono::steady_clock::time_point;

        template <typename Entry>
        void publish(const std::vector<Entry>& entries)
        {
            const auto next = std::ranges::min_element(entries, {}, &Entry::target_time);
            deadline_.store(next == entries.end() ? TimePoint::max() : next->target_time,
                            std::memory_order_release);
        }

        [[nodiscard]] auto pending() const -> bool
        {
            return deadline_.load(std::memory_order_acquire) != TimePoint::max();
        }

        [[nodiscard]] auto due(TimePoint now) const -> bool
        {
            const auto next = deadline_.load(std::memory_order_acquire);
            return next != TimePoint::max() && next <= now;
        }

    private:
        std::atomic<TimePoint> deadline_{TimePoint::max()};
    };
} // namespace kh3ap
