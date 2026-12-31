#pragma once

#include "kh3ap/core/performance_build.h"
#include "kh3ap/features/player/characters/swap/handoff.h"
#include "kh3ap/core/reflection/reflected_function_call.h"
#include "kh3ap/features/player/characters/character_ascension_state.h"
#include "kh3ap/features/player/characters/character_party.h"
#include "kh3ap/features/player/characters/swap/stats.h"
#include "kh3ap/features/player/characters/character_trap_state.h"
#include "kh3ap/features/player/player_ids.h"
#include <chrono>
#include <memory>
#include <optional>
#include <string_view>

namespace RC::Unreal
{
    class FProperty;
}

namespace kh3ap::character_swap::detail
{
    using RC::Unreal::FWeakObjectPtr;
    using RC::Unreal::FProperty;
    using RC::Unreal::UObject;
    using Clock = std::chrono::steady_clock;

    inline constexpr auto character_swap_prepare_timeout = std::chrono::seconds(30);
    inline constexpr auto library = L"/Script/TresGame.Default__TresGameBlueprintLibrary";
    inline constexpr int king_mickey_id = static_cast<int>(PlayerId::KingMickey);
    inline constexpr auto max_character_swap_parameter_bytes = 256;

    struct Call : ReflectedFunctionCall
    {
        Call(UObject* owner, const wchar_t* method)
            : ReflectedFunctionCall(owner, method, "character_swap",
                                max_character_swap_parameter_bytes)
        {
        }

        Call(const wchar_t* owner, const wchar_t* method)
            : ReflectedFunctionCall(owner, method, "character_swap",
                                max_character_swap_parameter_bytes)
        {
        }
    };

    struct SwapSession
    {
        FWeakObjectPtr owned_hero, swap_world, outgoing_rail_pawn;
        FWeakObjectPtr handoff_pawn;
        std::unique_ptr<character_party::Handoff> party_handoff;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        FWeakObjectPtr diagnostic_outgoing;
#endif
        int sora_id{}, target_id{-1}, hp{}, focus{};
        bool hp_only{};
        std::optional<CharacterSwapHpBreak> hp_break;
        CharacterSwapStats stats;
        int active_character_id{-1};
        int travel_character_id{-1};
        SwapHandoff handoff;
        bool return_requested{};
        bool selection_preload_pending{};
        FWeakObjectPtr cinematic_actor;
        FWeakObjectPtr native_cinematic_world;
        bool rebind_pending{};
        Clock::time_point rebind_deadline{};
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        Clock::time_point swap_started{};
#endif

        auto has_pending_work() const -> bool
        {
            return handoff.pending() || return_requested || rebind_pending;
        }
    };

    extern SwapSession session;
    extern CharacterAscensionState ascension;
    extern CharacterTrapState trap;

    FProperty* property(UObject* owner, const wchar_t* field);
    UObject* object(UObject* owner, const wchar_t* field);
    UObject* player();
    int id(UObject* pawn);
    bool sora_variant(UObject* pawn);
    bool has_doom(UObject* pawn);
    bool ready(UObject* pawn, bool allow_chest_animation = false);
    void keep_island_floor(Clock::time_point now);
    bool island_floor_pending();
    void cancel_handoff();
    void finish_party_handoff(UObject* pawn);
    void capture_resources(UObject* pawn, int target, bool rebind = false);
    bool begin(UObject* pawn, int target, bool cinematic = false);
    UObject* finish_pending_swap(Clock::time_point now);

    bool in_final_world();
    void trace_cinematic(std::wstring_view stage, UObject* actor);
    void install_cinematic_return_hook();
    bool rebind_after_travel(Clock::time_point now);
    void settle_boarding_retry(UObject* pawn, UObject* world);

    bool ascension_locked();
    void enter_ascension(UObject* boss);
    void finish_ascension_entry();
    void install_ascension_hooks();
    bool encounter_player_started();
    void reset_encounters();
    void tick_ascension(Clock::time_point now);
    bool rescue_transition_pending(Clock::time_point now);
    void tick_character_trap(Clock::time_point now);
    void clear_trap();
    void fail_trap_initialization();
    void activate_trap(Clock::time_point now);
    bool restore_trap_hud();

    int selected_character();
    void request_asset_preload(int player_id);
    bool prepare_shared_support(int player_id);
    bool swap_preparation_pending(int target);
    void reset_selection_preload();
    void selection_player_started();
    bool selection_update_pending();
    void tick_selection(Clock::time_point now);
} // namespace kh3ap::character_swap::detail
