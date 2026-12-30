#include "kh3ap/features/player/characters/swap/swap.h"
#include "kh3ap/features/player/characters/swap/internal.h"
#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/input/controller_input.h"
#include "kh3ap/features/party/betrayal_trap.h"
#include "kh3ap/features/player/player_state_ids.h"
#include "kh3ap/features/player/player_animation_support.h"
#include "kh3ap/features/player/character_ids.h"
#include "kh3ap/features/player/characters/swap/timing.h"
#include "kh3ap/features/player/characters/character_profile.h"
#include "kh3ap/features/player/characters/character_bonus_policy.h"
#include "kh3ap/features/player/characters/character_pawn_pool.h"
#include "kh3ap/features/player/characters/swap/assets.h"
#include "kh3ap/features/player/characters/swap/effects.h"
#include "kh3ap/features/player/characters/character_camera.h"
#include "kh3ap/features/player/characters/character_exploration.h"
#include "kh3ap/features/player/characters/character_reactions.h"
#include "kh3ap/features/player/characters/character_travel_policy.h"
#include "kh3ap/features/player/movement/character_traversal.h"
#include "kh3ap/features/player/movement/alternate_wall_run.h"
#include "kh3ap/features/player/combat/character_magic.h"
#include "kh3ap/features/player/combat/character_style.h"
#include "kh3ap/features/player/combat/character_shotlock.h"
#include "kh3ap/features/player/combat/character_weapon_collisions.h"
#include "kh3ap/features/player/combat/kairi_shining_hud.h"
#include "kh3ap/features/player/combat/combat_target_handoff.h"
#include "kh3ap/features/world/space/space_service.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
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

namespace kh3ap::character_swap::detail
{
    using namespace RC::Unreal;
    namespace
    {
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
            auto* based = property(pawn, L"BasedMovement");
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
            auto* levels = property(world, L"StreamingLevels");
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
                if (object(stream, L"LoadedLevel") != level)
                {
                    continue;
                }
                auto* visible = property(stream, L"bShouldBeVisible");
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
            constexpr uint8_t setter[]{0x44, 0x8b, 0x81, 0x10, 0x11, 0,    0,    0x41, 0x8b, 0xc0,
                                       0x83, 0xe0, 1,    0x44, 0x0f, 0xb6, 0xca, 0x44, 0x3b, 0xc8,
                                       0x74, 0x0e, 0x41, 0x83, 0xe0, 0xfe, 0x45, 0x0b, 0xc1, 0x44,
                                       0x89, 0x81, 0x10, 0x11, 0,    0,    0xc3};
            auto* method =
                (*reinterpret_cast<const uint8_t* const* const*>(pawn))[0x2000 / sizeof(void*)];
            if (!method || std::memcmp(method, setter, sizeof(setter)) != 0)
            {
                return {};
            }
            return (reinterpret_cast<const uint8_t*>(pawn)[0x1110] & 1) != 0;
        }

