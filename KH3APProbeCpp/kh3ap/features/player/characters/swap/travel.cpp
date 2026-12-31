#include "kh3ap/features/player/characters/swap/swap.h"
#include "kh3ap/features/player/characters/swap/internal.h"
#include "kh3ap/core/input/sora_control_readiness.h"
#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
#include "kh3ap/features/party/betrayal_trap.h"
#include "kh3ap/features/player/characters/character_cinematic_binding.h"
#include "kh3ap/features/player/characters/character_exploration.h"
#include "kh3ap/features/player/characters/character_pawn_pool.h"
#include "kh3ap/features/player/characters/swap/assets.h"
#include "kh3ap/features/player/characters/swap/effects.h"
#include "kh3ap/features/player/characters/character_travel_policy.h"
#include "kh3ap/features/player/characters/character_unlocks.h"
#include "kh3ap/features/player/combat/character_ground_slam.h"
#include "kh3ap/features/player/combat/character_magic.h"
#include "kh3ap/features/player/combat/character_style.h"
#include "kh3ap/features/player/combat/combat_target_handoff.h"
#include "kh3ap/features/player/combat/kairi_shining_hud.h"
#include "kh3ap/features/player/context/current_player.h"
#include "kh3ap/features/player/movement/character_traversal.h"
#include "kh3ap/features/player/movement/character_floating.h"
#include "kh3ap/features/world/portals/portal_policy.h"
#include "kh3ap/features/world/space/space_service.h"
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
#include "kh3ap/bridge/transport/bridge_io_helpers.h"
#include "kh3ap/bridge/transport/bridge_paths.h"
#include "kh3ap/bridge/utilities.h"
#include "kh3ap/features/enemies/enemy_clear_service.h"
#define NOMINMAX
#include <Windows.h>
#include <format>
#endif
#include <Unreal/AActor.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/FString.hpp>
#include <Unreal/GameplayStatics.hpp>
#include <Unreal/Hooks.hpp>
#include <Unreal/Property/FArrayProperty.hpp>
#include <Unreal/Property/FBoolProperty.hpp>
#include <Unreal/TArray.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <DynamicOutput/DynamicOutput.hpp>
#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace kh3ap::character_swap
{
    using namespace RC::Unreal;
    using namespace detail;

    namespace detail
    {
        namespace
        {
            constexpr int maximum_cinematic_groups = 512;
            bool cinematic_hooks_installed{};

            struct BoardingRetry
            {
                FWeakObjectPtr world;
                bool camera_finished{};
            };
            std::optional<BoardingRetry> boarding_retry;
            HeroRescueTransition rescue;
            FWeakObjectPtr rescue_world;
        }

        bool rescue_transition_pending(Clock::time_point now)
        {
            if (!rescue.pending(now))
            {
                return false;
            }
            auto* world = rescue_world.Get();
            if (!world || world != kh02_current_world())
            {
                rescue = {};
                return false;
            }
            return true;
        }

        bool in_final_world()
        {
            static FWeakObjectPtr last_world;
            static bool requires_native_player{};
            auto* world = kh02_current_world();
            if (!is_uobject_valid_fast(world))
            {
                return false;
            }
            if (world != last_world.Get())
            {
                last_world = make_uobject_weak(world);
                requires_native_player = final_world_requires_native_player(world->GetPathName());
            }
            return requires_native_player;
        }

        void trace_cinematic(std::wstring_view stage, UObject* actor)
        {
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            if (session.active_character_id < 0 && !session.handoff.pending())
            {
                return;
            }
            static const auto directory = try_get_current_module_directory();
            if (!directory)
            {
                return;
            }
            const auto name = [](UObject* value)
            {
                return is_uobject_valid_fast(value) ? value->GetFullName() : L"null";
            };
            append_text_file(
                *directory / L"experimental_cinematic_events.log",
                to_utf8(std::format(
                    L"pid={} stage={} active={} pending={} actor={} actor_world={} "
                    L"viewport_world={} owned={}\n",
                    GetCurrentProcessId(), stage, session.active_character_id, session.handoff.pending(),
                    name(actor),
                    name(is_uobject_valid_fast(actor) ? actor_owning_world(actor) : nullptr),
                    name(kh02_current_world()), name(session.owned_hero.Get()))));
#endif
        }

        bool inactive_collapse_sora_role(UObject* matinee, UObject* group)
        {
            auto* world = actor_owning_world(matinee);
            if (!is_uobject_valid_fast(world)) return false;
            const auto world_path = world->GetPathName();
            const auto scene_path = matinee->GetPathName();
            if (!is_olympus_collapse_scenery(world_path, scene_path)) return false;
            auto* field = group->GetPropertyByNameInChain(L"InterpTracks");
            if (!field || !field->IsA<FArrayProperty>()) return false;
            auto* inner = static_cast<FArrayProperty*>(field)->GetInner();
            if (!inner || inner->GetClass().GetName() != L"ObjectProperty" ||
                inner->GetElementSize() != sizeof(UObject*)) return false;
            const auto* tracks = field->ContainerPtrToValuePtr<TArray<UObject*>>(group);
            if (tracks->Num() < 1 || tracks->Num() > maximum_cinematic_groups) return false;
            size_t disabled_count = 0;
            for (auto* track : *tracks)
            {
                if (!is_uobject_valid_fast(track)) return false;
                auto* disabled = track->GetPropertyByNameInChain(L"bDisableTrack");
                if (!disabled || !disabled->IsA<FBoolProperty>()) return false;
                if (static_cast<FBoolProperty*>(disabled)->GetPropertyValueInContainer(track))
                    ++disabled_count;
            }
            return collapse_sora_role_is_inactive(world_path, scene_path, tracks->Num(), disabled_count);
        }

        bool cinematic_uses_sora(UObject* matinee)
        {
            if (!is_uobject_valid_fast(matinee) ||
                actor_owning_world(matinee) != kh02_current_world())
            {
                return false;
            }
            auto* data = object(matinee, L"MatineeData");
            auto* field = is_uobject_valid_fast(data)
                              ? data->GetPropertyByNameInChain(L"InterpGroups")
                              : nullptr;
            if (!field || field->GetClass().GetName() != L"ArrayProperty")
            {
                return false;
            }
            auto* inner = static_cast<FArrayProperty*>(field)->GetInner();
            if (!inner || inner->GetClass().GetName() != L"ObjectProperty" ||
                inner->GetElementSize() != sizeof(UObject*))
            {
                return false;
            }
            const auto* groups = field->ContainerPtrToValuePtr<TArray<UObject*>>(data);
            if (groups->Num() < 0 || groups->Num() > maximum_cinematic_groups)
            {
                return false;
            }
            for (auto* group : *groups)
            {
                if (!is_uobject_valid_fast(group))
                {
                    continue;
                }
                auto* mesh_field = group->GetPropertyByNameInChain(L"m_CharacterMesh");
                if (!mesh_field || mesh_field->GetClass().GetName() != L"StrProperty")
                {
                    continue;
                }
                // The city's p_bx001 movie model can use a p_ex001 pawn.
                // Match the authored Sora roles, not the pawn class's spelling.
                constexpr std::array<std::wstring_view, 9> sora_meshes{
                    L"p_ex001", L"p_ca001", L"p_mi001", L"p_ts001", L"p_po001",
                    L"p_bx001", L"p_ex011", L"p_ew001", L"p_dl001"};
                const auto mesh = try_read_object_string_property(group, L"m_CharacterMesh");
                if (mesh &&
                    std::find(sora_meshes.begin(), sora_meshes.end(), *mesh) != sora_meshes.end())
                {
                    // Inspect every authored role: another active Sora group
                    // must still take the normal binding/handoff path.
                    if (inactive_collapse_sora_role(matinee, group)) continue;
                    return true;
                }
            }
            return false;
        }

        bool adopt_travel_pawn()
        {
            if (session.travel_character_id < 0 || session.handoff.pending() || kh02_current_story_world() ||
                RuntimeSpaceService::is_space_active() ||
                !character_unlocks::available(session.travel_character_id))
            {
                return false;
            }
            auto* pawn = player();
            auto* controller = object(pawn, L"Controller");
            auto* local = object(controller, L"Player");
            if (id(pawn) != session.travel_character_id ||
                object(local, L"PlayerController") != controller ||
                !is_uobject_valid_fast(controller))
            {
                return false;
            }
            // A scenery Matinee can query cinematic ownership during glide.
            // Re-adopting this same controlled pawn queues full preparation and
            // overwrites its active movement settings with the ground snapshot.
            // Only a new pawn, world or character needs travel adoption.
            if (travel_adoption_is_current(session.owned_hero.Get() == pawn,
                    session.swap_world.Get() == actor_owning_world(pawn),
                    session.active_character_id, session.travel_character_id))
            {
                return true;
            }
            // Travel can recreate the alternate before cinematic input unlocks.
            // Retain the departure's stat snapshot; only adopt verified local possession.
            session.swap_world = make_uobject_weak(actor_owning_world(pawn));
            session.owned_hero = make_uobject_weak(pawn);
            session.active_character_id = session.travel_character_id;
            session.rebind_pending = true;
            session.rebind_deadline = Clock::now() + character_swap_prepare_timeout;
            return true;
        }

        void return_for_cinematic(UObject* matinee)
        {
            trace_cinematic(L"consider_return", matinee);
            adopt_travel_pawn();
            auto* world = kh02_current_world();
            if (is_uobject_valid_fast(matinee) && is_uobject_valid_fast(world) &&
                actor_owning_world(matinee) == world &&
                is_ascension_cinematic(world->GetPathName(), matinee->GetPathName()))
            {
                // This authored movie starts before BP_AscensionAttackStart.
                // Resolve its boss once at this event, before alternate binding.
                auto* type = UObjectGlobals::StaticFindObject<UClass*>(
                    nullptr, nullptr, L"/Script/TresGame.TresEnemyPawn_e_ex301");
                if (type)
                {
                    std::vector<AActor*> actors;
                    UGameplayStatics::GetAllActorsOfClass(world, type, actors);
                    for (auto* actor : actors)
                    {
                        if (is_uobject_valid_fast(actor) && actor_owning_world(actor) == world &&
                            actor->GetClassPrivate()->GetName() == L"e_ex301_Pawn_C")
                        {
                            enter_ascension(actor);
                            finish_ascension_entry();
                            break;
                        }
                    }
                }
            }
            const bool tornado_freefall = is_uobject_valid_fast(matinee) &&
                is_uobject_valid_fast(world) && actor_owning_world(matinee) == world &&
                is_tornado_freefall_cinematic(world->GetPathName(), matinee->GetPathName());
            const bool tornado_return = tornado_freefall && !character_ground_slam::ready(player());
            if (tornado_freefall)
            {
                character_floating::prepare_freefall(world);
                if (tornado_return)
                {
                    // Return under the lead-in movie, before the native dive
                    // captures its player/controller. Keep the ally selected
                    // for manual reuse after the slam, without auto-restoring it.
                    session.travel_character_id = -1;
                    session.rebind_pending = false;
                    session.return_requested = false;
                }
            }
            // Scream Strike's ending leaves a bound alternate at its old position
            // while the door scenery changes. Let its authored end-position pass
            // move native Sora, then restore the retained character after the movie.
            const bool scream_strike_exit = is_uobject_valid_fast(matinee) &&
                is_uobject_valid_fast(world) && actor_owning_world(matinee) == world &&
                is_scream_strike_exit_cinematic(world->GetPathName(), matinee->GetPathName());
            const bool kg_area_b_movie = is_uobject_valid_fast(matinee) &&
                is_uobject_valid_fast(world) && actor_owning_world(matinee) == world &&
                is_kg_area_b_movie(world->GetPathName(), matinee->GetPathName());
            const bool native_story_handoff = is_uobject_valid_fast(matinee) &&
                is_uobject_valid_fast(world) && actor_owning_world(matinee) == world &&
                requires_native_story_handoff(world->GetPathName(), matinee->GetPathName());
            const bool native_sora = in_final_world() || tornado_return || scream_strike_exit ||
                                     kg_area_b_movie || native_story_handoff;
            // Area B cameras and movies use Sora's authored performance.
            // The normal post-Luxord camera can also fault with an alternate.
            const bool native_level_matinee = is_uobject_valid_fast(matinee) &&
                is_uobject_valid_fast(world) && actor_owning_world(matinee) == world &&
                (is_remind_maze_exit_cinematic(world->GetPathName(), matinee->GetPathName()) ||
                 is_kg_area_b_camera(world->GetPathName(), matinee->GetPathName()));
            if (native_sora && session.travel_character_id >= 0 && cinematic_uses_sora(matinee))
            {
                session.native_cinematic_world = make_uobject_weak(world);
            }
            if (!native_sora && !native_level_matinee && !ascension_locked() && session.travel_character_id >= 0 &&
                cinematic_uses_sora(matinee) &&
                character_cinematic_binding::can_bind(matinee))
            {
                auto* incoming = player();
                if (!session.handoff.pending() && sora_variant(incoming))
                {
                    begin(incoming, session.travel_character_id, true);
                    incoming = player();
                }
                if (id(incoming) == session.travel_character_id && owns_swap_pawn(incoming) &&
                    character_cinematic_binding::bind(matinee, incoming))
                {
                    return;
                }
            }
            auto* outgoing = current_hero();
            if (!outgoing || session.handoff.pending() || !owns_swap_pawn(outgoing))
            {
                return;
            }
            if (!cinematic_uses_sora(matinee))
            {
                return;
            }
            // The movie binds players by their authored mesh before playback.
            // An alternate leaves Sora's group empty, including its end-position
            // track. Return before playback or a video's skipped end-position pass
            // initializes those bindings.
            // Cinematic input is already locked; ordinary input readiness is not
            // an appropriate gate for this owned-pawn lifecycle transition.
            capture_resources(outgoing, session.sora_id);
            if (!combat_target_handoff::prepare(outgoing))
            {
                return;
            }
            session.handoff.start_cinematic(Clock::now());
            // These level Matinees restore input through gameflow. The next
            // readiness check can resume the ally without a movie notification.
            if (!native_level_matinee)
            {
                session.native_cinematic_world = make_uobject_weak(world);
            }
            session.cinematic_actor = make_uobject_weak(matinee);
            session.rebind_pending = false;
            session.return_requested = false;
            session.target_id = session.sora_id;
            try
            {
                character_pawn_pool::clear();
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
                session.diagnostic_outgoing = make_uobject_weak(outgoing);
                RuntimeEnemyClearService::prepare_protection_handoff(outgoing);
#endif
                Call change(library, L"BP_TresGameChangePlayer");
                change.object(L"WorldContextObject", outgoing);
                change.integer(L"InKind", session.sora_id);
                session.party_handoff = std::make_unique<character_party::Handoff>(outgoing);
                session.party_handoff->run_factory(change);
                auto* incoming = player();
                if (is_uobject_valid_fast(incoming) && id(incoming) == session.target_id &&
                    owns_swap_pawn(incoming))
                {
                    finish_party_handoff(incoming);
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
                    RuntimeEnemyClearService::handoff_protection(session.diagnostic_outgoing,
                                                                 incoming);
#endif
                    combat_target_handoff::apply(incoming);
                }
                // Possession/UI publication can finish on the next frame.
                // The existing bounded swap transaction commits health and
                // targeting as soon as local ownership is established, even
                // while the movie intentionally keeps input locked.
            }
            catch (...)
            {
                cancel_handoff();
                throw;
            }
        }

        void install_cinematic_return_hook()
        {
            if (cinematic_hooks_installed)
            {
                return;
            }
            // Some movies show a video before starting their Matinee. Native
            // Skip can go straight to the end-position pass without calling Play.
            for (const auto* path :
                 {L"/Script/Engine.MatineeActor:Play",
                  L"/Script/Engine.MatineeActor:SQEX_SetActorLocationAtEndFrame"})
            {
                UObjectGlobals::RegisterHook(
                    path,
                    [path](UnrealScriptFunctionCallableContext& context, void*)
                    {
                        trace_cinematic(path, context.Context);
                        try
                        {
                            return_for_cinematic(context.Context);
                        }
                        catch (const std::exception& failure)
                        {
                            RC::Output::send<RC::LogLevel::Warning>(
                                STR("[KH3APProbeCpp] Experimental cinematic return failed: {}\n"),
                                std::wstring(failure.what(),
                                             failure.what() + std::strlen(failure.what())));
                        }
                    },
                    [](UnrealScriptFunctionCallableContext&, void*)
                    {
                    },
                    nullptr);
            }
            cinematic_hooks_installed = true;
            const auto prepare_scripted_ride = [](UnrealScriptFunctionCallableContext&, void*)
            {
                auto* pawn = player();
                // Story movies can board a vehicle before gameplay resumes.
                // Restore the retained hero before the ride captures its
                // player; restoring afterward strands the hero on foot.
                try
                {
                    if (!session.handoff.pending() && session.travel_character_id >= 0 &&
                        sora_variant(pawn) && session.native_cinematic_world.Get() != kh02_current_world() &&
                        !ascension_locked() &&
                        character_unlocks::available(session.travel_character_id))
                    {
                        const auto local_player = make_uobject_weak(
                            object(object(pawn, L"Controller"), L"Player"));
                        if (begin(pawn, session.travel_character_id, true))
                        {
                            pawn = object(object(local_player.Get(), L"PlayerController"), L"Pawn");
                        }
                    }
                    if (!owns_swap_pawn(pawn) || sora_variant(pawn) || id(pawn) == king_mickey_id)
                    {
                        return;
                    }
                    // The native queue needs these states even while the
                    // cinematic still owns input or the swap is pending.
                    const bool prepared = character_exploration::prepare_pawn(pawn) &&
                                          character_traversal::prepare(pawn);
                    RC::Output::send<RC::LogLevel::Normal>(
                        STR("[KH3APProbeCpp] Character scripted vehicle prepared={} pawn={}\n"),
                        prepared, pawn->GetName());
                }
                catch (const std::exception& failure)
                {
                    RC::Output::send<RC::LogLevel::Warning>(
                        STR("[KH3APProbeCpp] Character scripted vehicle preparation failed: {}\n"),
                        std::wstring(failure.what(), failure.what() + std::strlen(failure.what())));
                }
            };
            for (const auto* path : {L"/Script/TresGame.TresGameBlueprintLibrary:TresDirectRideVehicle",
                                    L"/Script/TresGame.TresGameBlueprintLibrary:TresDirectBaymaxRide"})
            {
                UObjectGlobals::RegisterHook(path, prepare_scripted_ride,
                    [](UnrealScriptFunctionCallableContext&, void*) {}, nullptr);
            }
            UObjectGlobals::RegisterHook(
                L"/Script/Engine.MatineeActor:Stop",
                [](UnrealScriptFunctionCallableContext&, void*)
                {
                },
                [](UnrealScriptFunctionCallableContext& context, void*)
                {
                    try
                    {
                        character_cinematic_binding::release(context.Context);
                    }
                    catch (...)
                    {
                    }
                },
                nullptr);
        }
        UObject* boarding_checkpoint(UObject* pawn, UObject* world)
        {
            auto* type = UObjectGlobals::StaticFindObject<UClass*>(
                nullptr, nullptr, L"/Script/TresGame.TresPlayerStart");
            if (!is_uobject_valid_fast(type))
            {
                return nullptr;
            }
            // Retry can load a second instance of the streamed gameflow while
            // the old instance still has the same object path.
            std::vector<AActor*> starts;
            UGameplayStatics::GetAllActorsOfClass(pawn, type, starts);
            for (auto* start : starts)
            {
                if (is_uobject_valid_fast(start) && start->GetName() == L"TresPlayerStart_Retry_06" &&
                    actor_owning_world(start) == world && start->GetPathName().starts_with(
                        L"/Game/Levels/ca/ca_02/umap/ca_02_gameflow.ca_02_gameflow:"))
                {
                    return start;
                }
            }
            return nullptr;
        }

        void settle_boarding_retry(UObject* pawn, UObject* world)
        {
            if (!boarding_retry || !boarding_retry->camera_finished ||
                !world || boarding_retry->world.Get() != world || sora_variant(pawn))
            {
                return;
            }
            // The boarding camera completes after the ship enters boarding mode.
            // Consume the request once the character handoff has returned control.
            boarding_retry.reset();
            auto* marker = boarding_checkpoint(pawn, world);
            if (!marker)
            {
                return;
            }
            Call start_location(marker, L"K2_GetActorLocation");
            start_location.run();
            const auto start = start_location.result_vector();
            Call current_location(pawn, L"K2_GetActorLocation");
            current_location.run();
            const auto current = current_location.result_vector();
            if (!is_below_caribbean_boarding_start(current[0] - start[0], current[1] - start[1],
                                                   current[2] - start[2]))
            {
                return;
            }
            auto* deck_type = UObjectGlobals::StaticFindObject<UClass*>(
                nullptr, nullptr, L"/Game/Blueprints/Enemy/e_ca404/e_ca404_BattleCollisionOnBoard."
                                  L"e_ca404_BattleCollisionOnBoard_C");
            if (!is_uobject_valid_fast(deck_type))
            {
                return;
            }
            std::vector<AActor*> decks;
            UGameplayStatics::GetAllActorsOfClass(pawn, deck_type, decks);
            if (decks.size() != 1 || actor_owning_world(decks.front()) != world ||
                !decks.front()->GetActorEnableCollision())
            {
                return;
            }
            // Restore the checkpoint above the deck and allow normal movement
            // to acquire the ship as its floor, including after a fall into water.
            Call place(pawn, L"K2_SetActorLocation");
            place.vector(L"NewLocation", start[0], start[1], start[2] + 180.0f);
            place.boolean(L"bSweep", false);
            place.boolean(L"bTeleport", true);
            place.run();
            if (place.boolean_result())
            {
                Call stop(object(pawn, L"MyMovement"), L"StopMovementImmediately");
                stop.run();
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
                RC::Output::send<RC::LogLevel::Normal>(
                    STR("[KH3APProbeCpp] Caribbean boarding Retry placed {} on authored deck start\n"),
                    pawn->GetName());
#endif
            }
        }

        auto rebind_after_travel(Clock::time_point now) -> bool
        {
            if (ascension_locked())
            {
                session.rebind_pending = false;
                return false;
            }
            if (now > session.rebind_deadline)
            {
                session.rebind_pending = false;
                ascension.restore_pending = false;
                return false;
            }
            auto* pawn = player();
            auto* world = kh02_current_world();
            if (in_final_world())
            {
                // The fragment mission binds the level's own Sora during startup.
                // Retain the travel choice so it can resume on the next ordinary map.
                if (!pawn)
                {
                    return false;
                }
                if (id(pawn) == session.travel_character_id && session.travel_character_id >= 0)
                {
                    if (adopt_travel_pawn() && begin(pawn, session.sora_id, true))
                    {
                        session.rebind_pending = false;
                    }
                    return false;
                }
                session.rebind_pending = false;
                session.return_requested = false;
                session.owned_hero = {};
                session.active_character_id = -1;
                character_swap_assets::release_return_class();
                return false;
            }
            bool covered_arrival = false;
            if (!ready(pawn))
            {
                // An ordinary map arrival used to wait until the loading
                // cover was gone, briefly displaying Sora before restoring the
                // selected hero. Reuse the cinematic factory path under that
                // cover, but only for a new, locally possessed ground-map pawn.
                if (!is_uobject_valid_fast(world) || !sora_variant(pawn) ||
                    !can_prepare_arrival_under_cover(world->GetPathName(),
                        session.swap_world.Get() != world, true))
                {
                    return false;
                }
                auto* controller = object(pawn, L"Controller");
                auto* local = object(controller, L"Player");
                if (!is_uobject_valid_fast(controller) ||
                    object(local, L"PlayerController") != controller)
                {
                    return false;
                }
                Call loading(library, L"TresUI_IsClosedLoadingScreen");
                loading.run();
                covered_arrival = !loading.boolean_result();
                if (!covered_arrival)
                {
                    return false;
                }
            }
            if (ascension.restore_pending && character_style::blocks_swap(pawn))
            {
                return false;
            }
            if (session.travel_character_id >= 0 && sora_variant(pawn) &&
                session.native_cinematic_world.Get() != kh02_current_world() &&
                !kh02_current_story_world() && !RuntimeSpaceService::is_space_active() &&
                character_unlocks::available(session.travel_character_id) &&
                begin(pawn, session.travel_character_id, true))
            {
                if (covered_arrival)
                {
                    RC::Output::send<RC::LogLevel::Normal>(
                        STR("[KH3APProbeCpp] CharacterTravel prepared_under_loading_cover "
                            "character={} world={}\n"), session.travel_character_id,
                        world->GetPathName());
                }
                ascension.clear();
                session.rebind_pending = false;
                return false;
            }
            if (id(pawn) == session.travel_character_id &&
                (session.owned_hero.Get() != pawn ||
                 session.swap_world.Get() != kh02_current_world()))
            {
                adopt_travel_pawn();
            }
            if (!ready(pawn))
            {
                return false;
            }
            session.rebind_pending = false;
            if (id(pawn) != session.active_character_id)
            {
                session.owned_hero = {};
                session.active_character_id = -1;
                session.return_requested = false;
                character_swap_assets::release_return_class();
                return false;
            }
            // A native map transition can reconstruct the selected pawn.
            // Rebind only after the existing player-start event, then stop.
            session.swap_world = make_uobject_weak(actor_owning_world(pawn));
            session.target_id = id(pawn);
            capture_resources(pawn, session.target_id, true);
            session.handoff_pawn = make_uobject_weak(pawn);
            session.handoff.start_gameplay(now);
            return true;
        }
    } // namespace detail

    void notify_player_started(UObject* controller)
    {
        rescue = {};
        auto* world = is_uobject_valid_fast(controller) ? actor_owning_world(controller) : nullptr;
        if (is_uobject_valid_fast(world) && world->GetPathName() == L"/Game/Maps/TresGameTitle.TresGameTitle")
        {
            session = {};
            reset_encounters();
            boarding_retry.reset();
            combat_target_handoff::cancel();
            character_swap_assets::release_return_class();
            character_magic::reset_session();
            reset_selection_preload();
            return;
        }
        character_cinematic_binding::prune(player());
        betrayal_trap::notify_player_started();
        install_ascension_hooks();
        selection_player_started();
        character_swap_assets::notify_player_started();
        kairi_shining_hud::notify_player_started();
        character_swap_effects::notify_player_started();
        boarding_retry.reset();
        if (session.travel_character_id >= 0 && is_uobject_valid_fast(world) &&
            world->GetPathName() == caribbean_high_seas)
        {
            Call start_tag(library, L"GetLastPlayerStartTag");
            start_tag.run();
            auto* result = start_tag.param(L"ReturnValue");
            if (result && result->GetClass().GetName() == L"StrProperty" &&
                result->GetElementSize() == sizeof(FString))
            {
                const auto* tag = result->ContainerPtrToValuePtr<FString>(start_tag.parameters.data())->GetCharArray();
                if (tag && is_caribbean_boarding_retry(world->GetPathName(), tag))
                {
                    // The following naval battle shares this PlayerStart.
                    // Match the boarding interval from the level's gameflow.
                    Call boarding_started(library, L"GreaterEqual_FlagLabel");
                    boarding_started.name(L"Flag", L"gameflow_CA");
                    boarding_started.name(L"label", L"CA_SEA_BATTLE_SHIP1");
                    boarding_started.run();
                    Call boarding_incomplete(library, L"Less_FlagLabel");
                    boarding_incomplete.name(L"Flag", L"gameflow_CA");
                    boarding_incomplete.name(L"label", L"CA_SEA_BATTLE_SHIPBOARD");
                    boarding_incomplete.run();
                    if (boarding_started.boolean_result() && boarding_incomplete.boolean_result())
                    {
                        boarding_retry = BoardingRetry{make_uobject_weak(world)};
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
                        RC::Output::send<RC::LogLevel::Normal>(
                            STR("[KH3APProbeCpp] Caribbean boarding Retry observed at {}\n"), tag);
#endif
                    }
                }
            }
        }
        if (encounter_player_started())
        {
            return;
        }
        adopt_travel_pawn();
        if (!session.handoff.pending() &&
            (session.active_character_id >= 0 || session.travel_character_id >= 0))
        {
            session.rebind_pending = true;
            session.rebind_deadline = Clock::now() + character_swap_prepare_timeout;
        }
    }

    UObject* controlled_travel_pawn()
    {
        auto* pawn = player();
        auto* controller = object(pawn, L"Controller");
        auto* local = object(controller, L"Player");
        return is_uobject_valid_fast(controller) &&
                       object(local, L"PlayerController") == controller &&
                       (sora_variant(pawn) || owns_swap_pawn(pawn)) &&
                       runtime_sora_control_ready(pawn)
                   ? pawn
                   : nullptr;
    }

    bool prepare_native_story_travel()
    {
        if (trap.locked())
        {
            trap.phase = CharacterTrapState::Phase::Returning;
        }
        session.travel_character_id = -1;
        session.rebind_pending = false;
        session.return_requested = false;
        if (session.handoff.pending())
        {
            return false;
        }
        auto* pawn = player();
        if (sora_variant(pawn))
        {
            return true;
        }
        if (pawn && pawn == current_hero() && owns_swap_pawn(pawn))
        {
            begin(pawn, session.sora_id, true);
        }
        return false;
    }

    UObject* return_to_sora_for_encounter(UObject* pawn)
    {
        if (sora_variant(pawn) && pawn == player())
        {
            return pawn;
        }
        if (session.handoff.pending() || !owns_swap_pawn(pawn) || pawn != current_hero())
        {
            return nullptr;
        }
        const auto read_vector = [](UObject* owner, const wchar_t* method)
        {
            Call call(owner, method);
            call.run();
            return call.result_vector();
        };
        const auto location = read_vector(pawn, L"K2_GetActorLocation");
        const auto rotation = read_vector(pawn, L"K2_GetActorRotation");
        const auto velocity = read_vector(pawn, L"GetVelocity");
        const auto control_rotation =
            read_vector(object(pawn, L"Controller"), L"GetControlRotation");
        const auto local_player = make_uobject_weak(object(object(pawn, L"Controller"), L"Player"));
        if (!begin(pawn, session.sora_id, true))
        {
            return nullptr;
        }
        // Keep the selected alternate available for R2 after this sequence,
        // without automatically restoring it during the freefall/ground slam.
        session.travel_character_id = -1;
        // The UI manager can still name the retired controller until the next
        // frame. LocalPlayer already owns the synchronous factory's possession.
        auto* incoming = object(object(local_player.Get(), L"PlayerController"), L"Pawn");
        if (!sora_variant(incoming) || !owns_swap_pawn(incoming))
        {
            return nullptr;
        }
        Call position(incoming, L"K2_SetActorLocationAndRotation");
        position.vector(L"NewLocation", location[0], location[1], location[2]);
        position.vector(L"NewRotation", rotation[0], rotation[1], rotation[2]);
        position.boolean(L"bSweep", false);
        position.boolean(L"bTeleport", true);
        position.run();
        auto* movement = object(incoming, L"MyMovement");
        auto* speed = property(movement, L"Velocity");
        if (speed && speed->GetElementSize() == sizeof(velocity))
        {
            std::memcpy(speed->ContainerPtrToValuePtr<void>(movement), velocity.data(),
                        sizeof(velocity));
        }
        Call camera(object(incoming, L"Controller"), L"SetControlRotation");
        camera.vector(L"NewRotation", control_rotation[0], control_rotation[1],
                      control_rotation[2]);
        camera.run();
        combat_target_handoff::apply(incoming);
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        RuntimeEnemyClearService::handoff_protection(session.diagnostic_outgoing, incoming);
#endif
        return incoming;
    }

    void notify_map_jump(UObject* source, std::wstring_view caller)
    {
        rescue = {};
        character_cinematic_binding::release_all();
        betrayal_trap::cancel();
        if (trap.locked())
        {
            prepare_native_story_travel();
        }
        // The Dark World portal also owns the KH0.2 entry. Its stock Dark Aqua
        // branch must not restore an experimental alternate in the destination.
        if (caller.find(L"/Game/Maps/GardenOfAssemblage/uasset/Textures/Portals/Portal_Base") ==
            caller.npos)
        {
            return;
        }
        auto portal_id = [](UObject* actor)
        {
            auto* property = is_uobject_valid_fast(actor)
                                 ? actor->GetPropertyByNameInChain(L"PortalID")
                                 : nullptr;
            return property && property->GetClass().GetName() == L"IntProperty" &&
                           property->GetElementSize() == sizeof(int32_t)
                       ? *property->ContainerPtrToValuePtr<int32_t>(actor)
                       : -1;
        };
        auto* selected_portal =
            object(object(object(player(), L"Controller"), L"m_pUICommandInfo"), L"m_Actor");
        if (portal_id(source) == portals::dark_world_portal_id ||
            portal_id(selected_portal) == portals::dark_world_portal_id)
        {
            prepare_native_story_travel();
        }
    }

    void notify_cinematic_finished(UObject* source)
    {
        auto* world = actor_owning_world(source);
        if (!world || world != kh02_current_world())
        {
            return;
        }
        if (rescue_transition_pending(Clock::now()))
        {
            rescue.finish_camera(source->GetPathName());
        }
        // The native pause-type hook also reports level camera scenes such
        // as Olympus's statue break (he_03_camera_ms027). Those scenes can
        // require a temporary Sora handoff just like movie assets. Type 0
        // releases that hold regardless of the source's asset directory.
        character_cinematic_binding::release_all();
        session.native_cinematic_world = {};
        if (boarding_retry && !boarding_retry->camera_finished &&
            boarding_retry->world.Get() == world &&
            source->GetPathName().starts_with(
                L"/Game/Levels/ca/ca_02/umap/ca_02_camera_ms070.ca_02_camera_ms070:PersistentLevel."))
        {
            boarding_retry->camera_finished = true;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            RC::Output::send<RC::LogLevel::Normal>(
                STR("[KH3APProbeCpp] Caribbean boarding Retry camera finished\n"));
#endif
        }
        if (ascension_locked())
        {
            return;
        }
        if (session.travel_character_id < 0 || session.handoff.pending())
        {
            return;
        }
        session.rebind_pending = true;
        session.rebind_deadline = Clock::now() + character_swap_prepare_timeout;
    }

    void notify_map_ready()
    {
        if (rescue_transition_pending(Clock::now()))
        {
            rescue.map_ready();
        }
    }

    void notify_cinematic_started(UObject* source)
    {
        betrayal_trap::cancel();
        if (is_uobject_valid_fast(source) &&
            actor_owning_world(source) == kh02_current_world())
        {
            if (rescue.start_camera(source->GetPathName(), Clock::now()))
            {
                rescue_world = make_uobject_weak(kh02_current_world());
            }
            if (session.handoff.pending() && session.target_id == session.travel_character_id)
            {
                session.handoff.cinematic_started(Clock::now());
            }
            adopt_travel_pawn();
        }
    }
} // namespace kh3ap::character_swap
