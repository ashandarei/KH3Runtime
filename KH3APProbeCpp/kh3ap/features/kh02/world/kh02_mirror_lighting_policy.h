#pragma once
#include <optional>
#include <string_view>

namespace kh3ap::kh02_mirror_lighting
{
    inline constexpr std::wstring_view corridor_world = L"/Game/Maps/APKH02Mirrors/APKH02Corridor.APKH02Corridor";
    inline constexpr std::wstring_view tunnel_world = L"/Game/Maps/APKH02Mirrors/APKH02Tunnel.APKH02Tunnel";
    inline constexpr std::wstring_view tunnel_level =
        L"/Game/Zaps/dw/umap/dw_06/dw_06_Tunnel.dw_06_Tunnel:PersistentLevel";

    // CheapContrast maps the shadow mask to [-contrast, 1 + contrast].
    // Leave a 1/64 margin even at the brightest texel.
    inline constexpr float floor_shadow_contrast = -1.0f / 64.0f;
    inline constexpr float floor_metallic_scale = -1.0f / floor_shadow_contrast;

    constexpr auto lantern_glass_slot(std::wstring_view world, std::wstring_view level, std::wstring_view actor_class)
        -> std::optional<int>
    {
        if (world != tunnel_world ||
            (level != tunnel_level &&
             level != L"/Game/Zaps/dw/umap/dw_06/dw_06_TunnelMirror.dw_06_TunnelMirror:PersistentLevel" &&
             level != L"/Game/Zevels/dw/dw_06/umap/dw_06_gimmick.dw_06_gimmick:PersistentLevel"))
        {
            return std::nullopt;
        }
        // Both meshes have the frame in slot zero. The second lantern swaps glass and candle.
        if (actor_class == L"BP_dw_Pro_LightA_C")
        {
            return 1;
        }
        if (actor_class == L"BP_dw_Pro_LightE_C")
        {
            return 2;
        }
        return std::nullopt;
    }

    constexpr bool is_sign_lantern(std::wstring_view world, std::wstring_view level, std::wstring_view actor_class,
                                   std::wstring_view actor_name)
    {
        return world == tunnel_world && level == tunnel_level && actor_class == L"BP_dw_Pro_LightA_C" &&
               actor_name == L"BP_dw_Pro_LightA5";
    }

    constexpr bool is_mirror_floor(std::wstring_view world, std::wstring_view level, std::wstring_view actor_class,
                                   std::wstring_view actor_name)
    {
        if (world != corridor_world || actor_class != L"StaticMeshActor")
        {
            return false;
        }
        // Each orientation has six separately streamed planes, including the ones above and below Sora.
        if (level == L"/Game/Zaps/dw/umap/dw_05/dw_05_NormalArea.dw_05_NormalArea:PersistentLevel")
        {
            return actor_name == L"SM_dw_Arc_DWFloorC" || actor_name == L"SM_dw_Arc_DWFloorC2" ||
                   actor_name == L"SM_dw_Arc_DWFloorC3_167" || actor_name == L"SM_dw_Arc_DWFloorC4_168" ||
                   actor_name == L"SM_dw_Arc_DWFloorC5" || actor_name == L"SM_dw_Arc_DWFloorC6";
        }
        if (level == L"/Game/Zaps/dw/umap/dw_05/dw_05_ReverseArea.dw_05_ReverseArea:PersistentLevel")
        {
            return actor_name == L"SM_dw_Arc_DWFloorC7" || actor_name == L"SM_dw_Arc_DWFloorC8" ||
                   actor_name == L"SM_dw_Arc_DWFloorC9" || actor_name == L"SM_dw_Arc_DWFloorC10" ||
                   actor_name == L"SM_dw_Arc_DWFloorC11" || actor_name == L"SM_dw_Arc_DWFloorC12";
        }
        return false;
    }

    constexpr bool is_floor_material(std::wstring_view path)
    {
        return path == L"/Game/Zaps/dw/uasset/Materials/MI_dw_Arc_FloorC_Top.MI_dw_Arc_FloorC_Top" ||
               path == L"/Game/Zaps/dw/uasset/Materials/M_dw_MirrorFloor.M_dw_MirrorFloor";
    }
} // namespace kh3ap::kh02_mirror_lighting
