#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "kh3ap/features/world/portals/portal_service.h"
#include "kh3ap/features/world/portals/portal_access.h"
#include "kh3ap/features/world/portals/final_door.h"
#include "kh3ap/features/world/portals/portal_gate_inventory.h"
#include "kh3ap/features/world/portals/portal_presentation.h"
#include "kh3ap/features/world/portals/portal_reflection.h"
#include "kh3ap/features/player/context/current_player.h"
#include "kh3ap/core/objects/asset_load_helpers.h"
#include "kh3ap/bridge/transport/pipe_transport.h"
#include "kh3ap/bridge/rewards/reconciliation/reconciliation.h"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/AActor.hpp>
#include <Unreal/World.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/FFrame.hpp>
#include <Unreal/GameplayStatics.hpp>
#include <Unreal/TArray.hpp>
#include <Unreal/Property/FBoolProperty.hpp>

namespace kh3ap
{
    using namespace RC::Unreal;

    using portals::object_property;
    using portals::PortalPresentation;

    struct RuntimePortalService::Impl
    {
        portals::PortalAccess access;
        portals::PortalGateInventory inventory;
        portals::FinalDoor final_door;
        PortalPresentation presentation{access};
        std::function<UObject*()> pawn;
        inline static Impl* instance{};
        FWeakObjectPtr observed_pawn, observed_world, engine, departing_world;
        bool travel_pending{}, garden_active{}, data_active{}, context_refresh_pending{true};
        uint64_t consumed_input_generation{};
        bool access_refresh_pending{true};
        portals::PortalGateSchedule gate_schedule;
        bool warned{};
        Impl(RuntimeSpaceAccess::BridgeResolver b, std::function<UObject*()> p)
            : access(std::move(b)), pawn(std::move(p))
        {
            instance = this;
        }
        ~Impl()
        {
            clear();
            if (instance == this)
            {
                instance = nullptr;
            }
        }
        void clear(bool restore_materials = true)
        {
            final_door.clear(restore_materials);
            presentation.clear(restore_materials);
        }

        bool has_resources() const
        {
            return final_door.has_mark() || presentation.has_resources();
        }

