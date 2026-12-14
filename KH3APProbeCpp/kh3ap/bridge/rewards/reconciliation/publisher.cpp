#include "kh3ap/bridge/rewards/reconciliation/publisher.h"
#include "kh3ap/bridge/transport/bridge_channels.h"
#include "kh3ap/bridge/transport/bounded_read.h"
#define NOMINMAX
#include <windows.h>
#include <fstream>

namespace kh3ap::reconciliation
{
    using namespace protocol;
    auto Publisher::checkpoint(const Receipts& r, int64_t slot, std::string source,
                               std::string at) const -> Json
    {
        Json label = slot == 0 ? Json("AUTO") : Json(slot);
        Json value{{"protocol_name", "kh3_ap_file_bridge"},
                   {"protocol_version", 1},
                   {"schema", "kh3ap.save_slot.v1"},
                   {"process_id", GetCurrentProcessId()},
                   {"seed_name", session.seed},
                   {"slot", session.ap_slot},
                   {"error", session.error},
                   {"owner", "dll"},
                   {"event", "runtime_current_save_slot"},
                   {"status", "known"},
                   {"source", source},
                   {"load_kind", source},
                   {"save_slot", label},
                   {"save_slot_label", label},
                   {"source_slot", label},
                   {"slot_file", slot_path(slot)},
                   {"observed_at_utc", at},
                   {"saved_receipts", receipt_json(r)},
                   {"replay_cutoff_index", r.through},
                   {"last_applied_index_at_save", r.through},
                   {"ap_index_at_save", r.through}};
        return value;
    }

    auto Publisher::configure(const Json& value) -> void
    {
        chest_catalog.configure(value);
        keyblade_manifest = encode(chest_catalog.keyblades(GetCurrentProcessId()));
        std::ifstream mom_clears(session.root / channels::runtime_mom_clear_state,
                                 std::ios::binary);
        if (mom_clears)
        {
            const auto data = read_stream_bounded(mom_clears, json::limits::checkpoint_bytes);
            if (!data)
            {
                throw std::runtime_error("checkpoint_read_failed");
            }
            chest_catalog.accept_clears(decode(*data));
        }
    }
    auto Publisher::accept_clears(const Json& input) -> bool
    {
        if (!chest_catalog.accept_clears(input))
        {
            return false;
        }
        chest_manifest_dirty = true;
        return true;
    }
    auto Publisher::publish_runtime_status(bool ready) const -> void
    {
        auto payload = runtime_status.project(GetCurrentProcessId(), session.seed, session.ap_slot,
                                              session.epoch, ready);
        payload["error"] = session.error;
        pipe::write(session.root / channels::runtime_status, encode(payload));
    }

    auto Publisher::publish_chests(const std::set<int64_t>& server_checked) -> void
    {
        if (!keyblade_manifest.empty())
        {
            if (!session.error.empty())
            {
                chest_snapshot.reset();
                pipe::erase(session.root / channels::runtime_music_chests);
                pipe::erase(session.root / channels::runtime_keyblade_chests);
            }
            else
            {
                if (chest_manifest_dirty || chest_checked != server_checked || !chest_snapshot)
                {
                    auto next_music =
                        encode(chest_catalog.music(server_checked, GetCurrentProcessId()));
                    if (!chest_snapshot || next_music != music_manifest)
                    {
                        chest_snapshot = std::make_shared<const chest_manifest::Snapshot>(
                            chest_catalog.snapshot(server_checked, GetCurrentProcessId(),
                                                   session.root, utf8_to_wstring));
                    }
                    music_manifest = std::move(next_music);
                    chest_checked = server_checked;
                    chest_manifest_dirty = false;
                }
                pipe::write(session.root / channels::runtime_music_chests, music_manifest);
                pipe::write(session.root / channels::runtime_keyblade_chests, keyblade_manifest);
            }
        }
    }

    auto Publisher::publish_save_state(const std::map<int64_t, Receipts>& slots,
                                       const ReplayWindow& replay_window) -> void
    {
        if (!current.is_null())
        {
            current["error"] = session.error;
            pipe::write(session.root / channels::runtime_current_save_slot, encode(current));
        }
        if (!replay_window.payload().is_null())
        {
            pipe::write(session.root / channels::runtime_death_retry_replay_window,
                        encode(replay_window.payload()));
        }
        if (!baseline.is_null())
        {
            pipe::write(session.root / channels::runtime_death_retry_baseline, encode(baseline));
        }
        projections.publish_saves(session.root, {slots, session.error},
                                  [&]()
                                  {
                                      Json ledger{{"protocol_name", "kh3_ap_file_bridge"},
                                                  {"protocol_version", 1},
                                                  {"owner", "dll"},
                                                  {"schema", "kh3ap.save_receipts.v1"},
                                                  {"process_id", GetCurrentProcessId()},
                                                  {"seed_name", session.seed},
                                                  {"slot", session.ap_slot},
                                                  {"error", session.error},
                                                  {"slots", Json::object_t{}}};
                                      for (const auto& [slot, r] : slots)
                                      {
                                          ledger["slots"][slot_path(slot)] =
                                              checkpoint(r, slot, "native_save_checkpoint", "");
                                      }
                                      return ledger;
                                  });
    }

