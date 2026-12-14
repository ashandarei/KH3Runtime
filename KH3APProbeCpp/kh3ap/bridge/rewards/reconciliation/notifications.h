#pragma once
#include "kh3ap/bridge/rewards/reconciliation/reconciliation.h"
#include "kh3ap/features/grants/delivery/runtime_loot_policy.h"
#include "kh3ap/bridge/rewards/reconciliation/session.h"
#include <deque>

namespace kh3ap::reconciliation
{
    class Notifications
    {
        using Json = protocol::Json;
        const Session& session;
        std::map<std::string, int64_t> already_notified;
        std::deque<RuntimeApMessageRequest> messages;
        uint64_t notification_sequence{};

        void ensure_capacity() const;

    public:
        explicit Notifications(const Session& session) : session(session)
        {
        }
        void clear();
        auto next() const -> std::shared_ptr<const RuntimeApMessageRequest>;
        bool complete(std::string_view id);
        void enqueue(std::string_view data);
        void acknowledge(const Json& ack) const;
        void notify(const std::string& key, const runtime_loot::Location& location,
                    std::string status, std::string message, bool in_game);
        void already_checked(const std::string& key, const runtime_loot::Location& location);
    };
} // namespace kh3ap::reconciliation
