#include "kh3ap/app/bridge_command_schedule.h"
#include "kh3ap/bridge/session/command_sources.h"
#include "kh3ap/app/config.h"
#include "kh3ap/bridge/transport/bridge_channels.h"
#include "kh3ap/app/bridge_dispatch_internal.h"
#include "kh3ap/bridge/rewards/reconciliation/reconciliation.h"

#include "kh3ap/bridge/transport/pipe_transport.h"
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
#include "kh3ap/bridge/transport/request_file_watcher.h"
#endif
#include "kh3ap/features/grants/messages/ap_message_call_helpers.h"
#include "kh3ap/features/grants/messages/ap_message_gate.h"
#include "kh3ap/bridge/transport/bridge_io_helpers.h"
#include "kh3ap/core/conditional_profile_scope.h"
#include "kh3ap/features/player/controller_abilities/controller_ability_service.h"
#include "kh3ap/features/grants/events/event_state.h"
#include "kh3ap/hooks/hook_integrity_diagnostic.h"
#include "kh3ap/features/grants/delivery/item_grant_service.h"
#include "kh3ap/bridge/rewards/trap_queue.h"
#include "kh3ap/features/player/keyblades/keyblade_options_helpers.h"
#include "kh3ap/features/player/objects/map_actor_lifecycle_service.h"
#include "kh3ap/features/world/portals/map_jump_command_helpers.h"
#include "kh3ap/features/moogle_shop/moogle_shop_service.h"
#include "kh3ap/features/player/objects/nearby_actor_scan_helpers.h"
#include "kh3ap/features/story/remind/remind_completion_service.h"
#include "kh3ap/features/story/save_points/save_menu_command_helpers.h"
#include "kh3ap/features/story/save_points/save_point_spawn_helpers.h"
#include "kh3ap/app/state.h"
#include "kh3ap/features/treasure/treasure_retry_queues.h"
#include "kh3ap/features/treasure/treasure_runtime_state.h"
#include "kh3ap/features/treasure/chest_persistence_service.h"
#include "kh3ap/features/story/save_points/save_point_discovery_service.h"

#include <atomic>
#include <utility>

#include <UnrealDef.hpp>

namespace kh3ap
{
    namespace
    {
        using bridge_dispatch::has_request;

        auto make_save_point_deps(RuntimeState& runtime_state,
                                  const std::optional<std::filesystem::path>& bridge_dir)
            -> RuntimeSavePointSpawnDeps
        {
            return RuntimeSavePointSpawnDeps{
                runtime_state,
                bridge_dir,
                settings::s_runtime_save_point_spawn_request_filename,
                settings::s_runtime_save_point_spawn_result_filename,
                settings::s_runtime_save_point_spawn_events_filename,
                settings::s_bridge_protocol_name,
                settings::s_bridge_protocol_version,
                settings::s_build_stamp,
                settings::s_save_point_class_path,
                settings::s_save_point_blueprint_path,
                settings::s_actor_get_location_path,
                settings::s_gameplay_statics_default_object_path,
                settings::s_load_game_from_slot_path,
                settings::s_create_save_game_object_path,
                settings::s_save_game_to_slot_path,
                settings::s_goa_save_point_data_class_path,
                settings::s_goa_save_point_data_blueprint_path,
                settings::s_runtime_save_point_default_player_start_tag,
                settings::s_runtime_save_point_default_my_reactor_path,
                settings::s_runtime_save_point_default_my_recover_path,
                settings::s_runtime_save_point_default_my_map_marker_path,
                settings::s_enable_runtime_save_point_lifetime_deep_samples,
                settings::s_debug_logging};
        }
    } // namespace

    struct RuntimeBridgeDispatchService::Impl
    {
        explicit Impl(RuntimeBridgeDispatchConfig config) : config(std::move(config))
        {
        }

