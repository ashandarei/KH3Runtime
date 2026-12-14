#include "kh3ap/bridge/rewards/reconciliation/rollback.h"
#include <utility>
#define NOMINMAX
#include <windows.h>

namespace kh3ap::reconciliation
{
    using namespace protocol;

    void Rollback::reset(Receipts checkpoint)
    {
        disk = std::move(checkpoint);
        room.reset();
        game_over = false;
        pawn.clear();
        death_map.clear();
    }

    void Rollback::died(std::string map)
    {
        death_map = std::move(map);
        game_over = true;
    }

    auto Rollback::checkpoint(const std::string& map) const -> const Receipts&
    {
        return room && room->map == map ? room->snapshot : disk;
    }

    auto Rollback::observe(const std::string& map, const std::string& object, bool room_entry,
                           bool loaded, const Receipts& active, InventorySnapshot& inventory)
        -> Action
    {
        if (game_over && (object != pawn || room_entry))
        {
            // A map callback can precede the authoritative native Restore.
            if (inventory.tracking() && !inventory.restored())
            {
                return Action::PublishOnly;
            }
            game_over = false;
            pawn = object;
            if (inventory.tracking())
            {
                inventory.resume();
                return Action::PublishOnly;
            }
            // Prepare & Retry can reuse Sora or report its first context in the
            // next room. The room where death occurred determines the checkpoint.
            return room && room->map == death_map ? Action::RestoreRoom : Action::RestoreDisk;
        }
        pawn = object;
        // Cached possession must not consume a room entry, and a duplicate
        // map-ready callback must not advance the checkpoint past later grants.
        if (!inventory.tracking() && loaded && room_entry &&
            (!room || room->map != map || room->pawn != object))
        {
            room = Room{map, object, active};
            return Action::CaptureRoom;
        }
        return Action::Continue;
    }

    void ReplayWindow::refresh(const Receipts& active, const ReceiptPolicies& catalog, bool loaded)
    {
        pending.clear();
        if (!loaded)
        {
            return;
        }
        for (const auto& [index, item] : catalog)
        {
            if (item.replay && !active.contains(index))
            {
                pending.insert(index);
            }
        }
    }

    void ReplayWindow::update()
    {
        if (retry.is_null())
        {
            return;
        }
        Json::array_t indices;
        for (auto i : pending)
        {
            indices.emplace_back(i);
        }
        retry["pending_replay_indices"] = std::move(indices);
        retry["pending_replay_index_count"] = pending.size();
        retry["status"] = pending.empty() ? "consumed" : "pending";
        if (pending.empty())
        {
            retry["consumed_reason"] = "native_receipt_completion";
            retry["consumed_at_utc"] = utc();
        }
    }

    void ReplayWindow::restore(Receipts& active, const ReceiptPolicies& catalog, std::string source,
                               std::string at)
    {
        // One-shot/non-runtime AP bookkeeping remains outside restore
        // membership; it must never resurrect a completed trap.
        for (const auto& [index, item] : catalog)
        {
            if (item.passthrough)
            {
                active.add(index);
            }
        }
        recovery_source = std::move(source);
        recovery_at = std::move(at);
        ++generation;

        refresh(active, catalog, true);
    }

    void ReplayWindow::begin(Json checkpoint, int64_t cutoff, const Json& context)
    {
        retry = std::move(checkpoint);
        retry["event"] = "runtime_death_retry_replay_window";
        retry["cutoff_index"] = cutoff;
        retry["continue_trigger_key"] =
            std::to_string(GetCurrentProcessId()) + ":" + std::to_string(generation);
        retry["runtime_context"] = context;
        update();
    }
} // namespace kh3ap::reconciliation
