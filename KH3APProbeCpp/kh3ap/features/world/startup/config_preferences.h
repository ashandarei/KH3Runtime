#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace kh3ap::config_preferences
{
    // Config rows 0..20. The menu packs its toggles into the first three
    // bytes. Combo Cam and the two gamepad sliders have their own bytes.
    inline constexpr uint32_t menu_mask = 0x0bfdff;

    struct Preferences
    {
        uint32_t flags{};
        uint8_t combo_cam{};
        uint8_t horizontal{};
        uint8_t vertical{};

        auto operator==(const Preferences&) const -> bool = default;
        constexpr bool valid() const
        {
            return !(flags & ~menu_mask) && combo_cam <= 2 &&
                   horizontal >= 1 && horizontal <= 100 && vertical >= 1 && vertical <= 100;
        }
    };

    // Only the prefix of the 32-byte native Config record. Leave unrelated
    // bits, the PC settings mirror at +4, and the rest of the record alone.
    struct MenuFields
    {
        uint8_t low, middle, high, combo_cam, pc_setting, horizontal, vertical;

        constexpr auto preferences() const -> Preferences
        {
            const uint32_t bits = low | (middle << 8) | (high << 16);
            return {bits & menu_mask, combo_cam, horizontal, vertical};
        }

        constexpr void apply(Preferences value)
        {
            low = static_cast<uint8_t>(value.flags);
            middle = static_cast<uint8_t>((middle & ~(menu_mask >> 8)) | (value.flags >> 8));
            high = static_cast<uint8_t>((high & ~(menu_mask >> 16)) | (value.flags >> 16));
            combo_cam = value.combo_cam;
            horizontal = value.horizontal;
            vertical = value.vertical;
        }
    };
    static_assert(sizeof(MenuFields) == 7);

    struct Profile
    {
        Preferences saved;
        std::map<std::string, Preferences> seeds;
        auto encode() const -> std::string;
        static auto decode(std::string_view text) -> std::optional<Profile>;

        // A slot load replaces the live Config record. Keep a seed-local copy
        // so later launches never import newer preferences from another seed.
        auto begin(const std::string& seed_slot) -> std::pair<Preferences, bool>
        {
            const auto [it, first] = seeds.try_emplace(seed_slot, saved);
            return {it->second, first};
        }
    };
}
