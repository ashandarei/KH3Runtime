#pragma once

#include <Unreal/FWeakObjectPtr.hpp>
#include <vector>

namespace kh3ap::color_objects
{
    struct SceneObject
    {
        RC::Unreal::FWeakObjectPtr weak;
        bool volume{};
        unsigned attempts{};
    };

    // Only Chaos drains this queue. Replaying it never enumerates GUObjectArray.
    auto scene_pending() -> bool;
    auto take_scene_objects(bool replay) -> std::vector<SceneObject>;
} // namespace kh3ap::color_objects
