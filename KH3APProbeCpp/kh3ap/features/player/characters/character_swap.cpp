#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/features/party/betrayal_trap.h"
#include <chrono>
#include "kh3ap/features/player/character_ids.h"
#include <utility>
#include "kh3ap/features/world/portals/portal_policy.h"
#include "kh3ap/features/player/characters/character_profile.h"
#include "kh3ap/features/player/characters/character_swap.h"
#include "kh3ap/hooks/blocking_ui/blocking_ui_state.h"
#include "kh3ap/features/player/characters/character_trap_state.h"
#include "kh3ap/bridge/rewards/trap_queue.h"
#include "kh3ap/bridge/session/deathlink.h"
#include "kh3ap/features/player/player_state_ids.h"
#include "kh3ap/features/grants/grant_safety.h"
#include "kh3ap/features/grants/trap_catalog.h"
#include "kh3ap/features/player/characters/character_swap_stats.h"
#include "kh3ap/features/player/combat/character_attack_completion.h"
#include "kh3ap/features/player/combat/character_union_cross.h"
#include "kh3ap/features/player/characters/character_cinematic_binding.h"
#include "kh3ap/features/player/characters/character_travel_policy.h"
#include "kh3ap/features/player/context/current_player.h"
#include "kh3ap/features/player/characters/character_ascension_state.h"
#include "kh3ap/features/player/characters/character_unlocks.h"
#include "kh3ap/features/player/characters/character_pawn_pool.h"
#include "kh3ap/features/player/characters/character_swap_assets.h"
#include "kh3ap/features/player/characters/character_swap_effects.h"
#include "kh3ap/features/player/movement/character_traversal.h"
#include "kh3ap/features/player/characters/character_camera.h"
#include "kh3ap/features/player/movement/character_rails.h"
#include "kh3ap/features/player/combat/character_magic.h"
#include "kh3ap/features/player/combat/character_style.h"
#include "kh3ap/features/player/combat/character_shotlock.h"
#include "kh3ap/features/player/combat/character_underwater_combat.h"
#include "kh3ap/features/player/characters/character_party.h"
#include "kh3ap/features/player/characters/character_swap_timing.h"
#include "kh3ap/features/player/player_animation_support.h"
#include "kh3ap/features/player/characters/character_idle.h"
#include "kh3ap/features/player/combat/character_ground_slam.h"
#include "kh3ap/features/player/combat/kairi_shining_hud.h"
#include "kh3ap/features/player/characters/character_exploration.h"
#include "kh3ap/features/player/characters/character_crowd.h"
#include "kh3ap/features/player/characters/character_reactions.h"
#include "kh3ap/features/player/movement/character_rails.h"
#include "kh3ap/features/player/movement/character_floating.h"
#include "kh3ap/features/player/movement/alternate_wall_run.h"
#include "kh3ap/features/player/combat/combat_target_handoff.h"
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
#include "kh3ap/diagnostics/character_swap_trace.h"
#include "kh3ap/features/enemies/enemy_clear_service.h"
#include "kh3ap/bridge/transport/bridge_paths.h"
#include "kh3ap/bridge/transport/bridge_io_helpers.h"
#include "kh3ap/bridge/utilities.h"
#endif
#include "kh3ap/features/world/garden_return/garden_return_service.h"
#include "kh3ap/features/kh02/ui/kh02_inventory_menu.h"
#include "kh3ap/core/input/options_input_ownership.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/core/input/runtime_player_control.h"
#include "kh3ap/core/input/runtime_controller_input.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/reflection/reflected_property_cache.h"
#include "kh3ap/core/reflection/reflected_function_call.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
#include "kh3ap/features/kh02/story/kh02_story.h"
#include "kh3ap/features/ui/options_menu.h"
#include "kh3ap/features/world/space/space_service.h"
#include <Unreal/UObject.hpp>
#include <Unreal/AActor.hpp>
#include <Unreal/GameplayStatics.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UScriptStruct.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/FString.hpp>
#include <Unreal/Property/FArrayProperty.hpp>
#include <Unreal/Property/FBoolProperty.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <Unreal/TArray.hpp>
#include <Unreal/Hooks.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <DynamicOutput/DynamicOutput.hpp>
#define NOMINMAX
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <format>
#include <memory>

