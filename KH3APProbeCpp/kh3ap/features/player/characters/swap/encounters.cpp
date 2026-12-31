#include "kh3ap/features/player/characters/swap/swap.h"
#include "kh3ap/features/player/characters/swap/internal.h"
#include "kh3ap/bridge/rewards/trap_queue.h"
#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/features/grants/grant_safety.h"
#include "kh3ap/features/grants/trap_catalog.h"
#include "kh3ap/features/party/party_helpers.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
#include "kh3ap/features/player/player_animation_support.h"
#include "kh3ap/features/player/characters/character_profile.h"
#include "kh3ap/features/world/garden_return/garden_return_service.h"
#include <Unreal/Hooks.hpp>
#include <Unreal/Property/FMulticastDelegateProperty.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <DynamicOutput/DynamicOutput.hpp>
#include <stdexcept>
#define NOMINMAX
#include <Windows.h>

namespace kh3ap::character_swap
{
    using namespace RC::Unreal;
    using namespace detail;

    namespace detail
    {
        CharacterAscensionState ascension;
        FWeakObjectPtr ascension_boss, ascension_world;
        bool ascension_entering{}, ascension_handoff_pending{}, ascension_recheck_pending{};
        Clock::time_point ascension_handoff_deadline{}, ascension_recheck_deadline{};
        Clock::time_point next_ascension_recheck{};
        void (*ascension_ended_callback)(){};
        constexpr auto ascension_recheck_interval = std::chrono::milliseconds(100);
        bool ascension_locked()
        {
            return ascension.active && ascension_world.Get() == kh02_current_world() &&
                   ascension_boss.Get();
        }

        void finish_ascension()
        {
            ascension.finish();
            ascension_handoff_pending = false;
            ascension_recheck_pending = false;
            if (ascension_ended_callback)
            {
                ascension_ended_callback();
            }
            if (ascension.restore_pending)
            {
                session.travel_character_id = ascension.restore_character;
                session.rebind_pending = true;
                session.rebind_deadline = Clock::now() + character_swap_prepare_timeout;
            }
            RC::Output::send<RC::LogLevel::Normal>(
                STR("[KH3APProbeCpp] Character Ascension ended restore={}\n"),
                ascension.restore_character);
        }

        void request_ascension_recheck()
        {
            next_ascension_recheck = Clock::now();
            ascension_recheck_deadline = next_ascension_recheck + character_swap_prepare_timeout;
            ascension_recheck_pending = true;
        }

        CharacterTrapState trap;
        FWeakObjectPtr trap_world;
        FWeakObjectPtr trap_cockpit;
        Clock::time_point trap_prepare_deadline{};
        constexpr int32_t normal_hud_command_mode = 0;
        constexpr int32_t king_mickey_hud_command_mode = 4;

        void clear_trap()
        {
            restore_trap_hud();
            trap.clear();
            trap_world = {};
            request_asset_preload(selected_character());
        }

        void fail_trap_initialization()
        {
            if (const auto receipt = trap.initialization_failed(); receipt >= 0)
            {
                native_traps::applied(receipt);
                RC::Output::send<RC::LogLevel::Warning>(
                    STR("[KH3APProbeCpp] King Mickey Trap initialization failed, consumed index={}\n"),
                    receipt);
            }
        }

        void activate_trap(Clock::time_point now)
        {
            if (const auto receipt = trap.activated(now); receipt >= 0)
            {
                native_traps::applied(receipt);
            }
        }

        UObject* current_cockpit()
        {
            auto* manager = object(object(kh02_current_viewport(), L"GameInstance"), L"m_UIManager");
            return object(object(manager, L"m_ActiveHUD"), L"TresCockpit");
        }

