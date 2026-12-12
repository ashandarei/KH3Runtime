#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include "kh3ap/features/player/player_ids.h"
#include "kh3ap/features/player/player_state_ids.h"

namespace kh3ap
{
    struct RuntimeTrapSpec
    {
        std::wstring_view token;
        std::wstring_view method;
        std::wstring_view name;
    };

    inline constexpr std::wstring_view betrayal_trap_token = L"KH3AP_TRAP::BETRAYAL";
    inline constexpr std::wstring_view betrayal_trap_method = L"betrayal_trap";
    inline constexpr std::wstring_view king_mickey_trap_token = L"KH3AP_TRAP::KING_MICKEY";
    inline constexpr std::wstring_view king_mickey_trap_method = L"king_mickey_trap";
    inline constexpr std::array runtime_trap_specs{
        RuntimeTrapSpec{L"ETresBadStatusType::TRES_BADSTAT_SNEEZE", L"direct_player_bad_status", L"Sneeze Trap"},
        RuntimeTrapSpec{L"ETresBadStatusType::TRES_BADSTAT_BURN", L"direct_player_bad_status", L"Burn Trap"},
        RuntimeTrapSpec{L"ETresBadStatusType::TRES_BADSTAT_STUN", L"direct_player_bad_status", L"Stun Trap"},
        RuntimeTrapSpec{king_mickey_trap_token, king_mickey_trap_method, L"King Mickey Trap"},
        RuntimeTrapSpec{betrayal_trap_token, betrayal_trap_method, L"Betrayal Trap"}};

    constexpr auto find_runtime_trap_spec(std::wstring_view token, std::wstring_view method)
        -> const RuntimeTrapSpec*
    {
        for (const auto& spec : runtime_trap_specs)
        {
            if (spec.token == token && spec.method == method)
            {
                return &spec;
            }
        }
        return nullptr;
    }

    // Direct bad-status grants also accept short tokens. Block the entire
    // trap method during Mickey, regardless of how the token was spelled.
    constexpr bool defer_trap_for_mickey(bool mickey_locked, std::wstring_view method)
    {
        if (!mickey_locked)
        {
            return false;
        }
        for (const auto& spec : runtime_trap_specs)
        {
            if (spec.method == method)
            {
                return true;
            }
        }
        return false;
    }

    constexpr bool supports_alternate_bad_status(std::wstring_view token, std::wstring_view method)
    {
        return method == L"direct_player_bad_status" && find_runtime_trap_spec(token, method);
    }

    constexpr bool alternate_bad_status_player_allowed(int player)
    {
        return player == player_id_value(PlayerId::Riku) ||
               player == player_id_value(PlayerId::Aqua) ||
               player == player_id_value(PlayerId::Kairi) ||
               player == player_id_value(PlayerId::Roxas);
    }

    // Mickey has no swim state or diving camera. ComboSwim can temporarily
    // change movement mode, so check the action as well as the water volume.
    constexpr bool blocks_mickey_swap(std::wstring_view method, uint8_t state)
    {
        return method == king_mickey_trap_method &&
               (state == player_state_ids::swim || state == player_state_ids::combo_swim);
    }

    // Match the existing trap allowlist. In particular, Hopping/athletic steps
    // (9), ShootFlow (41), and AthleticFlow/airstepping (42) must defer traps.
    constexpr bool runtime_trap_state_allowed(uint8_t state)
    {
        for (const auto allowed : {1, 3, 12, 15, 16, 18, 81, 86, 89})
        {
            if (state == allowed)
            {
                return true;
            }
        }
        return false;
    }
}
