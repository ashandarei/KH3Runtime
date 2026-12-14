#include "kh3ap/bridge/rewards/reconciliation/worker.h"
#include <algorithm>
#include <array>
#include <memory>
#include <utility>
#include "kh3ap/features/world/portals/gate_opener_policy.h"
#include "kh3ap/bridge/rewards/reconciliation/protocol.h"
#include "kh3ap/bridge/transport/bridge_channels.h"
#include "kh3ap/features/player/characters/character_unlocks.h"
#include "kh3ap/features/player/combat/aqua_style_unlock.h"
#include "kh3ap/features/player/combat/kairi_style_unlock.h"
#include "kh3ap/core/performance_build.h"
#include "kh3ap/bridge/catalog/catalog.h"
#include "kh3ap/bridge/session/runtime_status.h"
#include "kh3ap/bridge/transport/pipe_transport.h"
#include "kh3ap/bridge/transport/bounded_read.h"
#include "kh3ap/bridge/rewards/reconciliation/delivery_planner.h"
#include "kh3ap/bridge/rewards/reconciliation/report_hints.h"
#include "kh3ap/bridge/rewards/reconciliation/journal.h"
#include "kh3ap/bridge/rewards/reconciliation/inventory.h"
#include "kh3ap/bridge/rewards/reconciliation/rollback.h"
#include "kh3ap/bridge/rewards/reconciliation/save_transactions.h"
#include "kh3ap/bridge/rewards/reconciliation/receipt_catalog.h"
#include "kh3ap/bridge/rewards/reconciliation/check_progress.h"
#include "kh3ap/bridge/rewards/reconciliation/publisher.h"
#include "kh3ap/bridge/rewards/reconciliation/save_slots.h"
#include "kh3ap/bridge/rewards/reconciliation/notifications.h"
#include "kh3ap/bridge/rewards/reconciliation/deathlink_fence.h"
#include "kh3ap/bridge/rewards/reconciliation/receipt_batch.h"
#define NOMINMAX
#include <windows.h>
#include <fstream>
#include <stdexcept>

namespace kh3ap::reconciliation
{
    using namespace protocol;
    auto Session::bound(const Json& input) const -> bool
    {
        return number(field(input, "process_id")) == GetCurrentProcessId() && matches(input);
    }

    namespace
    {
        constexpr auto reconciliation_job_capacity = 16384;
        constexpr auto max_regrant_observations = 16384;
        constexpr auto catalog_event_capacity = 2048;
        constexpr auto item_apply_batch_capacity = 128;
        class State
        {
            WorkerSignals& signals;

        public:
            State(WorkerSignals& shared, const std::filesystem::path& root)
                : signals(shared), session{root}, inventory(shared.inventory_observer.load())
            {
            }

        private:
            Session session;
            bool initialized{};
            SaveSlots saves;
            ReceiptCatalog catalog;
            native_catalog::Seed seed_catalog;
            CheckProgress progress{session};
            Publisher publisher{session};
            DeliveryPlanner delivery;
            std::map<std::string, int64_t> reobserved;
            Notifications notifications{session};
            SaveTransactions transactions;
            InventorySnapshot inventory;
            Rollback recovery;
            ReplayWindow replay_window;
            Receipts active;
            Json context;
            DeathLinkFence deathlink;
            ReceiptBatch batch;
            ReportHints hints;
            gate_opener::State gates;
            std::deque<Job> before_catalog;

