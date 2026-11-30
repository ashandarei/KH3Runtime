#pragma once
#include <Unreal/FWeakObjectPtr.hpp>
#include <chrono>

namespace RC::Unreal
{
    struct FFrame;
    class UObject;
}

namespace kh3ap
{
    // Player readiness starts the preload, and the latent callback wakes the
    // patch. Only the outstanding request can perform bounded readiness checks.
    class RuntimeShopMovieService
    {
    public:
        using Clock = std::chrono::steady_clock;

        ~RuntimeShopMovieService();
        void on_player_changed(RC::Unreal::UObject* player, Clock::time_point now);
        auto update_pending(Clock::time_point now) const -> bool;
        void update(Clock::time_point now);

    private:
        static void asset_loaded(RC::Unreal::UObject* player, RC::Unreal::FFrame&, void*);
        void clear_request();

        inline static RuntimeShopMovieService* active_request_{};
        RC::Unreal::FWeakObjectPtr request_player_;
        bool complete_{};
        bool requested_{};
        bool completion_pending_{};
        Clock::time_point started_{}, deadline_{}, next_check_{};
    };
}