namespace kh3ap::character_swap
{
    using namespace RC::Unreal;
    static UObject* finish_pending_swap(std::chrono::steady_clock::time_point now);

    namespace
    {
        constexpr auto possession_property_cache_capacity = 64;
        constexpr auto max_character_swap_parameter_bytes = 256;

        constexpr auto character_swap_prepare_timeout = std::chrono::seconds(30);
        constexpr auto character_swap_handoff_timeout = std::chrono::seconds(10);
        constexpr int pooh_sora_factory_kind = player_id_value(PlayerId::SoraHundredAcreWood);
        constexpr int yozora_sora_factory_kind = player_id_value(PlayerId::SoraYozora);
        constexpr int maximum_cinematic_groups = 512;

        using Clock = std::chrono::steady_clock;
        thread_local ReflectedPropertyCache<possession_property_cache_capacity>
            possession_properties;
        constexpr auto library = L"/Script/TresGame.Default__TresGameBlueprintLibrary";

        struct Choice
        {
            const wchar_t* label;
            int id;
        };

        // ETresPlayerUniqueID: Ventus has no ordinary player pawn implementation.
        constexpr std::array choices{Choice{L"Off", -1},
                                     Choice{L"Aqua", player_id_value(PlayerId::Aqua)},
                                     Choice{L"Kairi", player_id_value(PlayerId::Kairi)},
                                     Choice{L"Roxas", player_id_value(PlayerId::Roxas)},
                                     Choice{L"Riku", player_id_value(PlayerId::Riku)}};
        size_t selected{};
        std::function<bool(int)> persist_selection;
        bool restored_selection_preload_pending{};
        RuntimeOptionsInputOwnership input;

        struct BoardingRetry
        {
            FWeakObjectPtr world;
            bool camera_finished{};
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
            std::optional<CharacterSwapHpBreak> hp_break;
            CharacterSwapStats stats;
            int active_character_id{-1};
            int travel_character_id{-1};
            bool pending{}, return_requested{};
            bool selection_preload_pending{};
            bool cinematic_return_pending{};
            FWeakObjectPtr cinematic_actor;
            FWeakObjectPtr native_cinematic_world;
            std::optional<BoardingRetry> boarding_retry;
            bool rebind_pending{};
            Clock::time_point deadline{};
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            Clock::time_point swap_started{};
#endif

            auto has_pending_work() const -> bool
            {
                return pending || return_requested || rebind_pending;
            }
        };
        SwapSession session;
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
        constexpr int king_mickey_id = static_cast<int>(PlayerId::KingMickey);
        constexpr int32_t normal_hud_command_mode = 0;
        constexpr int32_t king_mickey_hud_command_mode = 4;

        void request_asset_preload(int player_id);
        bool restore_trap_hud();

