#pragma once
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <string_view>

namespace kh3ap::kh02_enemy_audio
{
    // Only the two reported source banks. KH3 has similarly named cues under /Game/Sound/.
    inline constexpr std::array fluttering{1, 2, 3, 11, 12, 13, 14, 15, 16, 21, 22, 23, 24, 25, 26, 27};
    inline constexpr std::array flame_core{1,  2,  3,  11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 41,
                                           42, 43, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55};

    inline auto cue_path(std::wstring_view bank, int index) -> std::wstring
    {
        const auto cue = std::format(L"se{}_{:03}", bank, index);
        return std::format(L"/Game/Zound/SE/enemy/{}/{}.{}", bank, cue, cue);
    }

    inline auto reduce_volume(float& volume) -> bool
    {
        if (!std::isfinite(volume) || volume <= 0.f)
        {
            return false;
        }
        // Preserve the source balance, including the quieter Flame Core damage cues.
        volume *= 0.5f;
        return true;
    }
} // namespace kh3ap::kh02_enemy_audio