            auto rollback(Receipts r, std::string source, std::string at) -> void
            {
                active = std::move(r);
                notifications.clear();
                reobserved.clear();
                replay_window.restore(active, catalog.policies, std::move(source), std::move(at));
                replay_window.begin(publisher.checkpoint(active, saves.loaded_slot,
                                                         replay_window.source(),
                                                         replay_window.observed_at()),
                                    active.through, context);
            }
            auto journal() const -> Json
            {
                Json::array_t items;
                for (const auto& [index, item] : catalog.policies)
                {
                    items.emplace_back(Json{{"index", index},
                                            {"replay", item.replay},
                                            {"passthrough", item.passthrough}});
                }
                Json::array_t gate_choices;
                for (const auto& [receipt, portal] : gates.spent)
                {
                    gate_choices.emplace_back(Json{{"receipt", receipt}, {"portal", portal}});
                }
                return Json{{"schema", "kh3ap.native_reconciliation.v4"},
                            {"seed_name", session.seed},
                            {"slot", session.ap_slot},
                            {"receipt_accounting", batch.accounting.checkpoint()},
                            {"hint_report_numbers", hints.numbers()},
                            {"gate_openers", std::move(gate_choices)},
                            {"slots", saves.records()},
                            {"catalog", std::move(items)},
                            {"repair_keys", catalog.repairs},
                            {"observed_checks", progress.checks.observed},
                            {"completed_checks", progress.checks.completed},
                            {"goal_complete", progress.checks.goal},
                            {"forced_indices", catalog.forced},
                            {"deathlink", deathlink.checkpoint()},
                            {"complete", true}};
            }
            auto reconcile_local_receipts() -> void
            {
                catalog.reconcile_local(active, saves.loaded, progress.checks.completed,
                                        progress.location_ids);
                replay_window.refresh(active, catalog.policies, saves.loaded);
            }
            auto resolve_checks(bool announce) -> void
            {
                const auto added = progress.resolve(catalog.ready, catalog.received_item_ids);
                for (const auto& key : added)
                {
                    const bool fresh = progress.loot.complete(key, session.epoch);
                    if (announce && fresh)
                    {
                        const auto& location = progress.locations.at(key);
                        const auto message = runtime_loot::foreign_message(location);
                        if (!message.empty())
                        {
                            notifications.notify(key, location, "applied", message, true);
                        }
                    }
                }
                reconcile_local_receipts();
            }
            auto repeat(const std::string& key) -> void
            {
                const auto& location = progress.locations.at(key);
                const auto result = catalog.repeat(key, active);
                if (result == ReceiptCatalog::Repeat::Pending)
                {
                    return;
                }
                if (result == ReceiptCatalog::Repeat::Reopened)
                {
                    delivery.reopen(key);
                    replay_window.refresh(active, catalog.policies, saves.loaded);
                    commit();
                    notifications.notify(key, location, "regrant_queued",
                                         "Regrant queued after rollback: " + location.name, false);
                }
                else if (result == ReceiptCatalog::Repeat::Unknown && !location.foreign)
                {
                    // The AP receipt may arrive after the event. Preserve the
                    // observation until its declarative reward template arrives.
                    reobserved[key] = session.epoch;
                    if (reobserved.size() > max_regrant_observations)
                    {
                        throw std::runtime_error("regrant_observation_capacity");
                    }
                }
                else if (!location.always_on)
                {
                    notifications.already_checked(key, location);
                }
            }
            auto loot(const Job& job) -> void
            {
                if (!saves.loaded || recovery.dead() || job.epoch != session.epoch)
                {
                    return;
                }
                const auto event = decode(job.data);
                const auto key = text(field(event, "bridge_key"));
                const auto decision = progress.observe_loot(event, key, job.epoch);
                if (decision == runtime_loot::Decision::fresh)
                {
                    resolve_checks(true);
                }
                else if (decision == runtime_loot::Decision::repeated &&
                         progress.checks.completed.contains(key))
                {
                    repeat(key);
                }
            }
            auto commit() -> void
            {
                batch.remember(catalog, active);
                write_journal(session.root, journal());
                batch.committed_journal();
            }
            auto delivery_ready() const -> bool
            {
                return initialized && saves.loaded && !recovery.dead() && session.error.empty() &&
                       session.epoch == signals.current_epoch.load();
            }

            auto status_reason() const -> std::string
            {
                if (!session.error.empty())
                {
                    return session.error;
                }
                if (!initialized)
                {
                    return "awaiting_receipt_catalog";
                }
                if (!saves.loaded)
                {
                    return "awaiting_load";
                }
                return recovery.dead() ? "game_over" : "ready";
            }

            auto build_view() const -> std::shared_ptr<View>
            {
                auto next = std::make_shared<View>();
                next->ready = delivery_ready();
                next->game_over_rewards = initialized && saves.loaded && recovery.dead() &&
                                          inventory.tracking() && session.error.empty() &&
                                          session.epoch == signals.current_epoch.load();
                next->retry_inventory_restored = inventory.restored();
                next->epoch = signals.current_epoch.load();
                next->error = session.error;
                next->active = active;
                next->seed = utf8_to_wstring(session.seed);
                next->slot = session.ap_slot;
                next->gates = gates;
                next->gate_receipts = catalog.gate_receipts(active);
                next->kh02_progress_ready = initialized && saves.loaded && session.error.empty() &&
                                            saves.kh02_error.empty() &&
                                            session.epoch == signals.current_epoch.load();
                next->kh02_progress_revision = saves.kh02.revision;
                next->loaded_save_slot = saves.loaded_slot;
                next->sora_earned_experience = saves.experience.total();
                next->saved_character_loadouts = saves.loadouts();
                next->kh02_progress = saves.kh02.active;
                next->kh02_progress_error = saves.kh02_error;
                next->kh02_ap_chests = progress.kh02_ap_chests;
                next->chests = publisher.chest_snapshot;
                next->completed_checks = progress.checks.completed;
                next->goal_complete = progress.checks.goal;
                next->adversary_checks = progress.adversary_checks;
                if (next->ready)
                {
                    next->message = notifications.next();
                }
                next->deathlink_request = deathlink.request_id();
                next->expanded = catalog.expanded;
                return next;
            }

