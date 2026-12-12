#include "kh3ap/features/world/ui_control/ui_probes.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/core/objects/asset_load_helpers.h"
#include <Unreal/UObject.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UScriptStruct.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace kh3ap::ui_control_detail
{
    using namespace RC::Unreal;

    void remote_texture_screenshot(UObject* pawn)
    {
        auto* library = UObjectGlobals::StaticFindObject<UObject*>(
            nullptr, nullptr, L"/Script/Engine.Default__KismetSystemLibrary");
        auto* function = is_uobject_valid_fast(library)
                             ? library->GetFunctionByNameInChain(L"ExecuteConsoleCommand")
                             : nullptr;
        if (!is_uobject_valid_fast(function) ||
            function->GetParmsSize() > max_remote_screenshot_parameter_bytes)
        {
            throw std::runtime_error("remote_screenshot_function");
        }
        std::vector<std::byte> params(function->GetParmsSize());
        if (!write_object_function_param(function, params.data(), L"WorldContextObject", pawn))
        {
            throw std::runtime_error("remote_screenshot_context");
        }
        auto* field = find_function_param_by_name(function, L"Command");
        struct Borrowed
        {
            const wchar_t* data;
            int32_t count, capacity;
        };
        if (!field || field->GetClass().GetName() != L"StrProperty" ||
            field->GetElementSize() != sizeof(Borrowed))
        {
            throw std::runtime_error("remote_screenshot_string");
        }
        const std::wstring command = L"HighResShot 1920x1080 "
                                     L"filename=kh02-remote-texture.png";
        const Borrowed value{command.c_str(), static_cast<int32_t>(command.size() + 1),
                             static_cast<int32_t>(command.size() + 1)};
        std::memcpy(field->ContainerPtrToValuePtr<void>(params.data()), &value, sizeof(value));
        library->ProcessEvent(function, params.data());
    }

    // Diagnostic-only resize fixture. Uses normal engine settings methods;
    // never saves settings. The driver restores both viewport and config.
    std::string viewport_fixture(UObject* pawn, const std::optional<std::array<int, 3>>& requested,
                                 bool apply)
    {
        auto* cdo = find_loaded_runtime_asset(L"/Script/Engine.Default__GameUserSettings");
        UiProbeCall get(cdo, L"GetGameUserSettings");
        auto* returned = find_function_param_by_name(get.function, L"ReturnValue");
        if (!returned || returned->GetClass().GetName() != L"ObjectProperty" ||
            returned->GetElementSize() != sizeof(ViewportSize) ||
            returned->GetOffset_Internal() != 0 || get.params.size() != sizeof(ViewportSize))
        {
            throw std::runtime_error("viewport_settings_layout");
        }
        get.run();
        auto* settings = *returned->ContainerPtrToValuePtr<UObject*>(get.params.data());
        auto pair_field = [](UiProbeCall& call, const wchar_t* name)
        {
            auto* field = find_function_param_by_name(call.function, name);
            if (!field || !field->IsA<FStructProperty>() ||
                field->GetElementSize() != sizeof(ViewportSize) ||
                field->GetOffset_Internal() != 0 || call.params.size() != sizeof(ViewportSize) ||
                static_cast<FStructProperty*>(field)->GetStruct()->GetName() != L"IntPoint")
            {
                throw std::runtime_error("viewport_resolution_layout");
            }
            return field;
        };
        auto mode_field = [](UiProbeCall& call, const wchar_t* name)
        {
            auto* field = find_function_param_by_name(call.function, name);
            if (!field || field->GetClass().GetName() != L"ByteProperty" ||
                field->GetElementSize() != 1 || field->GetOffset_Internal() != 0 ||
                call.params.size() != 1)
            {
                throw std::runtime_error("viewport_mode_layout");
            }
            return field;
        };
        if (requested)
        {
            const auto [width, height, mode] = *requested;
            if (width < minimum_viewport_width || width > maximum_viewport_width ||
                height < minimum_viewport_height || height > maximum_viewport_height || mode < 0 ||
                mode > maximum_window_mode)
            {
                throw std::runtime_error("viewport_request_range");
            }
            UiProbeCall set_size(settings, L"SetScreenResolution");
            auto* size = pair_field(set_size, L"Resolution");
            const std::array<int, 2> values{width, height};
            std::memcpy(size->ContainerPtrToValuePtr<void>(set_size.params.data()), values.data(),
                        sizeof(ViewportSize));
            UiProbeCall set_mode(settings, L"SetFullscreenMode");
            auto* kind = mode_field(set_mode, L"InFullscreenMode");
            *kind->ContainerPtrToValuePtr<uint8_t>(set_mode.params.data()) =
                static_cast<uint8_t>(mode);
            UiProbeCall apply_size(settings, L"ApplyResolutionSettings");
            if (!write_bool_function_param(
                    find_function_param_by_name(apply_size.function,
                                                L"bCheckForCommandLineOverrides"),
                    apply_size.params.data(), false))
            {
                throw std::runtime_error("viewport_apply_layout");
            }
            set_size.run();
            set_mode.run();
            if (apply)
            {
                apply_size.run();
            }
        }
        UiProbeCall size(settings, L"GetScreenResolution");
        auto* size_result = pair_field(size, L"ReturnValue");
        size.run();
        ViewportSize configured{};
        std::memcpy(configured.data(),
                    size_result->ContainerPtrToValuePtr<void>(size.params.data()),
                    sizeof(configured));
        UiProbeCall mode(settings, L"GetFullscreenMode");
        auto* mode_result = mode_field(mode, L"ReturnValue");
        mode.run();
        const int fullscreen = *mode_result->ContainerPtrToValuePtr<uint8_t>(mode.params.data());
        auto* controller = try_read_reflected_object_property_value(pawn, L"Controller");
        UiProbeCall view(controller, L"GetViewportSize");
        if (view.params.size() != sizeof(ViewportSize))
        {
            throw std::runtime_error("viewport_actual_layout");
        }
        for (const auto& [name, offset] : {std::pair{L"SizeX", 0}, std::pair{L"SizeY", 4}})
        {
            auto* field = find_function_param_by_name(view.function, name);
            if (!field || field->GetClass().GetName() != L"IntProperty" ||
                field->GetElementSize() != sizeof(int32_t) || field->GetOffset_Internal() != offset)
            {
                throw std::runtime_error("viewport_actual_fields");
            }
        }
        view.run();
        ViewportSize actual{};
        std::memcpy(actual.data(), view.params.data(), sizeof(actual));
        std::ostringstream json;
        json << "{\"width\":" << actual[0] << ",\"height\":" << actual[1]
             << ",\"configured_width\":" << configured[0]
             << ",\"configured_height\":" << configured[1] << ",\"fullscreen_mode\":" << fullscreen
             << '}';
        return json.str();
    }
} // namespace kh3ap::ui_control_detail
