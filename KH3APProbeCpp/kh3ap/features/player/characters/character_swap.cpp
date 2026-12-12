#include "kh3ap/features/player/characters/character_swap.h"
#include "kh3ap/features/player/characters/character_swap_internal.h"
#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/reflection/reflected_property_cache.h"
#include "kh3ap/core/input/runtime_player_control.h"
#include "kh3ap/core/input/runtime_controller_input.h"
#include "kh3ap/hooks/blocking_ui/blocking_ui_state.h"
#include "kh3ap/bridge/session/deathlink.h"
#include "kh3ap/features/party/betrayal_trap.h"
#include "kh3ap/features/grants/grant_safety.h"
#include "kh3ap/features/grants/trap_catalog.h"
#include "kh3ap/features/player/player_state_ids.h"
#include "kh3ap/features/player/context/current_player.h"
#include "kh3ap/features/player/player_animation_support.h"
#include "kh3ap/features/player/character_ids.h"
#include "kh3ap/features/player/characters/character_swap_timing.h"
#include "kh3ap/features/player/characters/character_profile.h"
#include "kh3ap/features/player/characters/character_unlocks.h"
#include "kh3ap/features/player/characters/character_pawn_pool.h"
#include "kh3ap/features/player/characters/character_swap_assets.h"
#include "kh3ap/features/player/characters/character_swap_effects.h"
#include "kh3ap/features/player/characters/character_camera.h"
#include "kh3ap/features/player/characters/character_idle.h"
#include "kh3ap/features/player/characters/character_exploration.h"
#include "kh3ap/features/player/characters/character_crowd.h"
#include "kh3ap/features/player/characters/character_reactions.h"
#include "kh3ap/features/player/characters/character_travel_policy.h"
#include "kh3ap/features/player/movement/character_traversal.h"
#include "kh3ap/features/player/movement/character_rails.h"
#include "kh3ap/features/player/movement/character_floating.h"
#include "kh3ap/features/player/movement/alternate_wall_run.h"
#include "kh3ap/features/player/combat/character_attack_completion.h"
#include "kh3ap/features/player/combat/character_magic.h"
#include "kh3ap/features/player/combat/character_style.h"
#include "kh3ap/features/player/combat/character_shotlock.h"
#include "kh3ap/features/player/combat/character_underwater_combat.h"
#include "kh3ap/features/player/combat/character_ground_slam.h"
#include "kh3ap/features/player/combat/kairi_shining_hud.h"
#include "kh3ap/features/player/combat/combat_target_handoff.h"
#include "kh3ap/features/world/space/space_service.h"
#include "kh3ap/features/world/garden_return/garden_return_service.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
#include "kh3ap/features/kh02/story/kh02_story.h"
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
#include "kh3ap/diagnostics/character_swap_trace.h"
#include "kh3ap/features/enemies/enemy_clear_service.h"
#endif
#include <Unreal/AActor.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UScriptStruct.hpp>
#include <Unreal/Property/FArrayProperty.hpp>
#include <Unreal/Property/FBoolProperty.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <DynamicOutput/DynamicOutput.hpp>
#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <utility>
#define NOMINMAX
#include <Windows.h>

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

        // In the Caribbean the outgoing pawn's overlap exit can hide the island
        // while its replacement is still standing on it. Keep the supporting
        // level visible until the incoming pawn has registered its overlaps.
        UObject* visible_island_floor(UObject* pawn)
        {
            auto* world = actor_owning_world(pawn);
            if (!world || world->GetName() != L"ca_02")
            {
                return nullptr;
            }
            auto* based = possession_properties.resolve(pawn, L"BasedMovement");
            if (!based || !based->IsA<FStructProperty>())
            {
                return nullptr;
            }
            auto* schema = static_cast<FStructProperty*>(based)->GetStruct();
            auto* field = schema ? schema->GetPropertyByNameInChain(L"MovementBase") : nullptr;
            if (!field || field->GetClass().GetName() != L"ObjectProperty")
            {
                return nullptr;
            }
            auto* component = *field->ContainerPtrToValuePtr<UObject*>(
                based->ContainerPtrToValuePtr<uint8_t>(pawn));
            auto* actor = is_uobject_valid_fast(component) ? component->GetOuterPrivate() : nullptr;
            auto* level = is_uobject_valid_fast(actor) ? actor->GetOuterPrivate() : nullptr;
            if (!level || level == object(world, L"PersistentLevel"))
            {
                return nullptr;
            }
            auto* levels = possession_properties.resolve(world, L"StreamingLevels");
            if (!levels || !levels->IsA<FArrayProperty>())
            {
                return nullptr;
            }
            auto* entry = static_cast<FArrayProperty*>(levels)->GetInner();
            if (!entry || entry->GetClass().GetName() != L"ObjectProperty" ||
                entry->GetElementSize() != sizeof(UObject*))
            {
                return nullptr;
            }
            for (auto* stream : *levels->ContainerPtrToValuePtr<TArray<UObject*>>(world))
            {
                if (object(stream, L"LoadedLevel") != level) { continue; }
                auto* visible = possession_properties.resolve(stream, L"bShouldBeVisible");
                if (visible && visible->IsA<FBoolProperty>() &&
                    static_cast<FBoolProperty*>(visible)->GetPropertyValueInContainer(stream))
                {
                    return stream;
                }
            }
            return nullptr;
        }

        std::optional<bool> twilight_volume_detection_disabled(UObject* pawn)
        {
            auto* world = actor_owning_world(pawn);
            if (!world || world->GetPathName() != L"/Game/Levels/tt/tt_01/tt_01.tt_01")
            {
                return {};
            }
            // The opening fight temporarily ignores Tram Common's town volume.
            // Validate the native pawn setter before reading its packed bit.
            constexpr uint8_t setter[]{0x44,0x8b,0x81,0x10,0x11,0,0,0x41,0x8b,0xc0,
                0x83,0xe0,1,0x44,0x0f,0xb6,0xca,0x44,0x3b,0xc8,0x74,0x0e,0x41,
                0x83,0xe0,0xfe,0x45,0x0b,0xc1,0x44,0x89,0x81,0x10,0x11,0,0,0xc3};
            auto* method = (*reinterpret_cast<const uint8_t* const* const*>(pawn))[0x2000 / sizeof(void*)];
            if (!method || std::memcmp(method, setter, sizeof(setter)) != 0) { return {}; }
            return (reinterpret_cast<const uint8_t*>(pawn)[0x1110] & 1) != 0;
        }

        struct IslandFloorHandoff
        {
            FWeakObjectPtr stream, level, pawn;
            std::array<float, 3> origin{};
            Clock::time_point deadline{};
        };
        std::optional<IslandFloorHandoff> island_floor;
        UObject* player();

        void keep_island_floor(Clock::time_point now)
        {
            if (!island_floor) { return; }
            auto* stream = island_floor->stream.Get();
            auto* pawn = island_floor->pawn.Get();
            if (now >= island_floor->deadline || !stream || !pawn || actor_owning_world(pawn) != kh02_current_world() ||
                stream->GetOuterPrivate() != kh02_current_world() ||
                object(stream, L"LoadedLevel") != island_floor->level.Get())
            {
                island_floor.reset();
                return;
            }
            if (pawn != player()) { return; }
            auto* visible = static_cast<FBoolProperty*>(possession_properties.resolve(stream, L"bShouldBeVisible"));
            if (!visible || visible->GetPropertyValueInContainer(stream)) { return; }
            Call location(pawn, L"K2_GetActorLocation");
            location.run();
            const auto position = location.result_vector();
            const auto& origin = island_floor->origin;
            if (std::abs(position[0] - origin[0]) > 250 || std::abs(position[1] - origin[1]) > 250)
            {
                island_floor.reset();
                return;
            }
            visible->SetPropertyValueInContainer(stream, true);
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            RC::Output::send<RC::LogLevel::Normal>(STR("[KH3APProbeCpp] Kept swap floor visible level={}\n"), stream->GetName());
#endif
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

        class RikuItemLoadout
        {
        public:
            explicit RikuItemLoadout(int target)
            {
                if (target != static_cast<int>(player_animation_support::PlayerId::Riku))
                {
                    return;
                }
                // EGS InitBaseParam calls the item initializer at 0x1115420
                // for Riku on every new pawn (call site 0x73603c). It erases
                // equipped/consumed slots without returning items to stock.
                // Keep this record's existing loadout across our synchronous
                // factory call, while allowing an uninitialized record to start.
                const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
                if (!character_native::verify_sites(
                        {character_native::Site::character_form_record_lookup}))
                {
                    throw std::runtime_error("character_item_record_lookup_signature");
                }
                lookup_ = reinterpret_cast<Lookup>(base + record_lookup_rva);
                auto* world = kh02_current_world();
                auto* instance = object(world, L"OwningGameInstance");
                if (!is_uobject_valid_fast(instance) ||
                    instance->GetClassPrivate()->GetName() != L"TresGameInstance")
                {
                    throw std::runtime_error("character_item_save_owner_missing");
                }
                auto* record = find_record(instance);
                if (!matches(record))
                {
                    return;
                }
                const auto count = static_cast<uint8_t>(record[item_count_offset]);
                bool initialized = false;
                for (size_t slot = 0; slot < item_slots; ++slot)
                {
                    initialized |=
                        (static_cast<uint8_t>(
                             record[items_offset + slot * item_slot_bytes + item_flags_offset]) &
                         item_slot_available) != 0;
                }
                if (!count || count > item_slots || !initialized)
                {
                    return;
                }
                world_ = make_uobject_weak(world);
                instance_ = make_uobject_weak(instance);
                record_ = record;
                count_ = count;
                std::memcpy(items_.data(), record + items_offset, items_.size());
            }

            ~RikuItemLoadout()
            {
                auto* instance = instance_.Get();
                if (!record_ || !instance || !world_.Get() ||
                    world_.Get() != kh02_current_world() || find_record(instance) != record_ ||
                    !matches(record_))
                {
                    return;
                }
                record_[item_count_offset] = static_cast<std::byte>(count_);
                std::memcpy(record_ + items_offset, items_.data(), items_.size());
            }

            RikuItemLoadout(const RikuItemLoadout&) = delete;
            RikuItemLoadout& operator=(const RikuItemLoadout&) = delete;

        private:
            using Lookup = std::byte* (*)(void*, uint8_t, uint8_t);
            inline static const uintptr_t record_lookup_rva =
                character_native::rva(character_native::Site::character_form_record_lookup);
            static constexpr size_t active_save_data_offset = 0x870;
            static constexpr size_t item_count_offset = 5;
            static constexpr size_t items_offset = 0x118;
            static constexpr size_t item_slots = 8;
            static constexpr size_t item_slot_bytes = 8;
            static constexpr size_t item_flags_offset = 4;
            static constexpr uint8_t item_slot_available = 1;
            static constexpr uint8_t riku_character = character_id_value(CharacterId::Riku);
            static constexpr uint8_t riku_player = player_id_value(PlayerId::Riku);
            Lookup lookup_{};
            FWeakObjectPtr world_, instance_;
            // Borrowed only within one synchronous factory call, never a frame.
            std::byte* record_{};
            std::array<std::byte, item_slots * item_slot_bytes> items_{};
            uint8_t count_{};

            std::byte* find_record(UObject* instance) const
            {
                return lookup_(reinterpret_cast<std::byte*>(instance) + active_save_data_offset,
                               riku_character, riku_player);
            }

            static bool matches(const std::byte* record)
            {
                return record && static_cast<uint8_t>(record[0]) == riku_character &&
                       static_cast<uint8_t>(record[1]) == riku_player;
            }
        };

        bool begin(UObject* pawn, int target, bool cinematic)
        {
            if (in_final_world() && (pawn != session.owned_hero.Get() || target != session.sora_id))
            {
                return false;
            }
            if (ascension_locked() && !ascension.allows_target(target, session.sora_id))
            {
                return false;
            }
            const CharacterSwapOperationTimer begin_timer{L"begin", target, true};
            const bool cinematic_handoff = cinematic;
            const bool cinematic_owner = cinematic && is_uobject_valid_fast(pawn) &&
                                         pawn == player() && !kh02_current_story_world() &&
                                         !RuntimeSpaceService::is_space_active() &&
                                         !has_doom(pawn) &&
                                         character_integer_value(pawn, L"GetStateID") !=
                                             player_state_ids::open_treasure_box &&
                                         character_integer_value(pawn, L"GetHitPoint") > 0;
            if (character_style::blocks_swap(pawn) ||
                (!cinematic_owner && (!ready(pawn) || character_shotlock::blocks_swap(pawn))) ||
                !prepare_shared_support(target))
            {
                return false;
            }
            const bool returning = pawn == session.owned_hero.Get();
            if (!returning && !sora_variant(pawn))
            {
                return false;
            }
            CharacterSwapStats::validate(pawn);
            if (!returning)
            {
                session.sora_id = id(pawn);
                if (!session.stats.capture(pawn))
                {
                    return false;
                }
                alternate_wall_run::capture_sora(pawn);
                character_traversal::capture_sora(pawn);
                character_camera::capture_sora(
                    pawn, target == static_cast<int>(player_animation_support::PlayerId::Roxas) ||
                              target == static_cast<int>(player_animation_support::PlayerId::Kairi));
                character_swap_assets::retain_return_class(pawn);
                character_underwater_combat::capture_sora(pawn);
            }
            session.hp = character_integer_value(pawn, L"GetHitPoint");
            session.hp_break = CharacterSwapHpBreak::capture(pawn);
            character_magic::capture(pawn);
            session.focus = character_integer_value(pawn, L"GetFocusPoint");
            auto* outgoing_controller = object(pawn, L"Controller");
            const bool jump_held = !cinematic_handoff && runtime_controller_jump_held(outgoing_controller);
            const auto local_player = make_uobject_weak(object(outgoing_controller, L"Player"));
            Call get_control_rotation(outgoing_controller, L"GetControlRotation");
            get_control_rotation.run();
            const auto control_rotation = get_control_rotation.result_vector();
            session.target_id = target;
            session.swap_world = make_uobject_weak(actor_owning_world(pawn));
            if (cinematic_handoff)
            {
                session.deadline = Clock::now() + character_swap_handoff_timeout;
            }
            Call change(library, L"BP_TresGameChangePlayer");
            change.object(L"WorldContextObject", pawn);
            change.integer(L"InKind", target);
            if (!combat_target_handoff::prepare(pawn))
            {
                return false;
            }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            session.diagnostic_outgoing = make_uobject_weak(pawn);
            RuntimeEnemyClearService::prepare_protection_handoff(pawn);
#endif
            auto floor = cinematic_handoff ? FWeakObjectPtr{} : make_uobject_weak(visible_island_floor(pawn));
            const auto ignore_town_volume = cinematic_handoff ? std::nullopt : twilight_volume_detection_disabled(pawn);
            session.pending = true;
            session.outgoing_rail_pawn = make_uobject_weak(pawn);
            session.cinematic_return_pending = cinematic_handoff;
            betrayal_trap::prepare_player_swap(pawn);
            session.travel_character_id =
                target == king_mickey_id
                    ? -1
                    : travel_target_after_swap(session.travel_character_id, target, session.sora_id,
                                               cinematic);
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            session.swap_started = begin_timer.started;
#endif
            {
                const CharacterSwapOperationTimer factory_timer{L"native_factory", target, true};
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
                character_swap_trace::begin(target);
#endif
                session.party_handoff = std::make_unique<character_party::Handoff>(pawn);
                if (!cinematic_handoff)
                {
                    character_swap_effects::departing(pawn);
                }
                character_swap_assets::notify_player_swap_started(pawn);
                kairi_shining_hud::before_swap(pawn, target);
                // Close item/target submenus while the outgoing HUD still has
                // their state. The factory resets that state without closing
                // the visible menus, including when a parked pawn is reused.
                Call reset_commands(library, L"TresUI_ResetHudCommandState");
                reset_commands.run();
                const RikuItemLoadout riku_items(target);
                if (cinematic_handoff)
                {
                    character_pawn_pool::clear();
                    session.party_handoff->run_factory(change);
                }
                else
                {
                    character_style::capture(pawn, target);
                    character_pawn_pool::Transaction pooled(pawn, target);
                    session.party_handoff->run_factory(change);
                    pooled.finish();
                    if (auto* stream = floor.Get(); stream && stream->GetOuterPrivate() == kh02_current_world())
                    {
                        auto* incoming = object(object(local_player.Get(), L"PlayerController"), L"Pawn");
                        if (is_uobject_valid_fast(incoming))
                        {
                            Call location(incoming, L"K2_GetActorLocation");
                            location.run();
                            island_floor = IslandFloorHandoff{floor, make_uobject_weak(object(stream, L"LoadedLevel")),
                                make_uobject_weak(incoming), location.result_vector(), Clock::now() + std::chrono::seconds(2)};
                            keep_island_floor(Clock::now());
                        }
                    }
                }
            }
            auto* incoming = player();
            auto* possessed = object(object(local_player.Get(), L"PlayerController"), L"Pawn");
            if (!cinematic_handoff)
            {
                // The factory possesses the pawn synchronously. Camp or a
                // delayed UI update can postpone setup while possession stays valid.
                session.handoff_pawn = id(possessed) == target && owns_swap_pawn(possessed)
                                           ? make_uobject_weak(possessed)
                                           : FWeakObjectPtr{};
            }
            if (ignore_town_volume && is_uobject_valid_fast(possessed) && id(possessed) == target &&
                actor_owning_world(possessed) == actor_owning_world(pawn))
            {
                const auto incoming_mode = twilight_volume_detection_disabled(possessed);
                if (incoming_mode && *incoming_mode != *ignore_town_volume)
                {
                    Call restore(object(possessed, L"Controller"), L"BP_SetDisableRestrictVolumeDetect");
                    restore.boolean(L"InDisable", *ignore_town_volume);
                    restore.run();
                }
            }
            if (owns_swap_pawn(possessed))
            {
                if (!cinematic_handoff)
                {
                    runtime_controller_restore_jump_hold(object(possessed, L"Controller"), jump_held);
                }
                if (id(possessed) == session.target_id)
                {
                    session.party_handoff->finish(possessed);
                    session.party_handoff.reset();
                }
                if (id(possessed) == target)
                {
                    character_reactions::rebind_scripted_coaster(pawn, possessed);
                }
                character_shotlock::prepare_incoming_input(possessed);
            }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            character_shotlock::diagnostic_after_factory(possessed);
#endif
            if (id(incoming) == session.target_id)
            {
                if (!cinematic_handoff && owns_swap_pawn(incoming))
                {
                    Call restore_rotation(object(incoming, L"Controller"), L"SetControlRotation");
                    restore_rotation.vector(L"NewRotation", control_rotation[0],
                                            control_rotation[1], control_rotation[2]);
                    restore_rotation.run();
                }
                if (session.party_handoff && owns_swap_pawn(incoming))
                {
                    session.party_handoff->finish(incoming);
                    session.party_handoff.reset();
                }
                character_traversal::apply_movement(incoming);
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
                RuntimeEnemyClearService::handoff_protection(session.diagnostic_outgoing, incoming);
#endif
                combat_target_handoff::apply(incoming);
                betrayal_trap::handoff_player(incoming);
            }
            return true;
        }

        UObject* finish_pending_swap(Clock::time_point now)
        {
            const CharacterSwapOperationTimer finish_timer{L"finish", session.target_id};
            try
            {
                if (session.rebind_pending && !rebind_after_travel(now))
                {
                    return nullptr;
                }
                if (session.return_requested && !session.pending)
                {
                    auto* pawn = current_hero();
                    if (!pawn)
                    {
                        session.return_requested = false;
                        return nullptr;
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
                    return nullptr;
                }
                auto* world = kh02_current_world();
                auto* handoff_pawn = session.handoff_pawn.Get();
                const bool handoff_valid = session.cinematic_return_pending
                                               ? now <= session.deadline
                                               : owns_swap_pawn(handoff_pawn);
                if (session.swap_world.Get() != world || !handoff_valid)
                {
                    auto* incoming = player();
                    session.party_handoff.reset();
                    combat_target_handoff::cancel();
                    session.pending = false;
                    session.handoff_pawn = {};
                    session.hp_break.reset();
                    if (session.cinematic_return_pending)
                    {
                        session.cinematic_return_pending = false;
                        session.cinematic_actor = {};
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
                    return nullptr;
                }
                auto* pawn = player();
                if (!session.cinematic_return_pending && pawn != handoff_pawn)
                {
                    return nullptr;
                }
                if (id(pawn) == session.target_id)
                {
                    if (session.party_handoff && owns_swap_pawn(pawn))
                    {
                        session.party_handoff->finish(pawn);
                        session.party_handoff.reset();
                    }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
                    RuntimeEnemyClearService::handoff_protection(session.diagnostic_outgoing, pawn);
#endif
                    combat_target_handoff::apply(pawn);
                    betrayal_trap::handoff_player(pawn);
                }
                if (id(pawn) != session.target_id ||
                    (session.cinematic_return_pending ? !owns_swap_pawn(pawn) : !ready(pawn)))
                {
                    return nullptr;
                }
                if (!session.cinematic_return_pending)
                {
                    settle_boarding_retry(pawn, world);
                }
                const auto prepare = [&](std::wstring_view stage, auto action)
                {
                    const CharacterSwapOperationTimer timer{stage, session.target_id};
                    return action(pawn);
                };
                if (!session.cinematic_return_pending && !prepare(L"kairi_idle", character_idle::prepare_kairi))
                {
                    return nullptr;
                }
                if (!session.cinematic_return_pending &&
                    !prepare(L"wall_run", alternate_wall_run::prepare))
                {
                    return nullptr;
                }
                const bool alternate = session.target_id != session.sora_id &&
                                       session.target_id != king_mickey_id;
                // Galaxy Toys queues its scripted Gigas boarding while the intro
                // still owns control. The native queue needs the alternate's
                // shared Gigas state and animations before that request arrives.
                const bool needs_traversal = !session.cinematic_return_pending ||
                    (is_uobject_valid_fast(world) &&
                     world->GetPathName() == L"/Game/Levels/ts/ts_02/ts_02.ts_02");
                if (alternate && needs_traversal &&
                    (!prepare(L"exploration", character_exploration::prepare_pawn) ||
                     !prepare(L"traversal", character_traversal::prepare)))
                {
                    return nullptr;
                }
                if (!session.cinematic_return_pending && alternate &&
                    (!prepare(L"roxas_idle", character_idle::prepare_roxas) ||
                     !prepare(L"underwater_combat", character_underwater_combat::prepare) ||
                     !prepare(L"camera", character_camera::prepare) ||
                     !prepare(L"shotlock", character_shotlock::prepare) ||
                     !prepare(L"magic", character_magic::refresh_spells) ||
                     !prepare(L"attack_completion", character_attack_completion::prepare) ||
                     !prepare(L"ground_slam", character_ground_slam::prepare)))
                {
                    return nullptr;
                }
                if (session.cinematic_return_pending)
                {
                    if (character_integer_value(pawn, L"GetMaxHitPoint") < 1 ||
                        character_integer_value(pawn, L"GetMaxMagicPoint") < 0)
                    {
                        return nullptr;
                    }
                    trace_cinematic(L"cinematic_ownership_ready", session.cinematic_actor.Get());
                }
                if (session.target_id == session.sora_id)
                {
                    if (!restore_trap_hud())
                    {
                        return nullptr;
                    }
                    Kh02Story::refresh_sora_experience(pawn);
                }
                if (session.target_id != session.sora_id)
                {
                    session.owned_hero = make_uobject_weak(pawn);
                    session.active_character_id = session.target_id;
                    if (session.target_id == king_mickey_id)
                    {
                        session.stats.apply_base(pawn);
                        session.stats.synchronize_totals(pawn);
                    }
                    else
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
                character_reactions::rebind_scripted_coaster(session.outgoing_rail_pawn.Get(), pawn);
                session.outgoing_rail_pawn = {};
                if (auto hp_break = std::exchange(session.hp_break, std::nullopt))
                {
                    hp_break->restore(pawn);
                }
                Call health(pawn, L"SetHitPoint");
                health.integer(L"InHP", std::clamp(session.hp, 1,
                                                   character_integer_value(pawn, L"GetMaxHitPoint")));
                health.run();
                character_magic::restore(pawn);
                Call focus_gauge(pawn, L"SetFocusPoint");
                focus_gauge.integer(
                    L"InFP",
                    std::clamp(session.focus, 0, character_integer_value(pawn, L"GetMaxFocusPoint")));
                focus_gauge.run();
                if (!session.cinematic_return_pending)
                {
                    const int state = character_integer_value(pawn, L"GetStateID");
                    if (state != player_state_ids::special_ship && state != player_state_ids::gigas)
                    {
                        Call show_commands(library, L"TresUI_ShowHudCommand");
                        show_commands.run();
                    }
                }
                combat_target_handoff::finish(pawn);
                if (!session.cinematic_return_pending)
                {
                    character_camera::restore_active_view(pawn);
                }
                const bool restore_after_cinematic =
                    session.cinematic_return_pending && session.travel_character_id >= 0 &&
                    !ascension_locked();
                session.pending = false;
                session.handoff_pawn = {};
                session.cinematic_return_pending = false;
                runtime_observe_current_player(pawn);
                session.cinematic_actor = {};
                if (trap.locked() && session.target_id == king_mickey_id)
                {
                    activate_trap(now);
                }
                if (restore_after_cinematic)
                {
                    session.rebind_pending = true;
                    session.deadline = now + character_swap_prepare_timeout;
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
                const auto actual = CharacterSwapStats::totals(pawn);
                RC::Output::send<RC::LogLevel::Normal>(
                    STR("[KH3APProbeCpp] Experimental character ready id={} level={} "
                        "HP={} MP={} strength={} magic={} defense={}\n"),
                    session.target_id, session.stats.level(), actual[0], actual[1], actual[2],
                    actual[3], actual[4]);
                return pawn;
            }
            catch (const std::exception& failure)
            {
                session.party_handoff.reset();
                combat_target_handoff::cancel();
                // The native factory may already have possessed the incoming pawn.
                // Keep that verified ownership so a preparation failure can return
                // to Sora instead of stranding an unregistered alternate.
                auto* incoming = player();
                if (session.pending && session.target_id != session.sora_id && owns_swap_pawn(incoming))
                {
                    session.owned_hero = make_uobject_weak(incoming);
                    session.active_character_id = session.target_id;
                }
                session.pending = false;
                session.handoff_pawn = {};
                session.cinematic_return_pending = false;
                session.cinematic_actor = {};
                session.return_requested = session.owned_hero.Get() != nullptr;
                if (trap.locked())
                {
                    trap.phase = CharacterTrapState::Phase::Returning;
                }
                RC::Output::send<RC::LogLevel::Warning>(
                    STR("[KH3APProbeCpp] Experimental character failed: {}\n"),
                    std::wstring(failure.what(), failure.what() + std::strlen(failure.what())));
                return nullptr;
            }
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
        return session.has_pending_work() || island_floor.has_value() || ascension.active ||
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
        if (!session.has_pending_work() ||
            (!session.cinematic_return_pending && (session.pending || session.return_requested) &&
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
               session.active_character_id >= 0 || session.pending;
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
                (session.pending && id(pawn) == session.target_id));
    }

    bool swap_available(UObject* pawn)
    {
        return !ascension_locked() && enabled() && character_floating::allows_swap(pawn) &&
               (!in_final_world() || pawn == current_hero()) &&
               ready(pawn) &&
               (sora_variant(pawn) || pawn == current_hero() ||
                (session.pending && id(pawn) == session.target_id &&
                 actor_owning_world(pawn) == session.swap_world.Get())) &&
               !character_shotlock::blocks_swap(pawn) && !character_style::blocks_swap(pawn);
    }

    bool handoff_pending()
    {
        return session.pending;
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
        if (ascension_locked() || session.pending ||
            (!trap_target && pawn != current_hero() && !character_unlocks::available(target)) ||
            target != swap_target(pawn) ||
            (starting_trap && !runtime_trap_application_state_status(pawn, king_mickey_trap_method).ready))
        {
            return false;
        }
        return begin(pawn, target);
    }

    bool preparation_pending(int target)
    {
        return target != session.sora_id && swap_preparation_pending(target);
    }

    void refresh_alternate_stats()
    {
        auto* pawn = current_hero();
        if (!pawn || session.pending || id(pawn) == king_mickey_id)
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
        if (!pawn || session.pending)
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
            return !session.pending && ready(pawn) ? pawn : nullptr;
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
        return !session.pending && ready(current_hero(), true);
    }

    UObject* map_overlay_handoff_world()
    {
        if (!session.pending || session.cinematic_return_pending)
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
                                         !dead && !session.pending && ready(pawn) &&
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
