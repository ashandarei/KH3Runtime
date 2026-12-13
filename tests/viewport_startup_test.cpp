#include "kh3ap/features/ui/options_menu/viewport_startup.h"
#include <cassert>

int main()
{
    using namespace std::chrono_literals;
    using Startup = kh3ap::options_menu_detail::ViewportStartup;
    using Retry = Startup::Retry;
    auto now = Startup::Clock::time_point{};
    Startup startup;
    assert(!startup.pending());
    startup.request();
    assert(startup.begin(now));
    assert(!startup.begin(now));
    assert(startup.retry(Retry::MissingViewport, now));
    assert(!startup.begin(now + 249ms));
    now += 250ms;
    assert(startup.begin(now));
    assert(startup.retry(Retry::DetourFailed, now));
    assert(!startup.begin(now));
    assert(startup.begin(now + 250ms));
    // A successful or unsafe attempt consumes the request permanently.
    assert(!startup.pending());
    assert(!startup.begin(now + 10s));

    Startup exhausted;
    exhausted.request();
    for (int i = 0; i < 40; ++i)
    {
        assert(exhausted.begin(now));
        assert(exhausted.retry(Retry::MissingViewport, now));
        now += 250ms;
    }
    assert(exhausted.begin(now));
    assert(!exhausted.retry(Retry::MissingViewport, now));
    assert(!exhausted.pending());

    Startup failed;
    failed.request();
    assert(failed.begin(now));
    assert(failed.retry(Retry::MissingViewport, now));
    for (int i = 0; i < 3; ++i)
    {
        now += 250ms;
        assert(failed.begin(now));
        assert(failed.retry(Retry::DetourFailed, now));
    }
    assert(failed.begin(now + 250ms));
    assert(!failed.retry(Retry::DetourFailed, now + 250ms));
    assert(!failed.pending());
}