        auto resolve_context() const -> std::wstring
        {
            return config.runtime_context_resolver ? config.runtime_context_resolver()
                                                   : std::wstring{};
        }

        auto process_keyblade_style_sanity(std::chrono::steady_clock::time_point now) -> void
        {
            if constexpr (settings::s_enable_runtime_keyblade_style_sanity)
            {
                RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling>
                    profile{STR("on_update:keyblade_style_sanity")};
                const std::wstring context_summary = resolve_context();
                process_runtime_keyblade_style_sanity(RuntimeKeybladeStyleSanityDeps{
                    config.runtime_state, bridge_dir, settings::s_bp_get_equip_weapon_id_path,
                    settings::s_tres_player_controller_base_bp_set_ability_style_change_path,
                    settings::s_tres_player_controller_base_bp_set_restrict_style_path,
                    settings::s_tres_player_controller_base_bp_notify_start_special_anti_form_path,
                    settings::s_tres_enemy_pawn_e_ex_301_class_path,
                    settings::s_tres_enemy_pawn_e_ex_301_is_ascension_mode_path, context_summary,
                    now, settings::s_debug_logging});
            }
        }

        auto request_keyblade_style_refresh() -> void
        {
            keyblade_style_refresh_requested.store(true, std::memory_order_release);
        }

        void dispatch_ap_message(std::wstring_view context_summary)
        {
            RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling> profile{
                STR("on_update:ap_message")};
            const auto request_path =
                get_runtime_ap_message_path(bridge_dir, settings::s_runtime_ap_message_filename);
            const bool request_exists =
                (request_path.has_value() && path_points_to_regular_file(*request_path)) ||
                bool(reconciliation::view()->message);
            if (!request_exists)
            {
                return;
            }
            const std::wstring defer_reason = runtime_ap_message_defer_reason(
                config.ap_message_gate_state, config.runtime_state, request_exists);
            if (!defer_reason.empty())
            {
                maybe_log_runtime_ap_message_deferred(config.ap_message_gate_state, bridge_dir,
                                                      defer_reason, settings::s_build_stamp,
                                                      context_summary);
            }
            else
            {
                process_pending_runtime_ap_message(
                    config.runtime_state, bridge_dir, request_path, request_exists,
                    settings::s_runtime_ap_message_result_filename,
                    settings::s_bridge_protocol_name, settings::s_bridge_protocol_version,
                    settings::s_tresui_open_information_path,
                    settings::s_tresui_clear_information_text_cache_path,
                    settings::s_tres_game_blueprint_library_default_object_path,
                    settings::s_kismet_print_string_path,
                    settings::s_kismet_system_library_default_object_path, context_summary);
            }
        }

        void dispatch_save_commands()
        {
            if constexpr (settings::s_enable_runtime_save_menu_command)
            {
                for (const auto source : runtime_command_sources)
                {
                    const bool recovery = source == RuntimeCommandSource::Recovery;
                    const auto filename = recovery ? channels::runtime_gameflow_command_file
                                                   : settings::s_runtime_save_menu_request_filename;
                    if (!has_request(bridge_dir, filename))
                    {
                        continue;
                    }
                    RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling>
                        profile{STR("on_update:runtime_save_menu_command")};
                    process_pending_runtime_save_menu_command(RuntimeSaveMenuCommandDeps{
                        config.runtime_state,
                        bridge_dir,
                        filename,
                        recovery ? channels::runtime_gameflow_result_file
                                 : settings::s_runtime_save_menu_result_filename,
                        settings::s_runtime_save_menu_events_filename,
                        settings::s_bridge_protocol_name,
                        settings::s_bridge_protocol_version,
                        settings::s_build_stamp,
                        settings::s_actor_get_location_path,
                        settings::s_tres_reactor_do_command_delegate_signature_path,
                        settings::s_tres_player_controller_base_bp_notify_set_action_command1_path,
                        settings::s_tres_player_controller_base_notify_start_action_command_path,
                        settings::s_tres_player_controller_base_simulate_keypress_path,
                        settings::s_set_game_flag_path,
                        settings::s_set_game_flag_boolean_path,
                        settings::s_set_flag_label_path,
                        settings::s_get_game_flag_path,
                        settings::s_get_game_flag_boolean_path,
                        settings::s_tres_game_blueprint_library_default_object_path,
                        settings::s_world_map_progress_flag,
                        settings::s_debug_logging});
                }
            }
        }

