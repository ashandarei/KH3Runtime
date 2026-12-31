#pragma once

#include <chrono>
#include <cstdint>
#include <string_view>
#include <utility>

namespace kh3ap::character_swap
{
    inline constexpr auto character_trap_prepare_timeout = std::chrono::seconds(10);

    // The rescue can briefly give Sora control after EVENT_009, before the
    // final camera places him. A replacement pawn misses that placement.
    struct HeroRescueTransition
    {
        using Clock = std::chrono::steady_clock;
        static constexpr std::wstring_view landing_camera =
            L"/Game/Levels/bx/bx_02/umap/bx_02_camera_ms074e.";

        bool start_camera(std::wstring_view path, Clock::time_point now)
        {
            constexpr std::wstring_view prefix = L"/Game/Levels/bx/bx_02/umap/bx_02_camera_ms07";
            if (!path.starts_with(prefix))
            {
                return false;
            }
            const auto camera = path.substr(prefix.size());
            if (path.starts_with(landing_camera))
            {
                if (landing && pending(now))
                {
                    return true;
                }
                landing = true;
            }
            else if (camera.starts_with(L"0.") || camera.starts_with(L"1.") ||
                     camera.starts_with(L"2.") || camera.starts_with(L"3."))
            {
                landing = false;
            }
            else
            {
                return false;
            }
            // A cancelled sequence may never publish its final callbacks.
            deadline = now + std::chrono::minutes(2);
            camera_done = false;
            map_done = false;
            return true;
        }

        // With automatic skipping the camera finishes first. During normal
        // playback the map banner can appear while the camera is still running.
        void finish_camera(std::wstring_view path)
        {
            if (landing && path.starts_with(landing_camera))
            {
                camera_done = true;
            }
        }
        void map_ready() { map_done = landing; }
        bool pending(Clock::time_point now) const
        {
            return now < deadline && !(camera_done && map_done);
        }

    private:
        Clock::time_point deadline{};
        bool landing{};
        bool camera_done{};
        bool map_done{};
    };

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
