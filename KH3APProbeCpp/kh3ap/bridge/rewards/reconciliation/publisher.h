#pragma once
#include "kh3ap/bridge/rewards/reconciliation/projections.h"
#include "kh3ap/bridge/session/runtime_status.h"
#include "kh3ap/bridge/rewards/reconciliation/delivery_planner.h"
#include "kh3ap/bridge/rewards/reconciliation/report_hints.h"
#include "kh3ap/bridge/catalog/chest_manifest.h"
#include "kh3ap/bridge/rewards/reconciliation/session.h"
#include "kh3ap/bridge/rewards/reconciliation/receipt_catalog.h"

namespace kh3ap::reconciliation
{
    struct Publication
    {
        const ReceiptCatalog& catalog;
        const receipt_accounting::Accounting& accounting;
        uint64_t accounting_revision;
        const ReplayWindow& replay_window;
        const ReportHints& hints;
        const protocol::Json& context;
        bool initialized;
        std::string reason;
    };
    class Publisher
    {
        using Json = protocol::Json;
        const Session& session;
        chest_manifest::Catalog chest_catalog;
        std::string keyblade_manifest, music_manifest;
        std::set<int64_t> chest_checked;
        bool chest_manifest_dirty{true};
        ReconciliationProjections projections;

    public:
        explicit Publisher(const Session& session) : session(session)
        {
        }
        std::shared_ptr<const chest_manifest::Snapshot> chest_snapshot;
        Json current, baseline, last_load;
        runtime_status::Snapshot runtime_status;
        auto checkpoint(const Receipts& r, int64_t slot, std::string source, std::string at) const
            -> Json;
        auto configure(const Json& value) -> void;
        auto accept_clears(const Json& input) -> bool;
        auto publish_chests(const std::set<int64_t>& server_checked) -> void;
        auto publish_runtime_status(bool ready) const -> void;
        auto publish_delivery_state(const View& next, const DeliveryPlan& plan,
                                    const Publication& state) -> void;
        auto publish_save_state(const std::map<int64_t, Receipts>& slots,
                                const ReplayWindow& replay_window) -> void;
    };
} // namespace kh3ap::reconciliation
