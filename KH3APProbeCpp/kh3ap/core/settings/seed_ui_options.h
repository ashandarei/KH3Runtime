#pragma once
#include "kh3ap/bridge/serialization/json_fields.h"
#include "kh3ap/core/settings/seed_gameplay_options.h"
#include "kh3ap/features/ui/map_overlay/map_icon_options.h"
#include <array>
#include <cstddef>
#include <utility>

namespace kh3ap {
    namespace seed_ui_limits
    {
        inline constexpr int minimum_battle_offset = -3;
        inline constexpr int maximum_contiguous_battle_offset = 5;
        inline constexpr int bonus_battle_offset = 10;
        inline constexpr int maximum_mom_play_style = 2;
        inline constexpr int maximum_mom_starting_item = 3;
        inline constexpr int maximum_mom_party = 3;
        inline constexpr std::array maximum_mom_values{
            maximum_mom_play_style, maximum_mom_starting_item, maximum_mom_party};
    } // namespace seed_ui_limits

inline auto read_map_icon_modes(const JsonObject& source, uint32_t options) -> uint32_t
{
    for (const auto& [key, option] : std::array{
            std::pair{"map_chest_icons", MapIconOption::Chests},
            std::pair{"map_emblem_icons", MapIconOption::Emblems},
            std::pair{"map_ingredient_icons", MapIconOption::Ingredients},
            std::pair{"minimap_icons", MapIconOption::Minimap},
            std::pair{"large_map_icons", MapIconOption::LargeMap}})
    {
        const auto value = source.int64_field(key);
        if (value && *value >= 0 && *value <= static_cast<int64_t>(MapIconMode::Auto))
        {
            options = with_map_icon_mode(options, option, static_cast<MapIconMode>(*value));
        }
    }
    return options;
}

inline auto read_auto_map_checks(const JsonObject& source) -> AutoMapChecks
{
    AutoMapChecks result;
    const auto chests = source.string_array_field("chests");
    result.chests.insert(chests.begin(), chests.end());
    result.emblem_target = source.int64_field("emblem_target").value_or(0);
    for (const auto& row : source.objects_field("ingredients"))
    {
        if (const auto id = row.string_field("id"))
        {
            result.ingredients.emplace(*id, row.string_array_field("drops"));
        }
    }
    return result;
}

struct RuntimeUiSeedDefaults {
    bool map_overlay_enabled{true};
    bool song_display{true};
    bool auto_equip_essential_abilities{true};
    bool auto_skip_cutscenes{};
    bool fast_death_link{};
    uint32_t map_icon_options{map_icon_defaults};
    int32_t battle_level_offset{};
    std::array<std::size_t, 4> mom{};
};
inline auto read_runtime_ui_seed_defaults(const JsonObject& slot) -> RuntimeUiSeedDefaults {
    RuntimeUiSeedDefaults result;
    result.map_overlay_enabled = slot.int64_field("map_overlay_enabled").value_or(1) != 0;
    result.song_display = slot.int64_field("song_display").value_or(1) != 0;
    result.fast_death_link = seed_bool_option(slot, "fast_death_link");
    result.auto_skip_cutscenes = seed_bool_option(slot, "auto_skip_cutscenes");
    result.auto_equip_essential_abilities = slot.int64_field("auto_equip_essential_abilities").value_or(1) != 0;
    result.map_icon_options = read_map_icon_modes(slot, result.map_icon_options);
    if (slot.int64_field("hide_locked_chest_icons").value_or(0) != 0)
        result.map_icon_options &= ~static_cast<uint32_t>(MapIconOption::LockedChests);
    const auto offset = slot.int64_field("battle_level_offset").value_or(0);
    if ((offset >= seed_ui_limits::minimum_battle_offset &&
         offset <= seed_ui_limits::maximum_contiguous_battle_offset) ||
        offset == seed_ui_limits::bonus_battle_offset)
    {
        result.battle_level_offset = static_cast<int32_t>(offset);
    }
    constexpr std::array keys{"melody_of_memory_play_style", "melody_of_memory_starting_item", "melody_of_memory_party"};
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const auto value = slot.int64_field(keys[i]).value_or(0);
        if (value >= 0 && value <= seed_ui_limits::maximum_mom_values[i])
        {
            result.mom[i] = static_cast<std::size_t>(value);
        }
    }
    return result;
}
// Saved menu choices override the seed, including explicit true/zero choices.
inline auto apply_saved_map_ui_options(const JsonObject& saved, RuntimeUiSeedDefaults defaults)
        -> RuntimeUiSeedDefaults {
    defaults.map_overlay_enabled = saved.bool_field("map_overlay_enabled").value_or(defaults.map_overlay_enabled);
    defaults.song_display = saved.bool_field("song_display").value_or(defaults.song_display);
    defaults.fast_death_link = saved.bool_field("fast_death_link").value_or(defaults.fast_death_link);
    defaults.auto_skip_cutscenes = saved.bool_field("auto_skip_cutscenes").value_or(defaults.auto_skip_cutscenes);
    defaults.auto_equip_essential_abilities = saved.bool_field("auto_equip_essential_abilities").value_or(defaults.auto_equip_essential_abilities);
    defaults.map_icon_options = read_map_icon_modes(saved, defaults.map_icon_options);
    if (const auto locked = saved.bool_field("map_locked_chest_icons"))
    {
        defaults.map_icon_options = with_map_icon_mode(defaults.map_icon_options,
            MapIconOption::LockedChests, *locked ? MapIconMode::On : MapIconMode::Off);
    }
    return defaults;
}
}