        void on_map_jump()
        {
            if (!travel_pending)
            {
                departing_world = make_uobject_weak(current_world());
            }
            travel_pending = true;
            if (has_resources() || data_active)
            {
                presentation.log_release();
                // These rooted MIDs/targets have a map actor as their Outer. A
                // weak handle alone cannot stop a root from retaining that world.
                // Do not call SetMaterial on actors during world teardown.
                clear(false);
            }
            observed_pawn = FWeakObjectPtr{};
            observed_world = FWeakObjectPtr{};
            garden_active = data_active = false;
            context_refresh_pending = false;
            access_refresh_pending = true;
            presentation.reset_animation();
        }
        UObject* current_world()
        {
            auto* owner = engine.Get();
            if (!is_uobject_valid_fast(owner))
            {
                owner = UObjectGlobals::StaticFindObject<UObject*>(
                    nullptr, nullptr, L"/Engine/Transient.TresGameEngine_0");
                if (!is_uobject_valid_fast(owner))
                {
                    return nullptr;
                }
                engine = make_uobject_weak(owner);
            }
            auto* viewport = object_property(owner, L"GameViewport");
            return viewport ? object_property(viewport, L"World") : nullptr;
        }
        static int id(UObject* o)
        {
            if (!is_uobject_valid_fast(o))
            {
                return -1;
            }
            auto* p = o->GetPropertyByNameInChain(L"PortalID");
            return p && p->GetClass().GetName() == L"IntProperty" &&
                           p->GetElementSize() == sizeof(int32_t)
                       ? *p->ContainerPtrToValuePtr<int>(o)
                       : -1;
        }
        static void advance_query_frame(FFrame& stack)
        {
            auto* frame = reinterpret_cast<FFrame_50_AndBelow*>(&stack);
            if (frame->Code)
            {
                ++frame->Code;
            }
        }
        static void mode_thunk(UObject* object, FFrame& stack, void* result)
        {
            advance_query_frame(stack);
            if (result)
            {
                *static_cast<uint8_t*>(result) =
                    instance && instance->access.overrides_stock_unlock(id(object));
            }
        }
        static void enabled_thunk(UObject* o, FFrame& stack, void* result)
        {
            advance_query_frame(stack);
            if (result)
            {
                *static_cast<uint8_t*>(result) = instance && instance->access.owned(id(o));
            }
        }
        static void portraits_thunk(UObject* o, FFrame& stack, void* result)
        {
            advance_query_frame(stack);
            const bool show = instance && instance->access.show_portrait(id(o));
            if (result)
            {
                *static_cast<uint8_t*>(result) = show;
            }
            // The stock paint event may have created a new mesh-slot MID. Reassert
            // the cached portrait in response to that event, not by polling slots.
            if (show)
            {
                instance->presentation.invalidate();
                instance->context_refresh_pending = true;
            }
        }
        static void kh02_route_thunk(UObject* object, FFrame& stack, void* result)
        {
            advance_query_frame(stack);
            if (result)
            {
                *static_cast<uint8_t*>(result) =
                    instance && id(object) == portals::dark_world_portal_id &&
                    instance->access.space.access_ready && instance->access.space.kh02_enabled;
            }
        }
        static void dark_world_thunk(UObject* object, FFrame& stack, void* result)
        {
            advance_query_frame(stack);
            const bool allowed = instance && id(object) == portals::dark_world_portal_id &&
                                 instance->access.dark_world_available();
            if (result)
            {
                *static_cast<uint8_t*>(result) = allowed;
            }
        }
        void bind(UClass* klass)
        {
            auto* cdo = klass->GetClassDefaultObject();
            const auto bind_query = [cdo](const wchar_t* name, auto thunk)
            {
                auto* fn =
                    is_uobject_valid_fast(cdo) ? cdo->GetFunctionByNameInChain(name) : nullptr;
                auto* ret = is_uobject_valid_fast(fn) ? fn->GetReturnProperty() : nullptr;
                if (!ret || !ret->IsA<FBoolProperty>() || fn->GetNumParms() != 1 ||
                    fn->GetParmsSize() != 1 || fn->GetReturnValueOffset() != 0)
                {
                    throw std::runtime_error("portal_query_signature");
                }
                fn->SetFuncPtr(thunk);
                fn->GetFunctionFlags() |= FUNC_Native;
            };
            bind_query(L"APPartyPortalMode", mode_thunk);
            bind_query(L"APPartyPortalEnabled", enabled_thunk);
            bind_query(L"APPartyPortalPortraits", portraits_thunk);
            bind_query(L"APKH02RouteActive", kh02_route_thunk);
            bind_query(L"APDarkWorldAvailable", dark_world_thunk);
        }
        void refresh_access()
        {
            const auto generation = pipe::input_generation();
            if (generation != consumed_input_generation)
            {
                consumed_input_generation = generation;
                access_refresh_pending = true;
            }
            if (!access_refresh_pending)
            {
                return;
            }
            access_refresh_pending = false;
            gate_schedule = {};
            final_door.invalidate();
            const bool had_pair = access.space.items.contains(L"Oathkeeper") &&
                                  access.space.items.contains(L"Oblivion");
            const bool doors_changed = access.refresh();
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            ++presentation.access_refreshes;
#endif
            if (data_active && had_pair != (access.space.items.contains(L"Oathkeeper") &&
                                            access.space.items.contains(L"Oblivion")))
            {
                presentation.invalidate_data_battles();
            }
            if (doors_changed)
            {
                presentation.invalidate();
                context_refresh_pending = true;
                presentation.reset_animation();
            }
        }
        void refresh_context()
        {
            // Consume an actual lifecycle/paint/receipt event once. Never keep a
            // pending check armed until travel happens to finish.
            context_refresh_pending = false;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            ++presentation.context_validations;
#endif
            auto* world = current_world();
            // A ready event from the departing world's fade cannot recreate roots.
            // The new world's player/map-ready event will arm a fresh check.
            if (travel_pending)
            {
                if (!is_uobject_valid_fast(world) || world == departing_world.Get())
                {
                    return;
                }
                travel_pending = false;
                departing_world = FWeakObjectPtr{};
            }
            // Portal materials belong to the current Garden world. An owned
            // ally can provide that context while Sora is parked or absent.
            auto* context = runtime_current_player_pawn();
            const bool in_data_room =
                is_uobject_valid_fast(world) &&
                world->GetFullName().find(L"/Game/Levels/rg_DLC/rg_03/rg_03.rg_03") !=
                    std::wstring::npos;
            if (!is_uobject_valid_fast(context) || !is_uobject_valid_fast(world) ||
                (!in_data_room &&
                 world->GetFullName().find(L"/Game/Maps/GardenOfAssemblage/umap/GoA_01.") ==
                     std::wstring::npos &&
                 world->GetFullName().find(L"/Game/Maps/GardenOfAssemblage/umap/GoA_02.") ==
                     std::wstring::npos) ||
                static_cast<AActor*>(context)->GetWorld() != world)
            {
                if (has_resources() || data_active)
                {
                    clear(false);
                }
                observed_pawn = FWeakObjectPtr{};
                observed_world = FWeakObjectPtr{};
                garden_active = data_active = false;
                return;
            }
            if (observed_world.Get() != world)
            {
                clear(false);
                observed_world = make_uobject_weak(world);
                access_refresh_pending = true;
                refresh_access();
            }
            observed_pawn = make_uobject_weak(context);
            garden_active = !in_data_room;
            data_active = in_data_room;
            final_door.refresh_clears(true);
            if (data_active)
            {
                presentation.invalidate_data_battles();
                return;
            }
            final_door.bind(context);
            if (!presentation.actor_count())
            {
                for (auto* path : {L"/Game/Maps/GardenOfAssemblage/uasset/Textures/Portals/"
                                   L"Portal_Base.Portal_Base_C"})
                {
                    auto* klass = find_loaded_runtime_asset_class(path);
                    if (!klass)
                    {
                        continue;
                    }
                    bind(klass);
                    TArray<AActor*> actors;
                    UGameplayStatics::GetAllActorsOfClass(context, klass, actors);
                    for (auto* actor : actors)
                    {
                        if (is_uobject_valid_fast(actor) && portals::by_id(id(actor)))
                        {
                            presentation.add_actor(actor, id(actor));
                        }
                    }
                }
                RC::Output::send<RC::LogLevel::Normal>(
                    STR("[KH3APProbeCpp] Party portals bound actors={} party={} "
                        "travel_guards=lifecycle_events\n"),
                    presentation.actor_count(), access.space.party_portals.size());
            }
        }
        void sync_gates()
        {
            // Read the revision before the snapshot. A publication racing this
            // read will be observed again on the next update.
            const auto revision = reconciliation::view_revision();
            using Work = portals::PortalGateSchedule::Work;
            const auto work = gate_schedule.due(revision);
            if (work == Work::Idle)
            {
                return;
            }
            const auto view = reconciliation::view();
            if (work == Work::Refresh)
            {
                if (access.sync_gates(view->seed, view->slot, view->epoch, view->gates))
                {
                    presentation.invalidate();
                    context_refresh_pending = true;
                }
                final_door.invalidate();
            }
            gate_schedule.updated(revision, inventory.sync(view, access.space, pawn));
        }
        void tick(std::chrono::steady_clock::time_point now)
        {
            refresh_access();
            try
            {
                sync_gates();
                if (context_refresh_pending)
                {
                    refresh_context();
                }
                if (!travel_pending && (garden_active || data_active) &&
                    final_door.refresh_clears(false))
                {
                    if (data_active)
                    {
                        presentation.invalidate_data_battles();
                    }
                }
                if (!travel_pending && data_active)
                {
                    presentation.tick_data_battles(now, observed_pawn, final_door.clears);
                    return;
                }
                const bool active = !travel_pending && garden_active;
                final_door.tick(now, access.space, observed_pawn, active);
                if (!active)
                {
                    return;
                }
                const auto result = presentation.tick(now, observed_pawn);
                if (result == PortalPresentation::Result::LostContext)
                {
                    clear(false);
                    garden_active = false;
                    observed_pawn = FWeakObjectPtr{};
                    observed_world = FWeakObjectPtr{};
                }
                else if (result == PortalPresentation::Result::RefreshContext)
                {
                    context_refresh_pending = true;
                }
            }
            catch (const std::exception& ex)
            {
                if (!warned)
                {
                    RC::Output::send<RC::LogLevel::Warning>(
                        STR("[KH3APProbeCpp] Portal service: {}\n"),
                        std::wstring{ex.what(), ex.what() + std::strlen(ex.what())});
                }
                warned = true;
            }
        }
    };
    RuntimePortalService::RuntimePortalService(RuntimeSpaceAccess::BridgeResolver bridge,
                                               std::function<UObject*()> pawn)
        : impl_(std::make_unique<Impl>(std::move(bridge), std::move(pawn)))
    {
    }
    RuntimePortalService::~RuntimePortalService() = default;
    auto RuntimePortalService::kh02_access() -> portals::Kh02Access
    {
        if (!Impl::instance)
        {
            return {};
        }
        const auto& access = Impl::instance->access.space;
        return portals::kh02_access(access.access_ready, access.kh02_enabled,
                                    access.allowed.contains(L"dw"));
    }
    void RuntimePortalService::on_map_jump()
    {
        if (Impl::instance)
        {
            Impl::instance->on_map_jump();
        }
    }
    void RuntimePortalService::on_map_jump_canceled()
    {
        if (Impl::instance)
        {
            Impl::instance->travel_pending = false;
            Impl::instance->departing_world = FWeakObjectPtr{};
            notify_context_ready();
        }
    }
    void RuntimePortalService::notify_party_member_received()
    {
        if (Impl::instance)
        {
            Impl::instance->access_refresh_pending = true;
        }
    }
    void RuntimePortalService::notify_heart_piece_received()
    {
        if (Impl::instance)
        {
            Impl::instance->final_door.invalidate();
        }
    }
    void RuntimePortalService::notify_context_ready()
    {
        if (Impl::instance)
        {
            Impl::instance->context_refresh_pending = true;
            Impl::instance->access_refresh_pending = true;
            Impl::instance->presentation.invalidate();
            Impl::instance->presentation.reset_animation();
        }
    }
    void RuntimePortalService::tick(std::chrono::steady_clock::time_point now)
    {
        impl_->tick(now);
    }
    auto RuntimePortalService::level_lock_access_revision() -> uint64_t
    {
        return Impl::instance ? Impl::instance->access.level_lock_revision : 0;
    }
    auto RuntimePortalService::level_lock_world_count(const reconciliation::View& seed)
        -> std::optional<int>
    {
        const auto* service = Impl::instance;
        if (!service || !service->access.space.access_ready ||
            seed.seed != service->access.space.seed || seed.slot != service->access.space.ap_slot)
        {
            return {};
        }
        return service->access.space.level_lock_world_count;
    }
    auto RuntimePortalService::gate_opener_menu() -> std::wstring
    {
        auto* service = Impl::instance;
        const auto view = reconciliation::view();
        if (!service || !view->ready || !service->access.space.access_ready ||
            view->seed != service->access.space.seed || view->slot != service->access.space.ap_slot)
        {
            return L"0\tWaiting for this seed's inventory.";
        }
        std::wstring result = std::to_wstring(view->gates.available(view->gate_receipts)) +
                              L"\tSelect a locked world to open it";
        try
        {
            for (const auto& world : gate_opener::worlds)
            {
                const bool locked = !view->gates.opened(world.portal) &&
                                    service->presentation.gate_locked(world.portal);
                result += L"\n" + std::to_wstring(world.portal) + L"\t" + std::wstring{world.name} +
                          (locked ? L"\t1\t" : L"\t0\t") + gate_opener::texture(world);
            }
        }
        catch (...)
        {
            return L"0\tWorld access is not ready. Reopen this page after loading.";
        }
        return result;
    }
    auto RuntimePortalService::use_gate_opener(int portal) -> bool
    {
        auto* service = Impl::instance;
        const auto view = reconciliation::view();
        if (!service || !view->ready || view->seed != service->access.space.seed ||
            view->slot != service->access.space.ap_slot ||
            !view->gates.available(view->gate_receipts) || view->gates.opened(portal))
        {
            return false;
        }
        try
        {
            if (!service->presentation.gate_locked(portal))
            {
                return false;
            }
        }
        catch (...)
        {
            return false;
        }
        reconciliation::open_gate(portal, *view);
        return true;
    }
} // namespace kh3ap
