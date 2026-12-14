#include "kh3ap/bridge/rewards/reconciliation/notifications.h"
#include "kh3ap/bridge/transport/bridge_channels.h"
#include "kh3ap/bridge/transport/pipe_transport.h"
#define NOMINMAX
#include <windows.h>
#include <stdexcept>

namespace kh3ap::reconciliation
{
    using namespace protocol;
    namespace
    {
        constexpr size_t notification_queue_capacity = 4096;
    }

    void Notifications::ensure_capacity() const
    {
        if (messages.size() >= notification_queue_capacity)
        {
            throw std::runtime_error("notification_queue_capacity");
        }
    }
    void Notifications::clear()
    {
        messages.clear();
    }
    auto Notifications::next() const -> std::shared_ptr<const RuntimeApMessageRequest>
    {
        return messages.empty() ? nullptr
                                : std::make_shared<const RuntimeApMessageRequest>(messages.front());
    }
    bool Notifications::complete(std::string_view id)
    {
        if (messages.empty() || wstring_to_utf8(messages.front().request_id) != id)
        {
            return false;
        }
        messages.pop_front();
        return true;
    }
    void Notifications::enqueue(std::string_view data)
    {
        ensure_capacity();
        const auto notice = decode(data);
        messages.push_back(
            RuntimeApMessageRequest{.request_id = utf8_to_wstring(text(field(notice, "id"))),
                                    .message = utf8_to_wstring(text(field(notice, "message")))});
    }
    void Notifications::acknowledge(const Json& ack) const
    {
        pipe::write(session.root / channels::runtime_receipt_ack_event, encode(ack));
        size_t notice_index{};
        for (auto notice : array(field(ack, "client_notifications")))
        {
            notice["schema"] = "kh3ap.notification.v1";
            notice["owner"] = "dll";
            notice["process_id"] = GetCurrentProcessId();
            notice["seed_name"] = session.seed;
            notice["slot"] = session.ap_slot;
            notice["delivery_epoch"] = session.epoch;
            notice["request_id"] = "native-receipt-notification-" + text(field(ack, "event_key")) +
                                   "|" + std::to_string(notice_index++);
            pipe::write(session.root / channels::runtime_notification_event, encode(notice));
        }
    }

    void Notifications::notify(const std::string& key, const runtime_loot::Location& location,
                               std::string status, std::string message, bool in_game)
    {
        const auto id = "native-notification-" + std::to_string(GetCurrentProcessId()) + "-" +
                        std::to_string(GetTickCount64()) + "-" +
                        std::to_string(++notification_sequence);
        if (in_game)
        {
            ensure_capacity();
            messages.push_back(
                RuntimeApMessageRequest{.request_id = utf8_to_wstring(id),
                                        .message = utf8_to_wstring(message),
                                        .bridge_key = utf8_to_wstring(key),
                                        .location_name = utf8_to_wstring(location.name),
                                        .item_name = utf8_to_wstring(location.item),
                                        .information_text = status == "applied" && location.foreign
                                            ? utf8_to_wstring(runtime_loot::foreign_message(location, true))
                                            : std::wstring{}});
        }
        pipe::write(session.root / channels::runtime_notification_event,
                    encode(Json{{"schema", "kh3ap.notification.v1"},
                                {"owner", "dll"},
                                {"process_id", GetCurrentProcessId()},
                                {"seed_name", session.seed},
                                {"slot", session.ap_slot},
                                {"delivery_epoch", session.epoch},
                                {"request_id", id},
                                {"bridge_key", key},
                                {"location_name", location.name},
                                {"item_name", location.item},
                                {"status", status},
                                {"message", message},
                                {"event", "runtime_loot"}}));
    }

    void Notifications::already_checked(const std::string& key,
                                        const runtime_loot::Location& location)
    {
        const auto prior = already_notified.find(key);
        if (prior == already_notified.end() || session.epoch != prior->second)
        {
            already_notified[key] = session.epoch;
            notify(key, location, "already_checked",
                   "AP: Already obtained " +
                       (location.item.empty() ? location.name : location.item),
                   true);
        }
    }

} // namespace kh3ap::reconciliation
