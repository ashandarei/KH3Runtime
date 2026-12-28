#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "kh3ap/features/world/portals/portal_reflection.h"
#include "kh3ap/features/world/portals/portal_gate_inventory.h"
#include "kh3ap/features/world/space/space_access.h"
#include "kh3ap/bridge/rewards/reconciliation/reconciliation.h"
#include <DynamicOutput/DynamicOutput.hpp>
#include <limits>

namespace kh3ap::portals
{
    using namespace RC::Unreal;

    bool PortalGateInventory::sync(const std::shared_ptr<const reconciliation::View>& snapshot,
                                   const RuntimeSpaceAccess& access,
                                   const std::function<UObject*()>& pawn)
    {
        const auto& view = *snapshot;
        if (!view.ready || view.seed != access.seed || view.slot != access.ap_slot)
        {
            return true;
        }
        const auto count = static_cast<int64_t>(view.gates.available(view.gate_receipts));
        const auto signature = std::tie(view.seed, view.epoch, count);
        if (gate_inventory_synced && signature == gate_inventory_signature)
        {
            return true;
        }
        if (gate_inventory_view != snapshot && view.delivery)
        {
            for (const auto& grant : view.delivery->grants)
            {
                if (grant.runtime_token == L"KEY_ITEM20")
                {
                    // Delivery must publish a new view before this is actionable.
                    return true;
                }
            }
        }
        auto* sora = pawn();
        // Delivery/load publications and possession changes wake unfinished
        // synchronization. Do not repeatedly query native inventory while idle.
        if (gate_inventory_view == snapshot && gate_inventory_pawn.Get() == sora)
        {
            return false;
        }
        gate_inventory_view = snapshot;
        gate_inventory_pawn = make_uobject_weak(sora);
        if (!is_uobject_valid_fast(sora))
        {
            return false;
        }
        auto* owner = library(L"/Script/TresGame.Default__TresGameBlueprintLibrary");
        const auto stock = [&]()
        {
            Call query(owner, L"BP_TresGetBackyardItemNum");
            query.object_arg(L"WorldContextObject", sora);
            if (!write_name_or_string_function_param(query.field(L"InItemKeyName"),
                                                     query.data.data(), L"KEY_ITEM20"))
            {
                throw std::runtime_error("gate_inventory_token");
            }
            auto* result = query.field(L"ReturnValue");
            if (result->GetClass().GetName() != L"IntProperty" ||
                result->GetElementSize() != sizeof(int32_t))
            {
                throw std::runtime_error("gate_inventory_layout");
            }
            query.run();
            return *result->ContainerPtrToValuePtr<int32_t>(query.data.data());
        };
        const int actual = stock();
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        RC::Output::send<RC::LogLevel::Normal>(
            L"[KH3APProbeCpp] Gate Opener inventory native={} unspent={}\n", actual, count);
#endif
        if (actual < count || actual > std::numeric_limits<uint8_t>::max())
        {
            return false;
        }
        for (int remaining = actual; remaining > count; --remaining)
        {
            Call drop(owner, L"BP_TresDropBackyardItemOne");
            drop.object_arg(L"WorldContextObject", sora);
            if (!write_name_or_string_function_param(drop.field(L"InItemKeyName"), drop.data.data(),
                                                     L"KEY_ITEM20"))
            {
                throw std::runtime_error("gate_inventory_drop_token");
            }
            drop.run();
        }
        if (stock() != count)
        {
            throw std::runtime_error("gate_inventory_readback");
        }
        gate_inventory_signature = signature;
        gate_inventory_synced = true;
        return true;
    }
} // namespace kh3ap::portals
