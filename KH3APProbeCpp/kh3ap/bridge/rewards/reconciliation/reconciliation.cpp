#include "kh3ap/bridge/rewards/reconciliation/reconciliation.h"
#include "kh3ap/bridge/rewards/reconciliation/protocol.h"
#include "kh3ap/bridge/transport/bridge_channels.h"
#include "kh3ap/features/kh02/rewards/kh02_reward_notice.h"
#include "kh3ap/features/kh02/progress/kh02_progress_policy.h"
#include "kh3ap/bridge/rewards/experience_checkpoints.h"
#include "kh3ap/bridge/session/runtime_status.h"
#include "kh3ap/bridge/transport/pipe_transport.h"
#include "kh3ap/bridge/rewards/reconciliation/worker.h"
#include "kh3ap/bridge/rewards/reconciliation/check_progress.h"
#include "kh3ap/bridge/rewards/reconciliation/save_slots.h"
#include <algorithm>
#define NOMINMAX
#include <windows.h>
#include <chrono>

namespace kh3ap::reconciliation
{
    using namespace protocol;
    namespace
    {
        Worker worker;
        constexpr std::wstring_view save_slot_file_prefix = L"khiii_slot";
        constexpr std::wstring_view save_slot_file_suffix = L".bin";
    } // namespace
    auto start(const std::filesystem::path& path) -> void
    {
        worker.start(path);
    }
    auto stop() -> void
    {
        worker.stop();
    }
    auto view() -> std::shared_ptr<const View>
    {
        return worker.signals.snapshot.load();
    }
    auto view_revision() -> uint64_t
    {
        return worker.signals.snapshot_revision.load();
    }
    auto adversary_binding_revision() -> uint64_t
    {
        return worker.signals.adversary_revision.load();
    }
    auto epoch() -> int64_t
    {
        return worker.signals.current_epoch.load();
    }
    auto open_gate(int portal, const View& expected) -> void
    {
        if (!expected.ready || !portals::by_id(portal))
        {
            return;
        }
        worker.enqueue(Job{
            .kind = "gate_opener",
            .data = encode(Json{{"seed", wstring_to_utf8(expected.seed)}, {"slot", expected.slot}}),
            .slot = portal,
            .epoch = expected.epoch});
    }
    auto observe(std::string_view channel, std::string_view json) -> void
    {
        if (!runtime_status::Snapshot::channel(channel) &&
            channel != channels::runtime_receipt_catalog && channel != channels::runtime_context &&
            channel != channels::runtime_map_ready && channel != channels::runtime_trap_queue_ack &&
            channel != channels::runtime_mom_clear_state && !CheckProgress::accepts(channel) &&
            channel != channels::runtime_loot_event &&
            channel != channels::current_state_write_polyhook_events &&
            channel != channels::runtime_new_game_staging &&
            channel != channels::runtime_item_apply_event)
        {
            return;
        }
        if (channel == channels::runtime_new_game_staging)
        {
            ++worker.signals.current_epoch;
        }
        worker.enqueue(Job{.kind = std::string(channel),
                           .data = std::string(json),
                           .epoch = worker.signals.current_epoch.load()});
    }
    auto auto_save_begin(uint64_t filetime) -> void
    {
        worker.enqueue(Job{.kind = "auto_begin", .time = filetime});
    }
    auto capture_character_loadouts(character_loadouts::SnapshotPtr equipment) -> void
    {
        worker.enqueue(Job{.kind = "character_loadouts",
                           .epoch = worker.signals.current_epoch.load(),
                           .loadouts = std::move(equipment)});
    }
    auto record_sora_award(int native_experience, int earned, bool withheld, int64_t expected_epoch)
        -> void
    {
        if (earned > 0 && native_experience >= 0 &&
            native_experience <= experience_bank::maximum_experience)
        {
            worker.enqueue(Job{.kind = "sora_earned_experience",
                               .epoch = expected_epoch,
                               .native_experience = native_experience,
                               .earned_experience = earned,
                               .experience_withheld = withheld});
        }
    }
    auto sora_experience_revision() -> uint64_t
    {
        return worker.signals.bank_revision.load();
    }
    auto sora_experience_total() -> int
    {
        return worker.signals.bank_total.load();
    }
    auto character_loadouts_for_load(int64_t expected_epoch) -> std::shared_ptr<const View>
    {
        auto promise = std::make_shared<std::promise<std::shared_ptr<const View>>>();
        auto future = promise->get_future();
        worker.enqueue(Job{
            .kind = "character_loadout_query", .epoch = expected_epoch, .loadout_query = promise});
        if (future.wait_for(std::chrono::seconds{5}) != std::future_status::ready)
        {
            return {};
        }
        return future.get();
    }
    auto kh02_progress_update(kh02_progress::Snapshot progress, uint64_t revision,
                              std::wstring_view seed, int64_t player_slot) -> void
    {
        if (revision > INT64_MAX)
        {
            return;
        }
        kh02_progress::Update update{
            {wstring_to_utf8(seed), player_slot, revision, worker.signals.current_epoch.load()},
            kh02_progress::freeze(std::move(progress))};
        // Do not coalesce progress jobs: an intermediate completed challenge may
        // be observed before a reset, and native save boundaries share this FIFO.
        worker.enqueue(Job{.kind = "kh02_progress", .kh02_update = std::move(update)});
    }
    auto kh02_progress_reset(uint64_t revision, std::wstring_view seed, int64_t player_slot) -> void
    {
        if (revision > INT64_MAX)
        {
            return;
        }
        kh02_progress::Binding identity{wstring_to_utf8(seed), player_slot, revision,
                                        worker.signals.current_epoch.load()};
        worker.enqueue(Job{.kind = "kh02_reset", .kh02_reset = std::move(identity)});
    }
    auto inventory_snapshot_observer(bool enabled) -> void
    {
        worker.signals.inventory_observer = enabled;
        worker.enqueue(Job{.kind = "inventory_observer", .success = enabled});
    }
    auto inventory_snapshot(bool restored, uint64_t filetime, bool outside_item_grant,
                            std::array<uint8_t, vbonus_observation_capacity> bonuses) -> void
    {
        worker.enqueue(Job{.kind = restored ? "inventory_restore" : "inventory_capture",
                           .time = filetime,
                           .success = outside_item_grant,
                           .bonuses = bonuses});
    }
    auto file_open(std::wstring_view path, uint32_t access, uint64_t event, uint64_t filetime,
                   bool succeeded) -> void
    {
        std::wstring name{path};
        std::transform(name.begin(), name.end(), name.begin(),
                       [](wchar_t c)
                       {
                           return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c + (L'a' - L'A'))
                                                         : c;
                       });
        const auto start = name.rfind(save_slot_file_prefix);
        if (start == std::wstring::npos || !name.ends_with(save_slot_file_suffix))
        {
            return;
        }
        int64_t slot = 0;
        const auto begin = start + save_slot_file_prefix.size();
        if (begin >= name.size() - save_slot_file_suffix.size())
        {
            return;
        }
        for (auto i = begin; i < name.size() - save_slot_file_suffix.size(); ++i)
        {
            if (name[i] < L'0' || name[i] > L'9')
            {
                return;
            }
            slot = slot * 10 + name[i] - L'0';
            if (slot > max_journal_save_slot)
            {
                return;
            }
        }
        if (access & GENERIC_WRITE)
        {
            worker.enqueue(Job{.kind = "save_open",
                               .slot = slot,
                               .event = event,
                               .time = filetime,
                               .success = succeeded});
        }
        else if (succeeded && (access & GENERIC_READ))
        {
            ++worker.signals.current_epoch;
            worker.enqueue(Job{.kind = "load",
                               .slot = slot,
                               .epoch = worker.signals.current_epoch.load(),
                               .event = event,
                               .time = filetime});
            pipe::notify_grants();
        }
    }
    auto file_closed(uint64_t event, bool success) -> void
    {
        worker.enqueue(Job{.kind = "save_closed", .event = event, .success = success});
    }
    auto deathlink_begin(std::string_view id) -> void
    {
        worker.enqueue(Job{.kind = "deathlink_begin", .data = std::string(id)});
    }
    auto deathlink_end(std::string_view id) -> void
    {
        worker.enqueue(Job{.kind = "deathlink_end", .data = std::string(id)});
    }
    auto persistent_reward_notice(const RuntimeItemGrantRequest& request, int64_t delivery_epoch)
        -> void
    {
        const auto id =
            request.request_id + L":persistent-reward:" + std::to_wstring(request.index);
        const auto message = kh02rewards::reward_notice(request.item_name);
        worker.enqueue(Job{.kind = "persistent_reward_notice",
                           .data = encode(Json{{"id", wstring_to_utf8(id)},
                                               {"message", wstring_to_utf8(message)}}),
                           .epoch = delivery_epoch});
    }
    auto message_completed(std::wstring_view id, int64_t delivery_epoch) -> void
    {
        worker.enqueue(
            Job{.kind = "message_completed", .data = wstring_to_utf8(id), .epoch = delivery_epoch});
    }
} // namespace kh3ap::reconciliation