        void dispatch_map_commands()
        {
            if constexpr (settings::s_enable_runtime_map_jump_command)
            {
                for (const auto source : runtime_command_sources)
                {
                    const bool recovery = source == RuntimeCommandSource::Recovery;
                    const auto filename = recovery ? channels::runtime_warp_command_file
                                                   : settings::s_runtime_map_jump_request_filename;
                    if (!has_request(bridge_dir, filename))
                    {
                        continue;
                    }
                    RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling>
                        profile{STR("on_update:runtime_map_jump_command")};
                    process_pending_runtime_map_jump_command(RuntimeMapJumpCommandDeps{
                        config.runtime_state, bridge_dir, filename,
                        recovery ? channels::runtime_warp_result_file
                                 : settings::s_runtime_map_jump_result_filename,
                        settings::s_runtime_map_jump_events_filename,
                        settings::s_bridge_protocol_name, settings::s_bridge_protocol_version,
                        settings::s_build_stamp, settings::s_tres_map_jump_path,
                        settings::s_tres_game_blueprint_library_default_object_path,
                        settings::s_debug_logging});
                }
            }
        }

        auto dispatch_commands(std::chrono::steady_clock::time_point now,
                               const PhaseMarker& mark_phase, bool game_state_changed,
                               bool diagnostic_commands) -> void
        {
            RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling>
                poll_profile{STR("on_update:runtime_file_poll")};
            const std::wstring context_summary = resolve_context();
            mark_phase(STR("runtime_file_poll_context"));

            if (game_state_changed || config.remind_completion.has_pending_work())
            {
                config.remind_completion.process(bridge_dir, context_summary);
            }
            mark_phase(STR("runtime_file_poll_remind_completion"));

            if constexpr (settings::s_enable_moogle_shop_checks)
            {
                if (game_state_changed)
                {
                    config.moogle_shop.refresh(bridge_dir);
                }
            }
            mark_phase(STR("runtime_file_poll_moogle_shop"));

#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            if (diagnostic_commands)
            {
                bridge_dispatch::dispatch_manual_grant(config, bridge_dir, context_summary);
            }
#endif
            mark_phase(STR("runtime_file_poll_manual_grant"));

            dispatch_ap_message(context_summary);
            mark_phase(STR("runtime_file_poll_ap_message"));

#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            if constexpr (settings::s_enable_runtime_hook_integrity_diagnostic)
            {
                RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling>
                    profile{STR("on_update:hook_integrity_diagnostic")};
                if (diagnostic_commands)
                {
                    process_pending_runtime_hook_integrity_diagnostic(
                        RuntimeHookIntegrityDiagnosticDeps{
                            bridge_dir, settings::s_runtime_hook_integrity_diagnostic_filename,
                            settings::s_runtime_hook_integrity_diagnostic_result_filename,
                            settings::s_runtime_hook_integrity_diagnostic_events_filename,
                            settings::s_bridge_protocol_name, settings::s_bridge_protocol_version,
                            settings::s_build_stamp, context_summary});
                }
            }
#endif
            mark_phase(STR("runtime_file_poll_hook_integrity"));

#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            if constexpr (settings::s_enable_runtime_save_point_spawn_request)
            {
                RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling>
                    profile{STR("on_update:runtime_save_point_spawn")};
                // Deep diagnostic watches may need service without a new
                // command. Otherwise avoid setup and an unsuccessful file
                // open until a request exists; no absence is cached.
                if (diagnostic_commands &&
                    (settings::s_enable_runtime_save_point_lifetime_deep_samples ||
                     has_request(bridge_dir,
                                 settings::s_runtime_save_point_spawn_request_filename)))
                {
                    process_pending_runtime_save_point_spawn(
                        make_save_point_deps(config.runtime_state, bridge_dir));
                }
            }
#endif
            mark_phase(STR("runtime_file_poll_save_point_request"));

            dispatch_save_commands();
            mark_phase(STR("runtime_file_poll_save_menu_command"));

            dispatch_map_commands();
            mark_phase(STR("runtime_file_poll_map_jump_command"));

#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            if (diagnostic_commands)
            {
                config.map_actor_lifecycle.process(bridge_dir, now, mark_phase);
            }

            if constexpr (settings::s_enable_runtime_nearby_actor_scan_request)
            {
                RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling>
                    profile{STR("on_update:runtime_nearby_actor_scan")};
                if (diagnostic_commands)
                {
                    process_pending_runtime_nearby_actor_scan(RuntimeNearbyActorScanDeps{
                        config.runtime_state, bridge_dir,
                        settings::s_runtime_nearby_actor_scan_request_filename,
                        settings::s_runtime_nearby_actor_scan_result_filename,
                        settings::s_runtime_nearby_actor_scan_events_filename,
                        settings::s_bridge_protocol_name, settings::s_bridge_protocol_version,
                        settings::s_build_stamp, settings::s_actor_get_location_path,
                        settings::s_debug_logging});
                }
            }
#endif
            mark_phase(STR("runtime_file_poll_nearby_actor_scan"));
        }

