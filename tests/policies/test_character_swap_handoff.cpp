#include "kh3ap/features/player/characters/swap/handoff.h"
#include <cassert>

int main()
{
    using namespace kh3ap::character_swap::detail;
    using namespace std::chrono_literals;
    const auto start = std::chrono::steady_clock::time_point{} + 1h;
    SwapHandoff handoff;
    handoff.cinematic_started(start);
    assert(!handoff.pending() && !handoff.cinematic());

    // Gameplay waits on its weak pawn, even during a long Camp menu.
    handoff.start_gameplay();
    assert(handoff.pending() && !handoff.cinematic());
    assert(!handoff.expired(start + 1h));

    // A cutscene can take over an existing gameplay handoff.
    handoff.cinematic_started(start);
    assert(handoff.pending() && handoff.cinematic());
    handoff.cinematic_started(start + 9s);
    assert(!handoff.expired(start + 10s));
    assert(handoff.expired(start + 10s + 1ms));

    handoff.reset();
    assert(!handoff.pending() && !handoff.cinematic());
    handoff.start_cinematic(start + 1h);
    assert(!handoff.expired(start + 1h));
    assert(handoff.expired(start + 1h + 11s));
    handoff.reset();
    handoff.start_gameplay();
    assert(!handoff.cinematic() && !handoff.expired(start + 2h));
}