            auto publish() -> void
            {
                publisher.publish_chests(catalog.server_checked);
                if (session.error.empty() && saves.loaded)
                {
                    hints.reveal(active,
                                 [this]
                                 {
                                     commit();
                                 });
                }
                replay_window.update();
                auto next = build_view();
                const auto plan = delivery.prepare(
                    *next, {catalog.items, catalog.forced, catalog.repairs, inventory.preserved(),
                            inventory.magic(), catalog.ready, saves.loaded});
                signals.publish_view(next);
                publisher.publish_delivery_state(*next, plan,
                                                 {catalog, batch.accounting, batch.revision,
                                                  replay_window, hints, context, initialized,
                                                  status_reason()});
                publisher.publish_save_state(saves.slots, replay_window);
                if (initialized)
                {
                    pipe::notify_grants();
                }
                delivery.submit_traps(plan.traps);
            }
            auto update_catalog(const Json& input) -> void
            {
                if (!session.bound(input) ||
                    text(field(input, "schema")) != "kh3ap.receipt_catalog.v4")
                {
                    return;
                }
                // Build a candidate off to the side. Only a committed catalog can publish unlocks.
                auto candidate = catalog;
                auto candidate_active = active;
                candidate.merge(input, seed_catalog, session.seed, session.ap_slot,
                                candidate_active, saves.loaded);
                std::swap(catalog, candidate);
                std::swap(active, candidate_active);
                try
                {
                    resolve_checks(true);
                    commit();
                }
                catch (...)
                {
                    std::swap(catalog, candidate);
                    std::swap(active, candidate_active);
                    throw;
                }
                // Template updates must refresh the typed queue even if membership stayed the
                // same.
                delivery.invalidate();
                catalog.publish_unlocks();
                hints.index_catalog(catalog.items);
                auto waiting = std::move(reobserved);
                reobserved.clear();
                for (const auto& [key, observation] : waiting)
                {
                    if (observation == session.epoch)
                    {
                        repeat(key);
                    }
                }
                initialized = true;
                replay_window.refresh(active, catalog.policies, saves.loaded);
                auto saved_jobs = std::move(before_catalog);
                before_catalog.clear();
                for (const auto& job : saved_jobs)
                {
                    apply(job);
                }
            }

            auto configure_seed() -> void
            {
                const auto document = json::read_seed_document(session.root / "slot_data.json");
                const auto& value = document->value;
                const auto& identity = field(value, "kh3_seed");
                session.seed = text(field(identity, "seed_name"));
                session.ap_slot = number(field(identity, "slot"));
                if (session.seed.empty() || session.ap_slot <= 0)
                {
                    throw std::runtime_error("seed_metadata_invalid");
                }
                publisher.configure(value);
                hints.load(session.root, session.seed, session.ap_slot);
                seed_catalog.configure(value);
                progress.configure(value);
            }

            auto recover_progress() -> void
            {
                for (const auto& [channel, file, type] : CheckProgress::checkpoints)
                {
                    std::ifstream checkpoint_file(session.root / file, std::ios::binary);
                    if (checkpoint_file)
                    {
                        const auto data =
                            read_stream_bounded(checkpoint_file, json::limits::checkpoint_bytes);
                        if (!data)
                        {
                            throw std::runtime_error("checkpoint_read_failed");
                        }
                        if (progress.checkpoint(decode(*data), type) ==
                            CheckProgress::Result::Observed)
                        {
                            resolve_checks(false);
                        }
                    }
                }
            }

            auto restore_gates(const Json& j) -> void
            {

                if (j.contains("gate_openers"))
                {
                    for (const auto& choice : array(j["gate_openers"]))
                    {
                        const auto receipt = number(field(choice, "receipt"));
                        const auto portal = number(field(choice, "portal"));
                        if (receipt < 0 || portal < gate_opener::first_portal_id ||
                            portal > gate_opener::last_portal_id ||
                            !portals::by_id(static_cast<int>(portal)) ||
                            gates.spent.contains(receipt) || gates.opened(static_cast<int>(portal)))
                        {
                            throw std::runtime_error("invalid_gate_opener_choice");
                        }
                        gates.spent.emplace(receipt, static_cast<int>(portal));
                    }
                }
            }