        struct IslandFloorHandoff
        {
            FWeakObjectPtr stream, level, pawn;
            std::array<float, 3> origin{};
            Clock::time_point deadline{};
        };
        std::optional<IslandFloorHandoff> island_floor;

    } // namespace
    bool island_floor_pending()
    {
        return island_floor.has_value();
    }
    void keep_island_floor(Clock::time_point now)
    {
        if (!island_floor)
        {
            return;
        }
        auto* stream = island_floor->stream.Get();
        auto* pawn = island_floor->pawn.Get();
        if (now >= island_floor->deadline || !stream || !pawn ||
            actor_owning_world(pawn) != kh02_current_world() ||
            stream->GetOuterPrivate() != kh02_current_world() ||
            object(stream, L"LoadedLevel") != island_floor->level.Get())
        {
            island_floor.reset();
            return;
        }
        if (pawn != player())
        {
            return;
        }
        auto* visible = static_cast<FBoolProperty*>(property(stream, L"bShouldBeVisible"));
        if (!visible || visible->GetPropertyValueInContainer(stream))
        {
            return;
        }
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
        RC::Output::send<RC::LogLevel::Normal>(
            STR("[KH3APProbeCpp] Kept swap floor visible level={}\n"), stream->GetName());
#endif
    }

    namespace
    {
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

        bool prepare_outgoing(UObject* pawn, int target, bool cinematic)
        {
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
            if (returning && id(pawn) != king_mickey_id)
            {
                CharacterSwapStats::validate(pawn);
            }
            if (!returning)
            {
                session.sora_id = id(pawn);
                if (target != king_mickey_id && !session.stats.capture(pawn))
                {
                    return false;
                }
                character_exploration::prepare_portrait(pawn);
                alternate_wall_run::capture_sora(pawn);
                character_traversal::capture_sora(pawn);
                character_camera::capture_sora(
                    pawn,
                    target == static_cast<int>(player_animation_support::PlayerId::Roxas) ||
                        target == static_cast<int>(player_animation_support::PlayerId::Kairi));
                character_swap_assets::retain_return_class(pawn);
                if (target != king_mickey_id && !character_weapon_collisions::capture_sora(pawn))
                {
                    character_swap_assets::release_return_class();
                    throw std::runtime_error("weapon_collision_template_missing");
                }
            }
            capture_resources(pawn, target);
            return true;
        }

        // Stack-only snapshot for the synchronous native factory and its possession callbacks.
        struct ControllerSnapshot
        {
            bool jump_held;
            FWeakObjectPtr local_player;
            std::array<float, 3> control_rotation;
        };
        ControllerSnapshot capture_controller(UObject* pawn, bool cinematic_handoff)
        {
            auto* outgoing_controller = object(pawn, L"Controller");
            const bool jump_held =
                !cinematic_handoff && runtime_controller_jump_held(outgoing_controller);
            const auto local_player = make_uobject_weak(object(outgoing_controller, L"Player"));
            Call get_control_rotation(outgoing_controller, L"GetControlRotation");
            get_control_rotation.run();
            const auto control_rotation = get_control_rotation.result_vector();

            return {jump_held, local_player, control_rotation};
        }

        void run_factory(UObject* pawn, int target, bool cinematic_handoff, Call& change,
                         const FWeakObjectPtr& floor, const FWeakObjectPtr& local_player)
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
                if (auto* stream = floor.Get();
                    stream && stream->GetOuterPrivate() == kh02_current_world())
                {
                    auto* incoming =
                        object(object(local_player.Get(), L"PlayerController"), L"Pawn");
                    if (is_uobject_valid_fast(incoming))
                    {
                        Call location(incoming, L"K2_GetActorLocation");
                        location.run();
                        island_floor = IslandFloorHandoff{
                            floor, make_uobject_weak(object(stream, L"LoadedLevel")),
                            make_uobject_weak(incoming), location.result_vector(),
                            Clock::now() + std::chrono::seconds(2)};
                        keep_island_floor(Clock::now());
                    }
                }
            }
        }

        void bind_possession(UObject* pawn, int target, bool cinematic_handoff,
                             const ControllerSnapshot& controller,
                             std::optional<bool> ignore_town_volume)
        {
            const auto& [jump_held, local_player, control_rotation] = controller;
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
                    Call restore(object(possessed, L"Controller"),
                                 L"BP_SetDisableRestrictVolumeDetect");
                    restore.boolean(L"InDisable", *ignore_town_volume);
                    restore.run();
                }
            }
            if (owns_swap_pawn(possessed))
            {
                if (!cinematic_handoff)
                {
                    runtime_controller_restore_jump_hold(object(possessed, L"Controller"),
                                                         jump_held);
                }
                if (id(possessed) == session.target_id)
                {
                    finish_party_handoff(possessed);
                }
                if (id(possessed) == target)
                {
                    character_reactions::rebind_encounter_actions(pawn, possessed);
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
                    finish_party_handoff(incoming);
                }
                character_traversal::apply_movement(incoming);
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
                RuntimeEnemyClearService::handoff_protection(session.diagnostic_outgoing, incoming);
#endif
                combat_target_handoff::apply(incoming);
                betrayal_trap::handoff_player(incoming);
            }
        }
    } // namespace

    void capture_resources(UObject* pawn, int target, bool rebind)
    {
        session.hp = character_integer_value(pawn, L"GetHitPoint");
        session.hp_only = character_bonuses::hp_only_swap(id(pawn), target);
        session.hp_break.reset();
        if (session.hp_only)
        {
            return;
        }
        if (!rebind)
        {
            session.hp_break = CharacterSwapHpBreak::capture(pawn);
        }
        character_magic::capture(pawn);
        session.focus = character_integer_value(pawn, L"GetFocusPoint");
    }

    void finish_party_handoff(UObject* pawn)
    {
        if (session.party_handoff)
        {
            session.party_handoff->finish(pawn);
            session.party_handoff.reset();
        }
    }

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

        if (!prepare_outgoing(pawn, target, cinematic))
        {
            return false;
        }
        const auto controller = capture_controller(pawn, cinematic);
        session.target_id = target;
        session.swap_world = make_uobject_weak(actor_owning_world(pawn));
        Call change(library, L"BP_TresGameChangePlayer");
        change.object(L"WorldContextObject", pawn);
        change.integer(L"InKind", target);
        try
        {
            if (!combat_target_handoff::prepare(pawn))
            {
                return false;
            }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            session.diagnostic_outgoing = make_uobject_weak(pawn);
            RuntimeEnemyClearService::prepare_protection_handoff(pawn);
#endif
            auto floor = cinematic ? FWeakObjectPtr{} : make_uobject_weak(visible_island_floor(pawn));
            const auto ignore_town_volume =
                cinematic ? std::nullopt : twilight_volume_detection_disabled(pawn);

            if (cinematic)
            {
                session.handoff.start_cinematic(Clock::now());
            }
            else
            {
                session.handoff.start_gameplay(Clock::now());
            }
            session.outgoing_rail_pawn = make_uobject_weak(pawn);
            betrayal_trap::prepare_player_swap(pawn);
            session.travel_character_id =
                target == king_mickey_id ? -1
                                         : travel_target_after_swap(session.travel_character_id, target,
                                                                    session.sora_id, cinematic);
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            session.swap_started = begin_timer.started;
#endif

            run_factory(pawn, target, cinematic, change, floor, controller.local_player);
            bind_possession(pawn, target, cinematic, controller, ignore_town_volume);
        }
        catch (...)
        {
            cancel_handoff();
            throw;
        }
        return true;
    }
} // namespace kh3ap::character_swap::detail
