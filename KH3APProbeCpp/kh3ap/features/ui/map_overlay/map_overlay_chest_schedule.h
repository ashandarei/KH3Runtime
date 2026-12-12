#pragma once
#include <utility>

namespace kh3ap
{
    // A fresh map reconciles resident detectors once. Chest events only
    // invalidate completion, independent of the emblem tracker.
    class MapOverlayChestSchedule
    {
    public:
        struct Work
        {
            bool bootstrap{}, completion{};
        };

        void changed()
        {
            dirty_ = true;
        }

        auto take() -> Work
        {
            return {std::exchange(bootstrap_, false), std::exchange(dirty_, false)};
        }

    private:
        bool bootstrap_{true};
        bool dirty_{true};
    };
} // namespace kh3ap