        public:
            auto recover() -> void
            {
                configure_seed();
                recover_progress();
                if (const auto saved = read_journal(session.root, session.seed, session.ap_slot))
                {
                    batch.restore(*saved);
                    restore_gates(*saved);
                    saves.restore(*saved);
                    catalog.restore(*saved);
                    progress.restore(*saved);
                    hints.restore(*saved);
                    deathlink.restore(*saved);
                    initialized = true;
                }
                publish();
            }
            auto fail(std::string reason) -> void
            {
                session.error = std::move(reason);
                batch.discard();
                publish();
            }
            auto flush_receipt_acks() -> void
            {
                if (batch.empty())
                {
                    return;
                }
                // Coalesce completed frame slices already queued on the worker.
                // Save/load and other events remain strict ordering boundaries.
                commit();
                batch.mark_committed();
                publish();
                batch.acknowledge(notifications);
            }
            // Done includes ignored/stale events and events that publish their
            // own boundary. Finalize uses apply's shared check commit/publish tail.
            enum class EventDisposition
            {
                Done,
                Finalize
            };

            auto handle_item_applied(const Job& job) -> EventDisposition
            {
                batch.start();
                const auto event = decode(job.data);
                if (!session.bound(event) || text(field(event, "owner")) != "dll" ||
                    number(field(event, "delivery_epoch")) != session.epoch || !catalog.ready ||
                    !catalog.expanded || !saves.loaded ||
                    (recovery.dead() && !inventory.tracking()))
                {
                    return EventDisposition::Done;
                }
                if (text(field(event, "status")) == "applied" ||
                    text(field(event, "status")) == "partial")
                {
                    for (const auto& value : array(field(event, "applied_indices")))
                    {
                        const auto index = receipt_accounting::integer(value);
                        if (index < 0)
                        {
                            continue; // Native commands have no AP receipt.
                        }
                        if (!catalog.items.contains(index))
                        {
                            throw std::runtime_error("native_ack_unknown_receipt");
                        }
                        const auto& item = catalog.items.at(index);
                        const auto& grants = catalog.expanded->at(index);
                        if (recovery.dead() &&
                            !std::ranges::all_of(grants, item_delivery::supports_game_over_reward))
                        {
                            continue;
                        }
                        active.add(index);
                        replay_window.applied(index);
                        inventory.applied(index, grants);
                        if (item.bridge_required || catalog.forced.contains(index))
                        {
                            catalog.repairs.erase(item.bridge_key);
                        }
                    }
                }
                deathlink.confirm(event);
                batch.complete(event, catalog, active);
                return EventDisposition::Done;
            }

            auto handle_kh02_progress(const Job& job) -> EventDisposition
            {
                if (!job.kh02_update ||
                    !kh02_progress::accepts(job.kh02_update->binding, session.seed, session.ap_slot,
                                            saves.kh02.revision, session.epoch, saves.loaded,
                                            recovery.dead()))
                {
                    return EventDisposition::Done;
                }
                try
                {
                    if (!saves.kh02.update(job.kh02_update->snapshot,
                                           job.kh02_update->binding.revision))
                    {
                        return EventDisposition::Done;
                    }
                }
                catch (const std::exception& failure)
                {
                    saves.kh02_error = failure.what();
                    publish();
                    return EventDisposition::Done;
                }
                progress.observe_kh02(saves.kh02.active);
                resolve_checks(true);
                // Working progress is captured only by an actual save boundary.
                // Publish the new in-process bank for subsequent map entry.
                return EventDisposition::Finalize;
            }

            auto handle_kh02_reset(const Job& job) -> EventDisposition
            {
                if (!job.kh02_reset ||
                    !kh02_progress::accepts(*job.kh02_reset, session.seed, session.ap_slot,
                                            saves.kh02.revision, session.epoch, saves.loaded,
                                            recovery.dead()))
                {
                    return EventDisposition::Done;
                }
                // Local chapter replay has its own revision. AP receipts and
                // acknowledged checks remain monotonic across that replay.
                saves.kh02.new_game();
                saves.kh02_error.clear();
                return EventDisposition::Finalize;
            }

            auto handle_inventory_capture(const Job& job) -> EventDisposition
            {
                inventory.capture(active, job.success);
                saves.experience.capture_retry();
                publisher.baseline =
                    publisher.checkpoint(inventory.backup(), saves.loaded_slot,
                                         "native_inventory_snapshot", utc(job.time));
                return EventDisposition::Finalize;
            }

            auto handle_inventory_restore(const Job& job) -> EventDisposition
            {
                if (!job.success)
                {
                    throw std::runtime_error("native_inventory_restore_inside_item_grant");
                }
                if (!saves.loaded)
                {
                    return EventDisposition::Done;
                }
                inventory.restore();
                publisher.runtime_status.clear();
                session.epoch = ++signals.current_epoch;
                recovery.inventory_restored();
                saves.experience.restore_retry();
                rollback(inventory.backup(), "native_inventory_restore", utc(job.time));
                return EventDisposition::Finalize;
            }

