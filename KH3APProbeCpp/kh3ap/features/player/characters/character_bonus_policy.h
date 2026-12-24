#pragma once

#include "kh3ap/features/player/player_ids.h"

#include <array>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <algorithm>

namespace kh3ap::character_bonuses
{
    // The temporary MiRx pawn keeps its native stats and has no Focus gauge.
    constexpr bool hp_only_swap(int outgoing, int incoming)
    {
        return outgoing == player_id_value(PlayerId::KingMickey) ||
               incoming == player_id_value(PlayerId::KingMickey);
    }

    enum class Scope { CharacterSwap, ChapterAqua };

    inline constexpr size_t record_size = 0x9c0;
    inline constexpr size_t bonus_offset = 0x960;
    inline constexpr std::array<uint8_t, 9> hp_mp_kinds{1, 2, 3, 4, 5, 8, 9, 10, 11};
    inline constexpr size_t permanent_boost_offset = 0x980;
    inline constexpr size_t permanent_boost_count = 4;

    template <typename Byte>
    auto permanent_boosts(std::span<Byte, record_size> record)
    {
        return record.template subspan<permanent_boost_offset, permanent_boost_count>();
    }

    inline void share_consumed_boost(bool used, uint8_t before, uint8_t after, uint8_t& other)
    {
        if (used && after > before)
        {
            other = after;
        }
    }

    // Native records keep base capacities separately from earned VBonus counts.
    // Copy progression, never equipment, item quantities or another character's magic.
    struct StatBonuses
    {
        int16_t hp;
        int16_t mp;
    };

    template <typename ResolveAmounts>
    auto synchronize(std::span<uint8_t, record_size> target,
                     std::span<const uint8_t, record_size> sora, Scope scope,
                     int32_t difficulty, ResolveAmounts resolve_amounts) -> StatBonuses
    {
        if (scope == Scope::CharacterSwap)
        {
            for (size_t index = 0; index < 3; ++index)
            {
                if (target[3 + index] > 8)
                {
                    throw std::runtime_error("character_bonus_slot_capacity_invalid");
                }
            }
        }

        // Resolve the complete bonus before changing either the record or the live cache.
        int64_t total_hp = 0;
        int64_t total_mp = 0;
        for (const auto kind : hp_mp_kinds)
        {
            const auto count = sora[bonus_offset + kind];
            if (count == 0)
            {
                continue;
            }
            int32_t hp = 0;
            int32_t mp = 0;
            resolve_amounts(difficulty, kind, &hp, &mp);
            total_hp += static_cast<int64_t>(hp) * count;
            total_mp += static_cast<int64_t>(mp) * count;
        }
        if (total_hp < 0 || total_hp > INT16_MAX || total_mp < 0 || total_mp > INT16_MAX)
        {
            throw std::runtime_error("character_bonus_stat_range");
        }
        const StatBonuses totals{static_cast<int16_t>(total_hp), static_cast<int16_t>(total_mp)};
        for (const auto kind : hp_mp_kinds)
        {
            target[bonus_offset + kind] = sora[bonus_offset + kind];
        }
        if (scope == Scope::ChapterAqua)
        {
            return totals;
        }
        for (size_t index = 0; index < 3; ++index)
        {
            target[bonus_offset + 16 + index] = sora[bonus_offset + 16 + index];
            const auto capacity = std::min(8, target[3 + index] + sora[bonus_offset + 16 + index]);
            for (size_t slot = 0; slot < 8; ++slot)
            {
                auto& flags = target[0x9c + index * 0x40 + slot * 8];
                flags = static_cast<uint8_t>((flags & ~1u) | (slot < capacity ? 1u : 0u));
            }
        }
        return totals;
    }
}
