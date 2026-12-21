#pragma once
#include <string_view>

namespace RC::Unreal
{
    class UObject;
}

namespace kh3ap::kh02_mirror_lighting
{
    void on_begin_play(RC::Unreal::UObject* actor, RC::Unreal::UObject* world, std::wstring_view actor_class);
} // namespace kh3ap::kh02_mirror_lighting