            auto save_source() -> SaveSource
            {
                return {active, saves.kh02.active, saves.experience,
                        saves.loaded && !recovery.dead()};
            }

            auto handle_autosave_begin(const Job& job) -> EventDisposition
            {
                transactions.begin_autosave(job.time, save_source());
                return EventDisposition::Done;
            }

            auto handle_save_load(const Job& job) -> EventDisposition
            {
                transactions.reset();
                publisher.runtime_status.clear();
                session.epoch = job.epoch;
                auto disk = saves.load(job.slot);
                inventory.reset();
                recovery.reset(std::move(disk));
                const auto& disk_checkpoint = recovery.disk_checkpoint();
                context = nullptr;
                rollback(disk_checkpoint, "load_continue_retry", utc(job.time));
                publisher.current = publisher.checkpoint(disk_checkpoint, job.slot,
                                                         "receipt_snapshot_load", utc(job.time));
                publisher.last_load = publisher.current;
                publisher.last_load["access_kind"] = "load";
                return EventDisposition::Finalize;
            }

            auto handle_save_open(const Job& job) -> EventDisposition
            {
                transactions.open(job.event, job.slot, job.time, job.success, save_source());
                return EventDisposition::Done;
            }

            auto handle_save_closed(const Job& job) -> EventDisposition
            {
                const auto completed = transactions.close(job.event, job.success);
                if (!completed)
                {
                    return EventDisposition::Done;
                }
                const auto& saved = *completed;
                saves.save(saved,
                           [this]
                           {
                               commit();
                           });
                if (saved.slot == 0)
                {
                    recovery.autosaved(saved.snapshot);
                    publisher.current = publisher.checkpoint(
                        saved.snapshot, 0, "save_file_open_polyhook_autosave", saved.at);
                }
                else
                {
                    pipe::write(session.root / channels::runtime_display_save_slot,
                                encode(publisher.checkpoint(saved.snapshot, saved.slot,
                                                            "native_manual_save", saved.at)));
                }
                return EventDisposition::Finalize;
            }

            auto handle_new_game(const Job& job) -> EventDisposition
            {
                transactions.reset();
                publisher.runtime_status.clear();
                session.epoch = job.epoch;
                saves.new_game();
                context = decode(job.data);
                inventory.reset();
                recovery.reset({});
                rollback({}, "new_game_staging", utc());
                publisher.current =
                    publisher.checkpoint({}, 0, "new_game_staging", replay_window.observed_at());
                publisher.last_load = nullptr;
                return EventDisposition::Finalize;
            }

            auto handle_current_state_write(const Job& job) -> EventDisposition
            {
                const auto event = decode(job.data);
                const auto state =
                    text(field(event, "state_class")) + text(field(event, "new_state_class"));
                if (state.find("GameOver") == std::string::npos ||
                    !flag(field(event, "state_comp_matches_cached_pawn")))
                {
                    return EventDisposition::Done;
                }
                if (recovery.dead())
                {
                    return EventDisposition::Done;
                }
                publisher.runtime_status.clear();
                session.epoch = ++signals.current_epoch;
                recovery.died(map_path(context));
                notifications.clear();
                reobserved.clear();
                return EventDisposition::Finalize;
            }

            auto handle_runtime_context(const Job& job, size_t previous_observed,
                                        bool previous_goal) -> EventDisposition
            {
                const auto incoming = decode(job.data);
                const bool map_ready = job.kind == channels::runtime_map_ready;
                if (map_ready && text(field(incoming, "schema")) != "kh3ap.runtime_map_ready.v1")
                {
                    return EventDisposition::Done;
                }
                const auto object = text(field(incoming, "object"));
                const auto map = map_path(incoming);
                const auto source = text(field(incoming, "source"));
                const auto opened_at =
                    text(field(incoming, map_ready ? "observed_at_utc" : "opened_at"));
                if (job.epoch != session.epoch || source == "recovered_from_ue4ss_log" ||
                    source == "migrated_previous_bridge_context" ||
                    object.find("real=false") != std::string::npos)
                {
                    return EventDisposition::Done;
                }
                if (saves.loaded && !recovery.dead())
                {
                    const auto encounter = checks::Policy::encounter(
                        text(field(incoming, "hook")),
                        text(field(incoming, "world")) + "\n" + text(field(incoming, "outer")));
                    if (!encounter.empty())
                    {
                        progress.checks.observe("VBonus", encounter);
                        resolve_checks(true);
                    }
                    progress.checks.goal |= checks::Policy::ending(map);
                }
                if (text(field(incoming, "hook")) != "RuntimePlayablePawnContext" ||
                    object.empty() || map.empty())
                {
                    if (progress.checks.goal != previous_goal ||
                        progress.checks.observed.size() != previous_observed)
                    {
                        commit();
                    }
                    publish();
                    return EventDisposition::Done;
                }
                context = incoming;
                const bool room_entry = map_ready || text(field(incoming, "pawn_source")) ==
                                                         "VanillaLevelWritePolyhook:level_owner";
                const auto action =
                    recovery.observe(map, object, room_entry, saves.loaded, active, inventory);
                switch (action)
                {
                case Rollback::Action::PublishOnly:
                    publish();
                    return EventDisposition::Done;
                case Rollback::Action::RestoreRoom:
                case Rollback::Action::RestoreDisk:
                    rollback(deathlink.retry(recovery.retry_checkpoint()), "death_continue_retry",
                             opened_at);
                    if (action == Rollback::Action::RestoreRoom)
                    {
                        saves.experience.restore_retry();
                    }
                    else
                    {
                        saves.experience.restore_disk();
                    }
                    break;
                case Rollback::Action::CaptureRoom:
                    saves.experience.capture_retry();
                    publisher.baseline = publisher.checkpoint(active, saves.loaded_slot,
                                                              "sora_zone_entry", opened_at);
                    publisher.baseline["runtime_level_path"] = map;
                    publisher.baseline["cutoff_index"] = active.through;
                    break;
                case Rollback::Action::Continue:
                    break;
                }
                return EventDisposition::Finalize;
            }

