#pragma once

#include <string_view>

namespace RC::Unreal { class UObject; }

namespace kh3ap::deathlink_travel
{
    // Game-thread observations. Only the local attempt ID crosses to the worker.
    void remember_target(std::wstring_view attempt_id, RC::Unreal::UObject* pawn);
    void pause_focused(RC::Unreal::UObject* pause);
    void map_ready(RC::Unreal::UObject* world, RC::Unreal::UObject* pawn);
}
