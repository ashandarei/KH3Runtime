#pragma once
#include "kh3ap/features/player/characters/character_bonus_policy.h"
#include <array>
#include <chrono>
#include <cstdint>
#include <optional>

namespace RC::Unreal
{
    class UObject;
}
namespace kh3ap::character_swap
{
    auto character_integer_value(RC::Unreal::UObject* pawn, const wchar_t* method) -> int;

    struct CharacterSwapHpBreak
    {
        static auto capture(RC::Unreal::UObject* pawn) -> std::optional<CharacterSwapHpBreak>;
        static void clear_parked(RC::Unreal::UObject* pawn);
        void restore(RC::Unreal::UObject* pawn) const;

        int32_t cap{};
        float seconds{};
        std::chrono::steady_clock::time_point captured_at{};
    };

    // Copies values only. No pointer into the outgoing pawn survives a swap.
    class CharacterSwapStats
    {
    public:
        static void install_boost_sharing();
        static auto validate(RC::Unreal::UObject* pawn) -> void;
        static auto totals(RC::Unreal::UObject* pawn) -> std::array<int32_t, 5>;
        auto capture(RC::Unreal::UObject* pawn) -> bool;
        void apply_shared_progression(RC::Unreal::UObject* pawn);
        static void synchronize_bonuses(RC::Unreal::UObject* pawn,
                                        character_bonuses::Scope scope = character_bonuses::Scope::CharacterSwap);
        auto level() const -> int32_t
        {
            return sora_level;
        }

    private:
        std::array<int32_t, 7> sora_stats{};
        int32_t sora_level{};
    };
} // namespace kh3ap::character_swap
