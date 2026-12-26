#pragma once
#include "kh3ap/features/world/portals/data_battle_policy.h"
#include "kh3ap/features/story/progression/game_flag_events.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include <chrono>
#include <memory>
#include <optional>
namespace kh3ap
{
    struct RuntimeSpaceAccess;
    namespace reconciliation
    {
        struct View;
    }
} // namespace kh3ap

namespace kh3ap::portals
{
    class FinalDoor
    {
        using Clock = std::chrono::steady_clock;

    public:
        ~FinalDoor();
        bool refresh_clears(bool force);
        GardenClears clears;
        void bind(RC::Unreal::UObject* context);
        void invalidate()
        {
            final_pending = true;
        }
        bool has_mark() const
        {
            return marked_material.Get() != nullptr;
        }
        void clear(bool restore_materials);
        void tick(Clock::time_point now, const RuntimeSpaceAccess& access,
                  const RC::Unreal::FWeakObjectPtr& observed_pawn, bool active);

    private:
        void update_world_counter(Clock::time_point now);
        void restore_heart_surface(RC::Unreal::UObject* actor);
        void show_portal_mark(RC::Unreal::UObject* actor, int remaining);
        void update_final_door(const RuntimeSpaceAccess& access,
                               const RC::Unreal::FWeakObjectPtr& observed_pawn, bool active);
        RC::Unreal::FWeakObjectPtr final_actor;
        VBonusFlagEvents final_flags{true};
        bool final_subscribed{}, final_pending{true};
        std::shared_ptr<const reconciliation::View> final_view;
        std::optional<bool> final_enabled;
        RC::Unreal::FWeakObjectPtr marked_material, shown_mark;
        std::optional<int> desired_worlds, displayed_worlds;
        Clock::time_point counter_next_check{}, counter_load_deadline{};
    };
} // namespace kh3ap::portals