            auto handle_gate_opener(const Job& job) -> void
            {
                const auto expected = decode(job.data);
                if (!saves.loaded || recovery.dead() || job.epoch != session.epoch ||
                    text(field(expected, "seed")) != session.seed ||
                    number(field(expected, "slot")) != session.ap_slot)
                {
                    return;
                }
                auto previous = gates;
                if (!gates.consume(static_cast<int>(job.slot), catalog.gate_receipts(active)))
                {
                    return;
                }
                try
                {
                    commit();
                }
                catch (...)
                {
                    gates = std::move(previous);
                    throw;
                }
                publish();
                return;
            }
            auto handle_runtime_status(const Job& job) -> EventDisposition
            {
                if (job.epoch != session.epoch)
                {
                    return EventDisposition::Done;
                }
                const auto input = decode(job.data);
                const auto source = text(field(input, "source"));
                if (source == "recovered_from_ue4ss_log" ||
                    source == "migrated_previous_bridge_context" ||
                    (input.contains("process_id") &&
                     number(input["process_id"]) != GetCurrentProcessId()) ||
                    text(field(input, "object")).find("real=false") != std::string::npos)
                {
                    return EventDisposition::Done;
                }
                publisher.runtime_status.observe(job.kind, input);
                if (job.kind != channels::runtime_context &&
                    job.kind != channels::runtime_map_ready)
                {
                    publisher.publish_runtime_status(delivery_ready());
                    return EventDisposition::Done;
                }

                return EventDisposition::Finalize;
            }
            auto handle_trap_queue_ack(const Job& job) -> void
            {
                const auto ack = decode(job.data);
                if (!session.bound(ack) ||
                    !text(field(ack, "request_id")).starts_with("native-delivery-traps-"))
                {
                    return;
                }
                if (text(field(ack, "status")) != "accepted")
                {
                    throw std::runtime_error("native_trap_admission_failed");
                }
                for (const auto& i : array(field(ack, "indices")))
                {
                    const auto index = number(i);
                    if (!delivery.submitted(index))
                    {
                        throw std::runtime_error("trap_ack_receipt_mismatch");
                    }
                    catalog.policies.at(index).passthrough = true;
                    active.add(index);
                    replay_window.applied(index);
                }
                commit();
                publish();
                return;
            }
            auto handle_persistent_reward_notice(const Job& job) -> EventDisposition
            {
                if (job.epoch != session.epoch)
                {
                    return EventDisposition::Done;
                }
                notifications.enqueue(job.data);

                return EventDisposition::Finalize;
            }
            auto handle_message_completed(const Job& job) -> EventDisposition
            {
                if (job.epoch != session.epoch || !notifications.complete(job.data))
                {
                    return EventDisposition::Done;
                }

                return EventDisposition::Finalize;
            }
            auto handle_deathlink_begin(const Job& job) -> EventDisposition
            {
                if (!saves.loaded || recovery.dead())
                {
                    return EventDisposition::Done;
                }
                const auto& r = inventory.has_backup() ? inventory.backup()
                                                       : recovery.checkpoint(map_path(context));
                return deathlink.begin(job.data, r,
                                       [this]
                                       {
                                           commit();
                                       })
                           ? EventDisposition::Finalize
                           : EventDisposition::Done;
            }
            auto handle_deathlink_end(const Job& job) -> EventDisposition
            {
                return deathlink.end(job.data,
                                     [this]
                                     {
                                         commit();
                                     })
                           ? EventDisposition::Finalize
                           : EventDisposition::Done;
            }
            auto dispatch_event(const Job& job, size_t previous_observed, bool previous_goal)
                -> EventDisposition
            {
                struct Handler
                {
                    std::string_view channel;
                    EventDisposition (State::*apply)(const Job&);
                };
                static constexpr auto handlers = std::to_array<Handler>({
                    {"persistent_reward_notice", &State::handle_persistent_reward_notice},
                    {"message_completed", &State::handle_message_completed},
                    {"deathlink_begin", &State::handle_deathlink_begin},
                    {"deathlink_end", &State::handle_deathlink_end},
                    {channels::runtime_item_apply_event, &State::handle_item_applied},
                    {"kh02_progress", &State::handle_kh02_progress},
                    {"kh02_reset", &State::handle_kh02_reset},
                    {"inventory_capture", &State::handle_inventory_capture},
                    {"inventory_restore", &State::handle_inventory_restore},
                    {"auto_begin", &State::handle_autosave_begin},
                    {"save_open", &State::handle_save_open},
                    {"load", &State::handle_save_load},
                    {"save_closed", &State::handle_save_closed},
                    {channels::runtime_new_game_staging, &State::handle_new_game},
                    {channels::current_state_write_polyhook_events,
                     &State::handle_current_state_write},
                });
                for (const auto& handler : handlers)
                {
                    if (job.kind == handler.channel)
                    {
                        return (this->*handler.apply)(job);
                    }
                }
                if (job.kind == channels::runtime_loot_event)
                {
                    loot(job);
                }
                else if (job.kind == "inventory_observer")
                {
                    inventory.observe(job.success);
                }
                else if (job.kind == "character_loadouts")
                {
                    const bool saving_current_session =
                        job.epoch == session.epoch && saves.loaded && !recovery.dead();
                    transactions.prepare(job.loadouts, saving_current_session, saves.experience);
                    return EventDisposition::Done;
                }
                else if (job.kind == "sora_earned_experience")
                {
                    if (job.epoch == session.epoch && saves.loaded && !recovery.dead())
                    {
                        // Deltas queued during load must extend the restored total,
                        // even if the game thread has not seen that checkpoint yet.
                        saves.experience.award(job.native_experience, job.earned_experience);
                        signals.bank_total.store(saves.experience.total());
                        if (job.experience_withheld)
                        {
                            ++signals.bank_revision;
                        }
                    }
                    return EventDisposition::Done;
                }
                else if (job.kind == channels::runtime_context ||
                         job.kind == channels::runtime_map_ready)
                {
                    return handle_runtime_context(job, previous_observed, previous_goal);
                }
                else
                {
                    const auto result = progress.observe(job.kind, job.data,
                                                         saves.loaded && !recovery.dead() &&
                                                             job.epoch == session.epoch);
                    if (result == CheckProgress::Result::Ignored)
                    {
                        return EventDisposition::Done;
                    }
                    if (result == CheckProgress::Result::Observed)
                    {
                        resolve_checks(true);
                    }
                }
                return EventDisposition::Finalize;
            }

