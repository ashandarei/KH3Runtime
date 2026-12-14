#include "kh3ap/features/enemies/level_lock_service.h"
#include "kh3ap/bridge/rewards/reconciliation/reconciliation.h"
#include "kh3ap/core/events/character_level_events.h"
#include "kh3ap/core/events/world_context_events.h"
#include "kh3ap/core/input/sora_control_readiness.h"
#include "kh3ap/features/player/context/current_player.h"
#include "kh3ap/features/player/state/shared_sora_progression.h"
#include "kh3ap/features/world/portals/portal_service.h"
#include <DynamicOutput/DynamicOutput.hpp>
#include <UnrealDef.hpp>
#include <optional>

namespace kh3ap::level_lock
{
    using namespace RC;

    auto Service::begin_award(RC::Unreal::UObject* save_owner) -> Award
    {
        Award award{.epoch = reconciliation::epoch()};
        const auto current = read_sora_experience(save_owner);
        const auto view = reconciliation::view();
        const auto worlds = view->ready && view->epoch == award.epoch
            ? RuntimePortalService::level_lock_world_count(*view) : std::nullopt;
        const auto ceiling = worlds ? sora_experience_ceiling(level_cap(*worlds))
                                    : std::nullopt;
        // A missing cap is not permission to award uncapped EXP. Let the
        // native modifier calculate the actual award and queue all of it.
        award.current = current.value_or(0);
        award.ceiling = current && ceiling ? *ceiling : 0;
        if ((!current || !ceiling) && !reported_bank_wait_)
        {
            Output::send<LogLevel::Warning>(
                STR("[KH3APProbeCpp] Holding Sora EXP epoch={} ready={} access={} current={} curve={}\n"),
                award.epoch, view->ready, worlds.has_value(), current.has_value(), ceiling.has_value());
        }
        reported_bank_wait_ = !current || !ceiling;
        return award;
    }

    void Service::record_award(const Award& award)
    {
        reconciliation::record_sora_award(award.current, award.earned, award.earned > award.allowed(),
                                          award.epoch);
    }

    auto Service::limit_shared_award(RC::Unreal::UObject* save_owner, int earned) -> int
    {
        if (earned <= 0)
        {
            return earned;
        }
        auto award = begin_award(save_owner);
        award.earned = earned;
        record_award(award);
        return award.allowed();
    }

    void Service::tick(uint64_t state_event, const PawnResolver& sora, Payout pay)
    {
        const Revisions input{
            .epoch = reconciliation::epoch(),
            .access = RuntimePortalService::level_lock_access_revision(),
            .bank = reconciliation::sora_experience_revision(),
            .context = world_context_revision.load(),
            .player = runtime_current_player_revision(),
            .state_event = state_event,
        };
        if (!payout_.due(PayoutSchedule::Clock::now(), input))
        {
            return;
        }
        const auto view = reconciliation::view();
        const auto total = reconciliation::sora_experience_total();
        const auto worlds = RuntimePortalService::level_lock_world_count(*view);
        if (!total || !worlds || !view->ready || view->epoch != input.epoch ||
            view->epoch != reconciliation::epoch())
        {
            // Readiness and access have their own revision signals.
            payout_.settle();
            return;
        }
        auto* pawn = sora ? sora() : nullptr;
        if (!payout_.control_ready(runtime_sora_control_ready(pawn)))
        {
            return;
        }
        auto* save_owner = shared_sora_experience_owner(pawn);
        const auto ceiling = sora_experience_ceiling(level_cap(*worlds));
        const auto current = read_sora_experience(save_owner);
        if (!current || !ceiling)
        {
            if (payout_.exhausted())
            {
                Output::send<LogLevel::Warning>(STR("[KH3APProbeCpp] Sora EXP payout waiting for progression data\n"));
            }
            return;
        }
        const int amount = experience_bank::spendable(total, *current, *ceiling);
        if (amount <= 0)
        {
            payout_.settle(*current >= *ceiling);
            return;
        }
        if (view->epoch != reconciliation::epoch())
        {
            return;
        }
        pay(save_owner, amount);
        const auto applied = read_sora_experience(save_owner);
        if (applied && *applied > *current)
        {
            shared_experience_revision.fetch_add(1, std::memory_order_release);
            if (*applied >= total || *applied >= *ceiling)
            {
                payout_.settle(*applied >= *ceiling);
            }
            Output::send<LogLevel::Normal>(
                STR("[KH3APProbeCpp] Sora EXP bank released={} remaining={} worlds={}\n"),
                *applied - *current, std::max(0, total - *applied), *worlds);
        }
        else if (payout_.exhausted())
        {
            Output::send<LogLevel::Warning>(STR("[KH3APProbeCpp] Sora EXP payout stalled amount={}\n"), amount);
        }
    }
}
