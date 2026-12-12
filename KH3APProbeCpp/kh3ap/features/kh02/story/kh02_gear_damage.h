#pragma once
#include <cstdint>
#include <string_view>

namespace RC::Unreal
{
    class UObject;
    class UFunction;
} // namespace RC::Unreal

namespace kh3ap::kh02_gear_damage
{
    // The last projectile of Aqua's normal Spellweaver combo has no action
    // command. The separate FINISH_AQ situation command must keep its own rules.
    constexpr auto combo_end(std::wstring_view attack, int command, int attribute, bool finish) -> bool
    {
        constexpr int no_command = 0;
        constexpr int untyped = 7;
        return finish && command == no_command && attribute == untyped && attack == L"SCAQ_FINISH";
    }

    void before_hit(RC::Unreal::UObject* counter, RC::Unreal::UFunction* function, void* parameters);
    void after_event(RC::Unreal::UObject*, RC::Unreal::UFunction*, void* parameters);
} // namespace kh3ap::kh02_gear_damage
