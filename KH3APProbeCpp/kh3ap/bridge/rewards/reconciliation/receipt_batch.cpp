#include "kh3ap/bridge/rewards/reconciliation/receipt_batch.h"

namespace kh3ap::reconciliation
{
    using namespace protocol;

    void ReceiptBatch::restore(const Json& journal)
    {
        accounting.restore(field(journal, "receipt_accounting"));
        ++revision;
        committed_journal();
    }
    void ReceiptBatch::committed_journal()
    {
        committed = accounting;
    }
    void ReceiptBatch::discard()
    {
        acks.clear();
        accounting = committed;
        ++revision;
    }
    void ReceiptBatch::start()
    {
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        if (acks.empty())
        {
            receipt_started = std::chrono::steady_clock::now();
        }
#endif
    }
    auto ReceiptBatch::remember(const ReceiptCatalog& catalog, const Receipts& active,
                                const std::string& at) -> std::set<int64_t>
    {
        std::set<int64_t> accounted;
        for (const auto& [index, item] : catalog.items)
        {
            if (active.contains(index))
            {
                accounted.insert(index);
            }
        }
        if (accounting.remember(accounted, at))
        {
            ++revision;
        }
        return accounted;
    }
    void ReceiptBatch::remember(const ReceiptCatalog& catalog, const Receipts& active)
    {
        remember(catalog, active, utc());
    }
    void ReceiptBatch::complete(const Json& event, const ReceiptCatalog& catalog,
                                const Receipts& active)
    {
        const auto accounted = remember(catalog, active, text(field(event, "applied_at")));
        acks.push_back(accounting.complete(
            event, accounted, catalog.descriptions,
            item_delivery::schedule_catalog(catalog.items, *catalog.expanded, active,
                                            catalog.forced, catalog.repairs)
                .pending.size()));
        ++revision;
    }
    void ReceiptBatch::mark_committed()
    {
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        receipt_committed = std::chrono::steady_clock::now();
#endif
    }
    void ReceiptBatch::acknowledge(const Notifications& notifications)
    {
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        const auto receipt_published = std::chrono::steady_clock::now();
        auto& measured_ack = acks.back();
        measured_ack["runtime_receipt_commit_elapsed_ms"] =
            std::chrono::duration<double, std::milli>(receipt_committed - receipt_started).count();
        measured_ack["runtime_receipt_projection_elapsed_ms"] =
            std::chrono::duration<double, std::milli>(receipt_published - receipt_committed)
                .count();
        measured_ack["runtime_receipt_worker_elapsed_ms"] =
            std::chrono::duration<double, std::milli>(receipt_published - receipt_started).count();
        measured_ack["runtime_receipt_batch_count"] = acks.size();
#endif
        for (const auto& ack : acks)
        {
            notifications.acknowledge(ack);
        }
        acks.clear();
    }
} // namespace kh3ap::reconciliation
