#include "kh3ap/bridge/rewards/reconciliation/delivery_planner.h"
#include "kh3ap/bridge/rewards/trap_queue.h"
#define NOMINMAX
#include <windows.h>
#include <utility>

namespace kh3ap::reconciliation
{

    auto DeliveryPlanner::prepare(View& next, const DeliveryInputs& inputs) -> DeliveryPlan
    {
        const auto& [delivery_catalog, forced, repairs, retry_preserved, inventory_magic,
                     catalog_loaded, loaded] = inputs;
        auto batch = std::make_shared<RuntimeItemGrantBatchRequest>();
        batch->request_schema = L"kh3ap.item_delivery.v1";
        batch->process_id = GetCurrentProcessId();
        batch->delivery_epoch = next.epoch;
        batch->seed_name = next.seed;
        batch->slot = next.slot;
        batch->action_kind = L"runtime_item_grant_batch";
        batch->reapply_context_key = L"native_delivery:" + std::to_wstring(batch->process_id) +
                                     L":" + std::to_wstring(next.epoch);
        auto traps = std::make_shared<RuntimeItemGrantBatchRequest>(*batch);
        traps->action_kind = L"deferred_bad_status_trap";
        std::string signature = std::to_string(next.epoch) + ":";
        // Presentation includes pending receipts while dead/blocked too;
        // preserve that broader gate and share the ready-case schedule.
        auto plan = catalog_loaded && loaded && next.expanded
                        ? item_delivery::schedule_catalog(delivery_catalog, *next.expanded,
                                                          next.active, forced, repairs,
                                                          retry_preserved, next.game_over_rewards)
                        : item_delivery::ScheduledDelivery{};
        if (catalog_loaded && (next.ready || next.game_over_rewards))
        {
            for (auto& grant : plan.grants)
            {
                const auto& item = delivery_catalog.at(grant.index);
                signature += std::to_string(grant.index) + ",";
                grant.restore_staged_magic =
                    next.game_over_rewards && next.retry_inventory_restored &&
                    inventory_magic.contains(grant.index) && item_delivery::is_magic_reward(grant);
                grant.action_kind =
                    next.game_over_rewards ? L"game_over_reward" : batch->action_kind;
                grant.reapply_context_key = batch->reapply_context_key;
                if (repairs.contains(item.bridge_key))
                {
                    grant.reapply_context_key +=
                        L":repair:" + std::to_wstring(repair_generation[item.bridge_key]);
                }
                grant.show_info = !next.game_over_rewards &&
                                  (!item.local || item.level_up || item.bridge_required ||
                                   forced.contains(grant.index));
                batch->grants.push_back(std::move(grant));
            }
            for (const auto& trap : plan.traps)
            {
                if (!submitted_traps.contains(trap.index))
                {
                    traps->grants.push_back(trap);
                }
            }
        }
        if (signature != delivery_signature)
        {
            delivery_signature = signature;
            ++delivery_revision;
        }
        next.delivery_revision = delivery_revision;
        batch->request_id = L"native-delivery-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                            std::to_wstring(delivery_revision);
        for (auto& grant : batch->grants)
        {
            grant.request_id = batch->request_id;
        }
        if (!batch->grants.empty())
        {
            next.delivery = batch;
        }

        return {std::move(plan.pending), std::move(traps)};
    }
    auto DeliveryPlanner::submit_traps(const std::shared_ptr<RuntimeItemGrantBatchRequest>& traps)
        -> void
    {
        if (!traps->grants.empty())
        {
            traps->request_id = L"native-delivery-traps-" + std::to_wstring(GetCurrentProcessId()) +
                                L"-" + std::to_wstring(++delivery_revision);
            for (auto& grant : traps->grants)
            {
                grant.request_id = traps->request_id;
                grant.action_kind = traps->action_kind;
                submitted_traps.insert(grant.index);
            }
            native_traps::submit(traps);
        }
    }
} // namespace kh3ap::reconciliation
