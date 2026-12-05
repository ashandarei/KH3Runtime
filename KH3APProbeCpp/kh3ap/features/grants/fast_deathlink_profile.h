#pragma once

#include "kh3ap/core/platform/game_build.h"
#include <array>
#include <cstring>

namespace kh3ap::fast_deathlink
{
    struct GameOverProfile
    {
        uintptr_t update;
        std::array<uint8_t, 23> entry;
        uintptr_t start_menu_wait;
        uintptr_t fade_out;
        uintptr_t fade_in;

        bool matches(const uint8_t* image) const
        {
            constexpr uint8_t wait_store[]{0xc7, 0x87, 0x18, 0x02, 0, 0, 0, 0, 0x80, 0x3f};
            return std::memcmp(image + update, entry.data(), entry.size()) == 0 &&
                   std::memcmp(image + start_menu_wait, wait_store, sizeof(wait_store)) == 0 &&
                   matches_fade(image + fade_out, 2) && matches_fade(image + fade_in, 1);
        }

    private:
        static bool matches_fade(const uint8_t* setter, uint8_t command)
        {
            // Both retail setters write the layer command, duration and delay here.
            // The Steam linker placed the fade-in entry before the fade-out entry.
            const uint8_t writes[]{
                0xc7, 0x84, 0xd1, 0xd8, 0x07, 0, 0, command, 0, 0, 0,
                0xf3, 0x0f, 0x11, 0x84, 0xd1, 0xe4, 0x07, 0, 0,
                0xf3, 0x0f, 0x10, 0x44, 0x24, 0x30, 0xf3, 0x0f, 0x5f, 0xc1,
                0xf3, 0x0f, 0x11, 0x84, 0xd1, 0xe8, 0x07, 0, 0, 0xc3};
            return std::memcmp(setter + 0x67, writes, sizeof(writes)) == 0;
        }
    };

    inline constexpr GameOverProfile egs_game_over{
        0x111d500, {0x48, 0x8b, 0xc4, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
                    0x48, 0x8d, 0x68, 0xc8, 0x48, 0x81, 0xec, 0x10, 0x01, 0x00, 0x00},
        0x111e4a6, 0x18837b0, 0x1883840};
    inline constexpr GameOverProfile steam_game_over{
        0xead210, {0x48, 0x8b, 0xc4, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
                   0x48, 0x8d, 0x68, 0xb8, 0x48, 0x81, 0xec, 0x20, 0x01, 0x00, 0x00},
        0xeade87, 0x1528270, 0x15281e0};

    constexpr auto game_over_profile(native_build::Build build) -> const GameOverProfile*
    {
        switch (build)
        {
        case native_build::Build::Egs: return &egs_game_over;
        case native_build::Build::Steam: return &steam_game_over;
        default: return nullptr;
        }
    }
}