        bool restore_trap_hud()
        {
            auto* cockpit = trap_cockpit.Get();
            if (!cockpit)
            {
                trap_cockpit = {};
                return true;
            }
            // Mickey must retain his restricted reaction route until possession
            // has actually returned to Sora, including cinematic returns.
            if (!sora_variant(player()))
            {
                return false;
            }
            if (cockpit != current_cockpit())
            {
                trap_cockpit = {};
                return true;
            }
            auto& mode = *reinterpret_cast<int32_t*>(reinterpret_cast<std::byte*>(cockpit) + 0x1bc);
            if (mode == king_mickey_hud_command_mode)
            {
                auto* part = object(cockpit, L"m_pHudXehanort");
                if (!part || part->GetClassPrivate()->GetName() != L"TresUIP_HudXehanort" ||
                    !character_native::verify_sites({character_native::Site::mickey_hud_close,
                                                    character_native::Site::mickey_hud_restore_mode}))
                {
                    return false;
                }
                // The MiRx factory switches the shared cockpit to Mickey's mode, but
                // Sora's factory never closes it. Use the shipping close path:
                // retire its special command presentation, restore the status
                // display, and return to normal reaction routing.
                const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
                reinterpret_cast<void (*)(UObject*)>(base + character_native::rva(
                    character_native::Site::mickey_hud_close))(cockpit);
                if (mode != normal_hud_command_mode)
                {
                    return false;
                }
            }
            trap_cockpit = {};
            return true;
        }

        void bind_ascension_finisher_notifies(UObject* sora)
        {
            auto* world = ascension_world.Get();
            if (!is_uobject_valid_fast(sora) || !world || actor_owning_world(sora) != world)
            {
                return;
            }
            auto* controller = object(sora, L"Controller");
            auto* local_player = object(controller, L"Player");
            if (!controller || !local_player || object(local_player, L"PlayerController") != controller ||
                object(controller, L"Pawn") != sora)
            {
                return;
            }

            // BeginPlay in Scala's camera level binds the original pawn. A
            // replacement Sora needs that same listener for the D422/D424
            // animation notifies that drive Return to the Light and Descension.
            Call stream(L"/Script/Engine.Default__GameplayStatics", L"GetStreamingLevel");
            stream.object(L"WorldContextObject", sora);
            stream.name(L"PackageName", L"/Game/Levels/bt/bt_04/umap/bt_04_camera_assension");
            stream.run();
            auto* camera_script = object(object(stream.result(), L"LoadedLevel"), L"LevelScriptActor");
            if (!is_uobject_valid_fast(camera_script) || actor_owning_world(camera_script) != world ||
                camera_script->GetClassPrivate()->GetPathName() !=
                    L"/Game/Levels/bt/bt_04/umap/bt_04_camera_assension.bt_04_camera_assension_C")
            {
                return;
            }
            auto* function = camera_script->GetFunctionByNameInChain(
                L"OnAnimNotifyStartBpEvent_\u30a4\u30d9\u30f3\u30c8_0");
            auto* field = sora->GetPropertyByNameInChain(L"OnAnimNotifyStartBpEvent");
            if (!is_uobject_valid_fast(function) || !field || !field->IsA<FMulticastDelegateProperty>() ||
                field->GetElementSize() != sizeof(FMulticastScriptDelegate))
            {
                return;
            }

            auto& listeners = field->ContainerPtrToValuePtr<FMulticastScriptDelegate>(sora)->InvocationList;
            const FName callback = function->GetNamePrivate();
            if (listeners.ContainsByPredicate([&](const auto& entry)
                { return entry.Object.Get() == camera_script && entry.FunctionName == callback; }))
            {
                return;
            }
            listeners.Add(FScriptDelegate{make_uobject_weak(camera_script), callback});
            RC::Output::send<RC::LogLevel::Normal>(
                STR("[KH3APProbeCpp] Character Ascension finisher notifies bound pawn={} camera={}\n"),
                sora->GetName(), camera_script->GetName());
        }

