#include "kh3ap/features/colors/color_palette.h"
#include "kh3ap/features/colors/color_scene_palette.h"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>

int main()
{
    using namespace kh3ap;
    using namespace scene_palette;
    for (auto name : {L"Base Color", L"Emissive Color", L"0_Diffuse_Hue", L"1a_Diffuse_HSB", L"SkyColor"})
        assert(color_parameter(name));
    for (auto name : {L"UV_Repeat", L"ColorMaskChannel", L"atama_WP", L"ColorOffset", L"ActorScale"})
        assert(!color_parameter(name));
    const Vector source{0.6f, 0.7f, 0.8f, 0.25f};
    const auto tint = recolor(L"seed", L"wall", L"Base Color", source);
    assert(tint && (*tint)[3] == source[3]);
    assert(tint == recolor(L"seed", L"wall", L"Base Color", source));
    assert(tint != recolor(L"seed#reroll1", L"wall", L"Base Color", source));
    assert(!recolor(L"seed", L"wall", L"Color", Vector{}));
    const auto hsb = recolor(L"seed", L"wall", L"1_Diffuse_HSB", source);
    assert(hsb && (*hsb)[0] < 1.f && (*hsb)[1] == 0.9f && (*hsb)[2] == source[2] && (*hsb)[3] == source[3]);
    const auto shadows = gain(L"seed", L"room", L"ColorGainShadows");
    assert(shadows != gain(L"seed", L"room", L"ColorGainHighlights"));
    assert(shadows[3] == 1.0f);
    constexpr std::array slots{PaletteSlot::Nuno, PaletteSlot::Leather,
        PaletteSlot::Metal, PaletteSlot::Custom, PaletteSlot::Hair,
        PaletteSlot::HairTips, PaletteSlot::HairSS, PaletteSlot::Base,
        PaletteSlot::BaseForced, PaletteSlot::BaseSoft, PaletteSlot::Paint,
        PaletteSlot::Paint2, PaletteSlot::Paint3};
    for (auto mode : {RuntimeColorHarmonyMode::Coordinated, RuntimeColorHarmonyMode::Wild})
    {
        for (int seed = 0; seed < 1000; ++seed)
        {
            auto identity = std::to_wstring(seed);
            auto first = build_palette(identity, L"p_ex001", mode);
            auto repeated = build_palette(identity, L"p_ex001", mode);
            for (auto slot : slots)
            {
                auto a = palette_color(first, slot), b = palette_color(repeated, slot);
                assert(a.r == b.r && a.g == b.g && a.b == b.b);
                for (float channel : {a.r, a.g, a.b})
                    assert(std::isfinite(channel) && channel >= 0 && channel <= 1);
            }
        }
    }
    auto a = build_palette(L"seed", L"p_ex001", RuntimeColorHarmonyMode::Coordinated);
    auto b = build_palette(L"seed#reroll1", L"p_ex001", RuntimeColorHarmonyMode::Coordinated);
    assert(a.nuno.r != b.nuno.r || a.nuno.g != b.nuno.g || a.nuno.b != b.nuno.b);
    auto lifted = at_gain({0.2f, 0.4f, 0.1f}, 2.0f);
    assert(lifted.r == 1.0f && lifted.g == 2.0f && lifted.b == 0.5f);
    std::cout << "Color palette tests passed (2000 palettes)\n";
}
