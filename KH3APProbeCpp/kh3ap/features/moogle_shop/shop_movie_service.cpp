#include <span>
#include <utility>
#include "kh3ap/features/moogle_shop/shop_movie_service.h"
#include "kh3ap/features/moogle_shop/shop_movie_patch.h"
#include "kh3ap/features/moogle_shop/shop_movie_patch_variants.h"
#include "kh3ap/app/config.h"
#include "kh3ap/core/conditional_profile_scope.h"
#include "kh3ap/core/objects/asset_load_helpers.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/reflection/native_function_aliases.h"

#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/Property/FArrayProperty.hpp>
#include <Unreal/TArray.hpp>
#include <Unreal/UObject.hpp>

#include <chrono>
#include <exception>

namespace kh3ap
{
    namespace
    {
        constexpr auto shop_movie_load_uuid = 0x4b483350;
        constexpr auto shop_movie_load_callback = L"KH3APShopMovieLoaded";
        constexpr auto max_shop_movie_bytes = 4 * 1024 * 1024;
        constexpr auto shop_movie_fallback_interval = std::chrono::milliseconds(250);
        constexpr auto shop_movie_load_timeout = std::chrono::seconds(30);
    } // namespace

    RuntimeShopMovieService::~RuntimeShopMovieService()
    {
        clear_request();
    }

    void RuntimeShopMovieService::clear_request()
    {
        if (active_request_ == this)
        {
            active_request_ = nullptr;
        }
        request_player_ = {};
        requested_ = false;
        completion_pending_ = false;
        deadline_ = {};
    }

    void RuntimeShopMovieService::on_player_changed(RC::Unreal::UObject* player, Clock::time_point now)
    {
        if (complete_ || request_player_.Get() == player)
        {
            return;
        }
        clear_request();
        if (is_uobject_valid_fast(player))
        {
            request_player_ = make_uobject_weak(player);
            started_ = next_check_ = now;
            deadline_ = now + shop_movie_load_timeout;
        }
    }

    auto RuntimeShopMovieService::update_pending(Clock::time_point now) const -> bool
    {
        return deadline_ != Clock::time_point{} && (completion_pending_ || now >= next_check_);
    }

    void RuntimeShopMovieService::asset_loaded(RC::Unreal::UObject* player, RC::Unreal::FFrame&, void*)
    {
        // Latent actions run on the game thread. Ignore callbacks from a pawn
        // whose request was cancelled when the local player changed.
        if (active_request_ && active_request_->request_player_.Get() == player)
        {
            active_request_->completion_pending_ = true;
        }
    }

    void RuntimeShopMovieService::update(Clock::time_point now)
    {
        using namespace RC;
        using namespace RC::Unreal;
        RuntimeConditionalProfileScope<settings::s_enable_runtime_hot_path_profiling> profile{
            STR("on_update:shop_movie_preload")};
        auto* player = request_player_.Get();
        if (!is_uobject_valid_fast(player))
        {
            clear_request();
            return;
        }
        const bool completion = std::exchange(completion_pending_, false);
        next_check_ = now + shop_movie_fallback_interval;
        constexpr auto path = L"/Game/UI/Scaleform/41_shop/Shop.Shop";
        try
        {
            auto* asset = find_loaded_runtime_asset(path);
            if (!asset)
            {
                if (now >= deadline_)
                {
                    clear_request();
                    Output::send<LogLevel::Error>(L"[KH3APProbeCpp] Shop runtime movie preload timed out\n");
                    return;
                }
                if (!requested_)
                {
                    static const bool callback_installed = []
                    {
                        try
                        {
                            NativeFunctionAliases alias;
                            alias.add(L"/Script/Engine.Actor", shop_movie_load_callback,
                                      L"/Script/Engine.PrimitiveComponent:SetTranslucentSortPriority", asset_loaded);
                            return true;
                        }
                        catch (const std::exception&)
                        {
                            Output::send<LogLevel::Warning>(L"[KH3APProbeCpp] Shop movie latent callback unavailable\n");
                            return false;
                        }
                    }();
                    active_request_ = this;
                    RuntimeAssetLoadCallbackScope callback(callback_installed ? shop_movie_load_callback : L"");
                    requested_ = request_runtime_asset_load(player, path, nullptr, shop_movie_load_uuid);
                    if (requested_)
                    {
                        Output::send<LogLevel::Normal>(
                            L"[KH3APProbeCpp] Shop runtime movie preload requested trigger=player_ready callback={}\n",
                            callback_installed ? L"registered" : L"unavailable");
                    }
                }
                return;
            }
            const auto ready_via = completion ? L"latent_callback" : requested_ ? L"load_readiness" : L"already_loaded";
            complete_ = true;
            clear_request();
            auto* property = asset->GetPropertyByNameInChain(L"RawData");
            if (!property || property->GetClass().GetName() != L"ArrayProperty")
            {
                Output::send<LogLevel::Error>(L"[KH3APProbeCpp] Shop runtime movie patch "
                                              L"unavailable: asset/RawData not loaded\n");
                return;
            }
            auto* inner = static_cast<FArrayProperty*>(property)->GetInner();
            if (!inner || inner->GetElementSize() != 1 ||
                inner->GetClass().GetName() != L"ByteProperty")
            {
                return;
            }
            auto* raw = property->ContainerPtrToValuePtr<TArray<uint8_t>>(asset);
            if (!raw || raw->Num() <= 0 || raw->Num() > max_shop_movie_bytes || !raw->GetData())
            {
                return;
            }
            const std::span<const uint8_t> original{raw->GetData(),
                                                    static_cast<size_t>(raw->Num())};
            const auto hash = shop_movie_fingerprint(original);
            std::vector<uint8_t> result;
            const auto variant = decode_supported_shop_movie(original, result);
            if (variant.empty())
            {
                Output::send<LogLevel::Error>(
                    L"[KH3APProbeCpp] Shop runtime movie patch refused unknown movie size={} "
                    L"hash={:016x}; original retained\n",
                    original.size(), hash);
                return;
            }
            TArray<uint8_t> replacement;
            replacement.Append(result.data(), static_cast<int32_t>(result.size()));
            *raw = std::move(replacement);
            // Prevent GC/reloading an unpatched copy after returning to title or
            // changing worlds. No GFx wrapper or unprotected UObject is retained.
            asset->SetRootSet();
            Output::send<LogLevel::Normal>(
                L"[KH3APProbeCpp] Shop runtime movie ready source=original_ap_extension variant={} "
                L"bytes={} elapsed_ms={} asset={} ready_via={}\n",
                variant == "steam" ? L"steam" : L"egs", raw->Num(),
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - started_)
                    .count(),
                path, ready_via);
        }
        catch (const std::exception&)
        {
            complete_ = true;
            clear_request();
            Output::send<LogLevel::Error>(
                L"[KH3APProbeCpp] Shop runtime movie patch failed with an exception\n");
        }
    }
} // namespace kh3ap