        auto process_due_retries(std::chrono::steady_clock::time_point now) -> void
        {
            auto& treasure_state = config.runtime_state.treasure_state();
            const bool treasure_state_due = treasure_state.treasure_state_retry_queue().is_due(now);
            const bool treasure_actor_due =
                treasure_state.treasure_logic_actor_retry_queue().is_due(now);
            const bool event_state_due =
                config.runtime_state.event_state().deferred_resample_queue().is_due(now);
            if (!treasure_state_due && !treasure_actor_due && !event_state_due)
            {
                return;
            }

            RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling> profile{
                STR("on_update:background_drain")};
            if ((treasure_state_due || treasure_actor_due) && config.treasure_deps)
            {
                const auto deps = config.treasure_deps();
                if (treasure_state_due)
                {
                    drain_due_open_treasure_state_retries(deps);
                }
                if (treasure_actor_due)
                {
                    drain_due_treasure_logic_actor_retries(deps);
                }
            }
            if (event_state_due && config.event_snapshot_deps)
            {
                const auto deps = config.event_snapshot_deps();
                drain_due_deferred_event_state_resamples(deps);
            }
        }

        auto dispatch_item_grants() -> bool
        {
            RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling> profile{
                STR("on_update:runtime_item_grant")};
            const bool request_pending =
                has_request(bridge_dir, settings::s_runtime_item_grant_filename) ||
                has_request(bridge_dir, settings::s_runtime_item_grant_priority_filename);
            auto& poll = config.runtime_state.grant_state().item_grant_poll_state();
            if (!request_pending && !has_request(bridge_dir, native_traps::request_file) &&
                !native_traps::view()->head && !reconciliation::view()->delivery &&
                poll.scheduled_queue().empty() && poll.delivery_queue().empty() &&
                poll.delivery_queue(true).empty() && !poll.is_armed())
            {
                return false;
            }

            const std::wstring context_summary = resolve_context();
            config.item_grants.process_pending(context_summary, bridge_dir);
            return true;
        }

        auto has_pending_commands() const -> bool
        {
            return has_request(bridge_dir, channels::runtime_ap_message_file) ||
                   bool(reconciliation::view()->message) ||
                   has_request(bridge_dir, channels::runtime_gameflow_command_file) ||
                   has_request(bridge_dir, channels::runtime_warp_command_file) ||
                   config.remind_completion.has_pending_work();
        }

