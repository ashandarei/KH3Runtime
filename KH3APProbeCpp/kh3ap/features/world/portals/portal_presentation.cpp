#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "kh3ap/features/world/portals/portal_reflection.h"
#include "kh3ap/features/world/portals/portal_presentation.h"
#include "kh3ap/bridge/transport/bridge_io_helpers.h"
#include "kh3ap/bridge/utilities.h"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/Property/FBoolProperty.hpp>

namespace kh3ap::portals
{
    using namespace RC::Unreal;

    namespace
    {
        constexpr auto portal_animation_interval = std::chrono::milliseconds(33);
        float game_time(UObject* context)
        {
            Call c(library(L"/Script/Engine.Default__GameplayStatics"), L"GetTimeSeconds");
            c.object_arg(L"WorldContextObject", context);
            c.run();
            auto* p = c.field(L"ReturnValue");
            if (p->GetClass().GetName() != L"FloatProperty" || p->GetElementSize() != sizeof(float))
            {
                throw std::runtime_error("portal_time");
            }
            return *p->ContainerPtrToValuePtr<float>(c.data.data());
        }
        bool loading_closed()
        {
            Call c(library(L"/Script/TresGame.Default__TresGameBlueprintLibrary"),
                   L"TresUI_IsClosedLoadingScreen");
            auto* result = c.field(L"ReturnValue");
            if (!result->IsA<FBoolProperty>() || c.function->GetParmsSize() != 1)
            {
                throw std::runtime_error("portal_loading_layout");
            }
            c.run();
            return static_cast<FBoolProperty*>(result)->GetPropertyValueInContainer(c.data.data());
        }
    } // namespace

    void PortalPresentation::add_actor(UObject* actor, int id)
    {
        Entry e;
        e.actor = make_uobject_weak(actor);
        e.id = id;
        entries.push_back(e);
    }

    void PortalPresentation::log_release() const
    {
        RC::Output::send<RC::LogLevel::Normal>(
            STR("[KH3APProbeCpp] Party portals releasing before map jump actors={} "
                "canvases={} sources={}\n"),
            entries.size(), canvases.size(), portraits.size());
    }

    bool PortalPresentation::gate_locked(int portal) const
    {
        if (!access.gate_candidate(portal))
        {
            return false;
        }
        for (const auto& entry : entries)
        {
            if (entry.id == portal)
            {
                auto* actor = entry.actor.Get();
                if (!is_uobject_valid_fast(actor))
                {
                    return false;
                }
                Call query(actor, L"IsEnabled");
                auto* result = query.field(L"OutEnabled");
                if (!result->IsA<FBoolProperty>())
                {
                    return false;
                }
                query.run();
                return !static_cast<FBoolProperty*>(result)->GetPropertyValueInContainer(
                    query.data.data());
            }
        }
        return !access.owned(portal);
    }

    void PortalPresentation::clear(bool restore_materials)
    {
        for (auto& e : entries)
        {
            auto* actor = e.actor.Get();
            auto* original = e.original.Get();
            if (restore_materials && e.shown && is_uobject_valid_fast(actor) &&
                is_uobject_valid_fast(original))
            {
                if (auto* mesh = object_property(actor, L"MyMesh"))
                {
                    try
                    {
                        set_material(mesh, original);
                    }
                    catch (const std::exception&)
                    {
                    }
                }
            }
            if (e.rooted && is_uobject_valid_fast(original))
            {
                original->ClearRootSet();
            }
            if (auto* material = e.material.Get();
                e.material_rooted && is_uobject_valid_fast(material))
            {
                material->ClearRootSet();
            }
        }
        for (auto& [name, canvas] : canvases)
        {
            if (auto* object = canvas.target.Get(); is_uobject_valid_fast(object))
            {
                object->ClearRootSet();
            }
        }
        for (auto& [path, portrait] : portraits)
        {
            if (auto* object = portrait.source.Get();
                portrait.rooted && is_uobject_valid_fast(object))
            {
                object->ClearRootSet();
            }
        }
        const bool had_resources = has_resources();
        canvases.clear();
        entries.clear();
        requested.clear();
        portraits.clear();
        presentation_pending = true;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        loading_closed_at.reset();
        first_present_delay_ms.reset();
        prepared_while_loading = false;
#endif
        if (had_resources)
        {
            published_status.clear();
            if (!access.space.bridge.empty())
            {
                write_text_file_atomic_verified(
                    access.space.bridge / L"runtime_portal_state.json",
                    "{\"phase\":\"travel\",\"render_targets\":0,\"portals\":[]}\n");
            }
        }
    }
    std::ostringstream PortalPresentation::portal_status_prefix()
    {
        std::ostringstream status;
        status << "{\"party_portals\":" << (!access.space.party_portals.empty() ? "true" : "false")
               << ",\"ready\":" << (access.space.access_ready ? "true" : "false")
               << ",\"presentation\":\"stock_portal_mark\",\"render_targets\":" << canvases.size()
               << ",\"portals\":[";
        bool first = true;
        for (auto& e : entries)
        {
            if (!first)
            {
                status << ',';
            }
            first = false;
            status << "{\"id\":" << e.id << ",\"owned\":" << (access.owned(e.id) ? "true" : "false")
                   << ",\"party_portal\":" << (access.uses_party_unlock(e.id) ? "true" : "false")
                   << ",\"portrait_shown\":" << (e.shown ? "true" : "false")
                   << ",\"unlock_timer_stopped\":" << (e.timer_stopped ? "true" : "false") << '}';
        }
        return status;
    }
    void PortalPresentation::publish_portal_status(std::ostringstream& status)
    {
        status << "]";
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        status << ",\"prepared_while_loading\":" << (prepared_while_loading ? "true" : "false")
               << ",\"first_present_delay_ms\":";
        if (first_present_delay_ms)
        {
            status << *first_present_delay_ms;
        }
        else
        {
            status << "null";
        }
        status << ",\"access_refreshes\":" << access_refreshes
               << ",\"presentation_passes\":" << presentation_passes
               << ",\"stopped_timers\":" << stopped_timers
               << ",\"context_validations\":" << context_validations;
#endif
        status << "}";
        auto payload = std::move(status).str();
        if (!access.space.bridge.empty() && payload != published_status &&
            write_text_file_atomic_verified(access.space.bridge / L"runtime_portal_state.json",
                                            payload))
        {
            published_status = std::move(payload);
        }
    }

