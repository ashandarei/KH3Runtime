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
    static_assert(!christmas_date(11, 24) && !christmas_date(12, 23));
    static_assert(christmas_date(12, 24) && christmas_date(12, 25));
    static_assert(!christmas_date(12, 26) && !christmas_date(1, 25));
    static_assert(!christmas_colors(color_harmony(ColorRandomizationMode::Off, true)));
    for (auto mode : {ColorRandomizationMode::Coordinated, ColorRandomizationMode::Wild,
                      ColorRandomizationMode::Chaos})
    {
        assert(christmas_colors(color_harmony(mode, true)));
        assert(!christmas_colors(color_harmony(mode, false)));
        assert(wild_colors(color_harmony(mode, true)) == wild_colors(color_harmony(mode, false)));
    }
    const Vector source{0.6f, 0.7f, 0.8f, 0.25f};
    const auto tint = recolor(L"seed", L"wall", L"Base Color", source);
    assert(tint && (*tint)[3] == source[3]);
    assert(tint == recolor(L"seed", L"wall", L"Base Color", source));
    assert(tint != recolor(L"seed#reroll1", L"wall", L"Base Color", source));
    assert(!recolor(L"seed", L"wall", L"Color", Vector{}));
    const auto hsb = recolor(L"seed", L"wall", L"1_Diffuse_HSB", source);
    assert(hsb && (*hsb)[0] < 1.f && (*hsb)[1] == 0.9f && (*hsb)[2] == source[2] && (*hsb)[3] == source[3]);
    assert(!recolor(L"seed", L"wall", L"1_Diffuse_HSB", source, true));
    const auto red_frame = recolor(L"seed", L"MI_Generic_Emissive_Portal02", L"0_Diffuse_Hue", source, true);
    const auto green_frame = recolor(L"seed", L"MI_Generic_Emissive_Portal01", L"0_Diffuse_Hue", source, true);
    assert(red_frame && (*red_frame)[0] > 10 * (*red_frame)[1]);
    assert(green_frame && (*green_frame)[1] > 10 * (*green_frame)[0]);
    // Walk from the red entrance past all 13 frames, including the final door.
    size_t previous = holly;
    for (const std::wstring id : {L"12", L"10", L"08", L"06", L"04", L"02", L"01",
                                  L"03", L"05", L"07", L"09", L"11", L"13"})
    {
        const auto frame = L"MI_Generic_Emissive_Portal" + id;
        const auto mark = L"MI_rg_Arc_PortalMark" + (id == L"05" ? L"A" + id : id);
        const auto color = holiday_surface(L"seed", frame + L"." + frame, L"0_Diffuse_Hue");
        assert(color == (previous == holly ? pine : holly));
        assert(holiday_surface(L"other", mark, L"8_Emissive_Color") == color);
        previous = color;
    }
    assert(previous == pine);
    const auto festive = recolor(L"seed", L"wall", L"Base Color", source, true);
    assert(festive && (*festive)[3] == source[3]);
    assert(festive == recolor(L"seed", L"wall", L"ColorMulti", source, true));
    const auto snowy = recolor(L"seed", L"M_Snow", L"Color", source, true);
    const auto lamp = recolor(L"seed", L"lamp", L"Color", source, true);
    const auto leaf = recolor(L"seed", L"leaf", L"Color", source, true);
    assert(snowy && std::abs((*snowy)[0] - (*snowy)[2]) < 0.06f);
    assert(lamp && (*lamp)[0] > (*lamp)[1] && (*lamp)[1] > (*lamp)[2]);
    assert(leaf && (*leaf)[1] > 10 * (*leaf)[2] && (*leaf)[1] > 10 * (*leaf)[0]);
    assert(!recolor(L"seed", L"wall", L"Color", Vector{}, true));
    const auto shadows = gain(L"seed", L"room", L"ColorGainShadows");
    assert(shadows != gain(L"seed", L"room", L"ColorGainHighlights"));
    assert(shadows[3] == 1.0f);
    constexpr std::array slots{PaletteSlot::Nuno, PaletteSlot::Leather,
        PaletteSlot::Metal, PaletteSlot::Custom, PaletteSlot::Hair,
        PaletteSlot::HairTips, PaletteSlot::HairSS, PaletteSlot::Base,
        PaletteSlot::BaseForced, PaletteSlot::BaseSoft, PaletteSlot::Paint,
        PaletteSlot::Paint2, PaletteSlot::Paint3};
    for (auto mode : {RuntimeColorHarmonyMode::Coordinated, RuntimeColorHarmonyMode::Wild,
                      RuntimeColorHarmonyMode::ChristmasCoordinated, RuntimeColorHarmonyMode::ChristmasWild})
    {
        for (int seed = 0; seed < 1000; ++seed)
        {
            auto identity = std::to_wstring(seed);
            auto first = build_palette(identity, L"p_ex001", mode);
            auto repeated = build_palette(identity, L"p_ex001", mode);
            assert(first.christmas == christmas_colors(mode));
            if (first.christmas)
            {
                const bool red = first.nuno.r > 0.95f;
                assert((red ? first.leather.g : first.leather.r) > 0.95f);
                assert((red ? first.nuno.g : first.nuno.r) < 0.05f);
                assert(first.nuno.b < 0.03f && first.leather.b < 0.03f);
                assert(first.hair.r == first.hair_ss.r && first.hair.g == first.hair_ss.g &&
                       first.hair.b == first.hair_ss.b);
                const auto next = build_palette(identity, L"p_ex001", mode, garment_hue_step);
                assert(next.nuno.r == first.leather.r && next.nuno.g == first.leather.g);
            }
            for (auto slot : slots)
            {
                auto a = palette_color(first, slot), b = palette_color(repeated, slot);
                assert(a.r == b.r && a.g == b.g && a.b == b.b);
                if (christmas_colors(mode))
                {
                    assert(std::ranges::any_of(holiday_colors, [&](const auto& color)
                    {
                        const auto rgb = color.rgb();
                        return rgb.r == a.r && rgb.g == a.g && rgb.b == a.b;
                    }));
                }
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
    std::cout << "Color palette tests passed (4000 palettes)\n";
}