        void process_commands(std::chrono::steady_clock::time_point now,
                              const PhaseMarker& mark_phase, bool pipe_updates,
                              bool diagnostic_commands)
        {
            const bool lifecycle_refresh = lifecycle_refresh_requested.exchange(false);
            const bool notified = pipe_updates || lifecycle_refresh || diagnostic_commands;
            const bool message_queued =
                !notified && commands.retry_due(now) && bool(reconciliation::view()->message);
            if (!commands.should_dispatch(now, notified, message_queued))
            {
                return;
            }

            std::optional<std::uint64_t> revision;
            if (bridge_dir)
            {
                revision = pipe::input_revision(*bridge_dir / channels::game_state_file);
            }
            const bool changed = commands.observe_game_state(revision, lifecycle_refresh);
            bool pending = false;
            if (changed || diagnostic_commands || has_pending_commands())
            {
                dispatch_commands(now, mark_phase, changed, diagnostic_commands);
                // A dispatch can consume the last request or defer it for another attempt.
                pending = has_pending_commands();
            }
            commands.finish(now, pending);
        }

        void retry_map_and_shop(std::chrono::steady_clock::time_point now,
                                const PhaseMarker& mark_phase)
        {
            if (config.map_actor_lifecycle.has_pending_work() && now >= next_map_retry)
            {
                config.map_actor_lifecycle.process(bridge_dir, now, mark_phase);
                next_map_retry = now + settings::s_runtime_file_poll_interval;
            }
            if (config.moogle_shop.has_pending_work() && now >= next_shop_retry)
            {
                config.moogle_shop.refresh(bridge_dir);
                next_shop_retry = now + settings::s_runtime_file_poll_interval;
            }
        }

        auto process(std::chrono::steady_clock::time_point now, bool runtime_file_polling_ready,
                     const PhaseMarker& mark_phase) -> void
        {
            // Chest events can arrive before the gameplay grant gates open.
            // Pass the session root by reference even on the idle path.
            chest_persistence.process(config.runtime_state, bridge_dir, now);
            mark_phase(STR("runtime_chest_persistence"));
            if (save_point_discovery.has_pending_work())
            {
                RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling>
                    profile{STR("on_update:save_point_discovery")};
                save_point_discovery.process(make_save_point_deps(config.runtime_state, bridge_dir),
                                             now);
            }
            mark_phase(STR("runtime_save_point_discovery"));
            config.controller_abilities.process_pending_refresh(now);
            mark_phase(STR("controller_ability_refresh"));

            const bool style_event =
                keyblade_style_refresh_requested.exchange(false, std::memory_order_acquire);
            const auto& style = config.runtime_state.keyblade_style_state();
            const bool style_pending =
                style.force_apply || style.defer_apply_once || style.keyblade_save_pending ||
                style.ascension_actor_scan_requested || style.check_schedule.has_pending_settle();
            if (style_event ||
                (style_pending && now >= next_style_retry &&
                 config.runtime_state.grant_state().pawn_state().candidate_trusted()))
            {
                process_keyblade_style_sanity(now);
                next_style_retry = now + settings::s_runtime_file_poll_interval;
            }
            mark_phase(STR("keyblade_style_refresh"));

            const bool pipe_updates = runtime_file_polling_ready && pipe::take_updates();

            if constexpr (settings::s_enable_runtime_item_grant_polling)
            {
                // Request IPC and readiness hooks wake the game-thread consumer.
                // Only blocked/in-flight deliveries keep the retry watchdog.
                if (runtime_file_polling_ready)
                {
                    const bool request_changed = pipe::take_grant_updates();
                    auto& wake = config.runtime_state.grant_state()
                                     .item_grant_poll_state()
                                     .delivery_wake_schedule();
                    if (wake.should_process(now, request_changed))
                    {
                        wake.set_pending(dispatch_item_grants());
                    }
                }
            }
            mark_phase(STR("runtime_item_grant_poll"));

            bool diagnostic_commands = false;
            if (runtime_file_polling_ready)
            {
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
                diagnostic_commands =
                    diagnostic_requests.update(bridge_dir, commands.retry_due(now));
#endif
                process_commands(now, mark_phase, pipe_updates, diagnostic_commands);
                retry_map_and_shop(now, mark_phase);
            }
            mark_phase(STR("runtime_file_poll"));

#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            if (diagnostic_commands)
            {
                bridge_dispatch::process_manual_probes(config, bridge_dir);
            }
#endif
            mark_phase(STR("manual_probe_poll"));

            if (runtime_file_polling_ready)
            {
                process_due_retries(now);
            }
            mark_phase(STR("background_drain"));
        }

