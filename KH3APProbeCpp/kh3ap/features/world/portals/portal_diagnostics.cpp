#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "kh3ap/features/world/portals/portal_reflection.h"
#include "kh3ap/features/world/portals/portal_presentation.h"
#include "kh3ap/core/objects/asset_load_helpers.h"
#include <Unreal/Property/FBoolProperty.hpp>
#include <cmath>
#include "kh3ap/bridge/transport/bridge_io_helpers.h"
#include "kh3ap/bridge/utilities.h"
#include "kh3ap/bridge/serialization/json_fields.h"
#include <DynamicOutput/DynamicOutput.hpp>

namespace kh3ap::portals
{
    using namespace RC::Unreal;

    namespace
    {
        constexpr auto portrait_material_test_count = 8;
        constexpr auto portrait_material_source_test_start = 4;
        constexpr auto portrait_material_switch_cycle = 4;
        constexpr auto portrait_material_switch_on_count = 2;
        constexpr auto portrait_material_opacity_cycle = 2;
        float read_scalar(UObject* material, const wchar_t* name)
        {
            Call c(material, L"K2_GetScalarParameterValue");
            if (!write_name_or_string_function_param(c.field(L"ParameterName"), c.data.data(),
                                                     name))
            {
                throw std::runtime_error("portal_scalar_read");
            }
            c.run();
            auto* p = c.field(L"ReturnValue");
            if (p->GetElementSize() != sizeof(float) || p->GetClass().GetName() != L"FloatProperty")
            {
                throw std::runtime_error("portal_scalar_read_layout");
            }
            return *p->ContainerPtrToValuePtr<float>(c.data.data());
        }
    } // namespace

