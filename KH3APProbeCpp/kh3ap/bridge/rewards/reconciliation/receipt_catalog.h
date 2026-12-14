#pragma once
#include "kh3ap/bridge/rewards/reconciliation/protocol.h"
#include "kh3ap/bridge/catalog/catalog.h"
#include "kh3ap/bridge/rewards/reconciliation/rollback.h"
#include <memory>

namespace kh3ap::reconciliation
{
    struct ReceiptCatalog
    {
        using Json = protocol::Json;
        ReceiptPolicies policies;
        std::map<int64_t, item_delivery::ReceiptTemplate> items;
        std::shared_ptr<const item_delivery::ExpandedCatalog> expanded;
        std::set<int64_t> forced;
        std::set<std::string> repairs;
        std::set<int64_t> server_checked;
        std::set<int64_t> received_item_ids;
        bool ready{};
        std::map<int64_t, Json> facts;
        std::string description_payload;
        Json::object_t descriptions;
        uint64_t revision{};
        uint64_t description_revision{};

        auto restore(const Json& j) -> void;
        auto merge(const Json& input, const native_catalog::Seed& seed_catalog,
                   const std::string& seed, int64_t ap_slot, Receipts& active, bool loaded) -> void;
        auto publish_unlocks() const -> void;
        auto gate_receipts(const Receipts& active) const -> std::set<int64_t>;
        auto reconcile_local(Receipts& active, bool loaded, const std::set<std::string>& completed,
                             const std::map<std::string, int64_t>& location_ids) -> void;
        enum class Repeat
        {
            Unknown,
            Known,
            Pending,
            Reopened
        };
        auto repeat(const std::string& key, Receipts& active) -> Repeat;

    private:
        std::string description_items;
    };
} // namespace kh3ap::reconciliation