        void enter_ascension(UObject* boss)
        {
            auto* world = kh02_current_world();
            if (!is_uobject_valid_fast(boss) || !is_uobject_valid_fast(world) ||
                actor_owning_world(boss) != world ||
                world->GetPathName().find(L"/Game/Levels/bt/bt_04/") == std::wstring::npos)
            {
                return;
            }
            if (ascension_world.Get() != world || ascension_boss.Get() != boss)
            {
                ascension.clear();
            }
            ascension_boss = make_uobject_weak(boss);
            ascension_world = make_uobject_weak(world);
            ascension.start(session.travel_character_id);
            ascension_entering = true;
            ascension_handoff_pending = true;
            ascension_recheck_pending = false;
            ascension_handoff_deadline = Clock::now() + character_swap_handoff_timeout;
            session.rebind_pending = false;
            session.return_requested = false;
            if (trap.locked())
            {
                // A scripted Sora requirement takes priority over the
                // temporary Mickey pawn; pending receipts stay queued.
                clear_trap();
            }
            try
            {
                auto* pawn = player();
                if (!sora_variant(pawn) && !session.handoff.pending() && owns_swap_pawn(pawn))
                {
                    begin(pawn, session.sora_id, true);
                }
                if (auto* sora = player(); sora_variant(sora))
                {
                    ascension_handoff_pending = false;
                    if (session.handoff.pending() && session.target_id == session.sora_id)
                    {
                        // Commit resources before the boss's scripted
                        // transformation can change them on Sora.
                        finish_pending_swap(Clock::now());
                    }
                    bind_ascension_finisher_notifies(sora);
                }
                RC::Output::send<RC::LogLevel::Normal>(
                    STR("[KH3APProbeCpp] Character Ascension entered boss={} restore={} sora={}\n"),
                    boss->GetName(), ascension.restore_character, sora_variant(player()));
            }
            catch (const std::exception&)
            {
                RC::Output::send<RC::LogLevel::Warning>(
                    STR("[KH3APProbeCpp] Character Ascension Sora handoff pending\n"));
            }
        }

        void install_ascension_hooks()
        {
            static bool installed{};
            if (installed)
            {
                return;
            }
            installed = true;
            UObjectGlobals::RegisterHook(
                L"/Script/TresGame.TresPlayerControllerBase:BP_SetAbilityShortCutMenu",
                [](UnrealScriptFunctionCallableContext&, void*) {},
                [](UnrealScriptFunctionCallableContext& context, void*)
                {
                    // Only the opening tutorial scripts hard-code this restriction.
                    // Other activities still own their controller's shortcut setting.
                    auto* caller = get_frame_node(context.TheStack);
                    if (!is_uobject_valid_fast(caller))
                    {
                        return;
                    }
                    auto* type = caller->GetOuterPrivate();
                    if (!type || (type->GetName() != L"ew_04_gameflow_C" &&
                                  type->GetName() != L"ew_01_gameflow_C"))
                    {
                        return;
                    }
                    Call enable(context.Context, L"BP_SetAbilityShortCutMenu");
                    enable.boolean(L"InEnable", true);
                    enable.run();
                }, nullptr);
            // These are the shipping boss's gameplay entry/exit events. Return
            // before entry runs, while its player references can still resolve
            // the newly possessed Sora; never wait for the movie to finish.
            UObjectGlobals::RegisterHook(
                L"/Script/TresGame.TresEnemyPawn_e_ex301:BP_AscensionAttackStart",
                [](UnrealScriptFunctionCallableContext& context, void*)
                {
                    enter_ascension(context.Context);
                },
                [](UnrealScriptFunctionCallableContext&, void*)
                {
                    ascension_entering = false;
                }, nullptr);
            for (const auto* path :
                 {L"/Script/TresGame.TresEnemyPawn_e_ex301:BP_AscensionEnd",
                  L"/Script/TresGame.TresEnemyPawn_e_ex301:BP_DescensionStart",
                  L"/Script/TresGame.TresEnemyPawn_e_ex301:BattleEndAscensionMode"})
            {
                UObjectGlobals::RegisterHook(
                    path, [](UnrealScriptFunctionCallableContext&, void*) {},
                    [](UnrealScriptFunctionCallableContext& context, void*)
                    {
                        if (ascension_locked() && context.Context == ascension_boss.Get())
                        {
                            // Descension can begin while the finisher is still
                            // playing. Confirm the boss's flag after it settles.
                            request_ascension_recheck();
                        }
                    }, nullptr);
            }
        }