            auto apply(const Job& job) -> void
            {
                if (job.loadout_query && (initialized || !session.error.empty()))
                {
                    const auto published_view = signals.snapshot.load();
                    job.loadout_query->set_value(
                        published_view->ready && published_view->epoch == job.epoch ? published_view
                                                                                    : nullptr);
                    return;
                }
                if (!session.error.empty())
                {
                    return;
                }
                if (job.kind == "gate_opener")
                {
                    handle_gate_opener(job);
                    return;
                }
                if (runtime_status::Snapshot::channel(job.kind))
                {
                    if (handle_runtime_status(job) == EventDisposition::Done)
                    {
                        return;
                    }
                }
                if (job.kind == channels::runtime_receipt_catalog)
                {
                    update_catalog(decode(job.data));
                    publish();
                    return;
                }
                if (job.kind == channels::runtime_mom_clear_state)
                {
                    if (publisher.accept_clears(decode(job.data)))
                    {
                        publish();
                    }
                    return;
                }
                if (job.kind == channels::runtime_trap_queue_ack)
                {
                    handle_trap_queue_ack(job);
                    return;
                }
                if (!initialized)
                {
                    if (before_catalog.size() >= catalog_event_capacity)
                    {
                        throw std::runtime_error("catalog_event_overflow");
                    }
                    before_catalog.push_back(job);
                    publish();
                    return;
                }
                const auto previous_observed = progress.checks.observed.size();
                const auto previous_completed = progress.checks.completed.size();
                const auto previous_goal = progress.checks.goal;
                // Forced indices only grow while processing a progress event.
                const auto previous_forced = catalog.forced.size();
                if (dispatch_event(job, previous_observed, previous_goal) == EventDisposition::Done)
                {
                    return;
                }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
                if (job.kind == "inventory_capture" || job.kind == "inventory_restore")
                {
                    // Agent evidence only, emitted by this worker after the
                    // ordered receipt boundary. Never access vanilla saves.
                    std::ofstream trace(session.root / "runtime_inventory_snapshot_events.jsonl",
                                        std::ios::app);
                    Json::array_t bonus_counts;
                    for (auto n : job.bonuses)
                    {
                        bonus_counts.emplace_back(n);
                    }
                    trace << encode(Json{{"kind", job.kind},
                                         {"at", utc(job.time)},
                                         {"process_id", GetCurrentProcessId()},
                                         {"seed_name", session.seed},
                                         {"backup_receipts", receipt_json(inventory.backup())},
                                         {"active_receipts", receipt_json(active)},
                                         {"dead", recovery.dead()},
                                         {"delivery_epoch", session.epoch},
                                         {"source_bonus_counts", std::move(bonus_counts)}})
                          << '\n';
                }
#endif
                if (progress.checks.observed.size() != previous_observed ||
                    progress.checks.completed.size() != previous_completed ||
                    progress.checks.goal != previous_goal ||
                    catalog.forced.size() != previous_forced)
                {
                    commit();
                }
                publish();
            }
        };

