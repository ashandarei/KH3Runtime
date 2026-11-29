#pragma once
#include "kh02_postboss_handoff_state.h"
#include <chrono>
#include <Unreal/FWeakObjectPtr.hpp>
#include <nlohmann/json_fwd.hpp>

namespace kh3ap
{
    class Kh02PostBossHandoff
    {
      public:
        void bind(RC::Unreal::UObject* actor);
        void observe();
        auto observation_pending() const -> bool { return observing; }
        void clear_for_retry();
        auto dispatch(RC::Unreal::UObject* current_world, RC::Unreal::UObject* source_world, nlohmann::json& proof)
            -> bool;

        auto matinee_binding() -> RC::Unreal::FWeakObjectPtr&
        {
            return matinee;
        }

        Kh02PostBossHandoffState state;

      private:
        RC::Unreal::FWeakObjectPtr matinee;
        std::chrono::steady_clock::time_point start_deadline{};
        bool observing{};
    };
} // namespace kh3ap
