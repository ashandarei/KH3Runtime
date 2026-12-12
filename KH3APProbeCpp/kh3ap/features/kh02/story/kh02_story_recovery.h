#pragma once
#include <Unreal/FWeakObjectPtr.hpp>
#include <string>
#include <string_view>

namespace kh3ap
{
    // Local ownership of a failed story world. Kh02RecoveryService schedules
    // return attempts and the player notice independently of normal story updates.
    class Kh02StoryRecovery
    {
      public:
        void fail_compatibility(const std::string& message);
        auto compatibility_failure(RC::Unreal::UObject* world) const -> const std::string&;
        auto failure(RC::Unreal::UObject* world) const -> const std::string&;
        auto current_world_retired() const -> bool;
        auto retire(std::string_view reason) -> bool;
        auto blocks_frame() const -> bool;
        auto blocks_story() -> bool;
        auto exit(RC::Unreal::UObject* pawn) -> bool;
        static auto garden_ready(RC::Unreal::UObject* pawn) -> bool;

      private:
        std::string compat_failure;
        RC::Unreal::FWeakObjectPtr compat_failure_world;
        RC::Unreal::FWeakObjectPtr recovery_world;
        std::string recovery_error;
        bool recovery_exit_dispatched{};
    };
} // namespace kh3ap
