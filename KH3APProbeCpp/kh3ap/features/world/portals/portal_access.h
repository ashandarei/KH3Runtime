#pragma once
#include "kh3ap/features/world/portals/gate_opener_policy.h"
#include "kh3ap/features/world/space/space_access.h"
#include <optional>

namespace kh3ap::portals
{
    // A bridge refresh can change which slot the same ledger belongs to.
    // Keep unfinished possession checks separate from ledger notifications.
    class PortalGateSchedule
    {
    public:
        enum class Work
        {
            Idle,
            Refresh,
            RetryInventory
        };

        [[nodiscard]] Work due(uint64_t revision) const
        {
            if (observed != revision)
            {
                return Work::Refresh;
            }
            return inventory_pending ? Work::RetryInventory : Work::Idle;
        }

        void updated(uint64_t revision, bool inventory_ready)
        {
            observed = revision;
            inventory_pending = !inventory_ready;
        }

    private:
        std::optional<uint64_t> observed;
        bool inventory_pending{};
    };

    // Shared by the Blueprint queries, Gate Opener menu and portrait renderer.
    struct PortalAccess
    {
        explicit PortalAccess(RuntimeSpaceAccess::BridgeResolver bridge) : space(std::move(bridge))
        {
        }

        RuntimeSpaceAccess space;
        uint64_t level_lock_revision{};

        // Only changes to visible doors require a new presentation pass.
        bool refresh()
        {
            const auto before_world_count = space.level_lock_world_count;
            const auto before_allowed = space.allowed;
            const auto before_seed = space.seed;
            const bool before_ready = space.access_ready;
            const auto before_party = space.party_portals;
            const bool before_kh02 = space.kh02_enabled;
            space.refresh(
                [](auto&, auto&, auto, bool)
                {
                });
            // A Caribbean route item can change the cap without changing doors.
            if (before_ready != space.access_ready || before_seed != space.seed ||
                before_world_count != space.level_lock_world_count)
            {
                ++level_lock_revision;
            }
            return before_allowed != space.allowed || before_seed != space.seed ||
                   before_ready != space.access_ready || before_party != space.party_portals ||
                   before_kh02 != space.kh02_enabled;
        }

        bool sync_gates(const std::wstring& seed, int64_t slot, int64_t epoch,
                        const gate_opener::State& state)
        {
            // Compare only the ledger that applies to this player. A stale publication
            // must neither keep a previous slot's doors open nor wake the Garden every frame.
            const bool matches = seed == space.seed && slot == space.ap_slot;
            if (gate_seed == seed && gate_epoch == epoch &&
                (matches ? gates.spent == state.spent : gates.spent.empty()))
            {
                return false;
            }
            gate_seed = seed;
            gate_epoch = epoch;
            gates = matches ? state : gate_opener::State{};
            return true;
        }

        bool uses_party_unlock(int portal) const
        {
            return space.party_portals.contains(portal);
        }
        bool overrides_stock_unlock(int portal) const
        {
            return portal == data_garden_id || uses_party_unlock(portal) || gates.opened(portal) ||
                   (portal == portals::dark_world_portal_id && space.kh02_enabled);
        }
        bool owned(int portal) const
        {
            if (portal == data_garden_id)
            {
                return true;
            }
            if (portal == portals::dark_world_portal_id && space.kh02_enabled)
            {
                return space.access_ready && space.allowed.contains(L"dw");
            }
            const auto* def = portals::by_id(portal);
            return space.access_ready && def &&
                   (gates.opened(portal) || space.allowed.contains(std::wstring{def->code}));
        }

        bool show_portrait(int portal) const
        {
            return uses_party_unlock(portal) && space.access_ready && !owned(portal);
        }
        bool dark_world_available() const
        {
            return space.access_ready &&
                   (!uses_party_unlock(dark_world_portal_id) ||
                    gates.opened(dark_world_portal_id) || space.allowed.contains(L"dw"));
        }
        bool gate_candidate(int portal) const
        {
            // A Gate Opener cannot replace the KH0.2 chapter's configured portal unlock.
            return portal != data_garden_id && space.access_ready && by_id(portal) &&
                   !gates.opened(portal) && !(portal == dark_world_portal_id && space.kh02_enabled);
        }

    private:
        gate_opener::State gates;
        std::wstring gate_seed;
        int64_t gate_epoch{-1};
    };
} // namespace kh3ap::portals
