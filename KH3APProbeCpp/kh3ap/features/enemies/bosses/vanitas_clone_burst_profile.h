#pragma once

#include "kh3ap/core/platform/game_build.h"
#include <array>
#include <cstring>

namespace kh3ap::vanitas_clone_burst
{
    enum class CenterUse { initial_radius, destination, movement_radius };

    struct CenterSite
    {
        CenterUse use;
        uintptr_t rva;
        std::array<uint8_t, 16> signature;

        bool matches(const uint8_t* image) const
        {
            return std::memcmp(image + rva - 7, signature.data(), signature.size()) == 0;
        }
    };

    // TresAttack10_e_ex360_KBRCloneBurst's update, immediately before it
    // stores the initial radius, consumes the XY destination, or compares radii.
    using CenterSites = std::array<CenterSite, 3>;
    inline constexpr CenterSites egs_sites{{
        {CenterUse::initial_radius, 0xdb586f,
         {0x0f, 0x57, 0xc0, 0xf3, 0x0f, 0x51, 0xc1, 0xf3,
          0x0f, 0x11, 0x86, 0x1c, 0x02, 0x00, 0x00, 0x48}},
        {CenterUse::destination, 0xdb595c,
         {0x0f, 0x10, 0x05, 0x38, 0x87, 0xf7, 0x08, 0x49,
          0x8b, 0x07, 0xf3, 0x0f, 0x11, 0x7c, 0x24, 0x40}},
        {CenterUse::movement_radius, 0xdb5e73,
         {0x0f, 0x58, 0xc8, 0xf3, 0x0f, 0x51, 0xd1, 0x0f,
          0x2f, 0x96, 0x1c, 0x02, 0x00, 0x00, 0x76, 0x0c}},
    }};
    inline constexpr CenterSites steam_sites{{
        {CenterUse::initial_radius, 0xb672a9,
         {0x0f, 0x57, 0xc0, 0xf3, 0x0f, 0x51, 0xc1, 0xf3,
          0x0f, 0x11, 0x87, 0x1c, 0x02, 0x00, 0x00, 0x48}},
        {CenterUse::destination, 0xb672f0,
         {0x08, 0xff, 0x90, 0xb8, 0x06, 0x00, 0x00, 0x0f,
          0x14, 0xf7, 0x48, 0x8d, 0x54, 0x24, 0x50, 0x49}},
        {CenterUse::movement_radius, 0xb67584,
         {0x0f, 0x57, 0xc0, 0xf3, 0x0f, 0x51, 0xc1, 0x0f,
          0x2f, 0x87, 0x1c, 0x02, 0x00, 0x00, 0x76, 0x0b}},
    }};

    constexpr auto center_sites(native_build::Build build) -> const CenterSites*
    {
        switch (build)
        {
        case native_build::Build::Egs: return &egs_sites;
        case native_build::Build::Steam: return &steam_sites;
        default: return nullptr;
        }
    }
}
