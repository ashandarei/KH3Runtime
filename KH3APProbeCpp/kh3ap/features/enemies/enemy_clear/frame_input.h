#pragma once

#include "kh3ap/features/enemies/enemy_clear/frame_input_policy.h"

#include <Unreal/FWeakObjectPtr.hpp>
#include <chrono>
#include <string>

namespace kh3ap
{
    struct FrameInputMovie
    {
        using Clock = std::chrono::steady_clock;
        RC::Unreal::FWeakObjectPtr pawn{}, world{}, controller{};
        RC::Unreal::FWeakObjectPtr manager{}, timer{};
        RC::Unreal::FWeakObjectPtr aero{}, launcher{};
        int cast_frames{}, aero_frames{}, wind_age{};
        std::wstring world_path, pawn_path;
        std::string id;
        std::vector<frame_input::Step> steps;
        std::vector<frame_input::Sample> trace;
        int budget{}, held{}, row{}, buttons_down{}, neutral{};
        const char* result = "empty";
        Clock::time_point first{}, lease{}, wait_until{};
        std::int64_t tick{};
        bool active{}, started{}, suspended{};

        bool running() const { return active || neutral > 0; }
    };
}
