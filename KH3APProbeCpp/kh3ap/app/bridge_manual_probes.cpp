#include "kh3ap/app/bridge_dispatch_internal.h"
#include "kh3ap/app/config.h"
#include "kh3ap/core/conditional_profile_scope.h"
#include "kh3ap/features/grants/delivery/item_grant_service.h"
#include "kh3ap/diagnostics/ability_probe/manual_equipment_probe_helpers.h"
#include "kh3ap/diagnostics/grants/manual_item_grant_poll_helpers.h"
#include "kh3ap/diagnostics/grants/manual_keyblade_enhancement_probe_helpers.h"
#include <UnrealDef.hpp>

namespace kh3ap::bridge_dispatch
{
    namespace
    {
        constexpr auto manual_grant_armed_delay = std::chrono::milliseconds(750);
        constexpr auto manual_grant_fallback_delay = std::chrono::milliseconds(1500);
        constexpr auto manual_grant_fallback_interval = std::chrono::seconds(2);
    } // namespace

    void dispatch_manual_grant(const RuntimeBridgeDispatchConfig& config,
                               const std::optional<std::filesystem::path>& bridge_dir,
                               std::wstring_view context_summary)
    {
        if constexpr (settings::s_enable_manual_runtime_item_grant)
        {
            RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling> profile{
                STR("on_update:manual_runtime_item_grant")};
            const auto processor =
                [&config, &bridge_dir](RC::Unreal::UObject* preferred_world_context)
            {
                const std::wstring manual_context = config.runtime_context_resolver
                                                        ? config.runtime_context_resolver()
                                                        : std::wstring{};
                process_pending_manual_runtime_item_grant(
                    make_manual_runtime_item_grant_deps(
                        config.runtime_state, bridge_dir,
                        settings::s_manual_runtime_item_grant_filename,
                        settings::s_manual_runtime_item_grant_result_filename,
                        settings::s_bridge_protocol_name, settings::s_bridge_protocol_version,
                        config.item_grants.make_apply_deps(manual_context),
                        config.live_ability_owner_probe, true),
                    preferred_world_context);
            };
            process_armed_manual_runtime_item_grant(config.runtime_state, manual_grant_armed_delay,
                                                    processor);
            process_pending_manual_runtime_item_grant_fallback(
                config.runtime_state, bridge_dir, settings::s_manual_runtime_item_grant_filename,
                manual_grant_fallback_delay, manual_grant_fallback_interval, context_summary,
                processor);
        }
    }

    auto process_manual_probes(const RuntimeBridgeDispatchConfig& config,
                               const std::optional<std::filesystem::path>& bridge_dir) -> void
    {
        RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling> profile{
            STR("on_update:manual_probe_poll")};
        std::optional<std::wstring> context;
        const auto pending_context = [&]() -> const std::wstring&
        {
            if (!context)
            {
                context = config.runtime_context_resolver ? config.runtime_context_resolver()
                                                          : std::wstring{};
            }
            return *context;
        };
        if constexpr (settings::s_enable_manual_ability_state_probe)
        {
            if (has_request(bridge_dir, settings::s_manual_ability_state_probe_filename))
            {
                process_pending_manual_ability_state_probe(make_manual_ability_state_probe_deps(
                    config.runtime_state, bridge_dir,
                    settings::s_manual_ability_state_probe_filename,
                    settings::s_manual_ability_state_probe_result_filename,
                    settings::s_bridge_protocol_name, settings::s_bridge_protocol_version,
                    pending_context(), settings::s_build_stamp, config.ability_array_probe,
                    config.targeted_sora_state_probe, config.live_ability_owner_probe));
            }
        }
        if constexpr (settings::s_enable_manual_equipment_probe)
        {
            if (has_request(bridge_dir, settings::s_manual_equipment_probe_filename))
            {
                process_pending_manual_equipment_probe(make_manual_equipment_probe_deps(
                    config.runtime_state, bridge_dir, settings::s_manual_equipment_probe_filename,
                    settings::s_manual_equipment_probe_result_filename,
                    settings::s_bridge_protocol_name, settings::s_bridge_protocol_version,
                    pending_context(), settings::s_build_stamp));
            }
        }
        if constexpr (settings::s_enable_manual_keyblade_enhancement_probe)
        {
            if (has_request(bridge_dir, settings::s_manual_keyblade_enhancement_probe_filename))
            {
                process_pending_manual_keyblade_enhancement_probe(
                    make_manual_keyblade_enhancement_probe_deps(
                        bridge_dir, settings::s_manual_keyblade_enhancement_probe_filename,
                        settings::s_manual_keyblade_enhancement_probe_result_filename,
                        settings::s_manual_keyblade_enhancement_probe_events_filename,
                        settings::s_bridge_protocol_name, settings::s_bridge_protocol_version,
                        pending_context(), settings::s_build_stamp,
                        settings::s_tres_item_weapon_enhance_data_path,
                        settings::s_tres_item_manager_path,
                        settings::s_tres_item_synthesis_checker_default_object_path,
                        settings::s_tres_item_weapon_enhance_test_path));
            }
        }
    }
} // namespace kh3ap::bridge_dispatch
