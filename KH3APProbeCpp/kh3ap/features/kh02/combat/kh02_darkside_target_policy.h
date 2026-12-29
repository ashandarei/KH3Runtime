#pragma once
#include <cstdint>
#include <string_view>

namespace kh3ap::kh02_darkside
{
    struct Targets
    {
        const wchar_t* head;
        const wchar_t* left;
        const wchar_t* right;
    };

    inline constexpr Targets first{L"TresLockonTarget1", L"TresLockonTarget2", L"TresLockonTarget3"};
    inline constexpr Targets second{L"TresLockonTarget", L"TresLockonTarget1", L"TresLockonTarget2"};

    constexpr auto targets(std::wstring_view world, std::wstring_view actor, std::wstring_view type) -> const Targets*
    {
        if (world != L"/Game/Maps/APKH02Mirrors/APKH02Forest.APKH02Forest" ||
            !actor.starts_with(L"/Game/Zevels/dw/dw_08/umap/dw_08_enemy.dw_08_enemy:PersistentLevel."))
        {
            return nullptr;
        }
        if (type == L"/Game/Zlueprints/Enemy/e_dw407/e_dw407_Pawn.e_dw407_Pawn_C")
        {
            return &first;
        }
        if (type == L"/Game/Zlueprints/Enemy/e_dw407b/e_dw407b_Pawn.e_dw407b_Pawn_C")
        {
            return &second;
        }
        return nullptr;
    }

    // Both Forest bosses specify 50. Compare against the live, level-scaled maximum.
    constexpr auto head_phase(int64_t health, int64_t maximum) -> bool
    {
        return health > 0 && health <= maximum / 2;
    }

    constexpr auto head_available(int64_t health, int64_t maximum, bool left, bool right) -> bool
    {
        return head_phase(health, maximum) && left && right;
    }

    constexpr auto laser_state(std::wstring_view name) -> bool
    {
        return name.starts_with(L"e_dw407b_Attack5_BigRoarLaser");
    }
} // namespace kh3ap::kh02_darkside
