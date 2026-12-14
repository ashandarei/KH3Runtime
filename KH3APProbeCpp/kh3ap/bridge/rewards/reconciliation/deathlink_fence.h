#pragma once
#include "kh3ap/bridge/rewards/reconciliation/protocol.h"
#include <stdexcept>

namespace kh3ap::reconciliation
{
    class DeathLinkFence
    {
        using Json = protocol::Json;
        Json frozen;
        template <class Commit> void replace(Json next, Commit commit)
        {
            frozen.swap(next);
            try
            {
                commit();
            }
            catch (...)
            {
                frozen.swap(next);
                throw;
            }
        }

    public:
        void restore(const Json& j);
        void confirm(const Json& event);
        auto checkpoint() const -> const Json&
        {
            return frozen;
        }
        auto request_id() const -> std::string;
        auto retry(const Receipts& fallback) const -> Receipts;
        template <class Commit>
        bool begin(const std::string& id, const Receipts& saved, Commit commit)
        {
            if (request_id() == id)
            {
                return false;
            }
            if (!frozen.is_null())
            {
                throw std::runtime_error("deathlink_fence_conflict");
            }
            replace(pending(id, saved), commit);
            return true;
        }
        template <class Commit> bool end(const std::string& id, Commit commit)
        {
            if (request_id() != id)
            {
                return false;
            }
            replace(nullptr, commit);
            return true;
        }

    private:
        static auto pending(const std::string& id, const Receipts& saved) -> Json;
    };
} // namespace kh3ap::reconciliation
