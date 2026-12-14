#include "kh3ap/bridge/transport/bridge_channels.h"
#include "kh3ap/bridge/rewards/reconciliation/check_progress.h"
#include "kh3ap/bridge/rewards/reconciliation/deathlink_fence.h"
#include "kh3ap/bridge/rewards/reconciliation/save_slots.h"
#include "kh3ap/bridge/rewards/reconciliation/rollback.h"
#include <array>
#include <cassert>
#include <stdexcept>
#include <string_view>

using namespace kh3ap;
using namespace kh3ap::reconciliation;

namespace
{
    void room_retry()
    {
        InventorySnapshot inventory(false);
        Rollback recovery;
        Receipts active;
        active.add(0);
        recovery.reset(active);
        active.add(2);
        using Action = Rollback::Action;
        const auto enter = [&](const char* map, bool room_entry)
        {
            return recovery.observe(map, "Sora", room_entry, true, active, inventory);
        };
        assert(enter("room", false) == Action::Continue);
        assert(enter("room", true) == Action::CaptureRoom);
        active.add(1);
        assert(enter("room", true) == Action::Continue);
        recovery.died("room");
        assert(enter("room", false) == Action::Continue);
        assert(recovery.dead());
        assert(enter("garden", true) == Action::RestoreRoom);
        assert(!recovery.dead());
        assert(recovery.retry_checkpoint().contains(2));
        assert(!recovery.retry_checkpoint().contains(1));
        recovery.died("garden");
        assert(enter("garden", true) == Action::RestoreDisk);
        assert(recovery.retry_checkpoint().through == 0);
        assert(!recovery.retry_checkpoint().contains(2));
    }

    void mixed_inventory_retry()
    {
        InventorySnapshot inventory(true);
        Rollback recovery;
        Receipts active;
        inventory.capture(active, true);
        std::array<RuntimeItemGrantRequest, 2> grants{};
        grants[0].grant_method = L"bp_tres_get_item";
        grants[1].grant_method = L"durable_sora_vbonus";
        grants[1].runtime_token = L"ETresVictoryBonusKind::MELEM_FIRE";
        active.add(0);
        inventory.applied(0, grants);
        assert(!inventory.backup().contains(0));
        assert(inventory.magic().contains(0));
        recovery.died("room");
        using Action = Rollback::Action;
        assert(recovery.observe("room", "Sora", true, true, active, inventory) ==
               Action::PublishOnly);
        assert(recovery.dead());
        inventory.restore();
        recovery.inventory_restored();
        assert(inventory.preserved().contains(0));
        assert(recovery.observe("room", "Sora", true, true, active, inventory) ==
               Action::PublishOnly);
        assert(!recovery.dead() && !inventory.restored());
        inventory.applied(0, grants);
        assert(inventory.preserved().empty());
        inventory.capture(active, true);
        assert(inventory.magic().empty() && inventory.backup().contains(0));
        inventory.reset();
        assert(inventory.tracking() && !inventory.has_backup());
        try
        {
            inventory.restore();
            assert(false);
        }
        catch (const std::runtime_error& e)
        {
            assert(std::string_view(e.what()) == "native_inventory_snapshot_missing");
        }
    }

    void replay_window()
    {
        ReplayWindow replay;
        Receipts active;
        const ReceiptPolicies catalog{{0, {false, true}}, {1, {true, false}}, {2, {true, false}}};
        active.add(2);
        replay.restore(active, catalog, "load_continue_retry", "load");
        replay.begin(json::Value::object_t{}, active.through, nullptr);
        assert(active.contains(0) && active.contains(2));
        assert(replay.indices() == std::set<int64_t>{1});
        assert(protocol::text(protocol::field(replay.payload(), "status")) == "pending");
        replay.applied(1);
        replay.update();
        assert(protocol::text(protocol::field(replay.payload(), "status")) == "consumed");
        assert(replay.revision() == 1);
    }

    template <class Action> void expect_failed_commit(Action action)
    {
        try
        {
            action();
            assert(false);
        }
        catch (const std::runtime_error& error)
        {
            assert(std::string_view(error.what()) == "commit_failed");
        }
    }

