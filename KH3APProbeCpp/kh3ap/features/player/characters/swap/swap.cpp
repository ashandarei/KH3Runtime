#include "kh3ap/features/player/characters/swap/swap.h"
#include "kh3ap/features/player/characters/swap/internal.h"
#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/reflection/reflected_property_cache.h"
#include "kh3ap/core/input/sora_control_readiness.h"
#include "kh3ap/hooks/blocking_ui/blocking_ui_state.h"
#include "kh3ap/bridge/session/deathlink.h"
#include "kh3ap/features/party/betrayal_trap.h"
#include "kh3ap/features/grants/grant_safety.h"
#include "kh3ap/features/grants/trap_catalog.h"
#include "kh3ap/features/player/player_state_ids.h"
#include "kh3ap/features/player/characters/character_unlocks.h"
#include "kh3ap/features/player/characters/swap/assets.h"
#include "kh3ap/features/player/characters/swap/effects.h"
#include "kh3ap/features/player/movement/character_floating.h"
#include "kh3ap/features/player/movement/alternate_wall_run.h"
#include "kh3ap/features/player/combat/character_style.h"
#include "kh3ap/features/player/combat/character_shotlock.h"
#include "kh3ap/features/player/combat/kairi_shining_hud.h"
#include "kh3ap/features/world/space/space_service.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
#include "kh3ap/features/kh02/story/kh02_story.h"
#include <Unreal/AActor.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <DynamicOutput/DynamicOutput.hpp>
#include <cstring>

namespace kh3ap::character_swap
{
    using namespace RC::Unreal;
    using namespace detail;

    namespace detail
    {
        namespace
        {
            constexpr int pooh_sora_factory_kind = player_id_value(PlayerId::SoraHundredAcreWood);
            constexpr int yozora_sora_factory_kind = player_id_value(PlayerId::SoraYozora);
            thread_local ReflectedPropertyCache<64> possession_properties;
        }

        SwapSession session;

        FProperty* property(UObject* owner, const wchar_t* field)
        {
            return possession_properties.resolve(owner, field);
        }

        UObject* object(UObject* owner, const wchar_t* field)
        {
            return possession_properties.read_object(owner, field);
        }

        int id(UObject* pawn)
        {
            auto* property = possession_properties.resolve(pawn, L"m_PlayerUniqueID");
            return property && property->GetElementSize() == sizeof(uint8_t)
                       ? *property->ContainerPtrToValuePtr<uint8_t>(pawn)
                       : -1;
        }

        bool sora_variant(UObject* pawn)
        {
            const int kind = id(pawn);
            if (is_standard_sora_player_id(kind))
            {
                return true;
            }
            if (!is_uobject_valid_fast(pawn) || !is_uobject_valid_fast(pawn->GetClassPrivate()))
            {
                return false;
            }
            const auto class_name = pawn->GetClassPrivate()->GetName();
            // Hundred Acre Wood and Yozora use Sora factory IDs outside the
            // ordinary range. Preserve their own IDs for the return swap.
            return (kind == pooh_sora_factory_kind && class_name == L"p_po001_Pawn_C") ||
                   (kind == yozora_sora_factory_kind && class_name == L"p_dl001_Pawn_C");
        }

        UObject* player()
        {
            auto* viewport = kh02_current_viewport();
            auto* manager = object(object(viewport, L"GameInstance"), L"m_UIManager");
            auto* controller = object(manager, L"m_pPlayerController");
            auto* pawn = object(controller, L"Pawn");
            return is_uobject_valid_fast(pawn) && object(pawn, L"Controller") == controller &&
                           actor_owning_world(pawn) == kh02_current_world()
                       ? pawn
                       : nullptr;
        }

        bool has_doom(UObject* pawn)
        {
            // The native Death Sentence start owns this countdown component;
            // its clear path destroys it and resets the pawn's reference.
            // Read it at swap gates so replacing the pawn cannot dispel Doom.
            return object(pawn, L"m_pDeathSentenceCountEffect") != nullptr;
        }

        bool ready(UObject* pawn, bool allow_chest_animation)
        {
            if (!pawn || pawn != player() || kh02_current_story_world() ||
                RuntimeSpaceService::is_space_active() || has_doom(pawn))
            {
                return false;
            }
            const bool opening_chest = character_integer_value(pawn, L"GetStateID") ==
                                       player_state_ids::open_treasure_box;
            if (opening_chest ? !allow_chest_animation : !runtime_sora_control_ready(pawn))
            {
                return false;
            }
            Call loading(library, L"TresUI_IsClosedLoadingScreen");
            loading.run();
            Call paused(L"/Script/Engine.Default__GameplayStatics", L"IsGamePaused");
            paused.object(L"WorldContextObject", pawn);
            paused.run();
            return loading.boolean_result() && !paused.boolean_result();
        }
    } // namespace detail

