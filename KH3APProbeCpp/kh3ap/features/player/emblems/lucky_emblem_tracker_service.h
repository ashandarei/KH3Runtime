#pragma once
#include "kh3ap/features/ui/map_overlay/lucky_emblem_marker.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace RC::Unreal
{
    class UObject;
}

namespace kh3ap
{
    struct RuntimeLuckyEmblemTrackerConfig
    {
        bool enabled{};
        std::function<std::optional<std::filesystem::path>()>
                bridge_dir_resolver{};
        std::function<std::wstring()> runtime_context_resolver{};
        std::function<RC::Unreal::UObject*()> playable_pawn_resolver{};
        std::wstring_view build_stamp{};
        std::wstring_view state_filename{};
        std::wstring_view recorded_function_name{};
        std::wstring_view mark_id_property_name{};
        std::chrono::steady_clock::duration retry_interval{std::chrono::milliseconds(500)};
    };

    // Tracks the native Lucky Emblem components loaded in the current map and
    // publishes an additive exact-ID snapshot for the KH3 client. Components
    // are weakly held so map travel can never leave a stale raw UObject behind.
    class RuntimeLuckyEmblemTrackerService
    {
    public:
        explicit RuntimeLuckyEmblemTrackerService(
                RuntimeLuckyEmblemTrackerConfig config);
        ~RuntimeLuckyEmblemTrackerService();

        RuntimeLuckyEmblemTrackerService(
                const RuntimeLuckyEmblemTrackerService&) = delete;
        auto operator=(const RuntimeLuckyEmblemTrackerService&)
                -> RuntimeLuckyEmblemTrackerService& = delete;
        RuntimeLuckyEmblemTrackerService(
                RuntimeLuckyEmblemTrackerService&&) noexcept;
        auto operator=(RuntimeLuckyEmblemTrackerService&&) noexcept
                -> RuntimeLuckyEmblemTrackerService&;

        auto process_constructed_object(RC::Unreal::UObject* object) -> void;
        auto tick(std::chrono::steady_clock::time_point now) -> void;
        auto reset_map_lifecycle() -> void;
        auto notify_context_ready() -> void;
        // Recover missed constructor observations on the next visible map.
        auto request_marker_scan() -> void;
        // Current native state from the tracker, independent of bridge history.
        // Map entry also reconciles resident detectors such as boat attachments.
        [[nodiscard]] int photo_count(std::wstring_view seed, int64_t slot) const;
        auto unrecorded_markers(
                RC::Unreal::UObject* world_context,
                bool rediscover,std::vector<RuntimeLuckyEmblemMarker>& markers) -> void;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
