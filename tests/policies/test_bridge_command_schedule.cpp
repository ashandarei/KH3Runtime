#include "kh3ap/app/bridge_command_schedule.h"
#include <cassert>

int main()
{
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;
    const Clock::time_point start{};
    kh3ap::BridgeCommandSchedule schedule{500ms};

    assert(!schedule.should_dispatch(start, false, false));
    assert(schedule.should_dispatch(start, true, false));
    assert(!schedule.observe_game_state(std::nullopt, false));
    assert(schedule.observe_game_state(0, false));
    assert(!schedule.observe_game_state(0, false));
    assert(schedule.observe_game_state(0, true));
    assert(schedule.observe_game_state(1, false));
    assert(!schedule.observe_game_state(1, false));

    // Blocked commands retry at the deadline. New inputs still wake immediately.
    schedule.finish(start, true);
    assert(!schedule.retry_due(start + 499ms));
    assert(!schedule.should_dispatch(start + 499ms, false, false));
    assert(schedule.should_dispatch(start + 499ms, true, false));
    assert(schedule.should_dispatch(start + 500ms, false, false));

    // After completion, only a new notification or queued message wakes dispatch.
    schedule.finish(start + 500ms, false);
    assert(!schedule.should_dispatch(start + 999ms, false, true));
    assert(schedule.should_dispatch(start + 1s, false, true));
    assert(!schedule.should_dispatch(start + 10s, false, false));
}