    auto Publisher::publish_delivery_state(const View& next, const DeliveryPlan& plan,
                                           const Publication& input) -> void
    {
        const auto& catalog = input.catalog;
        const auto& replay_window = input.replay_window;
        const auto& active = next.active;
        Json::array_t delivery_indices;
        if (catalog.ready && (next.ready || next.game_over_rewards))
        {
            delivery_indices.assign(plan.pending.begin(), plan.pending.end());
        }
        std::set<int64_t> active_indices;
        std::map<int64_t, std::string> policies;
        std::set<std::string> repair_pending;
        int64_t last_applied = -1;
        for (const auto& [index, item] : catalog.items)
        {
            if (active.contains(index))
            {
                active_indices.insert(index);
                if (index == last_applied + 1)
                {
                    last_applied = index;
                }
            }
            else if (catalog.repairs.contains(item.bridge_key))
            {
                repair_pending.insert(item.bridge_key);
            }
            const bool trap = item.primary.grant.grant_method == L"direct_player_bad_status";
            policies[index] = trap                                ? "one_time"
                              : !item.supported                   ? "none"
                              : catalog.policies.at(index).replay ? "save_load_replay"
                                                                  : "local_seed_reward";
        }
        Json summary{
            {"received_count", catalog.items.size()},
            {"applied_count", active_indices.size()},
            {"pending_count", delivery_indices.size()},
            {"last_applied_index", last_applied},
            {"highest_received_index", catalog.items.empty() ? -1 : catalog.items.rbegin()->first},
            {"applied_item_indices", active_indices}};
        Json state{{"schema", "kh3ap.native_reconciliation_state.v1"},
                   {"owner", "dll"},
                   {"process_id", GetCurrentProcessId()},
                   {"seed_name", session.seed},
                   {"slot", session.ap_slot},
                   {"deathlink_request_id", next.deathlink_request},
                   {"ready", next.ready},
                   {"initialized", input.initialized},
                   {"reason", input.reason},
                   {"delivery_epoch", next.epoch},
                   {"generation", replay_window.revision()},
                   {"active_receipts", receipt_json(active)},
                   {"description_revision", catalog.description_revision},
                   {"delivery_summary", std::move(summary)},
                   {"pending_replay_indices", replay_window.indices()},
                   {"recovery_source", replay_window.source()},
                   {"pending_delivery_indices", std::move(delivery_indices)},
                   {"delivery_owner", "dll"},
                   {"pending_regrant_bridge_keys", repair_pending},
                   {"server_forced_local_item_indices",
                    Json::array_t(catalog.forced.begin(), catalog.forced.end())},
                   {"notification_owner", "dll"},
                   {"recovery_observed_at_utc", replay_window.observed_at()},
                   {"runtime_context", input.context},
                   {"last_save_load_event", last_load}};
        Json identity{{"owner", "dll"},
                      {"process_id", GetCurrentProcessId()},
                      {"seed_name", session.seed},
                      {"slot", session.ap_slot},
                      {"delivery_epoch", session.epoch}};

        projections.publish_receipts(
            session.root, input.accounting, identity, catalog.descriptions, catalog.facts,
            {input.accounting_revision, catalog.revision, policies, active_indices, plan.pending,
             state["delivery_summary"], state["pending_regrant_bridge_keys"], catalog.forced,
             next.ready, input.reason, session.epoch});
        pipe::write(session.root / channels::runtime_reconciliation_state, encode(state));
        publish_runtime_status(next.ready);
        pipe::write(session.root / channels::runtime_secret_report_hints,
                    encode(input.hints.payload(session.seed, session.ap_slot, session.error)));
        if (catalog.ready)
        {
            pipe::write(session.root / channels::runtime_item_descriptions,
                        catalog.description_payload);
        }
        pipe::write(session.root / channels::runtime_check_state,
                    encode(Json{{"schema", "kh3ap.check_state.v1"},
                                {"owner", "dll"},
                                {"process_id", GetCurrentProcessId()},
                                {"seed_name", session.seed},
                                {"slot", session.ap_slot},
                                {"ready", session.error.empty()},
                                {"reason", session.error},
                                {"checked_locations", next.completed_checks},
                                {"goal_complete", next.goal_complete},
                                {"delivery_epoch", next.epoch}}));
    }

} // namespace kh3ap::reconciliation
