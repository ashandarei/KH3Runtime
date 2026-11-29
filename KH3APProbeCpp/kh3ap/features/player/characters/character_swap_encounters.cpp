#include "kh3ap/features/player/characters/character_swap.h"
#include "kh3ap/features/player/characters/character_swap_internal.h"
#include "kh3ap/bridge/rewards/trap_queue.h"
#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/features/grants/grant_safety.h"
#include "kh3ap/features/grants/trap_catalog.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
#include "kh3ap/features/player/player_animation_support.h"
#include "kh3ap/features/player/characters/character_profile.h"
#include "kh3ap/features/world/garden_return/garden_return_service.h"
#include <Unreal/Hooks.hpp>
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
            if (ascension.restore_pending)
            {
                session.travel_character_id = ascension.restore_character;
                session.rebind_pending = true;
                session.deadline = Clock::now() + character_swap_prepare_timeout;
            }
        }
        CharacterTrapState trap;
        FWeakObjectPtr trap_world;
        FWeakObjectPtr trap_cockpit;
        int64_t trap_receipt_index{-1};
        Clock::time_point trap_prepare_deadline{};
        constexpr int32_t normal_hud_command_mode = 0;
        constexpr int32_t king_mickey_hud_command_mode = 4;

        void clear_trap()
        {
            restore_trap_hud();
            trap.clear();
            trap_receipt_index = -1;
            trap_world = {};
            request_asset_preload(selected_character());
        }

        void activate_trap(Clock::time_point now)
        {
            trap.activated(now);
            // Commit the receipt only after Mickey is actually ready. A crash
            // during preload/factory setup leaves the durable queue pending.
            if (trap_receipt_index >= 0)
            {
                native_traps::applied(trap_receipt_index);
                trap_receipt_index = -1;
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
                if (!sora_variant(pawn) && !session.pending && owns_swap_pawn(pawn))
                {
                    begin(pawn, session.sora_id, true);
                }
                if (sora_variant(player()))
                {
                    ascension_handoff_pending = false;
                    if (session.pending && session.target_id == session.sora_id)
                    {
                        // Commit resources before the boss's scripted
                        // transformation can change them on Sora.
                        finish_pending_swap(Clock::now());
                    }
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
                  L"/Script/TresGame.TresEnemyPawn_e_ex301:BattleEndAscensionMode"})
            {
                UObjectGlobals::RegisterHook(
                    path, [](UnrealScriptFunctionCallableContext&, void*) {},
                    [](UnrealScriptFunctionCallableContext& context, void*)
                    {
                        if (!ascension_locked() || context.Context != ascension_boss.Get())
                        {
                            return;
                        }
                        try
                        {
                            Call mode(context.Context, L"IsAscensionMode");
                            mode.run();
                            if (!mode.boolean_result())
                            {
                                finish_ascension();
                                RC::Output::send<RC::LogLevel::Normal>(
                                    STR("[KH3APProbeCpp] Character Ascension ended restore={}\n"),
                                    ascension.restore_character);
                            }
                        }
                        catch (...)
                        {
                            // Unknown state must retain the lock.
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
                    session.pending = false;
                    session.owned_hero = {};
                    session.active_character_id = -1;
                    clear_trap();
                }
                else if (id(pawn) == king_mickey_id)
                {
                    session.swap_world = trap_world;
                    session.owned_hero = make_uobject_weak(pawn);
                    session.active_character_id = king_mickey_id;
                    session.pending = false;
                }
            }
            if (trap.phase == CharacterTrapState::Phase::Preparing)
            {
                if (now > trap_prepare_deadline)
                {
                    clear_trap();
                }
                else if (!session.pending && !swap_preparation_pending(king_mickey_id) &&
                         sora_variant(pawn) && ready(pawn) &&
                         runtime_trap_application_state_status(pawn).ready)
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
                if (!session.pending && id(current_hero()) == king_mickey_id)
                {
                    activate_trap(now);
                }
                else if (now > trap_prepare_deadline && !session.pending)
                {
                    clear_trap();
                }
                else if (!session.pending && !RuntimeGardenReturnService::character_trap_swap_pending())
                {
                    // The queued swap was rejected at dispatch. Keep the receipt pending
                    // and retry within the same preparation deadline.
                    trap.phase = CharacterTrapState::Phase::Preparing;
                }
            }
            if (trap.due(now))
            {
                trap.phase = CharacterTrapState::Phase::Returning;
            }
            if (trap.phase == CharacterTrapState::Phase::Returning && !session.pending)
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
            // Retry can recreate the player in the same UWorld. Recheck once its
            // loading/control transition finishes, with a bounded readiness wait.
            if (ascension_locked() && !ascension_entering && !session.pending)
            {
                ascension_recheck_pending = true;
                ascension_recheck_deadline = Clock::now() + character_swap_prepare_timeout;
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
                    session.pending = false;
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
            trap_receipt_index = -1;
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
                    else if (!session.pending && ready(player()))
                    {
                        ascension_recheck_pending = false;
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
                        }
                    }
                }
                else if (ascension_handoff_pending && !session.pending)
                {
                    try
                    {
                        auto* pawn = player();
                        if (!sora_variant(pawn) && owns_swap_pawn(pawn))
                        {
                            begin(pawn, session.sora_id, true);
                        }
                        if (sora_variant(player()))
                        {
                            ascension_handoff_pending = false;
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

    bool start_king_mickey_trap(UObject* pawn, int64_t receipt_index)
    {
        if (manual_swaps_blocked() || session.pending || !sora_variant(pawn) || !ready(pawn) || in_final_world() ||
            !runtime_trap_application_state_status(pawn).ready)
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
        trap.prepare(id(pawn));
        trap_receipt_index = receipt_index;
        trap_world = make_uobject_weak(kh02_current_world());
        trap_prepare_deadline = Clock::now() + character_swap_prepare_timeout;
        return true;
    }

    bool manual_swaps_blocked()
    {
        return trap.locked() || ascension_locked();
    }
} // namespace kh3ap::character_swap
