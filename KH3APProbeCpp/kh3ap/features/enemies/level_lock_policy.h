#pragma once

#include "kh3ap/features/enemies/experience_bank.h"
#include <array>
#include <chrono>
#include <cstdint>
#include <string_view>

namespace kh3ap::level_lock
{
    inline constexpr int levels_per_world = 7;
    inline constexpr std::array farming_worlds{L"ca", L"fz", L"ra", L"bx", L"mi", L"ts"};

    constexpr auto level_cap(int unlocked_worlds) -> int
    {
        return unlocked_worlds >= static_cast<int>(farming_worlds.size())
            ? experience_bank::maximum_level : 1 + levels_per_world * std::max(0, unlocked_worlds);
    }

    // Count ordinary portal ownership only. A Gate Opener bypasses a door
    // without satisfying the seed's farming-world requirements.
    template <class HasWorld, class HasItem>
    int farming_world_count(HasWorld has_world, HasItem has_item, bool default_base_abilities, bool start_with_magic)
    {
        const bool caribbean_route = default_base_abilities || has_item(L"Ability: Air Slide") ||
            has_item(L"Ability: Dodge Roll") || has_item(L"Ability: Glide") ||
            (has_item(L"Magic: Blizzard") && (start_with_magic || has_item(L"Unlock: Magic")));
        int count = 0;
        for (const auto* code : farming_worlds)
        {
            if ((std::wstring_view{code} != L"ca" || caribbean_route) && has_world(code))
            {
                ++count;
            }
        }
        return count;
    }

    struct Award
    {
        int current{}, ceiling{}, earned{};
        int64_t epoch{};

        constexpr auto allowed() const -> int
        {
            return std::min(earned, std::max(0, ceiling - current));
        }
    };

    struct Revisions
    {
        int64_t epoch{-1};
        uint64_t access{}, bank{}, context{}, player{}, state_event{};
    };

    // A cap is stable until portal access or the loaded session changes.
    // Travel, possession and the end of a cinematic can resume unfinished work.
    class PayoutSchedule
    {
    public:
        using Clock = std::chrono::steady_clock;
        static constexpr int attempt_limit = 40;

        bool due(Clock::time_point now, Revisions input)
        {
            const bool changed = last_.epoch != input.epoch || last_.access != input.access;
            const bool new_award = last_.bank != input.bank;
            const bool resumed = last_.context != input.context || last_.player != input.player ||
                (waiting_for_control_ && exhausted() && last_.state_event != input.state_event);
            last_ = input;
            const bool restart = new_award && (!pending_ || exhausted());
            if (changed || (!capped_ && (restart || (pending_ && resumed))))
            {
                capped_ = false;
                pending_ = true;
                attempts_ = attempt_limit;
                next_ = {};
            }
            if (!pending_ || exhausted() || now < next_)
            {
                return false;
            }
            --attempts_;
            next_ = now + std::chrono::milliseconds{250};
            return true;
        }

        bool control_ready(bool ready)
        {
            waiting_for_control_ = !ready;
            return ready;
        }

        bool exhausted() const { return attempts_ == 0; }

        void settle(bool at_cap = false)
        {
            pending_ = false;
            waiting_for_control_ = false;
            capped_ = at_cap;
        }

    private:
        Revisions last_;
        bool capped_{}, pending_{}, waiting_for_control_{};
        int attempts_{};
        Clock::time_point next_{};
    };
}
