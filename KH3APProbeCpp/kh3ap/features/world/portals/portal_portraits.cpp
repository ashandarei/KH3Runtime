#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "kh3ap/features/world/portals/portal_reflection.h"
#include "kh3ap/features/world/portals/portal_presentation.h"
#include "kh3ap/core/objects/asset_load_helpers.h"
#include "kh3ap/features/world/portals/data_battle_policy.h"
#include <Unreal/Property/FBoolProperty.hpp>
#include <Unreal/FString.hpp>
#include <memory>
#include <cmath>

namespace kh3ap::portals
{
    using namespace RC::Unreal;

    namespace
    {
        constexpr auto portrait_mark_vertical_offset = .10f;
        constexpr auto portrait_mark_offset_intensity = .003f;
        constexpr auto portrait_backdrop_black_switch = .97f;
        constexpr auto portrait_mark_bump_offset = -.6f;
        constexpr std::array portrait_haze_color{.55f, .55f, .55f, 1.f};
        constexpr auto portrait_cycle_seconds = 8.f;
        constexpr auto portrait_face_seconds = 4.f;
        constexpr auto portrait_fade_seconds = .35f;
        constexpr auto portal_asset_load_uuid_base = 0x504f5200;
        constexpr float portrait_width_fraction = .48f;
        constexpr float portrait_height_fraction = .375f;
        constexpr float portrait_tint_channel = .38f;
        void draw_label(UObject* canvas, UObject* font, const std::wstring& label,
                        int32_t font_size, float x, float y)
        {
            Call draw(canvas, L"K2_DrawText");
            draw.object_arg(L"RenderFont", font);
            draw.floats<2>(L"ScreenPosition", {x, y});
            draw.floats<4>(L"RenderColor", {1.f, 1.f, 1.f, 1.f});
            auto* text = draw.field(L"RenderText");
            auto* size = font->GetPropertyByNameInChain(L"LegacyFontSize");
            if (!size || size->GetClass().GetName() != L"IntProperty" ||
                size->GetElementSize() != sizeof(int32_t) ||
                text->GetClass().GetName() != L"StrProperty" ||
                text->GetElementSize() != sizeof(FString) ||
                !write_bool_function_param(draw.field(L"bCentreX"), draw.data.data(), true) ||
                !write_bool_function_param(draw.field(L"bCentreY"), draw.data.data(), true))
            {
                throw std::runtime_error("portal_font_layout");
            }
            // This engine's canvas has no text scale. Restore the shared HUD font
            // immediately after the synchronous game-thread draw.
            struct ScopedText
            {
                FString* value;
                int32_t& points;
                int32_t previous;
                ~ScopedText()
                {
                    points = previous;
                    std::destroy_at(value);
                }
            };
            auto& points = *size->ContainerPtrToValuePtr<int32_t>(font);
            auto* value = text->ContainerPtrToValuePtr<FString>(draw.data.data());
            std::construct_at(value, label.c_str());
            ScopedText scoped{value, points, points};
            points = font_size;
            draw.run();
        }

        void color(UObject* material, const wchar_t* name, const std::array<float, 4>& value)
        {
            Call c(material, L"SetVectorParameterValue");
            if (!write_name_or_string_function_param(c.field(L"ParameterName"), c.data.data(),
                                                     name))
            {
                throw std::runtime_error("portal_color");
            }
            c.floats<4>(L"Value", value);
            c.run();
            Call read(material, L"K2_GetVectorParameterValue");
            if (!write_name_or_string_function_param(read.field(L"ParameterName"), read.data.data(),
                                                     name))
            {
                throw std::runtime_error("portal_color_read");
            }
            read.run();
            auto* returned = read.field(L"ReturnValue");
            if (!returned->IsA<FStructProperty>() || returned->GetElementSize() != sizeof(value))
            {
                throw std::runtime_error("portal_color_layout");
            }
            std::array<float, 4> actual{};
            std::memcpy(actual.data(), returned->ContainerPtrToValuePtr<void>(read.data.data()),
                        sizeof(actual));
            for (size_t i = 0; i < value.size(); ++i)
            {
                if (std::abs(actual[i] - value[i]) > portal_parameter_tolerance)
                {
                    throw std::runtime_error("portal_color_readback");
                }
            }
        }
    } // namespace

