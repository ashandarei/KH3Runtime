#pragma once
#include "kh3ap/bridge/rewards/receipts.h"
#include "kh3ap/core/types.h"
#include <set>
#include <span>

namespace kh3ap::reconciliation
{
    class InventorySnapshot
    {
    public:
        explicit InventorySnapshot(bool enabled) : observing(enabled)
        {
        }
        void observe(bool enabled)
        {
            observing = enabled;
        }
        bool tracking() const
        {
            return observing;
        }
        bool restored() const
        {
            return restored_for_retry;
        }
        void reset();
        void capture(const Receipts& active, bool outside_grant);
        void restore();
        void resume()
        {
            restored_for_retry = false;
        }
        void applied(int64_t index, std::span<const RuntimeItemGrantRequest> grants);
        auto backup() const -> const Receipts&
        {
            return saved;
        }
        bool has_backup() const
        {
            return observing && valid;
        }
        auto preserved() const -> const std::set<int64_t>&
        {
            return retry_preserved;
        }
        auto magic() const -> const std::set<int64_t>&
        {
            return staged_magic;
        }

    private:
        bool observing;
        bool valid{};
        bool restored_for_retry{};
        Receipts saved;
        std::set<int64_t> partial, retry_preserved, staged_magic;
    };
} // namespace kh3ap::reconciliation
