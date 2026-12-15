#pragma once

#include "kh3ap/features/kh02/progress/kh02_story_checkpoints.h"
#include <string_view>

namespace kh3ap
{
    constexpr auto kh02_music_slot(std::wstring_view cue) -> const wchar_t*
    {
        if (cue == L"BGM_yami_battle")
        {
            return L"Battle";
        }
        if (cue == L"BGM_yami_boss" || cue == L"BGM_genei_aqua" || cue == L"BGM_devilwave1" || cue == L"BGM_devilwave2")
        {
            return L"Boss";
        }
        return L"Field";
    }

    constexpr bool kh02_resume_depths_field(int area, int progress, std::wstring_view source_track)
    {
        return area == 9 && progress >= kh02_checkpoint::forest_scene_dw026 && source_track.empty();
    }

    // DW026 can clear the Matinee sound without releasing the higher-priority
    // Event slot. Only the Depths gameflow's return from Tower to Field owns it.
    constexpr bool kh02_depths_event_handoff(std::wstring_view caller, std::wstring_view previous,
                                             std::wstring_view requested, std::wstring_view event)
    {
        constexpr auto tower = L"/Game/Zound/BGM/Rebellis/BGM_yami_boss.BGM_yami_boss";
        return caller == L"dw_09_gameflow_C" && previous == tower &&
               requested == L"/Game/Zound/BGM/Rebellis/BGM_yami_field.BGM_yami_field" &&
               (event.empty() || event == tower);
    }
} // namespace kh3ap
