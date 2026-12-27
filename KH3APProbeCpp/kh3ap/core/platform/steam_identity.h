#pragma once

#include <cstdint>
#include <string_view>

namespace kh3ap
{
    // Public-universe, individual-account, desktop-instance SteamID64 base.
    // The user's 32-bit account id is added at runtime; this is not an
    // account-specific Steam id.
    constexpr uint64_t steam_individual_account_id64_base = 76561197960265728ULL;

    auto is_standard_steam_id64(std::wstring_view value) noexcept -> bool;
}
