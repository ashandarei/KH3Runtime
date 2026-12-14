#pragma once
#include "kh3ap/bridge/rewards/reconciliation/protocol.h"
#include "kh3ap/features/grants/delivery/item_delivery_catalog.h"
#include <filesystem>
#include <map>
#include <set>

namespace kh3ap::reconciliation
{

    class ReportHints
    {
        using Json = protocol::Json;
        std::map<int64_t, int64_t> report_receipts;
        std::set<int64_t> hint_reports;
        Json hint_targets = Json::object_t{};
        std::string hint_error;
        auto configure(const Json& metadata, const std::string& seed, int64_t ap_slot) -> void;

    public:
        auto load(const std::filesystem::path& root, const std::string& seed, int64_t ap_slot)
            -> void;
        auto
        index_catalog(const std::map<int64_t, item_delivery::ReceiptTemplate>& delivery_catalog)
            -> void;
        auto restore(const Json& j) -> void;
        auto numbers() const -> const std::set<int64_t>&
        {
            return hint_reports;
        }
        auto payload(const std::string& seed, int64_t ap_slot, const std::string& error) const
            -> Json;

        // Commit reads the staged numbers through journal(). Roll back if durability fails.
        template <class Commit> auto reveal(const Receipts& active, Commit commit) -> void
        {
            auto staged = hint_reports;
            for (const auto& [index, report] : report_receipts)
            {
                if (active.contains(index))
                {
                    staged.insert(report);
                }
            }
            if (staged == hint_reports)
            {
                return;
            }
            hint_reports.swap(staged);
            try
            {
                commit();
            }
            catch (...)
            {
                hint_reports.swap(staged);
                throw;
            }
        }
    };
} // namespace kh3ap::reconciliation
