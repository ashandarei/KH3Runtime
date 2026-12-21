#pragma once

#include <algorithm>
#include <atomic>
#include <forward_list>
#include <mutex>
#include <utility>
#include <vector>

namespace RC::Unreal
{
    class UObject;
    class UFunction;
}

namespace kh3ap::process_events
{
    using Callback = void (*)(RC::Unreal::UObject*, RC::Unreal::UFunction*, void*);

    // Registration is rare, including a few features enabled during gameplay.
    // Retain each immutable list so nested and concurrent dispatches can finish
    // without a lock, a reference count, or a pointer into a growing vector.
    class Listeners
    {
    public:
        void add(Callback callback)
        {
            if (!callback)
                return;

            std::lock_guard lock{writer_};
            const auto* current = published_.load(std::memory_order_relaxed);
            if (current && std::find(current->begin(), current->end(), callback) != current->end())
                return;

            List next = current ? *current : List{};
            next.push_back(callback);
            versions_.push_front(std::move(next));
            published_.store(&versions_.front(), std::memory_order_release);
        }

        void dispatch(RC::Unreal::UObject* object, RC::Unreal::UFunction* function, void* params) const
        {
            if (const auto* current = published_.load(std::memory_order_acquire))
            {
                for (const auto callback : *current)
                    callback(object, function, params);
            }
        }

    private:
        using List = std::vector<Callback>;
        std::mutex writer_;
        std::forward_list<List> versions_;
        std::atomic<const List*> published_{};
    };

    void install();
    void subscribe_pre(Callback callback);
    void subscribe_post(Callback callback);
}
