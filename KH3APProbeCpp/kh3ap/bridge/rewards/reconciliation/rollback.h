#pragma once
#include "kh3ap/bridge/rewards/reconciliation/inventory.h"
#include "kh3ap/bridge/rewards/reconciliation/protocol.h"
#include <map>
#include <optional>
#include <set>
#include <string>

namespace kh3ap::reconciliation
{
    struct ReceiptPolicy
    {
        bool replay{};
        bool passthrough{};
    };
    using ReceiptPolicies = std::map<int64_t, ReceiptPolicy>;

    // Inventory restores and room-based retries are mutually exclusive authorities.
    // The worker still owns the epoch transition and publication order.
    class Rollback
    {
    public:
        enum class Action
        {
            Continue,
            PublishOnly,
            CaptureRoom,
            RestoreRoom,
            RestoreDisk
        };
        void reset(Receipts checkpoint);
        void autosaved(const Receipts& snapshot)
        {
            disk = snapshot;
        }
        bool dead() const
        {
            return game_over;
        }
        void died(std::string map);
        void inventory_restored()
        {
            game_over = true;
        }
        auto observe(const std::string& map, const std::string& object, bool room_entry,
                     bool loaded, const Receipts& active, InventorySnapshot& inventory) -> Action;
        auto checkpoint(const std::string& map) const -> const Receipts&;
        auto disk_checkpoint() const -> const Receipts&
        {
            return disk;
        }
        auto retry_checkpoint() const -> const Receipts&
        {
            return checkpoint(death_map);
        }

    private:
        struct Room
        {
            std::string map, pawn;
            Receipts snapshot;
        };
        std::optional<Room> room;
        Receipts disk;
        std::string pawn, death_map;
        bool game_over{};
    };

    class ReplayWindow
    {
    public:
        void restore(Receipts& active, const ReceiptPolicies& catalog, std::string source,
                     std::string at);
        void refresh(const Receipts& active, const ReceiptPolicies& catalog, bool loaded);
        void applied(int64_t index)
        {
            pending.erase(index);
        }
        auto indices() const -> const std::set<int64_t>&
        {
            return pending;
        }
        auto source() const -> const std::string&
        {
            return recovery_source;
        }
        auto observed_at() const -> const std::string&
        {
            return recovery_at;
        }
        auto revision() const -> int64_t
        {
            return generation;
        }
        void begin(protocol::Json checkpoint, int64_t cutoff, const protocol::Json& context);
        void update();
        auto payload() const -> const protocol::Json&
        {
            return retry;
        }

    private:
        std::set<int64_t> pending;
        std::string recovery_source, recovery_at;
        int64_t generation{};
        protocol::Json retry;
    };
} // namespace kh3ap::reconciliation
