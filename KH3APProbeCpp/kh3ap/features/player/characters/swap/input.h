#pragma once

#include <string_view>

namespace kh3ap::character_swap
{
    constexpr bool is_swap_key(std::wstring_view key, bool gamepad)
    {
        return key == (gamepad ? L"Gamepad_RightTrigger" : L"Tab");
    }
} // namespace kh3ap::character_swap
