#include "kh3ap/features/kh02/world/kh02_mirror_lighting_policy.h"
#include <array>
#include <cassert>

using namespace kh3ap::kh02_mirror_lighting;

int main()
{
    constexpr auto corridor = L"/Game/Maps/APKH02Mirrors/APKH02Corridor.APKH02Corridor";
    constexpr auto tunnel = L"/Game/Maps/APKH02Mirrors/APKH02Tunnel.APKH02Tunnel";
    constexpr auto normal = L"/Game/Zaps/dw/umap/dw_05/dw_05_NormalArea.dw_05_NormalArea:PersistentLevel";
    constexpr auto reversed = L"/Game/Zaps/dw/umap/dw_05/dw_05_ReverseArea.dw_05_ReverseArea:PersistentLevel";
    constexpr auto mesh = L"StaticMeshActor";
    constexpr std::array upright{L"SM_dw_Arc_DWFloorC",      L"SM_dw_Arc_DWFloorC2", L"SM_dw_Arc_DWFloorC3_167",
                                 L"SM_dw_Arc_DWFloorC4_168", L"SM_dw_Arc_DWFloorC5", L"SM_dw_Arc_DWFloorC6"};
    constexpr std::array flipped{L"SM_dw_Arc_DWFloorC7",  L"SM_dw_Arc_DWFloorC8",  L"SM_dw_Arc_DWFloorC9",
                                 L"SM_dw_Arc_DWFloorC10", L"SM_dw_Arc_DWFloorC11", L"SM_dw_Arc_DWFloorC12"};
    for (const auto* name : upright)
    {
        assert(is_mirror_floor(corridor, normal, mesh, name));
        assert(!is_mirror_floor(corridor, reversed, mesh, name));
    }
    for (const auto* name : flipped)
    {
        assert(is_mirror_floor(corridor, reversed, mesh, name));
        assert(!is_mirror_floor(corridor, normal, mesh, name));
    }
    assert(!is_mirror_floor(tunnel, normal, mesh, upright[0]));
    assert(!is_mirror_floor(corridor, normal, L"BP_dw_Pro_Array_Column_C", upright[0]));
    assert(!is_mirror_floor(corridor, normal, mesh, L"SM_dw_Arc_FloorF3_5"));
    assert(!is_mirror_floor(corridor, reversed, mesh, L"SM_dw_Arc_DWFloorC120"));
    assert(!is_mirror_floor({}, {}, {}, {}));
    assert(is_floor_material(L"/Game/Zaps/dw/uasset/Materials/MI_dw_Arc_FloorC_Top.MI_dw_Arc_FloorC_Top"));
    assert(is_floor_material(L"/Game/Zaps/dw/uasset/Materials/M_dw_MirrorFloor.M_dw_MirrorFloor"));
    assert(!is_floor_material(L"/Game/Zaps/dw/uasset/Materials/MI_dw_Pro_ColumnA.MI_dw_Pro_ColumnA"));
    assert(!is_floor_material(L"/Game/Other/M_dw_MirrorFloor.M_dw_MirrorFloor"));

    // The whole input range must suppress the diffuse term, including the seam at one.
    static_assert(floor_shadow_contrast > -0.5f && floor_shadow_contrast < 0.0f);
    for (int texel = 0; texel <= 255; ++texel)
    {
        const float texture = static_cast<float>(texel) / 255.0f;
        const float mask = texture * (1.0f + 2.0f * floor_shadow_contrast) - floor_shadow_contrast;
        assert((1.0f - mask) * floor_metallic_scale >= 1.0f);
    }

    constexpr auto tunnel_level = L"/Game/Zaps/dw/umap/dw_06/dw_06_Tunnel.dw_06_Tunnel:PersistentLevel";
    constexpr auto reflected_level = L"/Game/Zaps/dw/umap/dw_06/dw_06_TunnelMirror.dw_06_TunnelMirror:PersistentLevel";
    constexpr auto lamp = L"BP_dw_Pro_LightA_C";
    constexpr auto sign = L"BP_dw_Pro_LightA5";
    constexpr auto gimmick = L"/Game/Zevels/dw/dw_06/umap/dw_06_gimmick.dw_06_gimmick:PersistentLevel";
    for (const auto* level : {tunnel_level, reflected_level, gimmick})
    {
        assert(lantern_glass_slot(tunnel, level, lamp) == 1);
        assert(lantern_glass_slot(tunnel, level, L"BP_dw_Pro_LightE_C") == 2);
        assert(!lantern_glass_slot(tunnel, level, L"BP_dw_Pro_LightB_C"));
        assert(!lantern_glass_slot(corridor, level, lamp));
    }
    assert(!lantern_glass_slot(tunnel, normal, lamp));
    assert(is_sign_lantern(tunnel, tunnel_level, lamp, sign));
    assert(!is_sign_lantern(tunnel, reflected_level, lamp, sign));
    assert(!is_sign_lantern(corridor, tunnel_level, lamp, sign));
    assert(!is_sign_lantern(tunnel, tunnel_level, lamp, L"BP_dw_Pro_LightA5275"));
    assert(!is_sign_lantern(tunnel, tunnel_level, L"BP_dw_Pro_LightB_C", sign));
}
