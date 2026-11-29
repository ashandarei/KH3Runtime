#include "kh3ap/diagnostics/deferred_event_state_resample_queue.h"

#include <utility>

namespace kh3ap
{
    auto DeferredEventStateResampleQueue::schedule(
            std::wstring source_label,
            std::chrono::steady_clock::duration delay,
            size_t max_pending,
            std::chrono::steady_clock::time_point now)
            -> DeferredEventStateResampleScheduleResult
    {
        DeferredEventStateResampleScheduleResult result{};
        std::lock_guard lock{mutex_};
        if (pending_.size() >= max_pending)
        {
            pending_.erase(pending_.begin());
            result.dropped_oldest = true;
        }

        pending_.emplace_back(DeferredEventStateResample{
                .target_time = now + delay,
                .source_label = std::move(source_label)});
        deadline_.publish(pending_);
        result.pending_count = pending_.size();
        return result;
    }

    auto DeferredEventStateResampleQueue::pop_due(std::chrono::steady_clock::time_point now)
            -> std::vector<std::wstring>
    {
        std::vector<std::wstring> result;
        std::lock_guard lock{mutex_};
        auto it = pending_.begin();
        while (it != pending_.end())
        {
            if (it->target_time <= now)
            {
                result.emplace_back(std::move(it->source_label));
                it = pending_.erase(it);
                continue;
            }
            ++it;
        }
        deadline_.publish(pending_);
        return result;
    }

    auto DeferredEventStateResampleQueue::size() const -> size_t
    {
        std::lock_guard lock{mutex_};
        return pending_.size();
    }
}
