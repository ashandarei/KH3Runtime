#include "kh3ap/features/player/characters/character_trap_state.h"
#include "kh3ap/features/grants/trap_catalog.h"
#include <cassert>

int main()
{
    using namespace kh3ap;
    using character_swap::CharacterTrapState;
    CharacterTrapState trap;
    const auto check_delivery = [&](bool deferred) {
        for (const auto& spec : runtime_trap_specs)
        {
            assert(defer_trap_for_mickey(trap.locked(), spec.method) == deferred);
        }
        assert(!defer_trap_for_mickey(trap.locked(), L"bp_tres_get_item"));
        assert(!defer_trap_for_mickey(trap.locked(), L"bp_tres_start_game_over"));
    };
    const auto started = CharacterTrapState::Clock::now();
    assert(!trap.locked());
    check_delivery(false);
    trap.prepare(13);
    assert(!trap.check_water(started));
    check_delivery(true);
    assert(trap.locked() && trap.return_player == 13);
    assert(!trap.due(started + std::chrono::hours(1)));
    trap.phase = CharacterTrapState::Phase::Starting;
    check_delivery(true);
    trap.activated(started);
    assert(trap.check_water(started));
    assert(!trap.check_water(started + std::chrono::milliseconds(99)));
    assert(trap.check_water(started + std::chrono::milliseconds(100)));
    check_delivery(true);
    assert(!trap.due(started + std::chrono::milliseconds(9999)));
    assert(trap.due(started + std::chrono::seconds(10)));
    trap.phase = CharacterTrapState::Phase::Returning;
    assert(!trap.check_water(started + std::chrono::seconds(1)));
    check_delivery(true);
    assert(trap.locked()); // Input stays locked during deferred return readiness.
    trap.clear(); // Map travel cancels both the duration and input ownership.
    check_delivery(false);
    assert(!trap.locked() && !trap.due(started + std::chrono::hours(1)));
    assert(trap.return_player == -1);

    assert(find_runtime_trap_spec(king_mickey_trap_token, king_mickey_trap_method));
    assert(find_runtime_trap_spec(betrayal_trap_token, betrayal_trap_method));
    assert(!find_runtime_trap_spec(betrayal_trap_token, L"bp_tres_get_item"));
    assert(!supports_alternate_bad_status(betrayal_trap_token, betrayal_trap_method));
    assert(!find_runtime_trap_spec(king_mickey_trap_token, L"bp_tres_get_item"));
    assert(find_runtime_trap_spec(L"ETresBadStatusType::TRES_BADSTAT_STUN", L"direct_player_bad_status"));
    assert(supports_alternate_bad_status(L"ETresBadStatusType::TRES_BADSTAT_STUN", L"direct_player_bad_status"));
    assert(!find_runtime_trap_spec(L"ETresBadStatusType::TRES_BADSTAT_FREEZE", L"direct_player_bad_status"));
    assert(supports_alternate_bad_status(L"ETresBadStatusType::TRES_BADSTAT_BURN", L"direct_player_bad_status"));
    assert(supports_alternate_bad_status(L"ETresBadStatusType::TRES_BADSTAT_SNEEZE", L"direct_player_bad_status"));
    assert(!supports_alternate_bad_status(king_mickey_trap_token, king_mickey_trap_method));
    assert(!supports_alternate_bad_status(L"ETresBadStatusType::TRES_BADSTAT_BURN", L"bp_tres_get_item"));
    for (const int player : {8, 10, 16, 17})
    {
        assert(alternate_bad_status_player_allowed(player));
    }
    for (const int player : {-1, 0, 18})
    {
        assert(!alternate_bad_status_player_allowed(player));
    }
    assert(runtime_trap_state_allowed(1));
    assert(runtime_trap_state_allowed(3));
    assert(runtime_trap_state_allowed(player_state_ids::combo_swim));
    for (const auto state : {player_state_ids::swim, player_state_ids::combo_swim})
    {
        assert(blocks_mickey_swap(king_mickey_trap_method, state));
        assert(!blocks_mickey_swap(betrayal_trap_method, state));
        assert(!blocks_mickey_swap(L"direct_player_bad_status", state));
    }
    assert(!blocks_mickey_swap(king_mickey_trap_method, player_state_ids::idle));
    assert(!blocks_mickey_swap(king_mickey_trap_method, player_state_ids::jump));
    for (const uint8_t state : {9, 41, 42, 59, 67, 74, 105, 106, 118})
    {
        assert(!runtime_trap_state_allowed(state));
    }
}
