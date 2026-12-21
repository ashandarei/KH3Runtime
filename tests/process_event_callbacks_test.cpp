#include "kh3ap/hooks/process_event_callbacks.h"
#include <Unreal/Hooks.hpp>

#include <cassert>
#include <latch>
#include <thread>
#include <utility>

using namespace kh3ap::process_events;
using namespace RC::Unreal;

namespace
{
    std::vector<Hook::ProcessEventCallback> engine_pre;
    std::vector<Hook::ProcessEventCallback> engine_post;

    struct Dispatch
    {
        Listeners* listeners;
        std::vector<int> calls;
    };

    template<int Index>
    void record(UObject*, UFunction*, void* params)
    {
        static_cast<Dispatch*>(params)->calls.push_back(Index);
    }

    void first(UObject* object, UFunction* function, void* params)
    {
        auto& state = *static_cast<Dispatch*>(params);
        state.calls.push_back(1);
        if (state.calls.size() == 1)
        {
            state.listeners->add(record<2>);
            state.listeners->dispatch(object, function, params);
        }
    }

    std::latch entered{1};
    std::latch resume{1};

    void block(UObject*, UFunction*, void*)
    {
        if (!entered.try_wait())
            entered.count_down();
        resume.wait();
    }

    template<int... Indices>
    void subscribe(Listeners& listeners, std::integer_sequence<int, Indices...>)
    {
        (listeners.add(record<Indices>), ...);
    }
}

void RC::Unreal::Hook::RegisterProcessEventPreCallback(ProcessEventCallback callback)
{
    engine_pre.push_back(std::move(callback));
}

void RC::Unreal::Hook::RegisterProcessEventPostCallback(ProcessEventCallback callback)
{
    engine_post.push_back(std::move(callback));
}

int main()
{
    install();
    install();
    assert(engine_pre.size() == 1 && engine_post.size() == 1);
    Dispatch relayed{nullptr, {}};
    engine_pre.front()(nullptr, nullptr, &relayed);
    assert(relayed.calls.empty());
    subscribe_pre(record<1>);
    subscribe_post(record<3>);
    subscribe_pre(record<2>);
    assert(engine_pre.size() == 1 && engine_post.size() == 1);
    engine_pre.front()(nullptr, nullptr, &relayed);
    assert((relayed.calls == std::vector<int>{1, 2}));
    engine_post.front()(nullptr, nullptr, &relayed);
    assert((relayed.calls == std::vector<int>{1, 2, 3}));

    Listeners nested;
    Dispatch event{&nested, {}};
    nested.add(nullptr);
    nested.add(first);
    nested.add(first);
    nested.dispatch(nullptr, nullptr, &event);
    // Only the nested dispatch can see the newly registered listener.
    assert((event.calls == std::vector<int>{1, 1, 2}));

    Listeners listeners;
    listeners.add(block);
    listeners.add(record<64>);
    Dispatch inflight{&listeners, {}};
    std::thread reader([&] { listeners.dispatch(nullptr, nullptr, &inflight); });
    entered.wait();
    // Force repeated growth from two writers while the old list is in use.
    auto add = [&] { subscribe(listeners, std::make_integer_sequence<int, 64>{}); };
    std::thread writer(add);
    add();
    writer.join();
    resume.count_down();
    reader.join();
    assert((inflight.calls == std::vector<int>{64}));

    Dispatch next{&listeners, {}};
    listeners.dispatch(nullptr, nullptr, &next);
    assert(next.calls.size() == 65 && next.calls.front() == 64);
    for (int i = 0; i < 64; ++i)
        assert(next.calls[i + 1] == i);
}
