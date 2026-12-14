#pragma once

#include <Unreal/FWeakObjectPtr.hpp>
#include <chrono>
#include <optional>
#include <string>

namespace kh3ap
{
    class CutsceneSkipView
    {
    public:
        void arm(RC::Unreal::UObject* source);
        void cover_auto_skip(RC::Unreal::UObject* world);
        void tick(bool skip_pending);
        bool active() const { return pending || cover_deadline.has_value(); }
        void cancel();

    private:
        void reset();
        void update_cover(bool skip_pending);
        RC::Unreal::FWeakObjectPtr cover_instance, cover_world;
        std::optional<std::chrono::steady_clock::time_point> cover_deadline, playable_since;
        std::chrono::steady_clock::time_point cover_next_check{};
        bool pending{}, clearing{};
        RC::Unreal::FWeakObjectPtr source_actor, source_world;
        std::wstring source_name;
        std::chrono::steady_clock::time_point deadline{}, next_check{};
    };
}
