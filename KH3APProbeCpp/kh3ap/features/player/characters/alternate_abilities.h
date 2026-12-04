#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace RC::Unreal { class UObject; }

namespace kh3ap::alternate_abilities
{
    inline constexpr std::array<std::wstring_view, 3> shared{
        L"ETresAbilityKind::LIBRA", L"ETresAbilityKind::DOUBLEFLIGHT", L"ETresAbilityKind::HIGHJUMP"};
    inline constexpr std::wstring_view kairi_glide_token = L"ETresAbilityKind::GLIDE";

    constexpr bool affects_refresh(std::wstring_view token)
    {
        return token == kairi_glide_token || std::find(shared.begin(), shared.end(), token) != shared.end();
    }

    void restore_chapter_aqua_defaults(RC::Unreal::UObject* parameter);
    bool refresh(RC::Unreal::UObject* pawn, std::wstring* failure);
}
