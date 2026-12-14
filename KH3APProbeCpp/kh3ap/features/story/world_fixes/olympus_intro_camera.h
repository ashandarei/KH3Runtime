#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace RC::Unreal { class UObject; }

namespace kh3ap
{
    inline constexpr auto runtime_olympus_intro_camera_class = L"he_03_camera_ms010_C";
    using OlympusIntroScriptName = std::array<uint32_t, 3>;
    enum class OlympusIntroCameraResult { rejected, applied, already_applied };

    struct OlympusIntroFade
    {
        uintptr_t library;
        uintptr_t start_fade_in;
        uintptr_t linear_color;
    };

    inline auto patch_olympus_intro_camera(
            std::vector<uint8_t>& script, const uint8_t* graph, size_t graph_size,
            const OlympusIntroScriptName& graph_name,
            const OlympusIntroScriptName& completion_name, OlympusIntroFade fade) -> OlympusIntroCameraResult
    {
        // ms010s owns a layer-0 fade track as well as the six-second shot.
        // Keep its fade in the start event, before the original completion.
        constexpr uint32_t play_entry = 1044;
        constexpr uint32_t completion_entry = 987;
        constexpr size_t wrapper_size = 22;
        constexpr size_t fade_size = 75;
        if (!graph || graph_size != 1151 || !fade.library || !fade.start_fade_in ||
            !fade.linear_color || (script.size() != wrapper_size && script.size() != fade_size + wrapper_size))
        {
            return OlympusIntroCameraResult::rejected;
        }
        const auto* entry = script.data() + script.size() - wrapper_size;
        if (!graph_name[0] || !completion_name[0] ||
            entry[0] != 0x1B || entry[13] != 0x1D || entry[18] != 0x16 ||
            entry[19] != 0x04 || entry[20] != 0x0B || entry[21] != 0x53 ||
            std::memcmp(entry + 1, graph_name.data(), sizeof(graph_name)) != 0)
        {
            return OlympusIntroCameraResult::rejected;
        }
        // Validate the complete callback shape and its linked FName before
        // retargeting the event. Unknown game/asset layouts remain untouched.
        const auto* callback = graph + completion_entry;
        uint32_t context_size{};
        std::memcpy(&context_size, callback + 20, sizeof(context_size));
        if (callback[0] != 0x14 || callback[1] != 0x00 ||
            callback[10] != 0x19 || callback[11] != 0x20 ||
            std::memcmp(callback + 12, &fade.library, sizeof(fade.library)) != 0 ||
            context_size != 24 || callback[32] != 0x1C ||
            callback[41] != 0x17 || callback[42] != 0x21 ||
            std::memcmp(callback + 43, completion_name.data(), sizeof(completion_name)) != 0 ||
            callback[55] != 0x16 || callback[56] != 0x4D ||
            graph[play_entry] != 0x14)
        {
            return OlympusIntroCameraResult::rejected;
        }
        uint32_t destination{};
        std::memcpy(&destination, entry + 14, sizeof(destination));
        const bool patched = script.size() != wrapper_size;
        if (destination != (patched ? completion_entry : play_entry))
        {
            return OlympusIntroCameraResult::rejected;
        }
        // The wrapper has no latent calls or branch addresses. Prefix the
        // game's non-latent BPTresStartFadeIn(self, black, FG, 2/3 s, false).
        // The level script ends cinematic mode immediately while KH3 fades in.
        std::vector<uint8_t> bytes{0x19, 0x20}; // EX_Context, EX_ObjectConst
        const auto append = [&bytes](auto value) {
            const auto* data = reinterpret_cast<const uint8_t*>(&value);
            bytes.insert(bytes.end(), data, data + sizeof(value));
        };
        append(fade.library);
        append(uint32_t{fade_size - 22}); // bytes in the context expression
        append(uintptr_t{0}); // void return
        bytes.push_back(0x1C); // EX_FinalFunction
        append(fade.start_fade_in);
        bytes.insert(bytes.end(), {0x17, 0x2F}); // EX_Self, EX_StructConst
        append(fade.linear_color);
        append(uint32_t{16});
        for (float channel : {0.f, 0.f, 0.f, 1.f})
        {
            bytes.push_back(0x1E); // EX_FloatConst
            append(channel);
        }
        bytes.insert(bytes.end(), {0x30, 0x24, 0, 0x1E}); // end struct, layer, duration
        append(2.f / 3.f);
        bytes.insert(bytes.end(), {0x28, 0x16}); // false, end parameters
        if (bytes.size() != fade_size)
        {
            return OlympusIntroCameraResult::rejected;
        }
        if (patched)
        {
            return std::memcmp(script.data(), bytes.data(), fade_size) == 0
                    ? OlympusIntroCameraResult::already_applied : OlympusIntroCameraResult::rejected;
        }
        bytes.insert(bytes.end(), entry, entry + wrapper_size);
        std::memcpy(bytes.data() + fade_size + 14, &completion_entry, sizeof(completion_entry));
        script.swap(bytes);
        return OlympusIntroCameraResult::applied;
    }

    auto try_apply_olympus_intro_camera(RC::Unreal::UObject* object) -> bool;
}
