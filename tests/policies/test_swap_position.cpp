#include "kh3ap/features/player/combat/swap/position_handoff.h"
#include <cassert>
#include <limits>

int main()
{
    using namespace kh3ap::combat_swap_detail;
    const SwapPosition source{1200, -350, 600};
    const SwapPosition parked{-200, 150, 100};
    assert(!position_changed_during_setup(source, source));
    assert(!position_changed_during_setup(source, {1200, -350, 600.001f}));
    assert(position_changed_during_setup(source, {1200, -350, 601}));
    assert(position_changed_during_setup(source, parked));

    // The first simulated step may move freely unless it lands back at
    // the distant parked pawn, including on a different floor.
    assert(returned_to_parked_position(source, parked, parked));
    assert(returned_to_parked_position(source, {-200, 150, 110}, parked));
    assert(returned_to_parked_position(source, {1200, -350, 100}, {1200, -350, 100}));
    assert(!returned_to_parked_position(source, source, parked));
    assert(!returned_to_parked_position(source, {1210, -350, 600}, {1210, -350, 600}));
    assert(!returned_to_parked_position(source, {1200, -350, 200}, parked));
    assert(!returned_to_parked_position(source, {2000, -350, 600}, parked));
    const SwapPosition invalid{std::numeric_limits<float>::quiet_NaN(), 0, 0};
    assert(!position_changed_during_setup(invalid, source));
    assert(!returned_to_parked_position(source, parked, invalid));
}
