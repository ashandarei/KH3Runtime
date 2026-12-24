#pragma once
#include <cstdint>
#include <set>
#include <map>
#include <algorithm>
#include <string>
#include <vector>

namespace kh3ap
{
    enum class MapIconOption : uint32_t
    {
        Chests = 1,
        Emblems = 2,
        Ingredients = 4,
        Minimap = 8,
        LargeMap = 16,
        LockedChests = 32
    };
    inline constexpr uint32_t map_marker_options =
        static_cast<uint32_t>(MapIconOption::Chests) |
        static_cast<uint32_t>(MapIconOption::Emblems) |
        static_cast<uint32_t>(MapIconOption::Ingredients);
    inline constexpr uint32_t map_icon_mask =
        map_marker_options | static_cast<uint32_t>(MapIconOption::Minimap) |
        static_cast<uint32_t>(MapIconOption::LargeMap) |
        static_cast<uint32_t>(MapIconOption::LockedChests);
    enum class MapIconMode : uint32_t { Off, On, Auto };
    // Low bits control visibility. The matching high bits select seed filtering.
    inline constexpr unsigned map_auto_shift = 8;
    inline constexpr uint32_t map_auto_mask =
        map_icon_mask & ~static_cast<uint32_t>(MapIconOption::LockedChests);
    inline constexpr uint32_t map_icon_defaults = map_icon_mask | (map_auto_mask << map_auto_shift);

    inline constexpr auto map_icon_enabled(uint32_t options, MapIconOption option) -> bool
    {
        return (options & static_cast<uint32_t>(option)) != 0;
    }
    inline constexpr auto map_icon_mode(uint32_t options, MapIconOption option) -> MapIconMode
    {
        if (!map_icon_enabled(options, option))
        {
            return MapIconMode::Off;
        }
        return map_icon_enabled(options >> map_auto_shift, option) ? MapIconMode::Auto : MapIconMode::On;
    }

    inline constexpr auto with_map_icon_mode(uint32_t options, MapIconOption option, MapIconMode mode)
        -> uint32_t
    {
        const auto bit = static_cast<uint32_t>(option);
        const auto automatic = bit << map_auto_shift;
        options &= ~(bit | automatic);
        if (mode != MapIconMode::Off)
        {
            options |= bit;
        }
        if (mode == MapIconMode::Auto)
        {
            options |= automatic;
        }
        return options;
    }

    inline constexpr bool filter_map_icons(uint32_t options, MapIconOption map, MapIconOption category)
    {
        return map_icon_mode(options, map) == MapIconMode::Auto &&
               map_icon_mode(options, category) == MapIconMode::Auto;
    }

    struct AutoMapChecks
    {
        std::set<std::wstring> chests;
        int64_t emblem_target{};
        // An empty list represents a spot check. Item checks share possible drops.
        std::map<std::wstring, std::vector<std::wstring>> ingredients;

        // Apply before either map's visibility override. Keep the saved choice
        // on Auto so the menu still reflects the player's preference.
        [[nodiscard]] uint32_t visible_options(uint32_t options) const
        {
            if (ingredients.empty() && map_icon_mode(options, MapIconOption::Ingredients) == MapIconMode::Auto)
            {
                return with_map_icon_mode(options, MapIconOption::Ingredients, MapIconMode::Off);
            }
            return options;
        }

        bool ingredient_needed(const std::wstring& spot, const std::set<std::wstring>& acquired) const
        {
            const auto found = ingredients.find(spot);
            if (found == ingredients.end())
            {
                return false;
            }
            const auto& drops = found->second;
            return drops.empty() || std::any_of(drops.begin(), drops.end(), [&](const auto& item)
            {
                return !acquired.contains(item);
            });
        }

        bool emblems_needed(int photos, const std::vector<int32_t>& milestones) const
        {
            return photos < emblem_target &&
                   std::none_of(milestones.begin(), milestones.end(),
                                [&](int32_t count) { return count >= emblem_target; });
        }
    };

    // Own the complete R2 cycle even if a menu or map closes during the press.
    class MapIconInput
    {
        std::set<int> held_;

    public:
        auto route(int controller, int event, bool eligible, bool& toggle) -> bool
        {
            toggle = false;
            if (held_.contains(controller))
            {
                if (event == 1)
                {
                    held_.erase(controller);
                }
                return true;
            }
            if (event != 0 || !eligible)
            {
                return false;
            }
            held_.insert(controller);
            toggle = true;
            return true;
        }
    };
    // Defer single-trigger zoom until release, allowing an overlapping L2/R2 chord.
    // Keep owned releases captured through map/menu closure and require both up
    // before another chord; different controllers never combine their triggers.
    class MapTriggerInput
    {
        struct Hold
        {
            unsigned held{};
            bool chord{}, cancelled{};
        };
        std::map<int, Hold> controllers_;

    public:
        void cancel_pending()
        {
            for (auto& [id, h] : controllers_)
            {
                h.cancelled = true;
            }
        }
        bool route(int controller, int direction, int event, bool eligible, int& zoom, bool& toggle)
        {
            zoom = 0;
            toggle = false;
            if (direction != -1 && direction != 1)
            {
                return false;
            }
            const unsigned bit = direction < 0 ? 1u : 2u;
            auto it = controllers_.find(controller);
            if (it != controllers_.end())
            {
                auto& h = it->second;
                if (!eligible)
                {
                    h.cancelled = true;
                }
                if (h.held & bit)
                {
                    if (event == 1)
                    {
                        if (!h.chord && !h.cancelled && eligible)
                        {
                            zoom = direction;
                        }
                        h.held &= ~bit;
                        if (!h.held)
                        {
                            controllers_.erase(it);
                        }
                    }
                    return true;
                }
                if (event == 0 && eligible)
                {
                    h.held |= bit;
                    if (!h.chord && !h.cancelled)
                    {
                        h.chord = true;
                        toggle = true;
                    }
                    return true;
                }
            }
            if (event != 0 || !eligible)
            {
                return false;
            }
            controllers_[controller] = {bit, false, false};
            return true;
        }
    };

} // namespace kh3ap
