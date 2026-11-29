#pragma once

#include "kh3ap/core/performance_build.h"
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>

namespace RC::Unreal { class UObject; }

namespace kh3ap
{
    // Tracks the native Winnie puzzle through result and pays its bonus on return to Sora.
    class PoohRewardTracker
    {
    public:
        using BridgeResolver = std::function<std::optional<std::filesystem::path>()>;
        using PlayableSora = std::function<RC::Unreal::UObject*()>;

        PoohRewardTracker(BridgeResolver bridge_dir, PlayableSora playable_sora);
        ~PoohRewardTracker();

        void initialize();
        void tick();
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        RC::Unreal::UObject* diagnostic_controller() const;
#endif

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