    PortalPresentation::Result PortalPresentation::tick(Clock::time_point now,
                                                        const FWeakObjectPtr& observed_pawn)
    {
        if (entries.empty() || now < next_animation)
        {
            return Result::Done;
        }
        next_animation = now + portal_animation_interval;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        const std::optional<std::filesystem::path> diagnostic_directory =
            access.space.bridge.empty() ? std::nullopt : std::optional{access.space.bridge};
        const bool diagnostic_event = diagnostic_requests.update(diagnostic_directory);
#else
        constexpr bool diagnostic_event = false;
#endif
        const bool animate_portraits =
            std::any_of(entries.begin(), entries.end(),
                        [](const auto& e)
                        {
                            const auto* def = portals::by_id(e.id);
                            return e.shown && (e.current_face < 0 || (def && !def->second.empty()));
                        });
        if (!presentation_pending && !animate_portraits && !diagnostic_event)
        {
            return Result::Done;
        }
        // Resolve the cached weak pawn only when doing real presentation,
        // animation or requested diagnostic work; no world/pawn discovery.
        auto* context = observed_pawn.Get();
        if (!is_uobject_valid_fast(context))
        {
            return Result::LostContext;
        }
        ++step;
        // Prepare only for the new pawn's verified viewport world. Keep
        // the asset/resource stages a frame apart, but do that work while
        // Garden is loading instead of adding seconds after arrival.
        const bool update_presentation = presentation_pending;
        if (update_presentation)
        {
            for (auto& e : entries)
            {
                prepare(context, e);
            }
        }
        if (update_presentation && !loading_closed())
        {
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            prepared_while_loading |=
                !canvases.empty() && std::all_of(entries.begin(), entries.end(),
                                                 [this](const auto& e)
                                                 {
                                                     return prepared(e);
                                                 });
#endif
            return Result::Done;
        }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        if (!loading_closed_at)
        {
            loading_closed_at = now;
        }
#endif
        if (update_presentation)
        {
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            ++presentation_passes;
#endif
            bool complete = access.space.access_ready;
            for (auto& e : entries)
            {
                apply_access(e);
                render(context, e);
                complete = complete && prepared(e) &&
                           (access.owned(e.id) || !access.uses_party_unlock(e.id) || e.shown);
            }
            presentation_pending = !complete;
        }
        // A presentation pass can have just made a solo portrait visible.
        if (animate_portraits || update_presentation)
        {
            const float time = game_time(context);
            for (auto& e : entries)
            {
                animate(e, time);
            }
        }
        if (!update_presentation && !diagnostic_event)
        {
            return Result::Done;
        }
        auto result = Result::Done;
        auto status = portal_status_prefix();
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        record_first_present(now);
        if (diagnostic_event && process_canvas_requests(context))
        {
            result = Result::RefreshContext;
        }
#endif
        publish_portal_status(status);
        return result;
    }
} // namespace kh3ap::portals
