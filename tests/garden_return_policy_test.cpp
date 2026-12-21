#include "kh3ap/features/world/garden_return/garden_return_policy.h"
#include <cassert>

int main()
{
    using kh3ap::camp_return_world_allowed;
    using kh3ap::camp_return_landing;
    using kh3ap::camp_return_state_allowed;
    namespace state = kh3ap::player_state_ids;
    static_assert(camp_return_state_allowed(state::idle));
    static_assert(camp_return_state_allowed(state::run));
    static_assert(!camp_return_state_allowed(state::game_over));
    static_assert(!camp_return_state_allowed(state::die));
    static_assert(!camp_return_state_allowed(state::vanish_die));
    static_assert(!camp_return_state_allowed(std::nullopt));

    constexpr auto corona = L"World /Game/Levels/ra/ra_01/ra_01.ra_01";
    constexpr auto kingdom = L"World /Game/Levels/ra/ra_02/ra_02.ra_02";
    constexpr auto garden = L"World /Game/Maps/GardenOfAssemblage/umap/GoA_01.GoA_01";
    constexpr auto olympus = L"World /Game/Levels/he/he_02/he_02.he_02";
    static_assert(camp_return_landing(corona)->flag == L"gameflow_RA");
    static_assert(camp_return_landing(corona)->label == L"RA_FOREST_EVENT4");
    static_assert(camp_return_landing(kingdom)->label == L"RA_FOREST_EVENT4");
    static_assert(!camp_return_landing(garden));
    static_assert(!camp_return_landing(olympus));
    static_assert(!camp_return_landing(L"World /Game/Maps/APKH02CastleTown/APKH02CastleTown.APKH02CastleTown"));

    // Normal camp returns on these maps still require the first Skein landing.
    constexpr auto requires_skein = [](std::wstring_view world) {
        const auto landing = camp_return_landing(world);
        return camp_return_world_allowed(world) && landing && landing->flag == L"gameflow_KG_DLC" &&
               landing->label == L"KG_DLC_04_EVENT_07";
    };
    static_assert(requires_skein(L"World /Game/Levels/kg_DLC/kg_04/kg_04.kg_04"));
    static_assert(requires_skein(L"World /Game/Levels/dw_DLC/dw_22/dw_22.dw_22"));
    static_assert(requires_skein(L"World /Game/Levels/kg_DLC/kg_08/kg_08.kg_08"));
    static_assert(!camp_return_landing(L"World /Game/Levels/dw/dw_21/dw_21.dw_21"));
    static_assert(!camp_return_landing(L"World /Game/Levels/kg/kg_02/kg_02.kg_02"));
    static_assert(!camp_return_landing(L"World /Game/Levels/kg_DLC/kg_05/kg_05.kg_05"));
    static_assert(!camp_return_landing(L"World /Game/Levels/kg_DLC/kg_080/kg_080.kg_080"));
    // Prepare & Retry must not offer an escape from the opening encounter.
    assert(!camp_return_world_allowed(L"World /Game/Levels/ew_DLC/ew_04/ew_04.ew_04"));
    // Keep normal world returns and Garden's Return to Space available.
    assert(camp_return_world_allowed(L"World /Game/Levels/he/he_02/he_02.he_02"));
    assert(camp_return_world_allowed(L"World /Game/Levels/ew/ew_01/ew_01.ew_01"));
    assert(camp_return_world_allowed(L"World /Game/Maps/GardenOfAssemblage/umap/GoA_01.GoA_01"));
    assert(camp_return_world_allowed(L"World /Game/Maps/APKH02CastleTown/APKH02CastleTown.APKH02CastleTown"));
    assert(camp_return_world_allowed(L"World /Game/Maps/APKH02WorldWithin/APKH02WorldWithin.APKH02WorldWithin"));
    assert(!camp_return_world_allowed(L"World /Game/Maps/APKH02CastleTown/Other.Other"));
    assert(!camp_return_world_allowed(L"World /Game/Maps/StationOfAwakening/umap/StationOfAwakening.StationOfAwakening"));
    assert(!camp_return_world_allowed(L"World /Game/Maps/TresGameTitle.TresGameTitle"));
    assert(!camp_return_world_allowed(L""));
}
