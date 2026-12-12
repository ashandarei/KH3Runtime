#pragma once

#include "kh3ap/features/enemies/level_lock_policy.h"
#include <functional>

namespace RC::Unreal { class UObject; }

namespace kh3ap::level_lock
{
    // Game-thread owner. The native hook supplies the modified award and the
    // one-shot payout callback. No pawn or save object survives a call.
    class Service
    {
    public:
        using PawnResolver = std::function<RC::Unreal::UObject*()>;
        using Payout = void (*)(RC::Unreal::UObject*, int);

        auto begin_award(RC::Unreal::UObject* save_owner) -> Award;
        static void record_award(const Award& award);
        auto limit_shared_award(RC::Unreal::UObject* save_owner, int earned) -> int;
        void tick(uint64_t state_event, const PawnResolver& sora, Payout pay);

    private:
        bool reported_bank_wait_{};
        PayoutSchedule payout_;
    };
}
