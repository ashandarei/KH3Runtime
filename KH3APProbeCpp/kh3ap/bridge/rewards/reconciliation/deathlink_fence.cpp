#include "kh3ap/bridge/rewards/reconciliation/deathlink_fence.h"
#define NOMINMAX
#include <windows.h>

namespace kh3ap::reconciliation
{
    using namespace protocol;
    namespace
    {
        constexpr auto max_reconciliation_request_id_bytes = 160;
    }
    auto DeathLinkFence::restore(const Json& j) -> void
    {
        const auto saved = field(j, "deathlink");
        if (!saved.is_null())
        {
            if (text(field(saved, "request_id")).empty() ||
                text(field(saved, "request_id")).size() > max_reconciliation_request_id_bytes ||
                !field(saved, "confirmed").is_boolean() || number(field(saved, "process_id")) <= 0)
            {
                throw std::runtime_error("invalid_deathlink_checkpoint");
            }
            (void)receipts(field(saved, "saved_receipts"));
            if (flag(field(saved, "confirmed")) ||
                number(field(saved, "process_id")) == GetCurrentProcessId())
            {
                frozen = saved;
            }
        }
    }

    auto DeathLinkFence::request_id() const -> std::string
    {
        return text(field(frozen, "request_id"));
    }
    auto DeathLinkFence::pending(const std::string& id, const Receipts& saved) -> Json
    {
        return Json{{"request_id", id},
                    {"process_id", GetCurrentProcessId()},
                    {"confirmed", false},
                    {"saved_receipts", receipt_json(saved)}};
    }
    auto DeathLinkFence::retry(const Receipts& fallback) const -> Receipts
    {
        return flag(field(frozen, "confirmed")) ? receipts(field(frozen, "saved_receipts"))
                                                : fallback;
    }
    void DeathLinkFence::confirm(const Json& event)
    {
        const auto id = request_id();
        if (!id.empty() && text(field(event, "request_id")) == id &&
            text(field(event, "status")) == "applied" && !flag(field(frozen, "confirmed")))
        {
            frozen["confirmed"] = true;
        }
    }
} // namespace kh3ap::reconciliation
