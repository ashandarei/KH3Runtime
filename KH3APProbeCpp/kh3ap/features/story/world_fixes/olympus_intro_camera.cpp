#include "kh3ap/features/story/world_fixes/olympus_intro_camera.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/NameTypes.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UScriptStruct.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <UnrealDef.hpp>
#include <string>

namespace kh3ap
{
    auto try_apply_olympus_intro_camera(RC::Unreal::UObject* object) -> bool
    {
        if (!is_uobject_valid_fast(object)) return false;
        auto* entry = object->GetFunctionByNameInChain(STR("he_03_gameflow_Evt_ms010_start"));
        auto* graph = object->GetFunctionByNameInChain(STR("ExecuteUbergraph_he_03_camera_ms010"));
        std::wstring entry_path;
        std::wstring graph_path;
        const std::wstring prefix = L"Function /Game/Levels/he/he_03/umap/"
                                    L"he_03_camera_ms010.he_03_camera_ms010_C:";
        if (!is_uobject_valid_fast(entry) || !is_uobject_valid_fast(graph) ||
            !try_get_uobject_full_name_fast(entry, entry_path) ||
            !try_get_uobject_full_name_fast(graph, graph_path) ||
            entry_path != prefix + L"he_03_gameflow_Evt_ms010_start" ||
            graph_path != prefix + L"ExecuteUbergraph_he_03_camera_ms010")
        {
            return false;
        }
        const auto script_name = [](const wchar_t* value) -> OlympusIntroScriptName {
            const RC::Unreal::FName name(value, RC::Unreal::FNAME_Add);
            return {name.GetComparisonIndex(), name.GetDisplayIndex(), name.GetNumber()};
        };
        using namespace RC::Unreal;
        auto* library = UObjectGlobals::StaticFindObject<UObject*>(
            nullptr, nullptr, L"/Script/TresGame.Default__TresGameBlueprintLibrary");
        auto* fade = UObjectGlobals::StaticFindObject<UFunction*>(
            nullptr, nullptr, L"/Script/TresGame.TresGameBlueprintLibrary:BPTresStartFadeIn");
        if (!is_uobject_valid_fast(library) || !is_uobject_valid_fast(fade) ||
            fade->GetNumParms() != 5 || fade->GetReturnProperty())
        {
            return false;
        }
        const auto parameter = [fade](const wchar_t* name, const wchar_t* type, int offset, int size) {
            auto* field = find_function_param_by_name(fade, name);
            return field && field->GetClass().GetName() == type &&
                   field->GetOffset_Internal() == offset && field->GetElementSize() == size;
        };
        if (!parameter(L"WorldContextObject", L"ObjectProperty", 0, 8) ||
            !parameter(L"InFadeColor", L"StructProperty", 8, 16) ||
            !parameter(L"InLayer", L"ByteProperty", 24, 1) ||
            !parameter(L"InFadeTime", L"FloatProperty", 28, 4) ||
            !parameter(L"InApplyGameSpeed", L"BoolProperty", 32, 1))
        {
            return false;
        }
        auto* color = static_cast<FStructProperty*>(find_function_param_by_name(fade, L"InFadeColor"))->GetStruct();
        if (!is_uobject_valid_fast(color) || color->GetPathName() != L"/Script/CoreUObject.LinearColor")
        {
            return false;
        }
        auto& entry_script = entry->GetScript();
        auto& graph_script = graph->GetScript();
        if (entry_script.Num() == 0) return false;
        std::vector<uint8_t> bytes(entry_script.GetData(), entry_script.GetData() + entry_script.Num());
        const auto result = patch_olympus_intro_camera(
                bytes, graph_script.GetData(), static_cast<size_t>(graph_script.Num()),
                script_name(L"ExecuteUbergraph_he_03_camera_ms010"),
                script_name(L"he_03_ms010s_REvt_ms010s_End"),
                {reinterpret_cast<uintptr_t>(library), reinterpret_cast<uintptr_t>(fade),
                 reinterpret_cast<uintptr_t>(color)});
        if (result == OlympusIntroCameraResult::applied)
        {
            entry_script.Empty();
            entry_script.Append(bytes.data(), static_cast<int32_t>(bytes.size()));
        }
        if (result != OlympusIntroCameraResult::already_applied)
        {
            RC::Output::send<RC::LogLevel::Warning>(
                    STR("[KH3APProbeCpp] OlympusIntroCamera result={} entry_size={} graph_size={} "
                        "timing=pre_begin_play camera=normal fade=native completion=original_remote_event\n"),
                    result == OlympusIntroCameraResult::applied ? STR("applied") : STR("rejected"),
                    entry_script.Num(), graph_script.Num());
        }
        return result != OlympusIntroCameraResult::rejected;
    }
}
