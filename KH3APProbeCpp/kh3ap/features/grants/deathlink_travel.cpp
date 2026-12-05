#include "deathlink_travel.h"
#include "kh3ap/features/grants/grant_safety.h"
#include "kh3ap/bridge/session/deathlink.h"
#include "kh3ap/bridge/utilities.h"
#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/objects/uobject_weak.h"

#include <utility>

namespace kh3ap::deathlink_travel
{
    namespace
    {
        RC::Unreal::FWeakObjectPtr target_world;
        RC::Unreal::FWeakObjectPtr target_pawn;
        std::string target_attempt;
        bool menu_seen{};
    }

    void remember_target(std::wstring_view attempt_id, RC::Unreal::UObject* pawn)
    {
        menu_seen = false;
        auto* world = actor_owning_world(pawn);
        target_world = make_uobject_weak(world);
        target_pawn = make_uobject_weak(pawn);
        target_attempt = world && target_world.Get() == world && target_pawn.Get() == pawn
                             ? to_utf8(attempt_id) : std::string{};
    }

    void pause_focused(RC::Unreal::UObject* pause)
    {
        if (!target_attempt.empty() && !menu_seen)
        {
            menu_seen = game_over_menu_open(pause).value_or(false);
        }
    }

    void map_ready(RC::Unreal::UObject* world, RC::Unreal::UObject* pawn)
    {
        if (!target_attempt.empty() && world && pawn &&
            (target_world.Get() != world || (menu_seen && target_pawn.Get() != pawn)))
        {
            deathlink::world_replaced(std::exchange(target_attempt, {}), menu_seen);
        }
    }
}