        void reset_unlocks()
        {
            character_unlocks::received_mask.store(0, std::memory_order_release);
            aqua_style_unlock::publish(false);
            kairi_style_unlock::publish(false);
        }
    } // namespace
    void WorkerSignals::publish_view(std::shared_ptr<const View> next)
    {
        const auto previous = snapshot.load();
        const bool bank_changed = previous->ready != next->ready || previous->epoch != next->epoch;
        if (bank_changed)
        {
            // A reader of a newly ready slot must never see the old slot's total.
            bank_total.store(next->ready ? next->sora_earned_experience : 0);
        }
        snapshot.store(next);
        ++snapshot_revision;
        if (bank_changed)
        {
            ++bank_revision;
        }
        if (previous->ready != next->ready ||
            previous->adversary_checks != next->adversary_checks ||
            previous->epoch != next->epoch || previous->seed != next->seed ||
            previous->slot != next->slot)
        {
            ++adversary_revision;
        }
    }
    auto Worker::enqueue(Job job) -> void
    {
        std::lock_guard lock{mutex};
        if (!running || stopping)
        {
            return;
        }
        if (jobs.size() >= reconciliation_job_capacity)
        {
            overflow = true;
            changed.notify_one();
            return;
        }
        jobs.push_back(std::move(job));
        changed.notify_one();
    }
    auto Worker::start(const std::filesystem::path& path) -> void
    {
        std::lock_guard lock{mutex};
        if (thread.joinable())
        {
            return;
        }
        root = path;
        stopping = false;
        running = true;
        jobs.clear();
        signals.current_epoch.store(1);
        overflow = false;
        reset_unlocks();
        signals.publish_view(std::make_shared<const View>());
        thread = std::thread(&Worker::run, this);
    }
    auto Worker::stop() -> void
    {
        {
            std::lock_guard lock{mutex};
            if (!thread.joinable())
            {
                return;
            }
            stopping = true;
            changed.notify_one();
        }
        thread.join();
        std::lock_guard lock{mutex};
        running = false;
        reset_unlocks();
    }
    auto Worker::run() -> void
    {
        State state{signals, root};
        try
        {
            state.recover();
        }
        catch (const std::exception& e)
        {
            state.fail(e.what());
        }
        for (;;)
        {
            std::vector<Job> batch;
            {
                std::unique_lock lock{mutex};
                changed.wait(lock,
                             [this]
                             {
                                 return stopping || !jobs.empty() || overflow;
                             });
                if (jobs.empty() && stopping)
                {
                    break;
                }
                if (std::exchange(overflow, false))
                {
                    lock.unlock();
                    state.fail("native_event_queue_overflow");
                    continue;
                }
                batch.push_back(std::move(jobs.front()));
                jobs.pop_front();
                if (batch.front().kind == channels::runtime_item_apply_event)
                {
                    while (!jobs.empty() &&
                           jobs.front().kind == channels::runtime_item_apply_event &&
                           batch.size() < item_apply_batch_capacity)
                    {
                        batch.push_back(std::move(jobs.front()));
                        jobs.pop_front();
                    }
                }
            }
            try
            {
                for (const auto& job : batch)
                {
                    state.apply(job);
                }
                state.flush_receipt_acks();
            }
            catch (const std::exception& e)
            {
                state.fail(e.what());
            }
        }
    }

} // namespace kh3ap::reconciliation
