#pragma once

#include <chrono>
#include <cstdint>
#include <utility>

namespace kh3ap::character_swap
{
    inline constexpr auto character_trap_prepare_timeout = std::chrono::seconds(10);

    // Timing and manual-input ownership are values; UObject/world lifetime is
    // checked by the existing character-swap transaction on the game thread.
    struct CharacterTrapState
    {
        using Clock = std::chrono::steady_clock;
        enum class Phase
        {
            Idle,
            Preparing,
            Starting,
            Active,
            Returning
        };
        Phase phase{Phase::Idle};
        Clock::time_point expires{};
        Clock::time_point next_water_check{};
        int return_player{-1};
        int64_t receipt_index{-1};

        bool locked() const
        {
            return phase != Phase::Idle;
        }
        bool due(Clock::time_point now) const
        {
            return phase == Phase::Active && now >= expires;
        }
        bool check_water(Clock::time_point now)
        {
            if (phase != Phase::Active || now < next_water_check)
            {
                return false;
            }
            next_water_check = now + std::chrono::milliseconds(100);
            return true;
        }
        void prepare(int player, int64_t receipt = -1)
        {
            return_player = player;
            receipt_index = receipt;
            phase = Phase::Preparing;
        }
        // Only a dispatched Mickey swap can spend the receipt. Keep it pending
        // across readiness deferrals and never spend it again on the way back.
        [[nodiscard]] int64_t initialization_failed()
        {
            if (phase != Phase::Starting)
            {
                return -1;
            }
            phase = Phase::Returning;
            return std::exchange(receipt_index, -1);
        }
        [[nodiscard]] int64_t activated(Clock::time_point now)
        {
            if (phase != Phase::Starting)
            {
                return -1;
            }
            phase = Phase::Active;
            next_water_check = now;
            expires = now + character_trap_prepare_timeout;
            return std::exchange(receipt_index, -1);
        }
        void clear()
        {
            *this = {};
        }
    };
} // namespace kh3ap::character_swap