    bool update_pending()
    {
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        if (character_shotlock::diagnostic_race_pending() || alternate_wall_run::diagnostic_pending())
        {
            return true;
        }
#endif
        return session.has_pending_work() || island_floor_pending() || ascension.active ||
               trap.locked() || selection_update_pending() || character_swap_assets::update_pending() ||
               kairi_shining_hud::preparation_pending() || character_swap_effects::update_pending();
    }

    UObject* tick(Clock::time_point now, const RuntimeBlockingUiState& blocking_ui)
    {
        keep_island_floor(now);

        tick_ascension(now);
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        character_shotlock::diagnostic_race_tick(now);
#endif

        tick_selection(now);
        character_swap_assets::tick(now);
        kairi_shining_hud::tick(now);
        character_swap_effects::tick(now);
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        alternate_wall_run::diagnostic_tick();
#endif
        tick_character_trap(now);
        // Focus events publish this flag, including the final Camp focus-out.
        // While the menu owns input, skip ordinary handoff readiness checks.
        session.handoff.set_blocked(now, blocking_ui.active());
        if (!session.has_pending_work() ||
            (!session.handoff.cinematic() && (session.handoff.pending() || session.return_requested) &&
             blocking_ui.active()))
        {
            return nullptr;
        }
        return finish_pending_swap(now);
    }

    UObject* current_hero()
    {
        auto* pawn = session.owned_hero.Get();
        return pawn && pawn == player() && session.swap_world.Get() == kh02_current_world() &&
                       !kh02_current_story_world()
                   ? pawn
                   : nullptr;
    }

    int owned_player_id(UObject* pawn)
    {
        return owns_swap_pawn(pawn) ? id(pawn) : -1;
    }

    UObject* party_owner()
    {
        auto* pawn = player();
        return owns_swap_pawn(pawn) ? pawn : nullptr;
    }

    bool enabled()
    {
        return trap.locked() ||
               (selected_character() >= 0 && character_unlocks::available(selected_character())) ||
               session.active_character_id >= 0 || session.handoff.pending();
    }

    bool owns_swap_pawn(UObject* pawn)
    {
        // Input must be seeded before the incoming controller is control-ready.
        // Ownership, possession and world lifetime still have to match this swap.
        auto* controller = object(pawn, L"Controller");
        auto* local = object(controller, L"Player");
        return is_uobject_valid_fast(pawn) && !kh02_current_story_world() &&
               session.swap_world.Get() == kh02_current_world() &&
               actor_owning_world(pawn) == session.swap_world.Get() &&
               object(controller, L"Pawn") == pawn &&
               object(local, L"PlayerController") == controller &&
               (pawn == session.owned_hero.Get() ||
                (session.handoff.pending() && id(pawn) == session.target_id));
    }

    bool swap_available(UObject* pawn)
    {
        return !ascension_locked() && enabled() && character_floating::allows_swap(pawn) &&
               (!in_final_world() || pawn == current_hero()) &&
               ready(pawn) &&
               (sora_variant(pawn) || pawn == current_hero() ||
                (session.handoff.pending() && id(pawn) == session.target_id &&
                 actor_owning_world(pawn) == session.swap_world.Get())) &&
               !character_shotlock::blocks_swap(pawn) && !character_style::blocks_swap(pawn);
    }

    bool handoff_pending()
    {
        return session.handoff.pending();
    }

    int swap_target(UObject* pawn)
    {
        if (trap.phase == CharacterTrapState::Phase::Starting)
        {
            return king_mickey_id;
        }
        if (trap.phase == CharacterTrapState::Phase::Returning)
        {
            return trap.return_player;
        }
        return pawn && pawn == current_hero() ? session.sora_id : selected_character();
    }

