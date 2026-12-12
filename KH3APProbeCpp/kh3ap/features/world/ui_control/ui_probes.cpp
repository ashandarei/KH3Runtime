#include "kh3ap/features/world/ui_control/ui_probes.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/bridge/utilities.h"
#include "kh3ap/core/reflection/reflected_function_call.h"
#include <Unreal/UObject.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <chrono>
#include <stdexcept>

namespace kh3ap::ui_control_detail
{
    using namespace RC::Unreal;

    void UiProbeCall::run()
    {
        owner->ProcessEvent(function, params.empty() ? nullptr : params.data());
    }

    UiProbeCall::UiProbeCall(UObject* object, const wchar_t* name)
        : owner(object),
          function(is_uobject_valid_fast(object) ? object->GetFunctionByNameInChain(name) : nullptr)
    {
        if (!is_uobject_valid_fast(function) ||
            function->GetParmsSize() > max_ui_command_parameter_bytes)
        {
            throw std::runtime_error("garden_probe_function_missing:" + to_utf8(name));
        }
        params.resize(function->GetParmsSize());
    }

    void cutscene_engine_pause(UObject* pawn, bool paused)
    {
        auto* library = require_loaded_object(L"/Script/Engine.Default__GameplayStatics");
        ReflectedFunctionCall set(library, L"SetGamePaused", "cutscene_pause",
                              max_cutscene_pause_parameter_bytes);
        set.object(L"WorldContextObject", pawn);
        set.boolean(L"bPaused", paused);
        set.run();
        if (engine_pause_active(pawn) != paused)
        {
            throw std::runtime_error("cutscene_engine_pause_not_observed");
        }
    }
    bool engine_pause_active(UObject* pawn)
    {
        ReflectedFunctionCall read(L"/Script/Engine.Default__GameplayStatics", L"IsGamePaused",
                               "engine_pause", max_cutscene_pause_parameter_bytes);
        read.object(L"WorldContextObject", pawn);
        read.run();
        return read.boolean_result();
    }

    int flight_hp(UObject* pawn)
    {
        if (!is_uobject_valid_fast(pawn))
        {
            return -1;
        }
        auto* fn = pawn->GetFunctionByNameInChain(L"GetHP");
        if (!is_uobject_valid_fast(fn) || fn->GetParmsSize() != sizeof(int32_t))
        {
            throw std::runtime_error("flight_hp_layout");
        }
        int hp = -1;
        pawn->ProcessEvent(fn, &hp);
        return hp;
    }
    void damage_flight(UObject* pawn, UObject* controller)
    {
        auto* lib = UObjectGlobals::StaticFindObject<UObject*>(
            nullptr, nullptr, L"/Script/Engine.Default__GameplayStatics");
        auto* fn =
            is_uobject_valid_fast(lib) ? lib->GetFunctionByNameInChain(L"ApplyDamage") : nullptr;
        if (!is_uobject_valid_fast(fn) || fn->GetParmsSize() > max_flight_damage_parameter_bytes)
        {
            throw std::runtime_error("flight_damage_layout");
        }
        std::vector<std::byte> params(fn->GetParmsSize());
        auto* amount = find_function_param_by_name(fn, L"BaseDamage");
        if (!amount ||
            !write_float_function_param(amount, params.data(),
                                        static_cast<double>(flight_hp(pawn)) + 1.0) ||
            !write_object_function_param(fn, params.data(), L"DamagedActor", pawn) ||
            !write_object_function_param(fn, params.data(), L"EventInstigator", controller) ||
            !write_object_function_param(fn, params.data(), L"DamageCauser", pawn))
        {
            throw std::runtime_error("flight_damage_parameters");
        }
        lib->ProcessEvent(fn, params.data());
    }
    int64_t unix_ms()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::system_clock::now().time_since_epoch())
            .count();
    }
    UObject* unique(const wchar_t* name)
    {
        std::vector<UObject*> objects;
        UObjectGlobals::FindAllOf(name, objects);
        UObject* found = nullptr;
        for (auto* object : objects)
        {
            if (!is_uobject_valid_fast(object) ||
                object->GetPathName().find(L"Default__") != std::wstring::npos)
            {
                continue;
            }
            if (found)
            {
                throw std::runtime_error("ambiguous_live_ui_object");
            }
            found = object;
        }
        return found;
    }
} // namespace kh3ap::ui_control_detail
