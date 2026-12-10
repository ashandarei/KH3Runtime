#pragma once

#include <optional>

namespace RC::Unreal { class UObject; }
namespace kh3ap
{
    struct SharedSoraProgression
    {
        int experience{};
        int level{};
    };
    // Reads lane zero's saved EXP and the loaded Sora curve, never the
    // alternate's mirrored base parameters. No gameplay or save mutation.
    auto read_shared_sora_progression(RC::Unreal::UObject* pawn)
        -> std::optional<SharedSoraProgression>;
    auto shared_sora_experience_owner(RC::Unreal::UObject* pawn) -> RC::Unreal::UObject*;
    auto read_sora_experience(RC::Unreal::UObject* owner) -> std::optional<int>;
    auto sora_experience_ceiling(int level) -> std::optional<int>;
}
