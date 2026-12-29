#include "kh3ap/features/kh02/combat/kh02_darkside_target_policy.h"
#include <cassert>

int main()
{
    using namespace kh3ap::kh02_darkside;
    constexpr auto forest = L"/Game/Maps/APKH02Mirrors/APKH02Forest.APKH02Forest";
    constexpr auto actor = L"/Game/Zevels/dw/dw_08/umap/dw_08_enemy.dw_08_enemy:PersistentLevel.e_dw407_Pawn_C_0";
    constexpr auto type = L"/Game/Zlueprints/Enemy/e_dw407/e_dw407_Pawn.e_dw407_Pawn_C";
    constexpr auto other = L"/Game/Zlueprints/Enemy/e_dw407b/e_dw407b_Pawn.e_dw407b_Pawn_C";
    assert(targets(forest, actor, type) == &first);
    assert(targets(forest, actor, other) == &second);
    assert(!targets(L"OtherWorld", actor, type));
    assert(!targets(forest, L"OtherLevel", other));
    assert(!targets(forest, actor, L"e_dw407a_s0_Pawn_C"));
    assert(!head_available(172, 342, true, true));
    assert(head_available(171, 342, true, true));
    assert(!head_available(223, 445, true, true));
    assert(head_available(222, 445, true, true));
    assert(!head_available(1, 445, true, false));
    assert(!head_available(1, 445, false, true));
    assert(!head_available(1, 445, false, false));
    assert(head_available(1, 445, true, true));
    assert(!head_available(0, 445, true, true));
    assert(!head_available(1, 0, true, true));
    assert(laser_state(L"e_dw407b_Attack5_BigRoarLaser_d1_C_0"));
    assert(!laser_state(L"e_dw407b_Attack4_DarkHoming_C_0"));
}
