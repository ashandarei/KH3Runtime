#include "kh3ap/bridge/transport/bridge_paths.h"
#include "kh3ap/bridge/transport/pipe_transport.h"
#include "kh3ap/bridge/utilities.h"

#include <cassert>

namespace
{
    int config_reads{};
    int candidate_checks{};
    bool connected{};
} // namespace

namespace kh3ap
{
    auto read_text_file(const std::filesystem::path&) -> std::optional<std::string>
    {
        ++config_reads;
        return R"([[Mods\KH3APProbeCpp\runtime_loot_event.json]], [[seed\runtime_loot_event.json]])";
    }

    bool pipe::manages(const std::filesystem::path&)
    {
        ++candidate_checks;
        return true;
    }

    auto pipe::revision(const std::filesystem::path&) -> uint64_t
    {
        return connected ? 1 : 0;
    }
} // namespace kh3ap

int main()
{
    kh3ap::BridgePathResolver resolver{L"fallback", L"config.lua", false};
    const auto expected = std::filesystem::absolute("seed");
    assert(resolver.try_get_bridge_dir() == expected);
    const int initial_checks = candidate_checks;
    assert(initial_checks > 0);
    for (int frame = 0; frame < 10000; ++frame)
    {
        connected = frame >= 5000;
        assert(resolver.try_get_bridge_dir() == expected);
    }
    assert(config_reads == 1);
    assert(candidate_checks == initial_checks);

    kh3ap::BridgePathResolver next_session{L"fallback", L"config.lua", false};
    assert(next_session.try_get_bridge_dir() == expected);
    assert(config_reads == 2);
    assert(candidate_checks > initial_checks);
}
