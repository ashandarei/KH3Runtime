#include "kh3ap/bridge/rewards/experience_checkpoints.h"
#include "kh3ap/bridge/rewards/reconciliation/reconciliation.h"
#include "kh3ap/core/events/character_level_events.h"
#include "kh3ap/core/input/sora_control_readiness.h"
#include "kh3ap/features/enemies/level_lock_service.h"
#include "kh3ap/features/player/context/current_player.h"
#include "kh3ap/features/player/state/shared_sora_progression.h"
#include "kh3ap/features/world/portals/portal_service.h"
#include <cassert>

namespace RC::Unreal { class UObject {}; }

namespace
{
    using namespace kh3ap;
    RC::Unreal::UObject pawn, owner;
    auto session = std::make_shared<reconciliation::View>();
    reconciliation::ExperienceCheckpoints checkpoints;
    std::optional<int> worlds = 0;
    uint64_t access_revision{}, bank_revision{};
    int native_exp{}, payouts{}, resolutions{};

    void pay(RC::Unreal::UObject* target, int amount)
    {
        assert(target == &owner && amount > 0);
        ++payouts;
        native_exp += amount;
    }

    void test_schedule()
    {
        using Schedule = level_lock::PayoutSchedule;
        Schedule schedule;
        level_lock::Revisions input{.epoch = 1};
        auto now = Schedule::Clock::time_point{};
        assert(schedule.due(now, input));
        schedule.settle(true);
        ++input.bank;
        ++input.context;
        ++input.player;
        assert(!schedule.due(now, input));
        ++input.access;
        assert(schedule.due(now, input));
        assert(!schedule.due(now, input));
        for (int i = 1; i < Schedule::attempt_limit; ++i)
        {
            now += std::chrono::milliseconds{250};
            assert(schedule.due(now, input));
        }
        now += std::chrono::hours{1};
        assert(!schedule.due(now, input));
        assert(!schedule.control_ready(false));
        ++input.state_event;
        assert(schedule.due(now, input));
        ++input.player;
        assert(schedule.due(now, input));
        schedule.settle();
        ++input.context;
        assert(!schedule.due(now, input));
        ++input.bank;
        assert(schedule.due(now, input));
        schedule.settle(true);
        ++input.epoch;
        assert(schedule.due(now, input));
    }

    void test_checkpoints()
    {
        reconciliation::ExperienceCheckpoints bank;
        bank.recover(0, 100);
        bank.load(0);
        bank.award(80, 50);
        bank.prepare(true);
        bank.capture_retry();
        bank.award(90, 30);
        assert(bank.consume_prepared(100) == 150);
        assert(bank.consume_prepared(100) == 100);
        bank.save(1, 180, [&] { assert(bank.saved(1) == 180); });
        bank.restore_disk();
        assert(bank.total() == 100);
        bank.restore_retry();
        assert(bank.total() == 150);
        for (const int slot : {0, 2})
        {
            try
            {
                bank.save(slot, 999, [&] {
                    assert(bank.saved(slot) == 999);
                    throw std::runtime_error("journal write failed");
                });
                assert(false);
            }
            catch (const std::runtime_error&) {}
            assert(bank.saved(slot) == (slot == 0 ? 100 : 0));
        }
        bank.restore_disk();
        assert(bank.total() == 100);
        bank.save(0, 150, [] {});
        bank.restore_disk();
        assert(bank.total() == 150);
        bank.prepare(true);
        bank.new_game();
        assert(bank.total() == 0 && bank.consume_prepared(0) == 0);
        bank.load(1);
        assert(bank.total() == 180);
        for (const int invalid : {-1, experience_bank::maximum_experience + 1})
        {
            try
            {
                bank.recover(3, invalid);
                assert(false);
            }
            catch (const std::runtime_error&) {}
            assert(bank.saved(3) == 0);
        }
    }
}

// Exercise the production service with a deterministic curve and a synchronous
// worker. The delivery worker suite covers actual FIFO and disk boundaries.
namespace kh3ap::reconciliation
{
    auto view() -> std::shared_ptr<const View> { return session; }
    auto epoch() -> int64_t { return 1; }
    auto sora_experience_total() -> int { return checkpoints.total(); }
    auto sora_experience_revision() -> uint64_t { return bank_revision; }
    void record_sora_award(int current, int earned, bool withheld, int64_t expected_epoch)
    {
        assert(expected_epoch == epoch());
        checkpoints.award(current, earned);
        if (withheld)
        {
            ++bank_revision;
        }
    }
}

namespace kh3ap
{
    uint64_t runtime_current_player_revision() { return 1; }
    bool runtime_sora_control_ready(RC::Unreal::UObject* value) { return value == &pawn; }
    RC::Unreal::UObject* shared_sora_experience_owner(RC::Unreal::UObject*) { return &owner; }
    auto read_sora_experience(RC::Unreal::UObject* value) -> std::optional<int>
    {
        assert(value == &owner);
        return native_exp;
    }
    auto sora_experience_ceiling(int level) -> std::optional<int> { return level * 100 - 1; }
    uint64_t RuntimePortalService::level_lock_access_revision() { return access_revision; }
    auto RuntimePortalService::level_lock_world_count(const reconciliation::View&) -> std::optional<int>
    {
        return worlds;
    }
}

int main()
{
    using namespace kh3ap;
    static_assert(level_lock::level_cap(0) == 1);
    static_assert(level_lock::level_cap(1) == 8);
    static_assert(level_lock::level_cap(5) == 36);
    static_assert(level_lock::level_cap(6) == 99);
    constexpr auto earned = experience_bank::record_award(2000, 1400, 500);
    static_assert(earned == 2500);
    static_assert(experience_bank::spendable(earned, 1400, 2000) == 600);
    static_assert(experience_bank::spendable(earned, 2000, 2500) == 500);
    static_assert(experience_bank::spendable(earned, 2500, 9000) == 0);
    static_assert(experience_bank::record_award(9999998, 0, 500) == experience_bank::maximum_experience);
    static_assert(experience_bank::spendable(9500, 799, 1499) == 700);
    static_assert(experience_bank::spendable(9500, 1499, 9999999) == 8001);
    test_schedule();
    test_checkpoints();

    level_lock::Service service;
    const auto tick = [&] {
        service.tick(0, [] { ++resolutions; return &pawn; }, pay);
    };
    session->epoch = 1;
    session->ready = true;
    auto award = service.begin_award(&owner);
    award.earned = 125;
    native_exp += award.allowed();
    service.record_award(award);
    assert(native_exp == 99 && checkpoints.total() == 125);
    tick();
    assert(payouts == 0 && resolutions == 1);
    assert(service.limit_shared_award(&owner, 1000) == 0);
    tick();
    assert(payouts == 0 && resolutions == 1 && checkpoints.total() == 1125);

    worlds = 1;
    ++access_revision;
    tick();
    assert(native_exp == 799 && payouts == 1);
    worlds = 2;
    ++access_revision;
    tick();
    assert(native_exp == 1125 && payouts == 2);
    tick();
    assert(resolutions == 3 && shared_experience_revision.load() == 2);

    // A missing access snapshot holds the full award until the next revision.
    worlds.reset();
    ++access_revision;
    assert(service.limit_shared_award(&owner, 50) == 0);
    tick();
    assert(native_exp == 1125 && payouts == 2);
    worlds = 2;
    ++access_revision;
    tick();
    assert(native_exp == 1175 && payouts == 3);
}
