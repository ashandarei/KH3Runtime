#pragma once

#include "kh3ap/core/events/deferred_queue_deadline.h"
#include <chrono>
#include <cstddef>
#include <mutex>
#include <string>
#include <vector>

namespace kh3ap
{
    struct DeferredEventStateResample
    {
        std::chrono::steady_clock::time_point target_time{};
        std::wstring source_label{};
    };

    struct DeferredEventStateResampleScheduleResult
    {
        bool dropped_oldest{false};
        size_t pending_count{0};
    };

    class DeferredEventStateResampleQueue
    {
    public:
        static constexpr size_t max_pending = 64;

        auto schedule(
                std::wstring source_label,
                std::chrono::steady_clock::duration delay,
                size_t max_pending,
                std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now())
                -> DeferredEventStateResampleScheduleResult;

        auto pop_due(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now())
                -> std::vector<std::wstring>;

        [[nodiscard]] auto has_pending() const -> bool { return deadline_.pending(); }
        [[nodiscard]] auto is_due(std::chrono::steady_clock::time_point now) const -> bool
        {
            return deadline_.due(now);
        }
        [[nodiscard]] auto size() const -> size_t;

    private:
        mutable std::mutex mutex_{};
        std::vector<DeferredEventStateResample> pending_{};
        DeferredQueueDeadline deadline_;
    };
}
