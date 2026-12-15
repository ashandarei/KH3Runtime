#include "kh02_enemy_audio.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/objects/uobject_weak.h"
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
#include "kh3ap/bridge/utilities.h"
#endif
#include <Unreal/FProperty.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UObject.hpp>
#include "kh3ap/core/objects/asset_load_helpers.h"

namespace kh3ap
{
    using namespace RC::Unreal;

    namespace
    {
        auto cue_volume(UObject* sound) -> float*
        {
            constexpr auto loading =
                static_cast<EObjectFlags>(RF_NeedLoad | RF_NeedPostLoad | RF_NeedPostLoadSubobjects);
            if (!is_uobject_valid_fast(sound) || sound->HasAnyFlags(loading) ||
                sound->GetClassPrivate()->GetPathName() != L"/Script/SQEXSEAD.SQEXSEADSound")
            {
                return nullptr;
            }
            auto* volume = sound->GetPropertyByNameInChain(L"Volume");
            if (!volume || volume->GetClass().GetName() != L"FloatProperty" ||
                volume->GetElementSize() != sizeof(float))
            {
                return nullptr;
            }
            return volume->ContainerPtrToValuePtr<float>(sound);
        }

        template <std::size_t N>
        void prepare_bank(std::wstring_view bank, const std::array<int, N>& cues,
                          std::array<FWeakObjectPtr, N>& applied)
        {
            for (std::size_t index = 0; index < N; ++index)
            {
                // A whole wave shares these private assets. Only a newly loaded object needs gain applied.
                if (is_uobject_valid_fast(applied[index].Get()))
                {
                    continue;
                }
                const auto path = kh02_enemy_audio::cue_path(bank, cues[index]);
                auto* sound = find_loaded_runtime_asset(path);
                auto* volume = cue_volume(sound);
                if (!volume || sound->GetPathName() != path)
                {
                    continue;
                }
                const auto identity = make_uobject_weak(sound);
                if (identity.Get() == sound && kh02_enemy_audio::reduce_volume(*volume))
                {
                    applied[index] = identity;
                }
            }
        }
    } // namespace

    void Kh02EnemyAudio::prepare()
    {
        pending = false;
        prepare_bank(L"00407", kh02_enemy_audio::fluttering, fluttering);
        prepare_bank(L"00415", kh02_enemy_audio::flame_core, flame_core);
    }

#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
    auto Kh02EnemyAudio::snapshot() const -> nlohmann::json
    {
        nlohmann::json result = nlohmann::json::object();
        const auto collect = [&](const auto& applied)
        {
            for (const auto& weak : applied)
            {
                auto* sound = weak.Get();
                if (const auto* volume = cue_volume(sound))
                {
                    result[to_utf8(sound->GetName())] = *volume;
                }
            }
        };
        collect(fluttering);
        collect(flame_core);
        return result;
    }
#endif
} // namespace kh3ap
