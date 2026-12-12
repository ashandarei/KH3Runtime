#pragma once
#include "kh3ap/core/gfx/gfx_reflection_models.h"
#include <cstdint>
#include <functional>
#include <optional>
#include <memory>
#include <string>
namespace kh3ap {
struct NowPlayingInputs {
    uint64_t context_revision{};
    uint64_t state_event{};
    std::optional<uint8_t> state_id;
    bool enabled{};
    bool operator==(const NowPlayingInputs&) const = default;
};
struct NowPlayingOverlayConfig {
    GfxProbeFunctionPaths gfx;
    std::function<const std::wstring&()> title;
    std::function<bool()> visible;
};
class NowPlayingOverlay {
public:
    explicit NowPlayingOverlay(NowPlayingOverlayConfig);
    ~NowPlayingOverlay();
    auto tick(bool music_updated, const NowPlayingInputs& inputs) -> void;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
    auto test_snapshot() -> std::string;
#endif
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