    void save_commit_failure()
    {
        SaveSlots saves;
        SaveSnapshot saved;
        saved.slot = 0;
        saved.snapshot.add(0);
        saved.sora_earned_experience = 50;
        saves.save(saved,
                   []
                   {
                   });
        saved.slot = 2;
        saves.save(saved,
                   []
                   {
                   });
        const auto prior = saves.records();
        saved.snapshot.add(1);
        saved.sora_earned_experience = 90;
        for (const auto slot : {0, 2, 3})
        {
            saved.slot = slot;
            expect_failed_commit(
                [&]
                {
                    saves.save(saved,
                               [&]
                               {
                                   assert(saves.slots.at(slot).through == 1);
                                   assert(saves.experience.saved(slot) == 90);
                                   throw std::runtime_error("commit_failed");
                               });
                });
            assert(saves.records() == prior);
            assert(!saves.kh02.slots.contains(3));
        }
        SaveSlots recovered;
        recovered.restore(protocol::Json{{"slots", prior}});
        assert(recovered.load(0).through == 0);
        assert(recovered.experience.total() == 50);
        assert(recovered.load(3).through == -1);
        assert(recovered.experience.total() == 0);
    }

    void deathlink_commit_failure()
    {
        DeathLinkFence fence;
        Receipts active;
        active.add(3);
        auto fail = []
        {
            throw std::runtime_error("commit_failed");
        };
        expect_failed_commit(
            [&]
            {
                fence.begin("request", active, fail);
            });
        assert(fence.checkpoint().is_null());
        assert(fence.begin("request", active,
                           []
                           {
                           }));
        assert(!fence.begin("request", {}, fail));
        fence.confirm({{"request_id", "other"}, {"status", "applied"}});
        assert(!fence.retry({}).contains(3));
        fence.confirm({{"request_id", "request"}, {"status", "applied"}});
        expect_failed_commit(
            [&]
            {
                fence.end("request", fail);
            });
        DeathLinkFence recovered;
        recovered.restore({{"deathlink", fence.checkpoint()}});
        assert(recovered.retry({}).contains(3));
        assert(!recovered.end("other", fail));
        assert(recovered.end("request",
                             []
                             {
                             }));
        assert(recovered.checkpoint().is_null());
    }

    void progress_sources()
    {
        using Result = CheckProgress::Result;
        using Json = protocol::Json;
        const std::filesystem::path root;
        Session session{root, "seed", {}, 1};
        CheckProgress progress{session};
        const Json row{{"bridge_key", "chest"},
                       {"source_table", "MusicChest"},
                       {"source_id", "track"},
                       {"type", "melody_of_memory"},
                       {"music_chest_placement_version", 1}};
        progress.configure({{"kh3_seed", {{"seed_name", "seed"}, {"slot", 1}}},
                            {"bridge", {{"locations", Json::array({row})}}}});
        Json event{{"schema", "kh3ap.chest_progress.v1"},
                   {"seed_name", "seed"},
                   {"slot", 2},
                   {"completed", Json::array({"track"})}};
        assert(progress.checkpoint(event, "treasure") == Result::Unchanged);
        assert(progress.checks.observed.empty());
        event["slot"] = 1;
        assert(progress.checkpoint(event, "treasure") == Result::Observed);
        assert(progress.resolve(false, {}).contains("chest"));
        const auto observed = progress.checks.observed;
        progress.checks.observed.clear();
        event["completed"] = Json::array({"chest"});
        assert(progress.observe(channels::runtime_chest_checks, protocol::encode(event), true) ==
               Result::Observed);
        assert(progress.checks.observed == observed);
        assert(progress.resolve(false, {}).empty());
        assert(progress.observe("unknown", "{", false) == Result::Ignored);
    }
} // namespace

int main()
{
    room_retry();
    mixed_inventory_retry();
    replay_window();
    save_commit_failure();
    deathlink_commit_failure();
    progress_sources();
}
