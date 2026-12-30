#pragma once
#include "kh3ap/features/player/player_action_commands.h"
#include "kh3ap/features/player/player_ids.h"
#include <cstdint>
#include <string_view>

namespace kh3ap::character_reactions
{
    inline constexpr auto actor_event = L"OnActorSpecificAction";
    inline constexpr auto player_event = L"OnPlayerSpecificAction";
    inline constexpr auto animation_event = L"OnAnimNotifyStartBpEvent";
    inline constexpr auto xigbar_notify = L"OnAnimNotifyStartBpEvent_\u30a4\u30d9\u30f3\u30c8_0";

    constexpr bool data_xigbar_world(std::wstring_view world)
    {
        return world.substr(0, world.find(L'.')) == L"/Game/Levels/rg_DLC/rg_13/rg_13";
    }

    // Only move existing subscriptions in encounters with conditional or
    // multiple handlers. Never start a new camera or vehicle sequence here.
    constexpr bool move_encounter_listener(std::wstring_view world, std::wstring_view script, std::wstring_view event)
    {
        if (event == animation_event)
        {
            return data_xigbar_world(world) && script == L"rg_13_camera_ms140_C";
        }
        const bool player_action = event == player_event;
        if (!player_action && event != actor_event) { return false; }
        // The same package can appear as ca_03.ca_03 or ca_03.CA_03
        // depending on which FName spelling was loaded first.
        const auto package = world.substr(0, world.find(L'.'));
        if (package == L"/Game/Levels/bx/bx_02/bx_02")
        {
            return !player_action && script == L"bx_02_camera_ms050e_C";
        }
        if (package == L"/Game/Levels/ra/ra_01/ra_01")
        {
            return !player_action && script == L"ra_01_camera_ms160_C";
        }
        if (package == L"/Game/Levels/kg/kg_01/kg_01")
        {
            return player_action && (script == L"kg_01_enemy_01_C" || script == L"kg_01_camera_ms011_C");
        }
        if (package == L"/Game/Levels/he/he_02/he_02")
        {
            return player_action && (script == L"he_02_enemy_rocktitan_C" || script == L"he_02_camera_ms070s_C");
        }
        if (package == L"/Game/Levels/ca/ca_02/ca_02")
        {
            return script == L"ca_02_camera_ms030_C" || script == L"ca_02_camera_ms070_C" ||
                   (player_action ? script == L"ca_02_camera_ms056_C" || script == L"ca_02_camera_ms300_C"
                                  : script == L"ca_02_camera_ms040_C");
        }
        if (package == L"/Game/Levels/ca/ca_03/ca_03")
        {
            return script == (player_action ? L"ca_03_camera_ms110_C" : L"ca_03_camera_ms120_C");
        }
        return player_action && package == L"/Game/Levels/ca/ca_05/ca_05" && script == L"ca_05_camera_ms020_C";
    }

    constexpr bool special_ship_command(int command)
    {
        switch (static_cast<PlayerActionCommand>(command))
        {
        case PlayerActionCommand::SPECIALSHIP_RAGINGCANNON:
        case PlayerActionCommand::SPECIALSHIP_WINDCHASER:
        case PlayerActionCommand::SPECIALSHIP_TIDALWAVE:
        case PlayerActionCommand::SPECIALSHIP_DASH:
            return true;
        default:
            return false;
        }
    }

    // Only Sora's audited shared situation branches. Preserve each alternate's
    // authored team dispatcher where it has a character-specific implementation.
    constexpr bool shared_situation(int command, PlayerId player)
    {
        if (player != PlayerId::Aqua && player != PlayerId::Riku &&
            player != PlayerId::Kairi && player != PlayerId::Roxas) { return false; }
        const auto action = static_cast<PlayerActionCommand>(command);
        if ((player == PlayerId::Aqua && (action == PlayerActionCommand::FR_MICKEY ||
                 action == PlayerActionCommand::FR_MICKEYCHAIN)) ||
            (player == PlayerId::Kairi && (action == PlayerActionCommand::FR_LINKOFHEARTS ||
                 action == PlayerActionCommand::FR_PROMISEWINGS)) ||
            (player == PlayerId::Riku && action == PlayerActionCommand::FR_SORA)) { return false; }
        return (command >= player_action_command_value(PlayerActionCommand::FR_DONALD) &&
                command <= player_action_command_value(PlayerActionCommand::FR_GOOFY2)) ||
               (command >= player_action_command_value(PlayerActionCommand::AF_JETCOASTER_BM) &&
                command <= player_action_command_value(PlayerActionCommand::FR_FINISH)) ||
               action == PlayerActionCommand::FR_POPPINGHOLY ||
               action == PlayerActionCommand::FR_ULTIMATEEND ||
               action == PlayerActionCommand::FR_LINKOFHEARTS ||
               action == PlayerActionCommand::FR_PROMISEWINGS;
    }

    // ETresReactorCommandID is a different enum from ETresCommandKind.
    constexpr bool matches_reactor(int command, uint8_t reactor)
    {
        switch (static_cast<PlayerActionCommand>(command))
        {
        case PlayerActionCommand::TALK: return reactor == 2;
        case PlayerActionCommand::OPEN: return reactor == 3;
        case PlayerActionCommand::CHECK: return reactor == 4;
        case PlayerActionCommand::RESCUE: return reactor == 6;
        case PlayerActionCommand::VEHICLE: return reactor == 7;
        case PlayerActionCommand::PLANE: return reactor == 9;
        case PlayerActionCommand::PLANEBOSS: return reactor == 13;
        case PlayerActionCommand::ENEMYSHIP: return reactor == 14;
        case PlayerActionCommand::TRICK: return reactor == 15;
        case PlayerActionCommand::WATERPLAY: return reactor == 16;
        case PlayerActionCommand::EXTENDHAND: return reactor == 17;
        case PlayerActionCommand::PUDDING: return reactor == 18;
        case PlayerActionCommand::POSTCARD: return reactor == 19;
        case PlayerActionCommand::SWING: return reactor == 26;
        case PlayerActionCommand::CARDDRAW: return reactor == 30;
        default: return false;
        }
    }
}
