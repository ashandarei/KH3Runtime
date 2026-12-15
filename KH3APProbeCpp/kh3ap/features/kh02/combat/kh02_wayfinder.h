#pragma once

#include "kh3ap/features/player/player_action_commands.h"
#include <cstdint>
#include <string_view>

namespace RC::Unreal
{
    class UObject;
}

namespace kh3ap::kh02_wayfinder
{
    // The ordinary Mickey team command has no usable action or label in
    // the Depths. Light Chain is a separate scripted Destiny Islands offer.
    constexpr bool suppress_offer(int command, std::wstring_view world)
    {
        return command == player_action_command_value(PlayerActionCommand::FR_MICKEY) &&
               world == L"/Game/Maps/APKH02Mirrors/APKH02Depths.APKH02Depths";
    }

    constexpr bool is_finish(int command)
    {
        return command == player_action_command_value(PlayerActionCommand::FINISH_A2);
    }

    constexpr bool stale_gauge(int active, int displayed)
    {
        return active == player_action_command_value(PlayerActionCommand::NONE) &&
               displayed == player_action_command_value(PlayerActionCommand::CHANGE_A2);
    }

    // Wait for the native style to end before retiring its HUD.
    bool finish_hud_done(RC::Unreal::UObject* controller);

    constexpr bool pending_hold(int stage, float remaining)
    {
        return stage == 3 && remaining > 0.0f && remaining <= 10.0f;
    }

    // Attach only the missing KH0.2 motions to the two active animation instances.
    bool prepare(RC::Unreal::UObject* pawn);
    // Returns false only while this Finish is waiting for the core to bind.
    bool clear_hold(RC::Unreal::UObject* state, RC::Unreal::UObject* pawn);
    bool start(RC::Unreal::UObject* state, RC::Unreal::UObject* pawn);
} // namespace kh3ap::kh02_wayfinder