        void clear_trap()
        {
            restore_trap_hud();
            trap.clear();
            trap_receipt_index = -1;
            trap_world = {};
            request_asset_preload(choices[selected].id);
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
        bool cinematic_hooks_installed{};
        bool shared_support_prepared{};
        bool shared_support_pending{};
        Clock::time_point shared_support_deadline{};
        void install_cinematic_return_hook();

        bool swap_preparation_pending(int target)
        {
            return shared_support_pending || character_swap_assets::preparation_pending(target) ||
                   (target == static_cast<int>(player_animation_support::PlayerId::Kairi) &&
                    kairi_shining_hud::preparation_pending());
        }

        bool prepare_shared_support(int player_id)
        {
            if (shared_support_prepared)
            {
                return true;
            }
            const CharacterSwapOperationTimer timer{L"shared_prepare", player_id, true};
            if (!character_exploration::prepare() || !character_traversal::initialize() ||
                !character_shotlock::initialize() || !character_magic::initialize())
            {
                return false;
            }
            Kh02InventoryMenu::install_shared();
            character_union_cross::initialize();
            install_cinematic_return_hook();
            shared_support_prepared = true;
            return true;
        }

        void request_asset_preload(int player_id)
        {
            character_pawn_pool::clear();
            character_swap_assets::select(player_id);
            kairi_shining_hud::select(player_id);
            character_swap_effects::select(player_id >= 0);
            shared_support_pending = player_id >= 0 && !shared_support_prepared;
            shared_support_deadline = Clock::now() + character_swap_prepare_timeout;
        }

        void trace_cinematic(std::wstring_view stage, UObject* actor)
        {
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            if (session.active_character_id < 0 && !session.pending)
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
                    GetCurrentProcessId(), stage, session.active_character_id, session.pending,
                    name(actor),
                    name(is_uobject_valid_fast(actor) ? actor_owning_world(actor) : nullptr),
                    name(kh02_current_world()), name(session.owned_hero.Get()))));
#endif
        }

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

        bool has_doom(UObject* pawn)
        {
            // The native Death Sentence start owns this countdown component;
            // its clear path destroys it and resets the pawn's reference.
            // Read it at swap gates so replacing the pawn cannot dispel Doom.
            return object(pawn, L"m_pDeathSentenceCountEffect") != nullptr;
        }

        bool ready(UObject* pawn, bool allow_chest_animation = false)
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

        bool begin(UObject* pawn, int target, bool cinematic = false)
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
            if (session.travel_character_id < 0 || session.pending || kh02_current_story_world() ||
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
            session.deadline = Clock::now() + character_swap_prepare_timeout;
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
                            ascension_entering = false;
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
                if (!session.pending && sora_variant(incoming))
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
            if (!outgoing || session.pending || !owns_swap_pawn(outgoing))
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
            session.hp = character_integer_value(outgoing, L"GetHitPoint");
            session.hp_break = CharacterSwapHpBreak::capture(outgoing);
            character_magic::capture(outgoing);
            session.focus = character_integer_value(outgoing, L"GetFocusPoint");
            if (!combat_target_handoff::prepare(outgoing))
            {
                return;
            }
            session.pending = true;
            session.cinematic_return_pending = true;
            // These level Matinees restore input through gameflow. The next
            // readiness check can resume the ally without a movie notification.
            if (!native_level_matinee)
            {
                session.native_cinematic_world = make_uobject_weak(world);
            }
            session.cinematic_actor = make_uobject_weak(matinee);
            session.deadline = Clock::now() + character_swap_handoff_timeout;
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
                    session.party_handoff->finish(incoming);
                    session.party_handoff.reset();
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
                session.party_handoff.reset();
                combat_target_handoff::cancel();
                session.pending = false;
                session.cinematic_return_pending = false;
                session.cinematic_actor = {};
                throw;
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
                    if (!session.pending && session.travel_character_id >= 0 &&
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
            if (!session.boarding_retry || !session.boarding_retry->camera_finished ||
                !world || session.boarding_retry->world.Get() != world || sora_variant(pawn))
            {
                return;
            }
            // The boarding camera completes after the ship enters boarding mode.
            // Consume the request once the character handoff has returned control.
            session.boarding_retry.reset();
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
            if (now > session.deadline)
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
            session.hp = character_integer_value(pawn, L"GetHitPoint");
            session.hp_break.reset();
            character_magic::capture(pawn);
            session.focus = character_integer_value(pawn, L"GetFocusPoint");
            session.target_id = id(pawn);
            session.handoff_pawn = make_uobject_weak(pawn);
            session.pending = true;
            return true;
        }

    } // namespace

    void restore_selection(int player_id, std::function<bool(int)> persist)
    {
        persist_selection = std::move(persist);
        selected = 0;
        for (size_t index = 0; index < choices.size(); ++index)
        {
            if (choices[index].id == player_id && character_unlocks::enabled(player_id))
            {
                selected = index;
                break;
            }
        }
        // Start the bounded preload on the existing player-start event, not
        // while the user may spend an arbitrary time at the title screen.
        restored_selection_preload_pending = selected != 0;
        RC::Output::send<RC::LogLevel::Normal>(
            STR("[KH3APProbeCpp] Combat ally restored id={}\n"), choices[selected].id);
    }

    void append_menu(RuntimeOptionsPageBuilder& page)
    {
        std::vector<RuntimeOptionsChoice> entries;
        for (const auto& choice : choices)
        {
            entries.push_back({std::to_wstring(choice.id), choice.label, [player_id = choice.id]
                               {
                                   return character_unlocks::available(player_id);
                               }});
        }
        page.choice(
            L"character_swap", L"Combat Ally", std::move(entries),
            []
            {
                return selected;
            },
            [](size_t choice)
            {
                if (manual_swaps_blocked() || choice >= choices.size() ||
                    !character_unlocks::available(choices[choice].id))
                {
                    return;
                }
                auto* pawn = player();
                const bool controlled_alternate = owns_swap_pawn(pawn) && !sora_variant(pawn);
                if (has_doom(pawn) || (session.pending && !controlled_alternate))
                {
                    return;
                }
                if (choice != selected && controlled_alternate)
                {
                    session.return_requested = true;
                }
                selected = choice;
                if (persist_selection && !persist_selection(choices[selected].id))
                {
                    RC::Output::send<RC::LogLevel::Warning>(
                        STR("[KH3APProbeCpp] Combat ally selection could not be saved\n"));
                }
                ascension.clear();
                session.travel_character_id = -1;
                // Keep the incoming pawn's assets pinned until its handoff settles.
                session.selection_preload_pending = session.pending;
                if (!session.selection_preload_pending)
                {
                    request_asset_preload(choices[selected].id);
                }
            },
            {},
            []
            {
                return std::wstring{L"R2 swaps Sora with one selected character, carrying movement "
                                    L"and normal combos. "
                                    L"Map zoom takes priority."};
            },
            []
            {
                return std::wstring{
                    L"AP unlocks: Aqua after 0.2, Roxas after Keyblade Graveyard with Oblivion and "
                    L"Oathkeeper owned (any order), Kairi after Re "
                    L"Mind, Riku after all 13 Data battles. "
                    L"Changing selection returns to Sora first."};
            });
    }

    bool route(int controller, std::wstring_view key, int event, bool gamepad)
    {
        if (character_rails::route(controller, key, event, gamepad) ||
            character_traversal::route(controller, key, event, gamepad) ||
            character_camera::route(controller, key, event, gamepad))
        {
            return true;
        }
        if (!gamepad || key != L"Gamepad_RightTrigger")
        {
            return false;
        }
        if (manual_swaps_blocked())
        {
            return true;
        }
        return input.route(controller, std::wstring(key), event,
                           [&]
                           {
                               if (event != 0)
                               {
                                   return true;
                               }
                               if (session.pending)
                               {
                                   return true;
                               }
                               if (!selected && !session.owned_hero.Get())
                               {
                                   return false;
                               }
                               try
                               {
                                   auto* pawn = player();
                                   return RuntimeGardenReturnService::request_experimental_swap(
                                       pawn);
                               }
                               catch (...)
                               {
                                   session.party_handoff.reset();
                                   combat_target_handoff::cancel();
                                   session.pending = false;
                                   return false;
                               }
                           });
    }

    static void tick_shared_support(Clock::time_point now)
    {
        if (!shared_support_pending)
        {
            return;
        }

        try
        {
            if (now >= shared_support_deadline)
            {
                shared_support_pending = false;
            }
            else if (player() && !kh02_current_story_world() &&
                     !RuntimeSpaceService::is_space_active())
            {
                shared_support_pending = !prepare_shared_support(choices[selected].id);
            }
        }
        catch (const std::exception& failure)
        {
            shared_support_pending = false;
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[KH3APProbeCpp] Character shared preparation failed: {}\n"),
                std::wstring(failure.what(), failure.what() + std::strlen(failure.what())));
        }
    }
    static void tick_character_trap(Clock::time_point now)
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
    static UObject* finish_pending_swap(Clock::time_point now)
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
                if (selected == 0)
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

    UObject* tick(Clock::time_point now, const RuntimeBlockingUiState& blocking_ui)
    {
        keep_island_floor(now);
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
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        character_shotlock::diagnostic_race_tick(now);
#endif
        if (session.selection_preload_pending && !session.pending)
        {
            session.selection_preload_pending = false;
            request_asset_preload(choices[selected].id);
        }
        tick_shared_support(now);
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

    void notify_player_started(UObject* controller)
    {
        auto* world = is_uobject_valid_fast(controller) ? actor_owning_world(controller) : nullptr;
        if (is_uobject_valid_fast(world) && world->GetPathName() == L"/Game/Maps/TresGameTitle.TresGameTitle")
        {
            session = {};
            ascension.clear();
            ascension_entering = ascension_handoff_pending = ascension_recheck_pending = false;
            trap.clear();
            trap_world = {};
            trap_cockpit = {};
            trap_receipt_index = -1;
            combat_target_handoff::cancel();
            character_swap_assets::release_return_class();
            character_magic::reset_session();
            restored_selection_preload_pending = selected != 0;
            return;
        }
        character_cinematic_binding::prune(player());
        betrayal_trap::notify_player_started();
        install_ascension_hooks();
        if (restored_selection_preload_pending)
        {
            restored_selection_preload_pending = false;
            request_asset_preload(choices[selected].id);
        }
        character_swap_assets::notify_player_started();
        kairi_shining_hud::notify_player_started();
        character_swap_effects::notify_player_started();
        session.boarding_retry.reset();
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
                        session.boarding_retry = BoardingRetry{make_uobject_weak(world)};
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
                        RC::Output::send<RC::LogLevel::Normal>(
                            STR("[KH3APProbeCpp] Caribbean boarding Retry observed at {}\n"), tag);
#endif
                    }
                }
            }
        }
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
            return;
        }
        adopt_travel_pawn();
        if (!session.pending &&
            (session.active_character_id >= 0 || session.travel_character_id >= 0))
        {
            session.rebind_pending = true;
            session.deadline = Clock::now() + character_swap_prepare_timeout;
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
        if (session.pending)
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
        if (session.pending || !owns_swap_pawn(pawn) || pawn != current_hero())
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
        auto* speed = possession_properties.resolve(movement, L"Velocity");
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
        // The native pause-type hook also reports level camera scenes such
        // as Olympus's statue break (he_03_camera_ms027). Those scenes can
        // require a temporary Sora handoff just like movie assets. Type 0
        // releases that hold regardless of the source's asset directory.
        character_cinematic_binding::release_all();
        session.native_cinematic_world = {};
        if (session.boarding_retry && !session.boarding_retry->camera_finished &&
            session.boarding_retry->world.Get() == world &&
            source->GetPathName().starts_with(
                L"/Game/Levels/ca/ca_02/umap/ca_02_camera_ms070.ca_02_camera_ms070:PersistentLevel."))
        {
            session.boarding_retry->camera_finished = true;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            RC::Output::send<RC::LogLevel::Normal>(
                STR("[KH3APProbeCpp] Caribbean boarding Retry camera finished\n"));
#endif
        }
        if (ascension_locked())
        {
            return;
        }
        if (session.travel_character_id < 0 || session.pending)
        {
            return;
        }
        session.rebind_pending = true;
        session.deadline = Clock::now() + character_swap_prepare_timeout;
    }

    void notify_cinematic_started(UObject* source)
    {
        betrayal_trap::cancel();
        if (is_uobject_valid_fast(source) &&
            actor_owning_world(source) == kh02_current_world())
        {
            if (session.pending && session.target_id == session.travel_character_id)
            {
                session.cinematic_return_pending = true;
            }
            adopt_travel_pawn();
        }
    }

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

    bool enabled()
    {
        return trap.locked() ||
               (selected != 0 && character_unlocks::available(choices[selected].id)) ||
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
        return pawn && pawn == current_hero() ? session.sora_id : choices[selected].id;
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
            (starting_trap && !runtime_trap_application_state_status(pawn).ready))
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
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
    bool diagnostic_select(int player_id, bool preload, bool persist)
    {
        if (manual_swaps_blocked() || session.pending || session.owned_hero.Get() ||
            !character_unlocks::available(player_id))
        {
            return false;
        }
        for (size_t index = 0; index < choices.size(); ++index)
        {
            if (choices[index].id == player_id)
            {
                selected = index;
                if (persist && (!persist_selection || !persist_selection(player_id)))
                {
                    return false;
                }
                // Diagnostic-only cold-load control for comparable A/B captures.
                request_asset_preload(preload ? player_id : -1);
                return true;
            }
        }
        return false;
    }
#endif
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
