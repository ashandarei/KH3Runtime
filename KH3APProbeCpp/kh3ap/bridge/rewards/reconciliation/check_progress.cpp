#include "kh3ap/bridge/rewards/reconciliation/check_progress.h"
#include "kh3ap/bridge/transport/bridge_channels.h"
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <stdexcept>

namespace kh3ap::reconciliation
{
    using namespace protocol;
    namespace
    {
        constexpr auto item_progression_mask = 1;
        constexpr auto item_skip_balancing_mask = 8;
        constexpr auto item_priority_mask = item_progression_mask | item_skip_balancing_mask;
        constexpr auto ingredient_items_mode = 1;
        constexpr auto ingredient_spots_mode = 2;
        constexpr std::array table_channels{
            channels::runtime_classic_kingdom_state,
            channels::runtime_olympus_coliseum_state,
            channels::runtime_space_checks,
            channels::runtime_minigame_rewards,
            channels::runtime_ingredient_state,
            channels::runtime_adversary_state,
            channels::runtime_workshop,
        };
    } // namespace
    auto CheckProgress::accepts(std::string_view channel) -> bool
    {
        return std::any_of(checkpoints.begin(), checkpoints.end(),
                           [channel](const auto& row)
                           {
                               return channel == row.channel;
                           }) ||
               std::find(table_channels.begin(), table_channels.end(), channel) !=
                   table_channels.end();
    }
    auto CheckProgress::configure(const Json& value) -> void
    {
        ingredient_mode =
            number(field(value, "ingredients"), number(field(value, "ingredient_checks"), 0));
        exclude_caribbean_ingredients =
            number(field(value, "exclude_caribbean_ingredients"), 0) == 1;
        adversary_checks = number(field(value, "adversary_checks"), 0) == 1;
        classic_mode = number(field(value, "classic_kingdom_checks"), 0);
        coliseum_mode = number(field(value, "olympus_coliseum_pool"), 0);
        const auto& bridge = field(value, "bridge");
        if (bridge.contains("locations"))
        {
            for (const auto& row : array(bridge["locations"]))
            {
                const auto key = text(field(row, "bridge_key"));
                const auto table = text(field(row, "source_table"));
                checks.locations[key] = {key, table, text(field(row, "source_id"))};
                if (auto condition = kh02_checks::condition(row))
                {
                    if (text(field(row, "type")) == "kh02_chest")
                    {
                        kh02_ap_chests.insert(utf8_to_wstring(
                            condition->id.substr(std::string_view{"Treasure:"}.size())));
                    }
                    kh02_check_conditions.push_back(std::move(*condition));
                }
                location_ids[key] = number(field(row, "ap_location_id"));
                const auto trigger = text(field(row, "trigger_bridge_key"));
                if (!trigger.empty() && !row.contains("required_item_ids"))
                {
                    extra_triggers[key] = trigger;
                }
                auto name = text(field(row, "location_description"));
                if (name.empty())
                {
                    name = text(field(row, "ap_location_name"));
                }
                const auto& classification = field(row, "assigned_item_classification");
                const auto classification_text = text(classification);
                locations[key] = {
                    .name = name,
                    .item = text(field(row, "assigned_item_name")),
                    .recipient = text(field(row, "assigned_item_player_name")),
                    .type = text(field(row, "type")),
                    .source_id = text(field(row, "source_id")),
                    .foreign = flag(field(row, "is_foreign_item")),
                    .priority =
                        classification.is_number()
                            ? (number(classification) & item_priority_mask) != 0
                            : classification_text.find("progression") != std::string::npos ||
                                  classification_text.find("advancement") != std::string::npos,
                    .always_on = text(field(row, "world")) == "Always On" ||
                                 name.starts_with("Always On - ")};
                progress_keys[{locations[key].type, locations[key].source_id}] = key;
                progress_keys[{locations[key].type, key}] = key;
                // Placed Melody chests share the chest completion channel and
                // checkpoint with ordinary treasure, while retaining their
                // melody_of_memory location type. Alias only placed chests
                // so both live progress and cold recovery resolve them.
                if (locations[key].type == "melody_of_memory" && table == "MusicChest" &&
                    number(field(row, "music_chest_placement_version")) == 1)
                {
                    progress_keys[{"treasure", locations[key].source_id}] = key;
                    progress_keys[{"treasure", key}] = key;
                }
            }
        }
        if (bridge.contains("conditional_checks"))
        {
            for (const auto& rule : array(bridge["conditional_checks"]))
            {
                const auto start = text(field(rule, "unless_start_option"));
                if (!start.empty() &&
                    (flag(field(value, start)) || number(field(value, start), 0) != 0))
                {
                    continue;
                }
                const auto target = number(field(rule, "ap_location_id"));
                for (const auto& [key, id] : location_ids)
                {
                    if (id == target)
                    {
                        std::vector<int64_t> required_items;
                        if (rule.contains("required_item_ids"))
                        {
                            for (const auto& item : array(rule["required_item_ids"]))
                            {
                                required_items.push_back(number(item));
                            }
                        }
                        conditional_checks.push_back({key, text(field(rule, "trigger_bridge_key")),
                                                      number(field(rule, "unless_item_id"), -1),
                                                      std::move(required_items)});
                    }
                }
            }
        }
    }
    auto CheckProgress::restore(const Json& j) -> void
    {
        for (const auto& key : array(field(j, "observed_checks")))
        {
            checks.observed.insert(text(key));
        }
        for (const auto& key : array(field(j, "completed_checks")))
        {
            if (!checks.locations.contains(text(key)))
            {
                throw std::runtime_error("invalid_completed_check");
            }
            checks.completed.insert(text(key));
            loot.checked.insert(text(key));
        }
        checks.goal = flag(field(j, "goal_complete"));
    }
    auto CheckProgress::resolve(bool catalog_loaded, const std::set<int64_t>& received_item_ids)
        -> std::set<std::string>
    {
        auto added = checks.resolve();
        for (const auto& [extra, trigger] : extra_triggers)
        {
            if (checks.completed.contains(trigger) && checks.completed.insert(extra).second)
            {
                added.insert(extra);
            }
        }
        if (catalog_loaded)
        {
            for (const auto& rule : conditional_checks)
            {
                if (!received_item_ids.contains(rule.unless_item) &&
                    checks.completed.contains(rule.trigger) &&
                    std::all_of(rule.required_items.begin(), rule.required_items.end(),
                                [&received_item_ids](int64_t item)
                                {
                                    return received_item_ids.contains(item);
                                }) &&
                    checks.completed.insert(rule.key).second)
                {
                    added.insert(rule.key);
                }
            }
        }
        return added;
    }
    auto CheckProgress::observe_kh02(const kh02_progress::SnapshotPtr& snapshot) -> void
    {
        for (const auto& condition : kh02_check_conditions)
        {
            if (kh02_checks::earned(snapshot, condition))
            {
                checks.observe("KH02", condition.id);
            }
        }
    }
    auto CheckProgress::observe_loot(const Json& event, const std::string& key, int64_t epoch)
        -> runtime_loot::Decision
    {
        const auto found = locations.find(key);
        if (found == locations.end())
        {
            return runtime_loot::Decision::ignored;
        }
        const auto decision = loot.observe({.key = key,
                                            .type = text(field(event, "type")),
                                            .source = text(field(event, "source")),
                                            .resolution = text(field(event, "resolution_kind")),
                                            .mapping = text(field(event, "mapping_reason")),
                                            .epoch = epoch},
                                           found->second);
        if (decision == runtime_loot::Decision::fresh)
        {
            // Native progress owns treasure, level and Lucky Mark checks.
            // Event hooks still pass through the encounter prerequisites.
            loot.checked.erase(key);
            const auto& row = checks.locations.at(key);
            checks.observe(row.table, row.id);
        }
        return decision;
    }
    auto CheckProgress::checkpoint(const Json& input, std::string_view type) -> Result
    {
        if (!session.matches(input))
        {
            return Result::Unchanged;
        }
        const auto kind = type == "treasure" ? "chest" : std::string(type);
        if (text(field(input, "schema")) != "kh3ap." + kind + "_progress.v1")
        {
            return Result::Unchanged;
        }
        // Lucky Mark is the native channel/schema name; generated AP
        // location rows use the lucky_emblem type.
        const auto location_type = type == "lucky_mark" ? "lucky_emblem" : std::string(type);
        for (const auto& id : array(field(input, "completed")))
        {
            const auto found = progress_keys.find({location_type, text(id)});
            if (found == progress_keys.end())
            {
                continue;
            }
            const auto& key = found->second;
            const auto& row = checks.locations.at(key);
            checks.observe(row.table, row.id);
        }
        return Result::Observed;
    }
    auto CheckProgress::table_progress(const Json& input, std::string_view table,
                                       std::string_view member) -> Result
    {
        if (!session.matches(input))
        {
            return Result::Unchanged;
        }
        for (const auto& id : array(field(input, member)))
        {
            checks.observe(table, text(id));
        }
        return Result::Observed;
    }
    auto CheckProgress::observe(std::string_view channel, std::string_view data, bool live)
        -> Result
    {
        for (const auto& [source, file, type] : checkpoints)
        {
            if (channel == source)
            {
                return checkpoint(decode(data), type);
            }
        }
        if (std::find(table_channels.begin(), table_channels.end(), channel) ==
            table_channels.end())
        {
            return Result::Ignored;
        }
        const auto input = decode(data);
        if (channel == channels::runtime_classic_kingdom_state)
        {
            if (text(field(input, "schema")) != "kh3ap.runtime_classic_kingdom_state.v3" ||
                classic_mode < 1 || number(field(input, "classic_kingdom_checks")) != classic_mode)
            {
                return Result::Ignored;
            }
            return table_progress(input, "ClassicKingdomHighScore", "high_score_games");
        }
        if (channel == channels::runtime_olympus_coliseum_state)
        {
            if (text(field(input, "schema")) != "kh3ap.runtime_olympus_coliseum_state.v1" ||
                coliseum_mode < 1 || number(field(input, "olympus_coliseum_pool")) != coliseum_mode)
            {
                return Result::Ignored;
            }
            return table_progress(input, "OlympusColiseumCup", "completed_cups");
        }
        if (channel == channels::runtime_space_checks)
        {
            if (text(field(input, "schema")) != "kh3ap.space_checks.v1" ||
                text(field(input, "source")) != "native_space_completion")
            {
                return Result::Ignored;
            }
            return table_progress(input, "GummiSpace", "completed");
        }
        if (channel == channels::runtime_minigame_rewards)
        {
            if (text(field(input, "schema")) != "kh3ap.minigame_rewards.v1" ||
                text(field(input, "source")) != "remuneration_reward")
            {
                return Result::Ignored;
            }
            return table_progress(input, "MinigameReward", "completed_rewards");
        }
        if (channel == channels::runtime_ingredient_state)
        {
            if (text(field(input, "schema")) != "kh3ap.runtime_ingredient_state.v1" ||
                text(field(input, "source")) != "food_prize" ||
                ingredient_mode < ingredient_items_mode || ingredient_mode > ingredient_spots_mode)
            {
                return Result::Ignored;
            }
            if (ingredient_mode == ingredient_spots_mode)
            {
                return table_progress(input, "IngredientSpot", "acquired_spots");
            }
            else
            {
                return table_progress(input, "Ingredient",
                                      exclude_caribbean_ingredients
                                          ? "acquired_ingredients_outside_caribbean"
                                          : "acquired_ingredients");
            }
        }
        if (channel == channels::runtime_adversary_state)
        {
            if (!adversary_checks || !live ||
                number(field(input, "process_id")) != GetCurrentProcessId() ||
                text(field(input, "schema")) != "kh3ap.runtime_adversary_state.v1" ||
                text(field(input, "source")) != "native_kill_counters")
            {
                return Result::Ignored;
            }
            return table_progress(input, "Adversary", "defeated");
        }
        if (channel == channels::runtime_workshop)
        {
            if (text(field(input, "schema")) != "kh3ap.workshop.v1" ||
                text(field(input, "source")) != "native_workshop_flags" || !session.matches(input))
            {
                return Result::Ignored;
            }
            for (const auto& raw : array(field(input, "completed_checks")))
            {
                const auto key = text(raw);
                const auto found = checks.locations.find(key);
                if (found != checks.locations.end())
                {
                    checks.observe(found->second.table, found->second.id);
                }
            }
            return Result::Observed;
        }
        return Result::Ignored;
    }
} // namespace kh3ap::reconciliation