    void PortalPresentation::visual_probe(UObject* context)
    {
        const auto request = access.space.bridge / L"portal_visual_probe.request";
        if (!std::filesystem::exists(request))
        {
            return;
        }
        const auto output = access.space.bridge / L"portal_material_probes";
        std::filesystem::create_directories(output);
        std::ostringstream snapshot;
        snapshot << "{\"portals\":[";
        bool first = true;
        Entry* example = nullptr;
        for (auto& e : entries)
        {
            auto* actor = e.actor.Get();
            if (!is_uobject_valid_fast(actor))
            {
                continue;
            }
            auto* mesh = object_property(actor, L"MyMesh");
            if (!mesh)
            {
                continue;
            }
            Call actual(mesh, L"GetMaterial");
            actual.index();
            actual.run();
            auto* painted =
                try_read_function_object_param(actual.function, actual.data.data(), L"ReturnValue");
            auto* mid = e.shown ? e.material.Get() : painted;
            if (!is_uobject_valid_fast(mid))
            {
                continue;
            }
            if (!example && e.shown)
            {
                example = &e;
            }
            if (!first)
            {
                snapshot << ',';
            }
            first = false;
            auto* parent = object_property(mid, L"Parent");
            Call enabled(actor, L"IsEnabled");
            enabled.run();
            auto* answer = enabled.field(L"OutEnabled");
            if (!answer->IsA<FBoolProperty>())
            {
                throw std::runtime_error("portal_enabled_probe_layout");
            }
            auto* timer = actor->GetPropertyByNameInChain(L"TEnabledTimer");
            Call active(library(L"/Script/Engine.Default__KismetSystemLibrary"),
                        L"K2_IsTimerActiveHandle");
            auto* handle = active.field(L"Handle");
            if (!timer || !timer->IsA<FStructProperty>() || !handle->IsA<FStructProperty>() ||
                timer->GetElementSize() != handle->GetElementSize())
            {
                throw std::runtime_error("portal_timer_probe_layout");
            }
            active.object_arg(L"WorldContextObject", actor);
            std::memcpy(handle->ContainerPtrToValuePtr<void>(active.data.data()),
                        timer->ContainerPtrToValuePtr<void>(actor), timer->GetElementSize());
            active.run();
            auto* timer_answer = active.field(L"ReturnValue");
            if (!timer_answer->IsA<FBoolProperty>())
            {
                throw std::runtime_error("portal_timer_probe_result");
            }
            Call mark(mid, L"K2_GetTextureParameterValue");
            write_name_or_string_function_param(mark.field(L"ParameterName"), mark.data.data(),
                                                L"Mark_Texture");
            mark.run();
            auto* icon =
                try_read_function_object_param(mark.function, mark.data.data(), L"ReturnValue");
            snapshot << "{\"id\":" << e.id
                     << ",\"assigned\":" << (painted == mid ? "true" : "false")
                     << ",\"portrait_shown\":" << (e.shown ? "true" : "false") << ",\"enabled\":"
                     << (static_cast<FBoolProperty*>(answer)->GetPropertyValueInContainer(
                             enabled.data.data())
                             ? "true"
                             : "false")
                     << ",\"unlock_timer_active\":"
                     << (static_cast<FBoolProperty*>(timer_answer)
                                 ->GetPropertyValueInContainer(active.data.data())
                             ? "true"
                             : "false")
                     << ",\"parent\":\"" << json_escape(parent ? parent->GetFullName() : L"")
                     << "\",\"mark\":\"" << json_escape(icon ? icon->GetFullName() : L"")
                     << "\",\"scalars\":{";
            bool comma = false;
            for (auto name : {L"Switch_Mark", L"Switch_Black", L"Mark_Opacity",
                              L"Mark_emmsivePower", L"Mark_BumpOffset", L"Mark_OffsetY_2"})
            {
                if (comma)
                {
                    snapshot << ',';
                }
                comma = true;
                snapshot << '"' << json_escape(name) << "\":" << read_scalar(mid, name);
            }
            snapshot << "},\"colors\":{";
            comma = false;
            for (auto name : {L"Color_Bluie", L"Color_Red"})
            {
                Call read(mid, L"K2_GetVectorParameterValue");
                write_name_or_string_function_param(read.field(L"ParameterName"), read.data.data(),
                                                    name);
                read.run();
                auto* returned = read.field(L"ReturnValue");
                if (!returned->IsA<FStructProperty>() ||
                    returned->GetElementSize() != sizeof(std::array<float, 4>))
                {
                    throw std::runtime_error("portal_probe_color_layout");
                }
                std::array<float, 4> value{};
                std::memcpy(value.data(), returned->ContainerPtrToValuePtr<void>(read.data.data()),
                            sizeof(value));
                if (comma)
                {
                    snapshot << ',';
                }
                comma = true;
                snapshot << '"' << json_escape(name) << "\":[" << value[0] << ',' << value[1] << ','
                         << value[2] << ',' << value[3] << ']';
            }
            snapshot << "}}";
        }
        snapshot << "]}";
        write_text_file_atomic_verified(output / L"snapshot.json", snapshot.str());
        if (read_text_file(request).value_or("") == "snapshot")
        {
            std::filesystem::remove(request);
            return;
        }
        if (!example)
        {
            return;
        }
        auto* current = example->material.Get();
        auto* stock_parent = object_property(current, L"Parent");
        const auto* def = portals::by_id(example->id);
        auto* source = find_loaded_runtime_asset(portrait_path(def->portrait_a));
        const auto target = canvases.at(std::wstring{def->portrait_a}).target;
        auto* rendering = library(L"/Script/Engine.Default__KismetRenderingLibrary");
        for (int test = 0; test < portrait_material_test_count; ++test)
        {
            Call make(library(L"/Script/Engine.Default__KismetMaterialLibrary"),
                      L"CreateDynamicMaterialInstance");
            make.object_arg(L"WorldContextObject", context);
            make.object_arg(L"Parent", stock_parent);
            make.run();
            auto* mid =
                try_read_function_object_param(make.function, make.data.data(), L"ReturnValue");
            if (!is_uobject_valid_fast(mid))
            {
                throw std::runtime_error("portal_probe_mid");
            }
            mid->SetRootSet();
            const auto weak_mid = make_uobject_weak(mid);
            Call copy(mid, L"CopyInterpParameters");
            copy.object_arg(L"Source", current);
            copy.run();
            texture(mid, L"Mark_Texture",
                    test >= portrait_material_source_test_start ? source : target.Get());
            scalar(mid, L"Mark_emmsivePower", portrait_emissive_power);
            scalar(mid, L"Switch_Mark",
                   test % portrait_material_switch_cycle < portrait_material_switch_on_count ? 1.f
                                                                                             : 0.f);
            scalar(mid, L"Mark_Opacity", test % portrait_material_opacity_cycle ? 1.f : 0.f);
            Call create(rendering, L"CreateRenderTarget2D");
            create.object_arg(L"WorldContextObject", context);
            create.integer(L"Width", portrait_canvas_pixels);
            create.integer(L"Height", portrait_canvas_pixels);
            create.run();
            auto* image =
                try_read_function_object_param(create.function, create.data.data(), L"ReturnValue");
            if (!is_uobject_valid_fast(image))
            {
                throw std::runtime_error("portal_probe_target");
            }
            image->SetRootSet();
            const auto weak_target = make_uobject_weak(image);
            Call draw(rendering, L"DrawMaterialToRenderTarget");
            draw.object_arg(L"WorldContextObject", context);
            draw.object_arg(L"TextureRenderTarget", image);
            draw.object_arg(L"Material", mid);
            draw.run();
            Call save(rendering, L"ExportRenderTarget");
            save.object_arg(L"WorldContextObject", context);
            save.object_arg(L"TextureRenderTarget", image);
            const auto name = L"case_" + std::to_wstring(test) + L".hdr";
            if (!write_name_or_string_function_param(save.field(L"FilePath"), save.data.data(),
                                                     output.wstring()) ||
                !write_name_or_string_function_param(save.field(L"FileName"), save.data.data(),
                                                     name))
            {
                throw std::runtime_error("portal_probe_export");
            }
            save.run();
            if (auto* object = weak_mid.Get(); is_uobject_valid_fast(object))
            {
                object->ClearRootSet();
            }
            if (auto* object = weak_target.Get(); is_uobject_valid_fast(object))
            {
                object->ClearRootSet();
            }
        }
        std::filesystem::remove(request);
    }
    void PortalPresentation::visual_tuning()
    {
        // Bounded local material experiments reuse the verified active bridge.
        // This is excluded together with the other native agent handlers.
        const auto text = read_text_file(access.space.bridge / L"portal_visual_tuning.json");
        if (!text || *text == applied_visual_tuning)
        {
            return;
        }
        for (auto& e : entries)
        {
            if (e.shown)
            {
                if (auto* mid = e.material.Get(); is_uobject_valid_fast(mid))
                {
                    for (auto name :
                         {L"Switch_Mark", L"Mark_Opacity", L"Switch_Black", L"Mark_OffsetY_2"})
                    {
                        const auto key = json_escape(name);
                        if (auto value = JsonFieldReader::number_field(*text, key);
                            value && std::isfinite(*value) && *value >= -1.0 && *value <= 1.0)
                        {
                            scalar(mid, name, static_cast<float>(*value));
                        }
                    }
                }
            }
        }
        applied_visual_tuning = *text;
    }
    bool PortalPresentation::process_canvas_requests(UObject* context)
    {
        bool refresh_context = false;
        visual_tuning();
        visual_probe(context);
        const auto refresh_request = access.space.bridge / L"portal_refresh_canvases.request";
        if (std::filesystem::exists(refresh_request))
        {
            for (auto& [name, value] : canvases)
            {
                if (auto* target = value.target.Get(); is_uobject_valid_fast(target))
                {
                    target->ClearRootSet();
                }
            }
            canvases.clear();
            for (auto& e : entries)
            {
                e.current_face = -1;
                e.shown = false;
            }
            presentation_pending = true;
            refresh_context = true;
            std::filesystem::remove(refresh_request);
        }
        // Explicit local diagnostic request: inspect the offscreen icon
        // canvases, without a viewport capture or computer input.
        const auto capture_request = access.space.bridge / L"portal_capture_canvases.request";
        if (!canvases.empty() && std::filesystem::exists(capture_request))
        {
            const auto output = access.space.bridge / L"portal_canvases";
            std::filesystem::create_directories(output);
            for (auto& [name, value] : canvases)
            {
                if (auto* target = value.target.Get(); value.ready && is_uobject_valid_fast(target))
                {
                    Call export_image(library(L"/Script/Engine.Default__KismetRenderingLibrary"),
                                      L"ExportRenderTarget");
                    export_image.object_arg(L"WorldContextObject", context);
                    export_image.object_arg(L"TextureRenderTarget", target);
                    if (!write_name_or_string_function_param(export_image.field(L"FilePath"),
                                                             export_image.data.data(),
                                                             output.wstring()) ||
                        !write_name_or_string_function_param(export_image.field(L"FileName"),
                                                             export_image.data.data(),
                                                             name + L".hdr"))
                    {
                        throw std::runtime_error("portal_canvas_export");
                    }
                    export_image.run();
                }
            }
            std::filesystem::remove(capture_request);
        }
        return refresh_context;
    }

    void PortalPresentation::record_first_present(std::chrono::steady_clock::time_point now)
    {
        if (!first_present_delay_ms && !access.space.party_portals.empty() &&
            access.space.access_ready && !entries.empty() &&
            std::all_of(entries.begin(), entries.end(),
                        [this](const auto& e)
                        {
                            return !access.uses_party_unlock(e.id) || access.owned(e.id) || e.shown;
                        }))
        {
            first_present_delay_ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(now - *loading_closed_at)
                    .count();
            RC::Output::send<RC::LogLevel::Normal>(
                STR("[KH3APProbeCpp] Party portraits visible delay_ms={} "
                    "prepared_while_loading={}\n"),
                *first_present_delay_ms, prepared_while_loading);
        }
    }
} // namespace kh3ap::portals
