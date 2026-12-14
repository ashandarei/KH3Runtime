#include "kh3ap/bridge/rewards/reconciliation/report_hints.h"
#define NOMINMAX
#include <windows.h>
#include <stdexcept>
#include <utility>

namespace kh3ap::reconciliation
{
    using namespace protocol;
    namespace
    {
        constexpr std::wstring_view report_item_prefix = L"REPORT_ITEM";
        constexpr auto report_number_digits = 2;
        constexpr auto report_item_token_chars = report_item_prefix.size() + report_number_digits;
        constexpr auto report_tens_index = report_item_prefix.size();
        constexpr auto report_units_index = report_tens_index + 1;
        constexpr auto secret_report_count = 13;
    } // namespace
    auto ReportHints::load(const std::filesystem::path& root, const std::string& seed,
                           int64_t ap_slot) -> void
    {
        // Optional hints must never prevent checks, receipts or save recovery.
        try
        {
            configure(*json::read_seed_json(root / "runtime_seed_hints.json"), seed, ap_slot);
        }
        catch (const std::exception& e)
        {
            hint_error = e.what();
            hint_targets = Json::object_t{};
        }
    }
    auto ReportHints::configure(const Json& metadata, const std::string& seed, int64_t ap_slot)
        -> void
    {
        if (text(field(metadata, "seed_name")) != seed ||
            number(field(metadata, "slot")) != ap_slot)
        {
            throw std::runtime_error("secret_report_metadata_identity_mismatch");
        }
        Json::object_t targets;
        const auto& reports = field(metadata, "reports");
        if (!reports.is_object())
        {
            throw std::runtime_error("invalid_secret_report_targets");
        }
        for (const auto& [key, rows] : reports.get_ref<const Json::object_t&>())
        {
            if (key != "1" && key != "2" && key != "3" && key != "4" && key != "5" && key != "6" &&
                key != "7" && key != "8" && key != "9" && key != "10" && key != "11" &&
                key != "12" && key != "13")
            {
                throw std::runtime_error("invalid_secret_report_number");
            }
            if (!rows.is_array())
            {
                throw std::runtime_error("invalid_secret_report_targets");
            }
            std::set<std::pair<int64_t, int64_t>> unique;
            for (const auto& row : array(rows))
            {
                const auto player = number(field(row, "player"));
                const auto location = number(field(row, "location"));
                if (player <= 0 || location <= 0)
                {
                    throw std::runtime_error("invalid_secret_report_target");
                }
                unique.emplace(player, location);
            }
            Json::array_t checked;
            for (const auto& [player, location] : unique)
            {
                checked.emplace_back(Json{{"player", player}, {"location", location}});
            }
            targets.emplace(key, Json(std::move(checked)));
        }
        hint_targets = Json(std::move(targets));
    }

    auto ReportHints::index_catalog(
        const std::map<int64_t, item_delivery::ReceiptTemplate>& delivery_catalog) -> void
    {
        report_receipts.clear();
        for (const auto& [index, item] : delivery_catalog)
        {
            const auto& token = item.primary.grant.runtime_token;
            if (!item.supported || token.size() != report_item_token_chars ||
                !token.starts_with(report_item_prefix) || token[report_tens_index] < L'0' ||
                token[report_tens_index] > L'9' || token[report_units_index] < L'0' ||
                token[report_units_index] > L'9')
            {
                continue;
            }
            const auto report =
                (token[report_tens_index] - L'0') * 10 + token[report_units_index] - L'0' - 1;
            if (report >= 1 && report <= secret_report_count)
            {
                report_receipts.emplace(index, report);
            }
        }
    }
    auto ReportHints::restore(const Json& j) -> void
    {
        if (!field(j, "hint_report_numbers").is_array())
        {
            throw std::runtime_error("journal_hint_reports_missing");
        }
        for (const auto& i : array(field(j, "hint_report_numbers")))
        {
            const auto report = number(i);
            if (report < 1 || report > secret_report_count)
            {
                throw std::runtime_error("invalid_journal_hint_report");
            }
            hint_reports.insert(report);
        }
    }
    auto ReportHints::payload(const std::string& seed, int64_t ap_slot,
                              const std::string& error) const -> Json
    {
        Json::object_t reports;
        Json::array_t missing;
        if (error.empty() && hint_error.empty())
        {
            for (const auto report : hint_reports)
            {
                const auto key = std::to_string(report);
                if (hint_targets.contains(key))
                {
                    reports.emplace(key, field(hint_targets, key));
                }
                else
                {
                    missing.emplace_back(report);
                }
            }
        }

        return Json{{"schema", "kh3ap.secret_report_hints.v1"},
                    {"owner", "dll"},
                    {"process_id", GetCurrentProcessId()},
                    {"seed_name", seed},
                    {"slot", ap_slot},
                    {"reports", std::move(reports)},
                    {"missing_report_numbers", std::move(missing)},
                    {"error", error.empty() ? hint_error : error}};
    }
} // namespace kh3ap::reconciliation
