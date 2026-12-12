#pragma once
#include "kh3ap/features/world/portals/portal_policy.h"
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
namespace RC::Unreal { class UObject; }
namespace kh3ap {
namespace reconciliation { struct View; }
class RuntimePortalService {
public:
    RuntimePortalService(std::function<std::optional<std::filesystem::path>()> bridge,
                         std::function<RC::Unreal::UObject*()> pawn);
    ~RuntimePortalService();
    static void on_map_jump();
    static void on_map_jump_canceled();
    // Game-thread receipt/lifecycle signals; no timed ownership refresh.
    static void notify_party_member_received();
    static void notify_heart_piece_received();
    static void notify_context_ready();
    static auto gate_opener_menu() -> std::wstring;
    static auto use_gate_opener(int portal) -> bool;
    static auto kh02_access() -> portals::Kh02Access;
    static auto level_lock_access_revision() -> uint64_t;
    static auto level_lock_world_count(const reconciliation::View& seed) -> std::optional<int>;
    void tick(std::chrono::steady_clock::time_point now);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
