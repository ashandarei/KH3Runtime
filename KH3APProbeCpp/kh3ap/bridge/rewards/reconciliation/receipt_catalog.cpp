#include "kh3ap/bridge/rewards/reconciliation/receipt_catalog.h"
#include "kh3ap/features/player/characters/character_unlocks.h"
#include "kh3ap/features/player/combat/aqua_style_unlock.h"
#include "kh3ap/features/player/combat/kairi_style_unlock.h"
#define NOMINMAX
#include <windows.h>
#include <stdexcept>

namespace kh3ap::reconciliation
{
    using namespace protocol;
    namespace
    {
        constexpr auto max_catalog_item_index = 1000000;
    }
    auto ReceiptCatalog::restore(const Json& j) -> void
    {
        for (const auto& row : array(field(j, "catalog")))
        {
            const auto index = number(field(row, "index"));
            if (index < 0 || index > max_catalog_item_index || policies.contains(index) ||
                !field(row, "replay").is_boolean() || !field(row, "passthrough").is_boolean())
            {
                throw std::runtime_error("invalid_journal_catalog");
            }
            policies.emplace(
                index, ReceiptPolicy{flag(field(row, "replay")), flag(field(row, "passthrough"))});
        }
        for (const auto& key : array(field(j, "repair_keys")))
        {
            repairs.insert(text(key));
        }
        for (const auto& i : array(field(j, "forced_indices")))
        {
            forced.insert(number(i));
        }
    }

    auto ReceiptCatalog::merge(const Json& input, const native_catalog::Seed& seed_catalog,
                               const std::string& seed, int64_t ap_slot, Receipts& active,
                               bool loaded) -> void
    {
        ReceiptPolicies next;
        server_checked.clear();
        for (const auto& i : array(field(input, "server_checked_locations")))
        {
            server_checked.insert(number(i));
        }
        for (const auto& row : array(field(input, "items")))
        {
            const auto index = number(field(row, "index"));
            if (index < 0 || index > max_catalog_item_index || next.contains(index))
            {
                throw std::runtime_error("invalid_receipt_catalog");
            }
            received_item_ids.insert(number(field(row, "item_id"), 0));
            auto item = seed_catalog.decode(row);
            const auto& key = item.bridge_key;
            const bool repairing = repairs.contains(key);
            const bool one_shot =
                item.supported && item.primary.grant.grant_method == L"direct_player_bad_status";
            const bool replay =
                repairing ||
                (!one_shot && item.supported &&
                 (!item.local || item.level_up || item.bridge_required || forced.contains(index)));
            const auto prior = policies.find(index);
            const bool pass = !replay && prior != policies.end() && prior->second.passthrough;
            next.emplace(index, ReceiptPolicy{replay, pass});
            items[index] = std::move(item);
            facts[index] = row;
            if (pass && loaded)
            {
                active.add(index);
            }
        }
        // Network reconnection may replay an older catalog. It cannot
        // erase native-known receipts or change their replay identity.
        for (const auto& [index, item] : next)
        {
            const auto old = policies.find(index);
            const bool promoted = old != policies.end() && !old->second.replay && item.replay;
            if (promoted)
            {
                active.remove(index);
            }
            policies[index] = ReceiptPolicy{
                item.replay,
                !item.replay && (item.passthrough ||
                                 (!promoted && old != policies.end() && old->second.passthrough))};
        }
        expanded = std::make_shared<const item_delivery::ExpandedCatalog>(
            item_delivery::expand_catalog(items));
        Json::object_t described;
        for (const auto& [index, item] : items)
        {
            described.emplace(std::to_string(index),
                              native_catalog::describe(facts.at(index), item, expanded->at(index)));
        }
        const auto item_json = Json(std::move(described));
        auto encoded_items = encode(item_json);
        const bool description_changed = encoded_items != description_items;
        if (description_changed)
        {
            description_payload = encode(Json{{"schema", "kh3ap.item_descriptions.v1"},
                                              {"owner", "dll"},
                                              {"process_id", GetCurrentProcessId()},
                                              {"seed_name", seed},
                                              {"slot", ap_slot},
                                              {"revision", description_revision + 1},
                                              {"items", item_json}});
            description_items = std::move(encoded_items);
            descriptions = item_json.get_ref<const Json::object_t&>();
            ++description_revision;
        }
        ready = true;
        ++revision;
    }
    auto ReceiptCatalog::publish_unlocks() const -> void
    {
        uint32_t character_mask{};
        bool spellweaver_received = false;
        bool seven_wishes_received = false;
        for (const auto& [index, item] : items)
        {
            if (item.supported)
            {
                character_mask |= character_unlocks::token_bit(item.primary.grant.runtime_token);
                spellweaver_received |=
                    item.primary.grant.runtime_token == aqua_style_unlock::token;
                seven_wishes_received |=
                    item.primary.grant.runtime_token == kairi_style_unlock::token;
            }
        }
        character_unlocks::received_mask.store(character_mask, std::memory_order_release);
        aqua_style_unlock::publish(spellweaver_received);
        kairi_style_unlock::publish(seven_wishes_received);
    }
    auto ReceiptCatalog::gate_receipts(const Receipts& active) const -> std::set<int64_t>
    {
        std::set<int64_t> result;
        for (const auto& [index, item] : items)
        {
            if (active.contains(index) && item.primary.grant.runtime_token == L"KEY_ITEM20")
            {
                result.insert(index);
            }
        }
        return result;
    }

    auto ReceiptCatalog::reconcile_local(Receipts& active, bool loaded,
                                         const std::set<std::string>& completed,
                                         const std::map<std::string, int64_t>& location_ids) -> void
    {
        for (const auto& [index, item] : items)
        {
            if (!item.local || item.level_up || item.always_on || item.bridge_required)
            {
                continue;
            }
            const auto location = location_ids.find(item.bridge_key);
            if (!completed.contains(item.bridge_key) && location != location_ids.end() &&
                server_checked.contains(location->second))
            {
                forced.insert(index);
            }
            auto& receipt = policies.at(index);
            if (forced.contains(index))
            {
                receipt = {item.supported, false};
            }
            else if (!repairs.contains(item.bridge_key) && completed.contains(item.bridge_key))
            {
                receipt = {false, true};
                if (loaded)
                {
                    active.add(index);
                }
            }
        }
    }
    auto ReceiptCatalog::repeat(const std::string& key, Receipts& active) -> Repeat
    {
        bool known{}, queued{}, reopened{};
        for (const auto& [index, item] : items)
        {
            if (!item.local || item.bridge_key != key)
            {
                continue;
            }
            known = true;
            if (!item_delivery::repairable(item))
            {
                continue;
            }
            // A repeated hook during an unfinished repair only refreshes
            // observation. It cannot invalidate partial bundle successes.
            if (repairs.contains(key) && !active.contains(index))
            {
                queued = true;
                continue;
            }
            repairs.insert(key);
            active.remove(index);
            policies.at(index) = ReceiptPolicy{true, false};
            queued = true;
            reopened = true;
        }

        if (reopened)
        {
            return Repeat::Reopened;
        }
        if (queued)
        {
            return Repeat::Pending;
        }
        return known ? Repeat::Known : Repeat::Unknown;
    }
} // namespace kh3ap::reconciliation
