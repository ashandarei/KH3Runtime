#include "kh3ap/features/player/characters/swap/swap.h"
#include "kh3ap/features/player/characters/swap/internal.h"
#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/features/party/betrayal_trap.h"
#include "kh3ap/features/player/player_state_ids.h"
#include "kh3ap/features/player/context/current_player.h"
#include "kh3ap/features/player/characters/swap/timing.h"
#include "kh3ap/features/player/characters/character_pawn_pool.h"
#include "kh3ap/features/player/characters/swap/assets.h"
#include "kh3ap/features/player/characters/character_camera.h"
#include "kh3ap/features/player/characters/character_idle.h"
#include "kh3ap/features/player/characters/character_exploration.h"
#include "kh3ap/features/player/characters/character_crowd.h"
#include "kh3ap/features/player/characters/character_reactions.h"
#include "kh3ap/features/player/movement/character_traversal.h"
#include "kh3ap/features/player/movement/character_rails.h"
#include "kh3ap/features/player/movement/alternate_wall_run.h"
#include "kh3ap/features/player/combat/character_attack_completion.h"
#include "kh3ap/features/player/combat/character_magic.h"
#include "kh3ap/features/player/combat/character_shotlock.h"
#include "kh3ap/features/player/combat/character_underwater_combat.h"
#include "kh3ap/features/player/combat/character_weapon_collisions.h"
#include "kh3ap/features/player/combat/character_ground_slam.h"
#include "kh3ap/features/player/combat/combat_target_handoff.h"
#include "kh3ap/features/world/garden_return/garden_return_service.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
#include "kh3ap/features/kh02/story/kh02_story.h"
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
#include "kh3ap/features/enemies/enemy_clear_service.h"
#endif
#include <Unreal/AActor.hpp>
#include <Unreal/UClass.hpp>
#include <DynamicOutput/DynamicOutput.hpp>
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace kh3ap::character_swap::detail
{
    using namespace RC::Unreal;

    void cancel_handoff()
    {
        session.party_handoff.reset();
        combat_target_handoff::cancel();
        session.handoff.reset();
        session.handoff_pawn = {};
        session.cinematic_actor = {};
        session.outgoing_rail_pawn = {};
        session.hp_break.reset();
    }

    namespace
    {
        void request_return()
        {
            auto* pawn = current_hero();
            if (!pawn)
            {
                session.return_requested = false;
                return;
            }
            if (trap.locked())
            {
                if (RuntimeGardenReturnService::request_character_trap_swap(pawn))
                {
                    session.return_requested = false;
                }
            }
            else
            {
                // The combat queue can reject the swap after accepting the request.
                // Keep the intent until the Sora handoff completes.
                RuntimeGardenReturnService::request_experimental_swap(pawn);
            }
        }

        void discard_invalid_handoff(UObject* world)
        {
            auto* incoming = player();
            const bool cinematic = session.handoff.cinematic();
            if (world && session.swap_world.Get() == world && session.target_id == king_mickey_id)
            {
                fail_trap_initialization();
            }
            cancel_handoff();
            if (cinematic)
            {
                session.active_character_id = -1;
            }
            if (trap.locked() && id(incoming) == king_mickey_id &&
                actor_owning_world(incoming) == world)
            {
                session.owned_hero = make_uobject_weak(incoming);
                session.swap_world = make_uobject_weak(kh02_current_world());
                session.active_character_id = king_mickey_id;
                trap.phase = CharacterTrapState::Phase::Returning;
            }
            else if (!owns_swap_pawn(incoming))
            {
                session.owned_hero = {};
            }
        }

        UObject* resolve_possession(UObject* world, Clock::time_point now)
        {
            auto* handoff_pawn = session.handoff_pawn.Get();
            const bool handoff_valid = session.handoff.cinematic() ? !session.handoff.expired(now)
                                                                   : owns_swap_pawn(handoff_pawn);
            if (session.swap_world.Get() != world || !handoff_valid)
            {
                discard_invalid_handoff(world);
                return nullptr;
            }
            auto* pawn = player();
            if (!session.handoff.cinematic() && pawn != handoff_pawn)
            {
                return nullptr;
            }
            if (id(pawn) == session.target_id)
            {
                if (session.party_handoff && owns_swap_pawn(pawn))
                {
                    finish_party_handoff(pawn);
                }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
                RuntimeEnemyClearService::handoff_protection(session.diagnostic_outgoing, pawn);
#endif
                // Once the controller and party point at the new pawn, AI can
                // run safely even if the HUD or an attack asset is still loading.
                if (!session.handoff.cinematic() && !session.party_handoff)
                {
                    combat_target_handoff::finish(pawn);
                }
                else
                {
                    combat_target_handoff::apply(pawn);
                }
                betrayal_trap::handoff_player(pawn);
            }
            if (id(pawn) != session.target_id ||
                (session.handoff.cinematic() ? !owns_swap_pawn(pawn) : !ready(pawn)))
            {
                return nullptr;
            }

            return pawn;
        }

        bool prepare_incoming(UObject* pawn, UObject* world)
        {
            if (!session.handoff.cinematic())
            {
                settle_boarding_retry(pawn, world);
            }
            const auto prepare = [&](std::wstring_view stage, auto action)
            {
                const CharacterSwapOperationTimer timer{stage, session.target_id};
                return action(pawn);
            };
            if (!session.handoff.cinematic() &&
                !prepare(L"kairi_idle", character_idle::prepare_kairi))
            {
                return false;
            }
            if (!session.handoff.cinematic() && !prepare(L"wall_run", alternate_wall_run::prepare))
            {
                return false;
            }
            const bool alternate =
                session.target_id != session.sora_id && session.target_id != king_mickey_id;
            // Galaxy Toys queues its scripted Gigas boarding while the intro
            // still owns control. The native queue needs the alternate's
            // shared Gigas state and animations before that request arrives.
            const bool needs_traversal =
                !session.handoff.cinematic() ||
                (is_uobject_valid_fast(world) &&
                 world->GetPathName() == L"/Game/Levels/ts/ts_02/ts_02.ts_02");
            if (alternate && needs_traversal &&
                (!prepare(L"exploration", character_exploration::prepare_pawn) ||
                 !prepare(L"traversal", character_traversal::prepare)))
            {
                return false;
            }
            if (!session.handoff.cinematic() && alternate &&
                (!prepare(L"roxas_idle", character_idle::prepare_roxas) ||
                 !prepare(L"weapon_collisions", character_weapon_collisions::prepare) ||
                 !prepare(L"underwater_combat", character_underwater_combat::prepare) ||
                 !prepare(L"camera", character_camera::prepare) ||
                 !prepare(L"shotlock", character_shotlock::prepare) ||
                 !prepare(L"magic", character_magic::refresh_spells) ||
                 !prepare(L"attack_completion", character_attack_completion::prepare) ||
                 !prepare(L"ground_slam", character_ground_slam::prepare)))
            {
                return false;
            }
            if (session.handoff.cinematic())
            {
                if (character_integer_value(pawn, L"GetMaxHitPoint") < 1 ||
                    (!session.hp_only && character_integer_value(pawn, L"GetMaxMagicPoint") < 0))
                {
                    return false;
                }
                trace_cinematic(L"cinematic_ownership_ready", session.cinematic_actor.Get());
            }
            if (session.target_id == session.sora_id)
            {
                if (!restore_trap_hud())
                {
                    return false;
                }
                Kh02Story::refresh_sora_experience(pawn);
            }

            return true;
        }

        void commit_ownership(UObject* pawn)
        {
            if (session.target_id != session.sora_id)
            {
                session.owned_hero = make_uobject_weak(pawn);
                session.active_character_id = session.target_id;
                if (!session.hp_only)
                {
                    session.stats.apply_shared_progression(pawn);
                }
            }
            else
            {
                session.owned_hero = {};
                session.active_character_id = -1;
                session.return_requested = false;
                if (selected_character() < 0)
                {
                    character_pawn_pool::clear();
                }
                character_swap_assets::release_return_class();
            }
            // Ownership is committed now. Resource restoration can fail after
            // possession, but crowds must still follow the actual local pawn.
            character_crowd::rebind(pawn);
            character_rails::rebind_doors(session.outgoing_rail_pawn.Get(), pawn);
            character_reactions::rebind_encounter_actions(session.outgoing_rail_pawn.Get(), pawn);
            session.outgoing_rail_pawn = {};
        }

        void restore_resources(UObject* pawn)
        {
            if (auto hp_break = std::exchange(session.hp_break, std::nullopt))
            {
                hp_break->restore(pawn);
            }
            Call health(pawn, L"SetHitPoint");
            health.integer(L"InHP", std::clamp(session.hp, 1,
                                               character_integer_value(pawn, L"GetMaxHitPoint")));
            health.run();
            if (session.hp_only)
            {
                return;
            }
            character_magic::restore(pawn);
            Call focus_gauge(pawn, L"SetFocusPoint");
            focus_gauge.integer(
                L"InFP",
                std::clamp(session.focus, 0, character_integer_value(pawn, L"GetMaxFocusPoint")));
            focus_gauge.run();
        }

        void restore_presentation(UObject* pawn)
        {
            if (!session.handoff.cinematic())
            {
                const int state = character_integer_value(pawn, L"GetStateID");
                if (state != player_state_ids::special_ship && state != player_state_ids::gigas)
                {
                    Call show_commands(library, L"TresUI_ShowHudCommand");
                    show_commands.run();
                }
            }
            if (session.handoff.cinematic())
            {
                combat_target_handoff::finish(pawn);
            }
            else
            {
                character_camera::restore_active_view(pawn);
            }
        }

        void complete_handoff(UObject* pawn, Clock::time_point now)
        {
            const bool restore_after_cinematic = session.handoff.cinematic() &&
                                                 session.travel_character_id >= 0 &&
                                                 !ascension_locked();

            session.handoff.reset();
            session.handoff_pawn = {};
            runtime_observe_current_player(pawn);
            session.cinematic_actor = {};
            if (trap.locked() && session.target_id == king_mickey_id)
            {
                activate_trap(now);
            }
            if (restore_after_cinematic)
            {
                session.rebind_pending = true;
                session.rebind_deadline = now + character_swap_prepare_timeout;
            }
            character_exploration::refresh_portrait(pawn);
            observe_game_over_state_write(reinterpret_cast<uintptr_t>(object(pawn, L"MyStateComp")),
                                          reinterpret_cast<uintptr_t>(object(
                                              object(pawn, L"MyStateComp"), L"m_pCurrentState")));
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            if (session.swap_started != Clock::time_point{})
            {
                RC::Output::send<RC::LogLevel::Normal>(
                    STR("[KH3APProbeCpp] CharacterSwapTiming operation=ready id={} "
                        "elapsed_us={}\n"),
                    session.target_id,
                    std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() -
                                                                          session.swap_started)
                        .count());
                session.swap_started = {};
            }
#endif
            if (session.hp_only)
            {
                RC::Output::send<RC::LogLevel::Normal>(
                    STR("[KH3APProbeCpp] Experimental character ready id={} hp_only=true\n"),
                    session.target_id);
                return;
            }
            const auto actual = CharacterSwapStats::totals(pawn);
            RC::Output::send<RC::LogLevel::Normal>(
                STR("[KH3APProbeCpp] Experimental character ready id={} level={} "
                    "HP={} MP={} strength={} magic={} defense={}\n"),
                session.target_id, session.stats.level(), actual[0], actual[1], actual[2],
                actual[3], actual[4]);
        }

        void recover_failure(const std::exception& failure)
        {
            if (session.handoff.pending() && session.target_id == king_mickey_id)
            {
                fail_trap_initialization();
            }
            // The native factory may already have possessed the incoming pawn.
            // Keep that verified ownership so a preparation failure can return
            // to Sora instead of stranding an unregistered alternate.
            auto* incoming = player();
            if (session.handoff.pending() && session.target_id != session.sora_id &&
                id(incoming) == session.target_id && owns_swap_pawn(incoming))
            {
                session.owned_hero = make_uobject_weak(incoming);
                session.active_character_id = session.target_id;
            }

            cancel_handoff();
            session.return_requested = session.owned_hero.Get() != nullptr;
            if (trap.locked())
            {
                trap.phase = CharacterTrapState::Phase::Returning;
            }
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[KH3APProbeCpp] Experimental character failed: {}\n"),
                std::wstring(failure.what(), failure.what() + std::strlen(failure.what())));
        }
    } // namespace

    UObject* finish_pending_swap(Clock::time_point now)
    {
        const CharacterSwapOperationTimer finish_timer{L"finish", session.target_id};
        try
        {
            if (!session.handoff.cinematic() && session.handoff.expired(now))
            {
                throw std::runtime_error("gameplay_handoff_timeout");
            }
            if (session.rebind_pending && !rebind_after_travel(now))
            {
                return nullptr;
            }
            if (session.return_requested && !session.handoff.pending())
            {
                request_return();
                return nullptr;
            }
            if (!session.handoff.pending())
            {
                return nullptr;
            }
            auto* world = kh02_current_world();
            auto* pawn = resolve_possession(world, now);
            if (!pawn || !prepare_incoming(pawn, world))
            {
                return nullptr;
            }
            commit_ownership(pawn);
            restore_resources(pawn);
            restore_presentation(pawn);
            complete_handoff(pawn, now);
            return pawn;
        }
        catch (const std::exception& failure)
        {
            recover_failure(failure);
            return nullptr;
        }
    }
} // namespace kh3ap::character_swap::detail
