#pragma once
#include "kh3ap/core/objects/uobject_weak.h"
#include <functional>
#include <memory>
#include <tuple>
#include <string>
namespace kh3ap
{
    struct RuntimeSpaceAccess;
    namespace reconciliation
    {
        struct View;
    }
} // namespace kh3ap

namespace kh3ap::portals
{
    class PortalGateInventory
    {
    public:
        void sync(const reconciliation::View& view, const RuntimeSpaceAccess& access,
                  const std::function<RC::Unreal::UObject*()>& pawn);

    private:
        std::tuple<std::wstring, int64_t, int64_t> gate_inventory_signature;
        bool gate_inventory_synced{};
        std::shared_ptr<const reconciliation::View> gate_inventory_view;
        RC::Unreal::FWeakObjectPtr gate_inventory_pawn;
    };
} // namespace kh3ap::portals
