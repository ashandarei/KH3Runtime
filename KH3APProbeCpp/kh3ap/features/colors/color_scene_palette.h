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

    inline auto holiday_surface(std::wstring_view seed, std::wstring_view material,
                                std::wstring_view name) -> size_t
    {
        // Group diffuse multipliers by source. Independent colours on layered
        // multipliers can cancel each other and turn the surface black.
        std::wstring key{material.substr(material.find_last_of(L'/') + 1)};
        const auto asset_size = key.size();
        key.append(L"_").append(name);
        for (auto& ch : key)
        {
            if (ch >= L'A' && ch <= L'Z')
            {
                ch = static_cast<wchar_t>(ch + (L'a' - L'A'));
            }
        }
        const auto contains = [&](std::wstring_view token) { return key.find(token) != std::wstring::npos; };
        // GoA has six world portals on each side of the final portal (01).
        // Start and end in green beside the red entrance across from it.
        constexpr std::array<std::wstring_view, 13> garden_ring{
            L"12", L"10", L"08", L"06", L"04", L"02", L"01",
            L"03", L"05", L"07", L"09", L"11", L"13"};
        const std::wstring_view asset{key.data(), asset_size};
        for (const std::wstring_view prefix : {L"emissive_portal", L"portalmark"})
        {
            if (const auto pos = asset.find(prefix); pos != std::wstring_view::npos)
            {
                const auto digit = asset.find_first_of(L"0123456789", pos + prefix.size());
                if (digit != std::wstring_view::npos)
                {
                    const auto end = asset.find_first_not_of(L"0123456789", digit);
                    const auto id = asset.substr(digit, end - digit);
                    const auto slot = std::ranges::find(garden_ring, id);
                    if (slot != garden_ring.end())
                    {
                        return (slot - garden_ring.begin()) % 2 == 0 ? pine : holly;
                    }
                    return (id.back() - L'0') % 2 ? holly : pine;
                }
            }
        }
        if (contains(L"emiss") || contains(L"light") || contains(L"lamp") || contains(L"gold"))
        {
            return gold;
        }
        if (contains(L"snow") || contains(L"ice_") || contains(L"cloud") || contains(L"foam") ||
            contains(L"floor") || contains(L"stairs") || contains(L"stone") || contains(L"wall"))
        {
            return snow;
        }
        if (contains(L"leaf") || contains(L"leaves") || contains(L"grass") || contains(L"foliage") ||
            contains(L"pillar"))
        {
            return pine;
        }
        if (contains(L"door") || contains(L"gate") || contains(L"ribbon") || contains(L"roof"))
        {
            return holly;
        }
        constexpr std::array choices{holly, pine, holly, pine, gold, snow};
        const auto hash = hash_color_inputs(seed, material, L"Christmas");
        return choices[(hash >> 24) % choices.size()];
    }

    inline auto recolor(std::wstring_view seed, std::wstring_view material, std::wstring_view name,
                        const Vector& original, bool christmas = false) -> std::optional<Vector>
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
        if (christmas)
        {
            // The Garden's 0_Diffuse_Hue vectors are neutral RGB multipliers
            // (1,1,1 or 2,2,2). Actual HSB offsets cannot set an absolute hue.
            if (name.ends_with(L"_HSB") || (name.ends_with(L"_Hue") && name != L"0_Diffuse_Hue"))
            {
                return std::nullopt;
            }
            const auto index = holiday_surface(seed, material, name);
            const auto rgb = holiday_colors[index].rgb();
            // Leave a little headroom in dark channels to retain texture detail.
            const auto tint = [peak](float channel) { return peak * (0.035f + channel); };
            return Vector{tint(rgb.r), tint(rgb.g), tint(rgb.b), original[3]};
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
