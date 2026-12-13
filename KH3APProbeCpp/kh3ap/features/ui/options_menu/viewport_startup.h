#pragma once

#include <atomic>
#include <chrono>

namespace kh3ap::options_menu_detail
{
    // Unreal initialization publishes one request. Only the game thread
    // resolves the current viewport and installs the input hooks.
    class ViewportStartup
    {
    public:
        using Clock = std::chrono::steady_clock;
        enum class Retry { MissingViewport, DetourFailed };

        void request() { pending_.store(true, std::memory_order_release); }

        bool pending() const { return pending_.load(std::memory_order_acquire); }

        bool begin(Clock::time_point now)
        {
            // Consume before calling native code. Success, bad layouts and
            // exceptions all stop attempts unless explicitly rescheduled.
            return now >= next_attempt_ && pending_.exchange(false, std::memory_order_acq_rel);
        }

        bool retry(Retry reason, Clock::time_point now)
        {
            auto& remaining = reason == Retry::MissingViewport ? viewport_retries_ : detour_retries_;
            if (remaining == 0)
            {
                return false;
            }
            --remaining;
            next_attempt_ = now + std::chrono::milliseconds(250);
            request();
            return true;
        }

    private:
        std::atomic_bool pending_{};
        Clock::time_point next_attempt_{};
        unsigned viewport_retries_{40};
        unsigned detour_retries_{3};
    };
}
