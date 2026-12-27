#pragma once

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace kh3ap
{
    inline auto seed_save_folder(std::string_view seed, int player) -> std::wstring
    {
        if (seed.substr(0, 3) == "AP_")
        {
            seed.remove_prefix(3);
        }
        if (seed.empty() || seed.size() > 64 || seed.find_first_not_of("0123456789") != seed.npos ||
            player <= 0)
        {
            return {};
        }
        return L"AP_" + std::wstring(seed.begin(), seed.end()) + L"-" + std::to_wstring(player);
    }

    inline auto seed_save_pak_matches(std::wstring_view name, const std::wstring& folder) -> bool
    {
        const auto suffix = L"-randomizer-" + folder + L"_99_P.pak";
        return !folder.empty() && name.size() >= suffix.size() &&
               std::equal(suffix.rbegin(), suffix.rend(), name.rbegin(),
                          [](wchar_t a, wchar_t b) { return std::towlower(a) == std::towlower(b); });
    }

    inline auto prepare_seed_save_directory(const std::filesystem::path& base, bool steam,
                                            const std::wstring& folder) -> std::wstring
    {
        if (!base.is_absolute() || folder.empty())
        {
            return {};
        }
        const auto target = base / (steam ? L"steam" : L"egs") / folder / L"SaveGames";
        std::filesystem::create_directories(target);
        return target.generic_wstring();
    }

    struct SeedSaveRoute
    {
        std::optional<std::wstring> redirected;
        bool denied{};

        auto effective(const wchar_t* original) const -> const wchar_t*
        {
            return redirected ? redirected->c_str() : original;
        }
    };

    // Only account SaveGames is routed. Never pass an unrecognized account,
    // mismatched store or traversal in that subtree through to the original path.
    inline auto route_seed_save_path(std::wstring_view path, std::wstring_view target, bool steam)
        -> SeedSaveRoute
    {
        std::wstring normalized{path};
        std::replace(normalized.begin(), normalized.end(), L'\\', L'/');
        std::wstring lower{normalized};
        for (auto& ch : lower)
        {
            if (ch >= L'A' && ch <= L'Z')
            {
                ch += L'a' - L'A';
            }
        }
        constexpr std::wstring_view steam_dir = L"/kingdom hearts iii/steam/";
        constexpr std::wstring_view epic_dir = L"/kingdom hearts iii/epic games store/";
        const auto steam_at = lower.rfind(steam_dir);
        const auto epic_at = lower.rfind(epic_dir);
        if (steam_at == lower.npos && epic_at == lower.npos)
        {
            return {};
        }
        const bool steam_path = steam_at != lower.npos;
        const auto start = steam_path ? steam_at + steam_dir.size() : epic_at + epic_dir.size();
        constexpr std::wstring_view segment = L"/savegames";
        const auto end = lower.find(segment, start - 1);
        if (end == lower.npos)
        {
            return {};
        }
        const auto suffix = end + segment.size();
        if (suffix < lower.size() && lower[suffix] != L'/')
        {
            return {};
        }
        if (end <= start)
        {
            return {std::nullopt, true};
        }
        const auto account = std::wstring_view{lower}.substr(start, end - start);
        const bool valid_account = steam
            ? !account.empty() && account.size() <= 32 && account.find_first_not_of(L"0123456789") == account.npos
            : account.size() == 32 && account.find_first_not_of(L"0123456789abcdef") == account.npos;
        if (steam_path != steam || !valid_account || target.empty() ||
            lower.find(L"/../", end) != lower.npos || lower.compare(lower.size() - 3, 3, L"/..") == 0)
        {
            return {std::nullopt, true};
        }
        return {std::wstring{target} + normalized.substr(suffix)};
    }
}
