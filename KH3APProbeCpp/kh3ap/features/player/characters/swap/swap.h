#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include "kh3ap/core/performance_build.h"

namespace RC::Unreal
{
    class UObject;
}

namespace kh3ap
{
    class RuntimeOptionsPageBuilder;
    class RuntimeBlockingUiState;

    namespace character_swap
    {
        void append_menu(RuntimeOptionsPageBuilder& page);
        void restore_selection(int player_id, std::function<bool(int)> persist);
        void set_ascension_ended_callback(void (*callback)());
        bool route(int controller, std::wstring_view key, int event, bool gamepad);
        // Game-thread work check using only existing request and effect flags.
        bool update_pending();
        // Returns the newly possessed pawn on the frame a handoff completes.
        RC::Unreal::UObject* tick(std::chrono::steady_clock::time_point now,
                                 const RuntimeBlockingUiState& blocking_ui);
        RC::Unreal::UObject* current_hero();
        // Party ownership only, including the synchronous incoming factory pawn.
        RC::Unreal::UObject* party_owner();
        RC::Unreal::UObject* reward_context();
        bool map_overlay_ready();
        RC::Unreal::UObject* map_overlay_handoff_world();
        RC::Unreal::UObject* bad_status_context();
        RC::Unreal::UObject* game_over_context();
        void observe_game_over_state_write(uintptr_t component, uintptr_t state);
        void notify_player_started(RC::Unreal::UObject* controller);
        void notify_map_jump(RC::Unreal::UObject* source, std::wstring_view caller);
        bool prepare_native_story_travel();
        RC::Unreal::UObject* return_to_sora_for_encounter(RC::Unreal::UObject* pawn);
        RC::Unreal::UObject* controlled_travel_pawn();
        void notify_cinematic_started(RC::Unreal::UObject* source);
        void notify_cinematic_finished(RC::Unreal::UObject* source);
        void notify_map_ready();
        void refresh_victory_bonuses();
        void refresh_alternate_stats();
        bool start_king_mickey_trap(RC::Unreal::UObject* pawn, int64_t receipt_index = -1);
        bool king_mickey_trap_locked();
        bool manual_swaps_blocked();
        bool handoff_pending();
        bool enabled();
        int owned_player_id(RC::Unreal::UObject* pawn);
        bool owns_swap_pawn(RC::Unreal::UObject* pawn);
        bool swap_available(RC::Unreal::UObject* pawn);
        int swap_target(RC::Unreal::UObject* pawn);
        bool dispatch_swap(RC::Unreal::UObject* pawn, int target);
        bool preparation_pending(int target);
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        bool diagnostic_select(int player_id, bool preload = true, bool persist = false);
#endif
    } // namespace character_swap

    // Shared ownership-only grant context; never an alternate's equipment bank.
    RC::Unreal::UObject* persistent_player_reward_context();
} // namespace kh3ap
