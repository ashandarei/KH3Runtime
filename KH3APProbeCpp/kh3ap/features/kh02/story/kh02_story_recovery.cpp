#include "kh02_story_recovery.h"
#include "kh02_map_session.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/objects/asset_load_helpers.h"
#include "kh3ap/core/input/runtime_player_control.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/core/reflection/reflected_function_call.h"
#include <Unreal/UObject.hpp>

namespace kh3ap
{
    using RC::Unreal::UObject;

    namespace
    {
        constexpr std::size_t parameter_limit = 2'048;
        const std::string no_failure;

        auto paused(UObject* hero) -> bool
        {
            ReflectedFunctionCall query(require_loaded_object(L"/Script/Engine.Default__GameplayStatics"),
                                        L"IsGamePaused", "kh02_story", parameter_limit);
            query.object(L"WorldContextObject", hero);
            query.run();
            return query.boolean_result();
        }
    } // namespace

    void Kh02StoryRecovery::fail_compatibility(const std::string& message)
    {
        compat_failure = message;
        compat_failure_world = make_uobject_weak(kh02_current_story_world());
    }

    auto Kh02StoryRecovery::compatibility_failure(UObject* world) const -> const std::string&
    {
        return compat_failure_world.Get() == world ? compat_failure : no_failure;
    }

    auto Kh02StoryRecovery::failure(UObject* world) const -> const std::string&
    {
        return recovery_world.Get() == world ? recovery_error : no_failure;
    }

    auto Kh02StoryRecovery::current_world_retired() const -> bool
    {
        auto* world = recovery_world.Get();
        return world && world == kh02_current_story_world();
    }

    auto Kh02StoryRecovery::retire(std::string_view reason) -> bool
    {
        auto* world = kh02_current_story_world();
        if (!is_uobject_valid_fast(world) || !failure(world).empty())
        {
            return false;
        }
        recovery_world = make_uobject_weak(world);
        recovery_error = reason.empty() ? "kh02_session_failed" : std::string(reason);
        recovery_exit_dispatched = false;
        return true;
    }

    auto Kh02StoryRecovery::blocks_frame() const -> bool
    {
        if (recovery_error.empty())
        {
            return false;
        }
        auto* world = kh02_current_world();
        return !is_uobject_valid_fast(world) || recovery_world.Get() == world;
    }

    auto Kh02StoryRecovery::blocks_story() -> bool
    {
        if (recovery_error.empty())
        {
            return false;
        }
        if (blocks_frame())
        {
            return true;
        }
        // A new native world owns a fresh session. An invalid old world is
        // never reused as authority for either recovery or normal gameplay.
        recovery_world = {};
        recovery_error.clear();
        recovery_exit_dispatched = false;
        return false;
    }

    auto Kh02StoryRecovery::exit(UObject* pawn) -> bool
    {
        auto* hero = kh02_story_player(pawn);
        auto* world = kh02_current_story_world();
        if (!is_uobject_valid_fast(world) || !is_uobject_valid_fast(hero) || actor_owning_world(hero) != world ||
            recovery_world.Get() != world || recovery_error.empty() || recovery_exit_dispatched)
        {
            return false;
        }
        auto* controller = try_read_reflected_object_property_value(hero, L"Controller");
        if (!is_uobject_valid_fast(controller) ||
            try_read_reflected_object_property_value(controller, L"Pawn") != hero || !Kh02MapSession::loading_closed())
        {
            return false;
        }
        if (paused(hero))
        {
            return false;
        }
        ReflectedFunctionCall travel(require_loaded_object(L"/Script/TresGame.Default__TresGameBlueprintLibrary"),
                                     L"TresMapJump", "kh02_story", parameter_limit);
        travel.name(L"MapName", L"/Game/Maps/GardenOfAssemblage/umap/GoA_01");
        travel.name(L"TargetTag", L"NormalSpawn");
        travel.integer(L"InFadeKind", 0);
        travel.run();
        recovery_exit_dispatched = true;
        return true;
    }

    auto Kh02StoryRecovery::garden_ready(UObject* pawn) -> bool
    {
        auto* hero = kh02_story_player(pawn);
        auto* world = kh02_current_world();
        if (!is_uobject_valid_fast(world) || !is_uobject_valid_fast(hero) || actor_owning_world(hero) != world ||
            world->GetPathName() != L"/Game/Maps/GardenOfAssemblage/umap/GoA_01.GoA_01" ||
            !Kh02MapSession::loading_closed() || !runtime_sora_control_ready(hero))
        {
            return false;
        }
        return !paused(hero);
    }
} // namespace kh3ap
