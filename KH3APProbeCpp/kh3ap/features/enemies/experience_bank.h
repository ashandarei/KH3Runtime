#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <string_view>

namespace kh3ap::experience_bank
{
    inline constexpr int maximum_experience = 9'999'999;
    inline constexpr int maximum_level = 99;
    inline constexpr int levels_per_world = 7;
    inline constexpr std::array farming_worlds{L"ca", L"fz", L"ra", L"bx", L"mi", L"ts"};

    constexpr auto level_cap(int unlocked_worlds) -> int
    {
        return unlocked_worlds >= static_cast<int>(farming_worlds.size())
            ? maximum_level : 1 + levels_per_world * std::max(0, unlocked_worlds);
    }

    // The journal stores total earned EXP. KH3 itself saves the amount already
    // applied, so a restored save carries the matching unspent difference.
    constexpr auto record_award(int previous_total, int native_experience, int earned) -> int
    {
        return static_cast<int>(std::min<int64_t>(maximum_experience,
            static_cast<int64_t>(std::max(previous_total, native_experience)) + earned));
    }

    // A cap is stable until portal access or the loaded session changes.
    // A pending payout can also wake when control returns after travel or a swap.
    struct PayoutSchedule
    {
        using Clock = std::chrono::steady_clock;
        static constexpr int attempt_limit = 40;
        int64_t epoch{-1};
        uint64_t access{}, bank{}, context{}, player{};
        uint64_t state_event{};
        bool capped{}, pending{}, waiting_for_control{};
        int attempts{};
        Clock::time_point next{};

        bool due(Clock::time_point now, int64_t session, uint64_t portals, uint64_t awards,
                 uint64_t world, uint64_t pawn, uint64_t state)
        {
            const bool changed = epoch != session || access != portals;
            const bool new_award = bank != awards;
            const bool resumed = context != world || player != pawn ||
                (waiting_for_control && attempts == 0 && state != state_event);
            state_event = state;
            epoch = session;
            access = portals;
            bank = awards;
            context = world;
            player = pawn;
            const bool restart = new_award && (!pending || attempts == 0);
            if (changed || (!capped && (restart || (pending && resumed))))
            {
                capped = false;
                pending = true;
                attempts = attempt_limit;
                next = {};
            }
            if (!pending || attempts == 0 || now < next)
            {
                return false;
            }
            --attempts;
            next = now + std::chrono::milliseconds{250};
            return true;
        }

        void settle(bool at_cap = false)
        {
            pending = false;
            waiting_for_control = false;
            capped = at_cap;
        }
    };

    constexpr auto spendable(int total_earned, int native_experience, int ceiling) -> int
    {
        return std::max(0, std::min(total_earned, ceiling) - native_experience);
    }
}
