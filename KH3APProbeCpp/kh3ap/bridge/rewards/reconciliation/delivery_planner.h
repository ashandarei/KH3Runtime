#pragma once
#include "kh3ap/bridge/rewards/reconciliation/reconciliation.h"
#include <map>
#include <vector>

namespace kh3ap::reconciliation
{

    struct DeliveryInputs
    {
        const std::map<int64_t, item_delivery::ReceiptTemplate>& catalog;
        const std::set<int64_t>& forced;
        const std::set<std::string>& repairs;
        const std::set<int64_t>& retry_preserved;
        const std::set<int64_t>& inventory_magic;
        bool catalog_loaded;
        bool loaded;
    };

    struct DeliveryPlan
    {
        std::vector<int64_t> pending;
        std::shared_ptr<RuntimeItemGrantBatchRequest> traps;
    };

    // Worker-owned. Grants and deferred traps share a single request sequence.
    class DeliveryPlanner
    {
        std::set<int64_t> submitted_traps;
        std::map<std::string, int64_t> repair_generation;
        uint64_t delivery_revision{};
        std::string delivery_signature;

    public:
        auto invalidate() -> void
        {
            delivery_signature.clear();
        }
        auto reopen(const std::string& key) -> void
        {
            ++repair_generation[key];
            invalidate();
        }
        auto submitted(int64_t index) const -> bool
        {
            return submitted_traps.contains(index);
        }
        auto prepare(View& next, const DeliveryInputs& inputs) -> DeliveryPlan;
        auto submit_traps(const std::shared_ptr<RuntimeItemGrantBatchRequest>& traps) -> void;
    };
} // namespace kh3ap::reconciliation
