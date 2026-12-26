#pragma once
#include "kh3ap/features/world/portals/portal_access.h"
#include "kh3ap/core/performance_build.h"
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
#include "kh3ap/bridge/transport/request_file_watcher.h"
#endif
#include "kh3ap/core/objects/uobject_weak.h"
#include <chrono>
#include <sstream>
#include <vector>
#include <map>

namespace kh3ap::portals
{

    // All Garden-owned roots are released together before travel.
    class PortalPresentation
    {
        using Clock = std::chrono::steady_clock;
        using UObject = RC::Unreal::UObject;
        using FWeakObjectPtr = RC::Unreal::FWeakObjectPtr;

    public:
        explicit PortalPresentation(const PortalAccess& access) : access(access)
        {
        }
        enum class Result
        {
            Done,
            LostContext,
            RefreshContext
        };
        Result tick(Clock::time_point now, const FWeakObjectPtr& observed_pawn);
        void add_actor(UObject* actor, int id);
        void tick_data_battles(Clock::time_point now, const FWeakObjectPtr& pawn,
                               const struct GardenClears& clears);
        void invalidate_data_battles()
        {
            data_pending = true;
            data_deadline = {};
            data_next_check = {};
        }
        size_t actor_count() const
        {
            return entries.size();
        }
        bool has_resources() const
        {
            return !entries.empty() || !canvases.empty() || !portraits.empty();
        }
        void clear(bool restore_materials);
        void log_release() const;
        bool gate_locked(int portal) const;
        void invalidate()
        {
            presentation_pending = true;
        }
        void reset_animation()
        {
            next_animation = {};
        }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        uint64_t access_refreshes{}, context_validations{};
#endif
    private:
        const PortalAccess& access;
        struct Entry
        {
            FWeakObjectPtr actor, original, material;
            bool rooted{}, material_rooted{};
            int id{};
            bool shown{};
            int current_face{-1};
            std::optional<bool> stock_enabled;
            bool timer_stopped{};
            float mark_power{-1.f};
        };
        std::vector<Entry> entries;
        struct Symbol
        {
            FWeakObjectPtr actor, material, original_mark;
            float original_bump_offset{};
            std::optional<bool> enabled;
        };
        std::array<Symbol, 13> symbols{};
        static constexpr std::wstring_view saix_mark = L"ThreeWorlds";
        bool data_pending{};
        Clock::time_point data_deadline{}, data_next_check{};
        // Render a portrait once, then let the shipped portal shader apply its
        // depth, moving smoke and distortion. No character image enters the pak.
        struct Canvas
        {
            FWeakObjectPtr target;
            bool ready{};
            uint64_t created_step{};
        };
        std::map<std::wstring, Canvas> canvases;
        std::set<std::wstring> requested;
        struct Portrait
        {
            FWeakObjectPtr source;
            bool rooted{};
            uint64_t ready_step{};
        };
        std::map<std::wstring, Portrait> portraits;
        uint64_t step{};
        bool presentation_pending{true};
        std::chrono::steady_clock::time_point next_animation{};
        std::string published_status;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        RequestFileWatcher diagnostic_requests{
            L"portal_visual_tuning.json", L"portal_visual_probe.request",
            L"portal_refresh_canvases.request", L"portal_capture_canvases.request"};
        uint64_t presentation_passes{}, stopped_timers{};
        std::string applied_visual_tuning;
        std::optional<std::chrono::steady_clock::time_point> loading_closed_at;
        std::optional<int64_t> first_present_delay_ms;
        bool prepared_while_loading{};
        void visual_probe(UObject* context);
        void visual_tuning();
        bool process_canvas_requests(UObject* context);
        void capture_canvases(UObject* context);
        void record_first_present(Clock::time_point now);
#endif

        static constexpr float portrait_emissive_power = 6.f;
        static constexpr int portrait_canvas_pixels = 512;
        static std::wstring portrait_path(std::wstring_view name);
        UObject* load(UObject* context, const std::wstring& path);
        UObject* canvas(UObject* context, UObject* source_asset, std::wstring_view name,
                        float face_center, UObject* second = nullptr);
        void prepare(UObject* context, const Entry& e);
        bool prepared(const Entry& e) const;
        void animate(Entry& e, float time);
        void apply_access(Entry& e);
        void render(UObject* context, Entry& e);
        std::ostringstream portal_status_prefix();
        void publish_portal_status(std::ostringstream& status);
    };
} // namespace kh3ap::portals