        void tick_character_trap(Clock::time_point now)
        {
            if (!trap.locked())
            {
                return;
            }
            if (trap.phase == CharacterTrapState::Phase::Preparing && rescue_transition_pending(now))
            {
                // Unskipped playback can outlast the normal preparation budget.
                // Keep the receipt pending and defer pawn checks until landing.
                trap_prepare_deadline = now + character_swap_prepare_timeout;
                return;
            }

            auto* pawn = player();
            if (trap_world.Get() != kh02_current_world())
            {
                // Save loads/retries and non-Blueprint travel can bypass the
                // ordinary map-jump hook. Never carry Mickey into a new world.
                trap.phase = CharacterTrapState::Phase::Returning;
                trap_world = make_uobject_weak(kh02_current_world());
                session.travel_character_id = -1;
                session.rebind_pending = false;
                if (sora_variant(pawn))
                {
                    cancel_handoff();
                    session.owned_hero = {};
                    session.active_character_id = -1;
                    clear_trap();
                }
                else if (id(pawn) == king_mickey_id)
                {
                    session.swap_world = trap_world;
                    session.owned_hero = make_uobject_weak(pawn);
                    session.active_character_id = king_mickey_id;
                    cancel_handoff();
                }
            }
            if (trap.phase == CharacterTrapState::Phase::Preparing)
            {
                if (now > trap_prepare_deadline)
                {
                    clear_trap();
                }
                else if (!session.handoff.pending() && !swap_preparation_pending(king_mickey_id) &&
                         sora_variant(pawn) && ready(pawn) &&
                         runtime_trap_application_state_status(pawn, king_mickey_trap_method).ready)
                {
                    trap.phase = CharacterTrapState::Phase::Starting;
                    if (!RuntimeGardenReturnService::request_character_trap_swap(pawn))
                    {
                        trap.phase = CharacterTrapState::Phase::Preparing;
                    }
                }
            }
            else if (trap.phase == CharacterTrapState::Phase::Starting)
            {
                if (!session.handoff.pending() && id(current_hero()) == king_mickey_id)
                {
                    activate_trap(now);
                }
                else if (now > trap_prepare_deadline && !session.handoff.pending())
                {
                    clear_trap();
                }
                else if (!session.handoff.pending() && !RuntimeGardenReturnService::character_trap_swap_pending())
                {
                    // The queued swap was rejected at dispatch. Keep the receipt pending
                    // and retry within the same preparation deadline.
                    trap.phase = CharacterTrapState::Phase::Preparing;
                }
            }
            // MiRx stays in Idle/Jump even below the surface. There is no Swim
            // state edge to observe. Sample only during the ten-second effect
            // and use the normal return transaction to restore Sora and the HUD.
            if (trap.due(now) ||
                (trap.check_water(now) && !session.handoff.pending() && pawn && pawn == session.owned_hero.Get() &&
                 owns_swap_pawn(pawn) && party_native::invoke_named_bool_getter(pawn, L"BP_IsInnerWater") == true))
            {
                trap.phase = CharacterTrapState::Phase::Returning;
            }
            if (trap.phase == CharacterTrapState::Phase::Returning && !session.handoff.pending())
            {
                if (sora_variant(pawn))
                {
                    clear_trap();
                }
                else if (id(current_hero()) == king_mickey_id)
                {
                    RuntimeGardenReturnService::request_character_trap_swap(pawn);
                }
            }
        }

        void finish_ascension_entry()
        {
            ascension_entering = false;
        }

