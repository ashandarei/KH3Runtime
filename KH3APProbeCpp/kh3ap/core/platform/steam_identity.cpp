#include "kh3ap/core/platform/steam_identity.h"

#include <limits>

namespace kh3ap
{
    namespace
    {
        constexpr size_t steam_id64_decimal_characters = 17;
    }

    auto is_standard_steam_id64(std::wstring_view value) noexcept -> bool
    {
        if (value.size() != steam_id64_decimal_characters)
        {
            return false;
        }

        uint64_t parsed = 0;
        for (const wchar_t character : value)
        {
            if (character < L'0' || character > L'9')
            {
                return false;
            }
            parsed = parsed * 10 + static_cast<uint64_t>(character - L'0');
        }

        return parsed > steam_individual_account_id64_base &&
                parsed <= steam_individual_account_id64_base +
                                  std::numeric_limits<uint32_t>::max();
    }
}
