#pragma once

#include "kh3ap/features/colors/color_palette.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>

namespace kh3ap::scene_palette
{
    using Vector = std::array<float, 4>;

    // A vector may encode a UV transform, a mask channel, or even a bone
    // position. Only drive colour controls, including KH3's map-specific HSBs.
    inline auto color_parameter(std::wstring_view name) -> bool
    {
        std::wstring key{name};
        for (auto& ch : key)
        {
            if (ch >= L'A' && ch <= L'Z')
            {
                ch = static_cast<wchar_t>(ch + (L'a' - L'A'));
            }
        }
        for (const auto token : {L"channel", L"mask", L"uv", L"offset", L"position", L"direction",
                                 L"axis", L"scale", L"index", L"selector", L"texture"})
        {
            if (key.find(token) != std::wstring::npos)
            {
                return false;
            }
        }
        return key.find(L"color") != std::wstring::npos || key.ends_with(L"tint") ||
               key.ends_with(L"_col") || key.ends_with(L"_diffuse_hsb") ||
               key.ends_with(L"_diffuse_hue") || key == L"0_diffuse_coloer" ||
               key == L"basecolmult";
    }

    inline auto recolor(std::wstring_view seed, std::wstring_view material, std::wstring_view name,
                        const Vector& original) -> std::optional<Vector>
    {
        if (!std::ranges::all_of(original,
                                 [](float v)
                                 {
                                     return std::isfinite(v);
                                 }))
        {
            return std::nullopt;
        }
        const float peak = std::max({original[0], original[1], original[2]});
        // Missing parameters return zero. Preserve black, including inactive glows.
        if (peak <= 0.0f || std::min({original[0], original[1], original[2]}) < 0.0f)
        {
            return std::nullopt;
        }
        const float hue = static_cast<float>(hash_color_inputs(seed, material, name) % 360);
        if (name.ends_with(L"_HSB") || name.ends_with(L"_Hue"))
        {
            return Vector{hue / 360.0f, 0.9f, std::clamp(original[2], 0.45f, 1.5f), original[3]};
        }
        const auto rgb = scaled_by(hsv_to_rgb(hue, 0.93f, 1.0f), peak * 1.25f);
        return Vector{rgb.r, rgb.g, rgb.b, original[3]};
    }

    inline auto gain(std::wstring_view seed, std::wstring_view room, std::wstring_view field)
        -> Vector
    {
        // Different hues for dark, middle and bright surfaces. Keep all channels
        // visible and leave the master multiplier neutral.
        const auto color = derive_color_forced(seed, room, field);
        return {0.58f + 0.92f * color.r, 0.58f + 0.92f * color.g, 0.58f + 0.92f * color.b, 1.0f};
    }
} // namespace kh3ap::scene_palette