        RuntimeBridgeDispatchConfig config;
        RuntimeChestPersistenceService chest_persistence{std::move(config.chest_completed)};
        RuntimeSavePointDiscoveryService save_point_discovery;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        RequestFileWatcher diagnostic_requests{
            settings::s_manual_runtime_item_grant_filename,
            settings::s_runtime_map_jump_request_filename,
            settings::s_runtime_save_menu_request_filename,
            settings::s_runtime_save_point_spawn_request_filename,
            settings::s_runtime_portal_spawn_request_filename,
            settings::s_runtime_nearby_actor_scan_request_filename,
            settings::s_runtime_hook_integrity_diagnostic_filename,
            settings::s_manual_ability_state_probe_filename,
            STR("runtime_frame_wait_request.json"),
            settings::s_manual_equipment_probe_filename,
            settings::s_manual_keyblade_enhancement_probe_filename};
#endif
        std::optional<std::filesystem::path> bridge_dir;
        BridgeCommandSchedule commands{settings::s_runtime_file_poll_interval};
        std::chrono::steady_clock::time_point next_map_retry{}, next_shop_retry{},
            next_style_retry{};
        std::atomic<bool> keyblade_style_refresh_requested{false};
        std::atomic<bool> lifecycle_refresh_requested{false};
    };

    RuntimeBridgeDispatchService::RuntimeBridgeDispatchService(RuntimeBridgeDispatchConfig config)
        : impl_(std::make_unique<Impl>(std::move(config)))
    {
    }

    RuntimeBridgeDispatchService::~RuntimeBridgeDispatchService() = default;
    RuntimeBridgeDispatchService::RuntimeBridgeDispatchService(
        RuntimeBridgeDispatchService&&) noexcept = default;
    auto RuntimeBridgeDispatchService::operator=(RuntimeBridgeDispatchService&&) noexcept
        -> RuntimeBridgeDispatchService& = default;

    auto RuntimeBridgeDispatchService::process(std::chrono::steady_clock::time_point now,
                                               bool runtime_file_polling_ready,
                                               const PhaseMarker& mark_phase) -> void
    {
        impl_->process(now, runtime_file_polling_ready, mark_phase);
    }

    auto RuntimeBridgeDispatchService::install_event_hooks(
        const std::optional<std::filesystem::path>& bridge_dir) -> void
    {
        impl_->bridge_dir = bridge_dir;
        impl_->save_point_discovery.install_once();
    }

    auto RuntimeBridgeDispatchService::request_keyblade_style_refresh() -> void
    {
        impl_->request_keyblade_style_refresh();
    }

    auto RuntimeBridgeDispatchService::request_lifecycle_refresh() -> void
    {
        impl_->lifecycle_refresh_requested.store(true);
    }

    auto RuntimeBridgeDispatchService::notify_treasure_changed() -> void
    {
        impl_->chest_persistence.notify_treasure_changed();
    }

} // namespace kh3ap
