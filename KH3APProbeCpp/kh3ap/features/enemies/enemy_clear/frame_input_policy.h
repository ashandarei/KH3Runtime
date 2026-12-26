#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace kh3ap::frame_input
{
    using Point = std::array<float, 3>;
    using Pad = std::array<int, 5>; // Two analog sticks in thousandths, then button bits.
    inline constexpr std::array<const wchar_t*, 10> buttons{
        L"jump", L"guard", L"right_shoulder", L"attack", L"interact", L"command_down",
        L"command_up", L"left_shoulder", L"command_left", L"command_right"};
    inline constexpr int frame_limit = 21600;
    inline constexpr int step_limit = 4096;

    struct Step
    {
        int frames{}, minimum{};
        Pad pad{};
        std::optional<Point> walk, look;
        std::optional<std::array<float, 2>> aim;
        std::optional<std::array<float, 5>> near_point;
        std::optional<std::array<float, 2>> altitude;
        std::optional<int> state, leave;
        std::optional<int> marker;
        std::optional<float> time;
        std::string lock;
        bool optional{};
    };

    struct Sample
    {
        std::int64_t tick{}, us{};
        float seconds{};
        float timer{};
        int marker{}, score{};
        bool started{};
        int row{}, state{};
        Point pos{}, camera{}, rotation{};
        float facing{};
        std::optional<Point> aero, launcher;
        std::string lock;
        Pad pad{};
    };

    enum class Action { send, next, miss };

    // All feedback becomes ordinary controller samples. A threshold is observed
    // before the next input, so there is no inserted idle frame between rows.
    inline auto evaluate(const Step& step, int held, Sample& s) -> Action
    {
        const auto rad = std::numbers::pi_v<float> / 180.0f;
        bool gated = false;
        bool reached = held >= step.minimum;
        s.pad = step.pad;
        if (step.walk)
        {
            const float x = (*step.walk)[0] - s.pos[0];
            const float y = (*step.walk)[1] - s.pos[1];
            const float angle = std::atan2(y, x) - s.rotation[1] * rad;
            const float scale = x == 0 && y == 0 ? 0 : (*step.walk)[2];
            s.pad[0] = static_cast<int>(std::lround(std::sin(angle) * scale));
            s.pad[1] = static_cast<int>(std::lround(std::cos(angle) * scale));
        }
        if (step.look)
        {
            const float x = (*step.look)[0] - s.camera[0];
            const float y = (*step.look)[1] - s.camera[1];
            const float z = (*step.look)[2] - s.camera[2];
            const float yaw = std::remainder(std::atan2(y, x) / rad - s.rotation[1], 360.0f);
            const float pitch = std::remainder(std::atan2(z, std::hypot(x, y)) / rad - s.rotation[0], 360.0f);
            if (step.aim)
            {
                gated = true;
                reached &= std::abs(yaw) <= (*step.aim)[0] && std::abs(pitch) <= (*step.aim)[1];
            }
            auto axis = [](float error) {
                if (std::abs(error) < 1.5f)
                {
                    return 0;
                }
                const float speed = std::clamp(std::abs(error) * 35.0f, 570.0f, 1000.0f);
                return static_cast<int>(std::copysign(speed, error));
            };
            s.pad[2] = axis(yaw);
            s.pad[3] = axis(-pitch);
        }
        if (step.near_point)
        {
            const auto& p = *step.near_point;
            gated = true;
            reached &= std::hypot(s.pos[0] - p[0], s.pos[1] - p[1]) <= p[3] &&
                       std::abs(s.pos[2] - p[2]) <= p[4];
        }
        if (step.altitude)
        {
            gated = true;
            reached &= s.pos[2] >= (*step.altitude)[0] && s.pos[2] <= (*step.altitude)[1];
        }
        if (step.state)
        {
            gated = true;
            reached &= s.state == *step.state;
        }
        if (step.leave)
        {
            gated = true;
            reached &= s.state != *step.leave;
        }
        if (step.marker)
        {
            gated = true;
            reached &= s.marker == *step.marker;
        }
        if (step.time)
        {
            gated = true;
            reached &= s.timer >= *step.time;
        }
        if (!step.lock.empty())
        {
            gated = true;
            reached &= s.lock == step.lock;
        }
        if (gated && reached)
        {
            return Action::next;
        }
        if (held < step.frames)
        {
            return Action::send;
        }
        return gated && !step.optional ? Action::miss : Action::next;
    }
} // namespace kh3ap::frame_input
