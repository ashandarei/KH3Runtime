#pragma once

namespace RC::Unreal
{
    class UObject;
}

namespace kh3ap::character_weapon_collisions
{
    // Base Happy Gear has all the shared groups even when Sora's active form does not.
    inline constexpr auto base_weapon_path =
        L"/Game/Blueprints/Player/p_ex001/w_so060_Wep.w_so060_Wep_C";

    bool capture_sora(RC::Unreal::UObject* pawn);
    bool prepare(RC::Unreal::UObject* pawn);
} // namespace kh3ap::character_weapon_collisions
