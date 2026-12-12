#include "kh3ap/features/world/ui_control/ui_probes.h"
#include "kh3ap/core/input/controller_input_profile.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include <Unreal/UObject.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/UObjectGlobals.hpp>

namespace kh3ap::ui_control_detail
{
    using namespace RC::Unreal;
    using namespace controller_input;

    std::optional<int64_t> selection_game_flag(const wchar_t* name)
    {
        auto* library = UObjectGlobals::StaticFindObject<UObject*>(
            nullptr, nullptr, L"/Script/TresGame.Default__TresGameBlueprintLibrary");
        auto* function = is_uobject_valid_fast(library)
                             ? library->GetFunctionByNameInChain(L"GetGameFlag")
                             : nullptr;
        auto* flag = function ? find_function_param_by_name(function, L"FlagName") : nullptr;
        auto* result = function ? find_function_param_by_name(function, L"ReturnValue") : nullptr;
        if (!flag || !result || function->GetParmsSize() != game_flag_parameter_bytes ||
            result->GetClass().GetName() != L"IntProperty" ||
            result->GetOffset_Internal() != game_flag_result_offset ||
            result->GetElementSize() != sizeof(int32_t))
        {
            return std::nullopt;
        }
        std::vector<std::byte> params(function->GetParmsSize());
        if (!write_name_or_string_function_param(flag, params.data(), name))
        {
            return std::nullopt;
        }
        library->ProcessEvent(function, params.data());
        return field<int32_t>(params.data(), game_flag_result_offset);
    }

    int sora_selection_index(std::wstring_view pawn_name)
    {
        const auto story = selection_game_flag(L"gameflow_KG_DLC");
        if (pawn_name.find(L"/Game/Levels/kg_DLC/kg_05/kg_05.") != std::wstring_view::npos)
        {
            // Cooked kg05 selections: Sora/Riku in A, Aqua/Sora in C.
            if (story == kg05_sora_riku_story_state &&
                selection_game_flag(L"gameflow_KG_DLC_13_A") == kg05_sora_riku_selection_state)
            {
                return 0;
            }
            if (story == kg05_aqua_sora_story_state &&
                selection_game_flag(L"gameflow_KG_DLC_13_C") == kg05_aqua_sora_selection_state)
            {
                return 1;
            }
        }
        if (pawn_name.find(L"/Game/Levels/kg_DLC/kg_06/kg_06.") != std::wstring_view::npos &&
            (story == kg06_initial_selection_story_state ||
             story == kg06_retry_selection_story_state ||
             story == kg06_final_selection_story_state))
        {
            // kg06's shared initial/Retry selector passes Sora (main_0010)
            // on the left and Kairi (main_0070) on the right. LAST_CHARSEL
            // records the previous choice; it does not reorder this UI.
            return 0;
        }
        return -1;
    }
} // namespace kh3ap::ui_control_detail