    bool dispatch_swap(UObject* pawn, int target)
    {
        const bool starting_trap = trap.phase == CharacterTrapState::Phase::Starting &&
                                   target == king_mickey_id;
        const bool trap_target = starting_trap ||
            (trap.phase == CharacterTrapState::Phase::Returning && target == trap.return_player);
        if (ascension_locked() || session.handoff.pending() ||
            (!trap_target && pawn != current_hero() && !character_unlocks::available(target)) ||
            target != swap_target(pawn) ||
            (starting_trap && (rescue_transition_pending(Clock::now()) ||
                               !runtime_trap_application_state_status(pawn, king_mickey_trap_method).ready)))
        {
            return false;
        }
        try
        {
            return begin(pawn, target);
        }
        catch (const std::exception&)
        {
            // A factory exception can occur before finish_pending_swap runs.
            // A normal dispatch rejection above or in begin remains retryable.
            if (starting_trap)
            {
                fail_trap_initialization();
            }
            throw;
        }
    }

    bool preparation_pending(int target)
    {
        return target != session.sora_id && swap_preparation_pending(target);
    }

    void refresh_alternate_stats()
    {
        auto* pawn = current_hero();
        if (!pawn || session.handoff.pending() || id(pawn) == king_mickey_id)
        {
            return;
        }
        try
        {
            session.stats.apply_shared_progression(pawn);
        }
        catch (const std::exception& error)
        {
            const std::string reason = error.what();
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[KH3APProbeCpp] Alternate stat refresh failed pawn={} reason={}\n"),
                pawn->GetName(), std::wstring(reason.begin(), reason.end()));
        }
    }

    void refresh_victory_bonuses()
    {
        auto* pawn = current_hero();
        if (!pawn || session.handoff.pending() || id(pawn) == king_mickey_id)
        {
            return;
        }
        try
        {
            CharacterSwapStats::synchronize_bonuses(pawn);
        }
        catch (...)
        {
            // The persistent reward is already committed. Return to Sora;
            // never retry the grant merely because its live mirror failed.
            session.return_requested = true;
        }
    }

    UObject* reward_context()
    {
        try
        {
            auto* pawn = current_hero();
            return !session.handoff.pending() && ready(pawn) ? pawn : nullptr;
        }
        catch (...)
        {
            return nullptr;
        }
    }

    UObject* bad_status_context()
    {
        auto* pawn = current_hero();
        return !trap.locked() && alternate_bad_status_player_allowed(id(pawn)) ? reward_context()
                                                                               : nullptr;
    }

    bool map_overlay_ready()
    {
        // Opening a chest briefly takes movement input away from the local pawn.
        return !session.handoff.pending() && ready(current_hero(), true);
    }

    UObject* map_overlay_handoff_world()
    {
        if (!session.handoff.pending() || session.handoff.cinematic())
        {
            return nullptr;
        }
        auto* world = session.swap_world.Get();
        return world == kh02_current_world() ? world : nullptr;
    }

    UObject* game_over_context()
    {
        auto* pawn = current_hero();
        return owns_swap_pawn(pawn) ? reward_context() : nullptr;
    }

    void observe_game_over_state_write(uintptr_t component, uintptr_t state)
    {
        betrayal_trap::observe_state(component, state);
        if (!deathlink::view()->observe_alternates)
        {
            return;
        }
        auto* pawn = player();
        auto* current = reinterpret_cast<UObject*>(state);
        if (is_uobject_valid_fast(pawn) && is_standard_sora_player_id(id(pawn)) &&
            object(pawn, L"MyStateComp") == reinterpret_cast<UObject*>(component))
        {
            deathlink::release_alternate_player();
            return;
        }
        if (!owns_swap_pawn(pawn) ||
            object(pawn, L"MyStateComp") != reinterpret_cast<UObject*>(component) ||
            !is_uobject_valid_fast(current) || object(current, L"MyCharPawn") != pawn)
        {
            return;
        }
        auto* field = current->GetPropertyByNameInChain(L"MyStateID");
        if (!field || field->GetElementSize() != sizeof(uint8_t))
        {
            return;
        }
        const bool dead =
            *field->ContainerPtrToValuePtr<uint8_t>(current) == player_state_ids::game_over;
        const auto weak = make_uobject_weak(pawn);
        if (weak.Get() != pawn)
        {
            return;
        }
        static_assert(sizeof(weak) == sizeof(uint64_t));
        uint64_t key{};
        std::memcpy(&key, &weak, sizeof(key));
        deathlink::observe_alternate_player(std::to_string(key), dead,
                                         !dead && !session.handoff.pending() && ready(pawn) &&
                                             current_runtime_trap_live_state_status(pawn).ready);
    }
} // namespace kh3ap::character_swap

namespace kh3ap
{
    RC::Unreal::UObject* persistent_player_reward_context()
    {
        if (auto* hero = character_swap::reward_context())
        {
            return hero;
        }
        return Kh02Story::persistent_reward_context();
    }
} // namespace kh3ap
