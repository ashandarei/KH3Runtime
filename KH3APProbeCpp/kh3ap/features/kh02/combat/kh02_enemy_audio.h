#pragma once
#include "kh02_enemy_audio_policy.h"
#include <Unreal/FWeakObjectPtr.hpp>
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
#include <nlohmann/json.hpp>
#endif

namespace kh3ap
{
    class Kh02EnemyAudio
    {
      public:
        void prepare();
        bool pending{};
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        auto snapshot() const -> nlohmann::json;
#endif

      private:
        std::array<RC::Unreal::FWeakObjectPtr, kh02_enemy_audio::fluttering.size()> fluttering;
        std::array<RC::Unreal::FWeakObjectPtr, kh02_enemy_audio::flame_core.size()> flame_core;
    };
} // namespace kh3ap
