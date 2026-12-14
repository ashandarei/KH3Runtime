#include "kh3ap/bridge/rewards/reconciliation/inventory.h"
#include "kh3ap/features/grants/delivery/item_delivery_catalog.h"
#include <algorithm>
#include <stdexcept>

namespace kh3ap::reconciliation
{
    void InventorySnapshot::reset()
    {
        // The observer is a process setting, independent of the loaded slot.
        valid = false;
        restored_for_retry = false;
        saved = {};
        partial.clear();
        retry_preserved.clear();
        staged_magic.clear();
    }

    void InventorySnapshot::capture(const Receipts& active, bool outside_grant)
    {
        if (!outside_grant)
        {
            throw std::runtime_error("native_inventory_snapshot_inside_item_grant");
        }
        // Use the worker's receipt boundary in the same FIFO as grant acknowledgements.
        const auto captured = [&](auto index)
        {
            return active.contains(index);
        };
        std::erase_if(staged_magic, captured);
        std::erase_if(partial, captured);
        saved = active;
        valid = true;
    }

    void InventorySnapshot::restore()
    {
        if (!valid)
        {
            throw std::runtime_error("native_inventory_snapshot_missing");
        }
        restored_for_retry = true;
        retry_preserved = partial;
    }

    void InventorySnapshot::applied(int64_t index, std::span<const RuntimeItemGrantRequest> grants)
    {
        // A mixed bundle must replay only the parts the native backup did not mirror.
        if (has_backup() && !grants.empty())
        {
            if (std::ranges::any_of(grants, item_delivery::is_magic_reward))
            {
                staged_magic.insert(index);
            }
            const auto mirrored = [](const auto& grant)
            {
                return item_delivery::writes_inventory_backup(grant.grant_method);
            };
            if (std::all_of(grants.begin(), grants.end(), mirrored))
            {
                saved.add(index);
            }
            else if (std::any_of(grants.begin(), grants.end(), mirrored))
            {
                partial.insert(index);
            }
        }
        retry_preserved.erase(index);
    }
} // namespace kh3ap::reconciliation
