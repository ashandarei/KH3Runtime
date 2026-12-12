#pragma once

#include "kh3ap/app/bridge_dispatch_service.h"
#include "kh3ap/bridge/transport/bridge_paths.h"

namespace kh3ap::bridge_dispatch
{
    inline auto has_request(const std::optional<std::filesystem::path>& bridge_dir,
                            std::wstring_view filename) -> bool
    {
        return bridge_dir.has_value() &&
               path_points_to_regular_file(*bridge_dir / std::filesystem::path{filename});
    }

#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
    void dispatch_manual_grant(const RuntimeBridgeDispatchConfig& config,
                               const std::optional<std::filesystem::path>& bridge_dir,
                               std::wstring_view context_summary);
    void process_manual_probes(const RuntimeBridgeDispatchConfig& config,
                               const std::optional<std::filesystem::path>& bridge_dir);
#endif
} // namespace kh3ap::bridge_dispatch