    std::wstring PortalPresentation::portrait_path(std::wstring_view name)
    {
        return L"/Game/UI/Icon/MenuFace/" + std::wstring{name} + L"." + std::wstring{name};
    }
    UObject* PortalPresentation::load(UObject* context, const std::wstring& path)
    {
        auto& value = portraits[path];
        if (auto* source = value.source.Get(); is_uobject_valid_fast(source))
        {
            return step >= value.ready_step ? source : nullptr;
        }
        if (auto* source = find_loaded_runtime_asset(path))
        {
            // A soft load alone does not retain the texture. Keep it alive
            // while the deferred Canvas draw uses its render resource, and
            // allow that resource to finish initialization before the bake.
            value.rooted = !source->HasAnyInternalFlags(EInternalObjectFlags::RootSet);
            if (value.rooted)
            {
                source->SetRootSet();
            }
            value.source = make_uobject_weak(source);
            if (value.source.Get() != source)
            {
                throw std::runtime_error("portal_portrait_weak");
            }
            value.ready_step = step + 1;
            return nullptr;
        }
        if (!requested.contains(path) &&
            request_runtime_asset_load(context, path, nullptr,
                                       portal_asset_load_uuid_base +
                                           static_cast<int>(requested.size())))
        {
            requested.insert(path);
        }
        return nullptr;
    }
    UObject* PortalPresentation::canvas(UObject* context, UObject* source_asset,
                                        std::wstring_view name, float face_center, UObject* second)
    {
        constexpr float portrait_canvas_extent = static_cast<float>(portrait_canvas_pixels);
        auto& value = canvases[std::wstring{name}];
        auto* target = value.target.Get();
        if (value.ready && is_uobject_valid_fast(target))
        {
            return target;
        }
        auto* rendering = library(L"/Script/Engine.Default__KismetRenderingLibrary");
        if (!is_uobject_valid_fast(target))
        {
            value = {};
            Call create(rendering, L"CreateRenderTarget2D");
            create.object_arg(L"WorldContextObject", context);
            create.integer(L"Width", portrait_canvas_pixels);
            create.integer(L"Height", portrait_canvas_pixels);
            create.run();
            target =
                try_read_function_object_param(create.function, create.data.data(), L"ReturnValue");
            if (!is_uobject_valid_fast(target))
            {
                throw std::runtime_error("portal_render_target");
            }
            target->SetRootSet();
            value.target = make_uobject_weak(target);
            if (value.target.Get() != target)
            {
                throw std::runtime_error("portal_canvas_weak");
            }
            value.created_step = step;
            // Resource initialization schedules a deferred clear. Paint on a
            // later refresh, after that clear, so it cannot erase the icon.
            return nullptr;
        }
        if (step <= value.created_step)
        {
            return nullptr;
        }
        // Copy RGBA directly with the Canvas texture shader. Its opaque blend
        // preserves the sampled alpha; ordinary Translucent writes RGB only.
        // An opaque material draw instead writes scene-color alpha, not the
        // portrait mask, and must not be used for this cached icon texture.
        Call clear_target(rendering, L"ClearRenderTarget2D");
        clear_target.object_arg(L"WorldContextObject", context);
        clear_target.object_arg(L"TextureRenderTarget", target);
        const bool world_title = name.starts_with(L"MenuWorldTitle");
        const bool has_caption = world_title && second;
        const float center = portrait_canvas_extent * .5f;
        // Canvas text writes RGB only. Keep its black background opaque for the mark shader.
        clear_target.floats<4>(L"ClearColor",
                               {0.f, 0.f, 0.f, name == saix_mark || has_caption ? 1.f : 0.f});
        clear_target.run();
        Call begin(rendering, L"BeginDrawCanvasToRenderTarget");
        begin.object_arg(L"WorldContextObject", context);
        begin.object_arg(L"TextureRenderTarget", target);
        begin.run();
        auto* drawing_canvas =
            try_read_function_object_param(begin.function, begin.data.data(), L"Canvas");
        if (!is_uobject_valid_fast(drawing_canvas))
        {
            throw std::runtime_error("portal_drawing_canvas");
        }
        auto tile = [&](UObject* image, float x, float y, float w, float h,
                        std::array<float, 4> tint, bool mirror = false)
        {
            Call draw(drawing_canvas, L"K2_DrawTexture");
            draw.object_arg(L"RenderTexture", image);
            draw.floats<2>(L"ScreenPosition", {x, y});
            draw.floats<2>(L"ScreenSize", {w, h});
            draw.floats<2>(L"CoordinatePosition", {mirror ? 1.f : 0.f, 0.f});
            draw.floats<2>(L"CoordinateSize", {mirror ? -1.f : 1.f, 1.f});
            draw.floats<4>(L"RenderColor", tint);
            auto* blend = draw.field(L"BlendMode");
            if (blend->GetElementSize() != 1)
            {
                throw std::runtime_error("portal_canvas_blend");
            }
            // Copy the first layer's RGBA. AlphaComposite keeps both outlines
            // where the second square's transparent pixels overlap the first.
            // For a caption, Translucent keeps the clear alpha underneath the
            // letters even where they overlap the title's transparent padding.
            const uint8_t mode = has_caption ? 2 : (mirror ? 5 : 0);
            *blend->ContainerPtrToValuePtr<uint8_t>(draw.data.data()) = mode;
            draw.run();
        };
        if (name == L"CrossedBlades")
        {
            tile(source_asset, -32, -32, 576, 576, {.58f, .74f, 1.f, 1.f});
            tile(second, -32, -32, 576, 576, {1.f, .67f, .36f, 1.f}, true);
        }
        else if (name == saix_mark)
        {
            draw_label(drawing_canvas, source_asset, std::to_wstring(saix_required_worlds), 64,
                       center, center);
        }
        else if (world_title)
        {
            // The circular opening sits just below the center of the mark texture.
            // Inset the 512 x 400 titles so their edges clear the curved rim.
            const float opening_center = center + 18.f;
            const float width = has_caption ? 200.f : 232.f;
            const float height = width * (400.f / 512.f);
            const float title_center = has_caption ? opening_center - 23.f : opening_center;
            tile(source_asset, center - width * .5f, title_center - height * .5f,
                 width, height, {.8f, .8f, .8f, 1.f});
            if (has_caption)
            {
                draw_label(drawing_canvas, second, L"Re Mind", 18, center, opening_center + 67.f);
            }
        }
        else
        {
            tile(source_asset,
                 (0.5f - face_center * portrait_width_fraction) * portrait_canvas_extent,
                 (.5f - .5f * portrait_height_fraction) * portrait_canvas_extent,
                 portrait_width_fraction * portrait_canvas_extent,
                 portrait_height_fraction * portrait_canvas_extent,
                 {portrait_tint_channel, portrait_tint_channel, portrait_tint_channel, 1.f});
        }
        Call end(rendering, L"EndDrawCanvasToRenderTarget");
        end.object_arg(L"WorldContextObject", context);
        auto* source = begin.field(L"Context");
        auto* destination = end.field(L"Context");
        if (!source->IsA<FStructProperty>() || !destination->IsA<FStructProperty>() ||
            source->GetElementSize() != destination->GetElementSize())
        {
            throw std::runtime_error("portal_canvas_context");
        }
        std::memcpy(destination->ContainerPtrToValuePtr<void>(end.data.data()),
                    source->ContainerPtrToValuePtr<void>(begin.data.data()),
                    source->GetElementSize());
        end.run();
        value.ready = true;
        return target;
    }
    void PortalPresentation::prepare(UObject* context, const Entry& e)
    {
        if (!access.show_portrait(e.id))
        {
            return;
        }
        const auto* def = portals::by_id(e.id);
        if (!def)
        {
            return;
        }
        if (auto* source = load(context, portrait_path(def->portrait_a)))
        {
            canvas(context, source, def->portrait_a, def->face_a_x);
        }
        if (!def->portrait_b.empty())
        {
            if (auto* source = load(context, portrait_path(def->portrait_b)))
            {
                canvas(context, source, def->portrait_b, def->face_b_x);
            }
        }
    }
    bool PortalPresentation::prepared(const Entry& e) const
    {
        if (!access.show_portrait(e.id))
        {
            return true;
        }
        const auto* def = portals::by_id(e.id);
        if (!def)
        {
            return true;
        }
        auto ready = [this](std::wstring_view name)
        {
            const auto value = canvases.find(std::wstring{name});
            return value != canvases.end() && value->second.ready &&
                   is_uobject_valid_fast(value->second.target.Get());
        };
        return ready(def->portrait_a) && (def->portrait_b.empty() || ready(def->portrait_b));
    }
    void PortalPresentation::animate(Entry& e, float time)
    {
        if (!e.shown)
        {
            return;
        }
        auto* mid = e.material.Get();
        const auto* def = portals::by_id(e.id);
        if (!is_uobject_valid_fast(mid) || !def)
        {
            return;
        }
        if (def->second.empty() && e.current_face == 0)
        {
            return;
        }
        const float cycle = std::fmod(std::max(0.f, time), portrait_cycle_seconds),
                    progress = std::fmod(cycle, portrait_face_seconds);
        const int face = def->second.empty() ? 0 : cycle >= portrait_face_seconds ? 1 : 0;
        if (e.current_face != face)
        {
            // Swap while fully dark, even if a slow frame crossed the boundary.
            scalar(mid, L"Mark_emmsivePower", 0.f);
            e.mark_power = 0.f;
            const auto& value = canvases.at(std::wstring{face ? def->portrait_b : def->portrait_a});
            auto* target = value.target.Get();
            if (!is_uobject_valid_fast(target))
            {
                throw std::runtime_error("portal_canvas_expired");
            }
            texture(mid, L"Mark_Texture", target);
            e.current_face = face;
        }
        auto smooth = [](float x)
        {
            x = std::clamp(x, 0.f, 1.f);
            return x * x * (3.f - 2.f * x);
        };
        const float fade =
            def->second.empty()
                ? 1.f
                : smooth(progress / portrait_fade_seconds) *
                      smooth((portrait_face_seconds - progress) / portrait_fade_seconds);
        const float power = portrait_emissive_power * fade;
        if (std::abs(power - e.mark_power) > portal_parameter_tolerance)
        {
            scalar(mid, L"Mark_emmsivePower", power);
            e.mark_power = power;
        }
    }
    void PortalPresentation::apply_access(Entry& e)
    {
        if ((!access.space.access_ready && e.id != data_garden_id) ||
            !access.overrides_stock_unlock(e.id))
        {
            return;
        }
        auto* actor = e.actor.Get();
        if (!is_uobject_valid_fast(actor))
        {
            return;
        }
        const bool enabled = access.owned(e.id);
        if (!e.stock_enabled || *e.stock_enabled != enabled)
        {
            // Restore the stock slot before its Blueprint paints the open icon.
            if (e.shown)
            {
                if (auto* mesh = object_property(actor, L"MyMesh"))
                {
                    if (auto* original = e.original.Get(); is_uobject_valid_fast(original))
                    {
                        set_material(mesh, original);
                    }
                }
            }
            e.shown = false;
            e.current_face = -1;
            e.mark_power = -1.f;
            Call change(actor, enabled ? L"EnablePortal" : L"DisablePortal");
            change.run();
            e.stock_enabled = enabled;
        }
        if (!e.timer_stopped)
        {
            auto* timer = actor->GetPropertyByNameInChain(L"TEnabledTimer");
            Call stop(library(L"/Script/Engine.Default__KismetSystemLibrary"),
                      L"K2_ClearAndInvalidateTimerHandle");
            auto* handle = stop.field(L"Handle");
            if (!timer || !timer->IsA<FStructProperty>() || !handle->IsA<FStructProperty>() ||
                timer->GetElementSize() != handle->GetElementSize())
            {
                throw std::runtime_error("portal_timer_layout");
            }
            stop.object_arg(L"WorldContextObject", actor);
            std::memcpy(handle->ContainerPtrToValuePtr<void>(stop.data.data()),
                        timer->ContainerPtrToValuePtr<void>(actor), timer->GetElementSize());
            stop.run();
            std::memcpy(timer->ContainerPtrToValuePtr<void>(actor),
                        handle->ContainerPtrToValuePtr<void>(stop.data.data()),
                        timer->GetElementSize());
            e.timer_stopped = true;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            ++stopped_timers;
#endif
        }
    }
    void PortalPresentation::render(UObject* context, Entry& e)
    {
        auto* actor = e.actor.Get();
        if (!is_uobject_valid_fast(actor))
        {
            return;
        }
        auto* mesh = object_property(actor, L"MyMesh");
        if (!mesh)
        {
            return;
        }
        const bool show = access.show_portrait(e.id);
        if (!show)
        {
            if (e.shown)
            {
                if (auto* old = e.original.Get(); is_uobject_valid_fast(old))
                {
                    set_material(mesh, old);
                }
            }
            e.shown = false;
            return;
        }
        const auto* def = portals::by_id(e.id);
        if (!def)
        {
            return;
        }
        if (!prepared(e))
        {
            return;
        }
        auto* mid = e.material.Get();
        if (!is_uobject_valid_fast(mid))
        {
            Call get(mesh, L"GetMaterial");
            get.index();
            get.run();
            auto* original =
                try_read_function_object_param(get.function, get.data.data(), L"ReturnValue");
            if (!is_uobject_valid_fast(original))
            {
                return;
            }
            if (!e.original.Get())
            {
                e.original = make_uobject_weak(original);
                e.rooted = !original->HasAnyInternalFlags(EInternalObjectFlags::RootSet);
                if (e.rooted)
                {
                    original->SetRootSet();
                }
            }
            // Inherit the real stock material and its world-specific settings.
            // Only the mark texture changes; the portal itself keeps its shader.
            // A MID cannot be another MID's parent, and the mesh factory would
            // return/mutate the existing MID. Create a separate instance from
            // its constant parent and copy the stock runtime overrides once.
            const bool dynamic =
                original->GetClassPrivate()->GetName() == L"MaterialInstanceDynamic";
            auto* stock_parent = dynamic ? object_property(original, L"Parent") : original;
            if (!is_uobject_valid_fast(stock_parent))
            {
                throw std::runtime_error("portal_stock_parent");
            }
            Call make(library(L"/Script/Engine.Default__KismetMaterialLibrary"),
                      L"CreateDynamicMaterialInstance");
            make.object_arg(L"WorldContextObject", context);
            make.object_arg(L"Parent", stock_parent);
            make.run();
            mid = try_read_function_object_param(make.function, make.data.data(), L"ReturnValue");
            if (!is_uobject_valid_fast(mid) || mid == original ||
                object_property(mid, L"Parent") != stock_parent)
            {
                throw std::runtime_error("portal_stock_parent_readback");
            }
            e.material_rooted = !mid->HasAnyInternalFlags(EInternalObjectFlags::RootSet);
            if (e.material_rooted)
            {
                mid->SetRootSet();
            }
            e.material = make_uobject_weak(mid);
            if (e.material.Get() != mid)
            {
                throw std::runtime_error("portal_material_weak");
            }
            if (dynamic)
            {
                Call copy(mid, L"CopyInterpParameters");
                copy.object_arg(L"Source", original);
                copy.run();
            }
            scalar(mid, L"Mark_OffsetX_1", 0.f);
            scalar(mid, L"Mark_OffsetY_2", portrait_mark_vertical_offset);
            scalar(mid, L"Mark_OffsetIntensity", portrait_mark_offset_intensity);
            // Locked portals normally force the backdrop black. Retain a dim
            // portion of the stock haze around/over the recessed portrait.
            scalar(mid, L"Switch_Black", portrait_backdrop_black_switch);
            scalar(mid, L"Mark_BumpOffset", portrait_mark_bump_offset);
            // Keep the stock moving haze but neutralize its blue/red palette
            // so it does not cast a blue tint over the character portraits.
            color(mid, L"Color_Bluie", portrait_haze_color);
            color(mid, L"Color_Red", portrait_haze_color);
            e.current_face = -1;
        }
        // Called only for bootstrap, access changes or a stock paint event.
        Call get(mesh, L"GetMaterial");
        get.index();
        get.run();
        if (try_read_function_object_param(get.function, get.data.data(), L"ReturnValue") != mid)
        {
            set_material(mesh, mid);
        }
        e.shown = true;
    }
} // namespace kh3ap::portals
