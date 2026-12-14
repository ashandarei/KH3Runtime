#pragma once
#include "kh3ap/bridge/rewards/receipt_accounting.h"
#include "kh3ap/core/performance_build.h"
#include "kh3ap/bridge/rewards/reconciliation/receipt_catalog.h"
#include "kh3ap/bridge/rewards/reconciliation/notifications.h"
#include <chrono>

namespace kh3ap::reconciliation
{
    // Only adjacent item-apply events share a commit. Other jobs close the batch.
    class ReceiptBatch
    {
        using Json = protocol::Json;
        receipt_accounting::Accounting committed;
        std::vector<Json> acks;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        std::chrono::steady_clock::time_point receipt_started;
#endif

    public:
        receipt_accounting::Accounting accounting;
        uint64_t revision{};
        void restore(const Json& journal);
        void remember(const ReceiptCatalog& catalog, const Receipts& active);
        void committed_journal();
        void discard();
        void start();
        void complete(const Json& event, const ReceiptCatalog& catalog, const Receipts& active);
        bool empty() const
        {
            return acks.empty();
        }
        void mark_committed();
        void acknowledge(const Notifications& notifications);

    private:
        auto remember(const ReceiptCatalog& catalog, const Receipts& active, const std::string& at)
            -> std::set<int64_t>;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        std::chrono::steady_clock::time_point receipt_committed;
#endif
    };
} // namespace kh3ap::reconciliation