        bool encounter_player_started()
        {
            // Retry can recreate the player in the same UWorld. Recheck the
            // native phase while the encounter resets.
            if (ascension_locked() && !ascension_entering && !session.handoff.pending())
            {
                request_ascension_recheck();
            }
            if (trap.locked())
            {
                if (sora_variant(player()) && trap.phase != CharacterTrapState::Phase::Preparing &&
                    trap.phase != CharacterTrapState::Phase::Starting)
                {
                    // Retry/Continue can recreate Sora in the same UWorld. A dead
                    // Mickey must not retain the manual-swap lock on that new pawn.
                    session.owned_hero = {};
                    session.active_character_id = -1;
                    session.travel_character_id = -1;
                    cancel_handoff();
                    clear_trap();
                }
                return true;
            }
            return false;
        }

        void reset_encounters()
        {
            ascension.clear();
            ascension_entering = ascension_handoff_pending = ascension_recheck_pending = false;
            trap.clear();
            trap_world = {};
            trap_cockpit = {};
        }

        void tick_ascension(Clock::time_point now)
        {
            if (ascension.active)
            {
                if (ascension_world.Get() != kh02_current_world())
                {
                    ascension.clear();
                    ascension_handoff_pending = false;
                    ascension_entering = false;
                    ascension_recheck_pending = false;
                }
                else if (!ascension_boss.Get())
                {
                    finish_ascension();
                }
                else if (ascension_recheck_pending)
                {
                    if (now >= ascension_recheck_deadline)
                    {
                        ascension_recheck_pending = false;
                    }
                    else if (now >= next_ascension_recheck && !session.handoff.pending() && !ascension_entering)
                    {
                        next_ascension_recheck = now + ascension_recheck_interval;
                        try
                        {
                            Call mode(ascension_boss.Get(), L"IsAscensionMode");
                            mode.run();
                            if (!mode.boolean_result())
                            {
                                finish_ascension();
                            }
                        }
                        catch (...)
                        {
                            // A failed read leaves the encounter lock in place.
                        }
                    }
                }
                else if (ascension_handoff_pending && !session.handoff.pending())
                {
                    try
                    {
                        auto* pawn = player();
                        if (!sora_variant(pawn) && owns_swap_pawn(pawn))
                        {
                            begin(pawn, session.sora_id, true);
                        }
                        if (auto* sora = player(); sora_variant(sora))
                        {
                            ascension_handoff_pending = false;
                            bind_ascension_finisher_notifies(sora);
                        }
                    }
                    catch (...)
                    {
                    }
                    if (ascension_handoff_pending && now >= ascension_handoff_deadline)
                    {
                        ascension_handoff_pending = false;
                        RC::Output::send<RC::LogLevel::Warning>(
                            STR("[KH3APProbeCpp] Character Ascension Sora handoff timed out\n"));
                    }
                }
            }
        }
    } // namespace detail

    void set_ascension_ended_callback(void (*callback)())
    {
        ascension_ended_callback = callback;
    }

    bool start_king_mickey_trap(UObject* pawn, int64_t receipt_index)
    {
        if (manual_swaps_blocked() || session.handoff.pending() || !sora_variant(pawn) || !ready(pawn) || in_final_world() ||
            !runtime_trap_application_state_status(pawn, king_mickey_trap_method).ready)
        {
            return false;
        }
        if (!character_native::verify_sites({character_native::Site::mickey_hud_close,
                                            character_native::Site::mickey_hud_restore_mode}))
        {
            return false;
        }
        auto* cockpit = current_cockpit();
        if (!cockpit || cockpit->GetClassPrivate()->GetName() != L"TresCockpit" ||
            *reinterpret_cast<int32_t*>(reinterpret_cast<std::byte*>(cockpit) + 0x1bc) != normal_hud_command_mode)
        {
            return false;
        }
        trap_cockpit = make_uobject_weak(cockpit);
        request_asset_preload(king_mickey_id);
        trap.prepare(id(pawn), receipt_index);
        trap_world = make_uobject_weak(kh02_current_world());
        trap_prepare_deadline = Clock::now() + character_swap_prepare_timeout;
        return true;
    }

    bool king_mickey_trap_locked()
    {
        return trap.locked();
    }

    bool manual_swaps_blocked()
    {
        return trap.locked() || ascension_locked();
    }
} // namespace kh3ap::character_swap
