#include "kh3ap/features/enemies/enemy_clear/frame_input_policy.h"

#include <cassert>
#include <cmath>

using namespace kh3ap::frame_input;

int main()
{
    Sample sample{};
    Step step{};
    step.frames = 42;
    step.pad[4] = 5;
    assert(evaluate(step, 41, sample) == Action::send);
    assert(sample.pad[4] == 5);
    assert(evaluate(step, 42, sample) == Action::next);

    // The Aero menu cannot start while an Airstep chain is in progress.
    step.leave = 42;
    sample.state = 42;
    assert(evaluate(step, 0, sample) == Action::send);
    assert(evaluate(step, 42, sample) == Action::miss);
    sample.state = 3;
    assert(evaluate(step, 42, sample) == Action::next);
    step.minimum = 4;
    assert(evaluate(step, 3, sample) == Action::send);
    assert(evaluate(step, 4, sample) == Action::next);

    step = {};
    step.frames = 3;
    step.state = 138;
    step.optional = true;
    assert(evaluate(step, 3, sample) == Action::next);
    sample.state = 138;
    assert(evaluate(step, 0, sample) == Action::next);
    step.near_point = std::array<float, 5>{10, 10, 10, 5, 1};
    sample.pos = {13, 14, 11};
    assert(evaluate(step, 0, sample) == Action::next);
    sample.pos[2] = 12;
    assert(evaluate(step, 0, sample) == Action::send);

    step = {};
    step.frames = 12;
    step.walk = Point{0, 100, 950};
    sample = {};
    assert(evaluate(step, 0, sample) == Action::send);
    assert(sample.pad[0] == 950 && sample.pad[1] == 0);
    sample.rotation[1] = 90;
    assert(evaluate(step, 0, sample) == Action::send);
    assert(sample.pad[0] == 0 && sample.pad[1] == 950);
    step.look = Point{-100, -1, 0};
    sample.rotation[1] = 179;
    step.aim = std::array<float, 2>{2, 2};
    assert(evaluate(step, 0, sample) == Action::next);
    sample.rotation[0] = 11;
    assert(evaluate(step, 0, sample) == Action::send);
    assert(sample.pad[2] > 0 && sample.pad[3] > 0);

    step = {};
    step.frames = 90;
    step.marker = 10;
    step.time = 35;
    step.altitude = std::array<float, 2>{900, 1300};
    sample.pos[2] = 1000;
    sample.timer = 35.1f;
    assert(evaluate(step, 0, sample) == Action::send);
    sample.marker = 10;
    assert(evaluate(step, 0, sample) == Action::next);
    sample.timer = 34;
    assert(evaluate(step, 90, sample) == Action::miss);
    return 0;
}
