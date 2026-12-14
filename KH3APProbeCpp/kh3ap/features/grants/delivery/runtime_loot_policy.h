#pragma once
#include "kh3ap/features/grants/delivery/item_delivery_catalog.h"
#include <map>
#include <set>
#include <string>

namespace kh3ap::runtime_loot
{
    struct Location
    {
        std::string name, item, recipient, type, source_id;
        bool foreign{}, always_on{};
        int64_t classification{};
    };

    // Archipelago JSONtoTextParser checks these flags in order for mixed items.
    inline auto item_color(int64_t flags) -> const char*
    {
        if (flags & 1) return "#AF99EF"; // Progression
        if (flags & 2) return "#6D8BE8"; // Useful
        if (flags & 4) return "#FA8072"; // Trap
        return "#00EEEE"; // Filler
    }

    inline auto banner_literal(std::string value) -> std::string
    {
        // Prevent player and item names from opening KH3 formatting tags.
        for (auto& c : value)
        {
            if (c == '<') c = '[';
            else if (c == '>') c = ']';
        }
        return value;
    }

    inline auto foreign_message(const Location& location, bool colored = false) -> std::string
    {
        if (!location.foreign || location.item.empty()) return {};
        const auto prefix = "AP: Found " + (location.recipient.empty() ? "" : location.recipient + "'s ");
        if (!colored) return prefix + location.item;
        return banner_literal(prefix) + "<color(" + item_color(location.classification) + ")>" +
               banner_literal(location.item) + "<color>";
    }
    struct Observation
    {
        std::string key, type, source, resolution, mapping;
        int64_t epoch{};
    };
    enum class Decision { ignored, duplicate, fresh, repeated };
    class Policy
    {
        std::map<std::string, int64_t> observed_epochs;
    public:
        std::set<std::string> checked;
        auto complete(const std::string& key, int64_t epoch) -> bool
        {
            if (!checked.insert(key).second) return false;
            observed_epochs[key] = epoch;
            return true;
        }
        auto observe(const Observation& event, const Location& location) -> Decision
        {
            if (event.key.empty() || location.type == "level_up" || location.type == "lucky_mark" || location.type == "treasure" ||
                (event.type != "event" && event.type != "vbonus" && event.type != "shop") ||
                (event.type == "event" && event.source == "UTresGameBlueprintLibrary::BP_TresGetItem" &&
                 event.resolution == "item_direct" && event.mapping == "resolved from slot_data.json event vanilla_item"))
                return Decision::ignored;
            if (complete(event.key, event.epoch)) return Decision::fresh;
            // Only a load/death/new-game event can make an observed reward a
            // rollback repair. Repeated callbacks in the same gameplay epoch
            // cannot become eligible just because time has passed.
            const auto prior = observed_epochs.find(event.key);
            if (location.always_on || (prior != observed_epochs.end() && prior->second == event.epoch))
                return Decision::duplicate;
            observed_epochs[event.key] = event.epoch;
            return Decision::repeated;
        }
    };
}
