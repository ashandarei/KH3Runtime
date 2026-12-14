#include "kh3ap/features/story/world_fixes/olympus_intro_camera.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <vector>

int main(int argc, char** argv)
{
    using namespace kh3ap;
    constexpr OlympusIntroFade links{0x12345, 0x6789, 0xabcde};
    const auto check = [](const auto& bytes, const auto& original, OlympusIntroFade fade) {
        assert(bytes.size() == 97);
        const auto matches = [&](size_t at, auto value) {
            return std::memcmp(bytes.data() + at, &value, sizeof(value)) == 0;
        };
        assert(bytes[0] == 0x19 && bytes[1] == 0x20 && matches(2, fade.library));
        assert(matches(10, uint32_t{53}) && matches(14, uintptr_t{0}));
        assert(bytes[22] == 0x1C && matches(23, fade.start_fade_in));
        assert(bytes[31] == 0x17 && bytes[32] == 0x2F && matches(33, fade.linear_color));
        assert(matches(41, uint32_t{16}));
        for (size_t i = 0; i < 4; ++i)
        {
            assert(bytes[45 + i * 5] == 0x1E && matches(46 + i * 5, i == 3 ? 1.f : 0.f));
        }
        assert(bytes[65] == 0x30 && bytes[66] == 0x24 && bytes[67] == 0);
        assert(bytes[68] == 0x1E && matches(69, 2.f / 3.f));
        assert(bytes[73] == 0x28 && bytes[74] == 0x16);
        auto wrapper = original;
        const uint32_t completion = 987;
        std::memcpy(wrapper.data() + 14, &completion, sizeof(completion));
        assert(std::equal(wrapper.begin(), wrapper.end(), bytes.begin() + 75));
    };
    // Optional passive runtime captures validate the real linked script layout
    // without distributing game bytecode as a repository fixture.
    if (argc == 3)
    {
        const auto read = [](const char* path) {
            std::ifstream stream(path, std::ios::binary);
            assert(stream);
            return std::vector<uint8_t>(std::istreambuf_iterator<char>(stream), {});
        };
        auto entry = read(argv[1]);
        const auto graph = read(argv[2]);
        assert(entry.size() == 22 && graph.size() == 1151);
        OlympusIntroScriptName graph_name{};
        OlympusIntroScriptName completion_name{};
        std::memcpy(graph_name.data(), entry.data() + 1, sizeof(graph_name));
        std::memcpy(completion_name.data(), graph.data() + 1030, sizeof(completion_name));
        const auto original = entry;
        auto fade = links;
        std::memcpy(&fade.library, graph.data() + 999, sizeof(fade.library));
        assert(patch_olympus_intro_camera(entry, graph.data(), graph.size(),
                                          graph_name, completion_name, fade) == OlympusIntroCameraResult::applied);
        check(entry, original, fade);
    }
    constexpr OlympusIntroScriptName graph_name{123, 123, 0};
    constexpr OlympusIntroScriptName completion_name{456, 456, 0};
    std::vector<uint8_t> original(22);
    original[0] = 0x1B;
    std::memcpy(original.data() + 1, graph_name.data(), sizeof(graph_name));
    original[13] = 0x1D;
    const uint32_t play = 1044;
    std::memcpy(original.data() + 14, &play, sizeof(play));
    original[18] = 0x16;
    original[19] = 0x04;
    original[20] = 0x0B;
    original[21] = 0x53;
    std::vector<uint8_t> graph(1151, 0);
    auto* callback = graph.data() + 987;
    callback[0] = 0x14;
    callback[1] = 0x00;
    callback[10] = 0x19;
    callback[11] = 0x20;
    std::memcpy(callback + 12, &links.library, sizeof(links.library));
    callback[20] = 24;
    callback[32] = 0x1C;
    callback[41] = 0x17;
    callback[42] = 0x21;
    std::memcpy(callback + 43, completion_name.data(), sizeof(completion_name));
    callback[55] = 0x16;
    callback[56] = 0x4D;
    graph[1044] = 0x14;
    const auto original_graph = graph;
    auto entry = original;
    const auto apply = [&]() {
        return patch_olympus_intro_camera(entry, graph.data(), graph.size(),
                                          graph_name, completion_name, links);
    };
    assert(apply() == OlympusIntroCameraResult::applied);
    check(entry, original, links);
    const auto expected = entry;
    assert(graph == original_graph);
    assert(apply() == OlympusIntroCameraResult::already_applied);
    assert(entry == expected);
    for (size_t i = 0; i < expected.size(); ++i)
    {
        entry = expected;
        entry[i] ^= 1;
        const auto before = entry;
        assert(apply() == OlympusIntroCameraResult::rejected && entry == before);
    }

    // Reject unexpected entry signatures and other event destinations without
    // writing anything, including when a previously patched entry is rechecked.
    for (const auto offset : {0, 1, 13, 14, 18, 19, 20, 21})
    {
        entry = original;
        entry[offset] = 0xFF;
        const auto before = entry;
        assert(apply() == OlympusIntroCameraResult::rejected);
        assert(entry == before);
    }
    for (const auto offset : {987, 988, 997, 998, 999, 1007, 1019, 1028, 1029, 1030, 1042, 1043, 1044})
    {
        graph = original_graph;
        graph[offset] = 0xFF;
        for (const auto baseline : {original, expected})
        {
            entry = baseline;
            assert(apply() == OlympusIntroCameraResult::rejected);
            assert(entry == baseline);
        }
    }
    entry = original;
    graph = original_graph;
    assert(patch_olympus_intro_camera(entry, graph.data(), graph.size(), graph_name,
                                      completion_name, {}) == OlympusIntroCameraResult::rejected);
    graph.pop_back();
    assert(apply() == OlympusIntroCameraResult::rejected);
    assert(entry == original);
}
