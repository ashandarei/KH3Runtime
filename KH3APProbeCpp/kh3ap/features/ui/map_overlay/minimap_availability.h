#pragma once
#include <cstdint>

namespace kh3ap
{
    // A zero selection revision means the native selector could not be observed.
    // In that case a missing texture is never a reason to skip a live check.
    struct MinimapRevision
    {
        std::uint64_t selection{};
        std::uint64_t player{};

        [[nodiscard]] bool unchanged_since(MinimapRevision previous) const
        {
            return selection && selection == previous.selection && player == previous.player;
        }
    };
} // namespace kh3ap
