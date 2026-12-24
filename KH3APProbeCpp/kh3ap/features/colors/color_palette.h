#pragma once

#include "kh3ap/features/colors/color_service.h"

#include <cstdint>
#include <string_view>

namespace kh3ap
{
    // An RGB triple as the material setters want it. Not FLinearColor:
    // these values are written into FVector parameters and routinely
    // exceed 1.0, so nothing here clamps.
    struct DerivedColor
    {
        float r{};
        float g{};
        float b{};
    };

    // Linear material multipliers. Keep blue very low in the two fabric
    // colours so cool lighting does not turn red pink or green cyan.
    struct HolidaySwatch
    {
        float hue;
        float saturation;
        [[nodiscard]] auto rgb() const -> DerivedColor;
    };
    inline constexpr HolidaySwatch holiday_colors[]{
        {359.5f, 0.995f}, {121.0f, 0.994f}, {34.0f, 0.96f}, {36.0f, 0.055f}};
    inline constexpr float garment_hue_step = 137.507764f;
    inline constexpr size_t holly = 0;
    inline constexpr size_t pine = 1;
    inline constexpr size_t gold = 2;
    inline constexpr size_t snow = 3;

    // Colours are a pure function of (seed, character, parameter), so the
    // same seed reproduces the same party on every load with no save slot
    // and no generator actor involved.
    [[nodiscard]] auto hash_color_inputs(
            std::wstring_view seed,
            std::wstring_view character_key,
            std::wstring_view parameter_name) -> uint64_t;

    [[nodiscard]] auto hsv_to_rgb(float hue, float saturation, float value) -> DerivedColor;

    // Rescales a colour so its brightest channel lands on `gain`, keeping
    // hue and the ratios between channels. `gain` above 1.0 is normal and
    // intended - see the implementation for why 1.0 is not a limit.
    [[nodiscard]] auto at_gain(const DerivedColor& color, float gain) -> DerivedColor;

    // Multiplies every channel by `gain`, keeping the palette's deliberate
    // per-material brightness differences instead of flattening them onto
    // a common peak the way at_gain does.
    [[nodiscard]] auto scaled_by(const DerivedColor& color, float gain) -> DerivedColor;

    [[nodiscard]] auto wrap_hue(float hue) -> float;

    // A small deterministic offset drawn from `hash`, so two characters
    // sharing a base hue still differ in saturation and value.
    [[nodiscard]] auto jitter(uint64_t hash, int shift, float scale) -> float;

    [[nodiscard]] auto derive_color(
            std::wstring_view seed,
            std::wstring_view character_key,
            std::wstring_view parameter_name) -> DerivedColor;

    // derive_color at full saturation and value, for the multipliers that
    // cover an entire surface and have no headroom to spend.
    [[nodiscard]] auto derive_color_forced(
            std::wstring_view seed,
            std::wstring_view character_key,
            std::wstring_view parameter_name) -> DerivedColor;

    // The parameters one character or weapon drives, as one set, so the
    // harmony modes can relate them to each other rather than each call
    // site deriving its own value in isolation.
    struct CharacterPalette
    {
        bool christmas{};
        DerivedColor nuno{};
        DerivedColor leather{};
        DerivedColor metal{};
        DerivedColor custom{};
        DerivedColor hair{};
        DerivedColor hair_point_end{};
        DerivedColor hair_ss{};
        DerivedColor base{};
        DerivedColor paint{};
        DerivedColor paint2{};
        DerivedColor paint3{};
        DerivedColor base_forced{};
        DerivedColor base_soft{};
    };

    // `hue_offset` rotates the whole Coordinated palette, so a caller
    // painting several slots can guarantee they land on different hues.
    [[nodiscard]] auto build_palette(
            std::wstring_view seed,
            std::wstring_view character_key,
            RuntimeColorHarmonyMode mode,
            float hue_offset = 0.0f) -> CharacterPalette;

    // Which entry of a palette a parameter is driven from. Shared by the
    // character and weapon tables: the slots describe roles (fabric,
    // metal, subsurface, ...), not a particular shader's names.
    enum class PaletteSlot : uint8_t
    {
        Nuno, Leather, Metal, Custom,
        Hair, HairTips, HairSS,
        Base, BaseForced, BaseSoft,
        Paint, Paint2, Paint3,
    };

    [[nodiscard]] auto palette_color(const CharacterPalette& palette, PaletteSlot slot) -> DerivedColor;

    // One row of a parameter table: the shader parameter name, the palette
    // entry it is driven from, and whether it wants the colour flattened
    // onto its peak first.
    struct ParameterBinding
    {
        std::wstring_view name;
        PaletteSlot slot;
        bool full_value{false};
    };
}
