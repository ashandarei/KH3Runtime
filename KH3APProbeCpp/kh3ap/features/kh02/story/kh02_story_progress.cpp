#include "kh02_story_progress.h"
#include "kh02_gameplay_binding.h"
#include "kh02_islands_resume_policy.h"
#include "kh3ap/features/kh02/world/kh02_area_resume.h"
#include "kh3ap/features/kh02/challenges/kh02_challenge_policy.h"
#include "kh3ap/features/kh02/combat/kh02_enemy_stats.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
#include "kh3ap/core/events/character_level_events.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/bridge/rewards/reconciliation/reconciliation.h"
#include <algorithm>
#include <stdexcept>

namespace kh3ap
{
    using RC::Unreal::UObject;

    Kh02StoryProgress::Kh02StoryProgress()
    {
        wardrobe.on_change(
            [this]
            {
                const auto equipped = wardrobe.progress_selection().equipped;
                tracker.wardrobe(
                    std::all_of(equipped.begin(), equipped.end(), [](const auto& item) { return item != 0; }));
                if (std::any_of(equipped.begin(), equipped.end(), [](const auto& item) { return item != 0; }))
                {
                    states[kh02_challenge_id::equip_accessorie_once] =
                        kh02_challenge_state::complete; // Equip a Wardrobe Piece.
                    counts[kh02_challenge_id::equip_accessorie_once] = 1;
                }
                session.publish();
            });
    }

    void Kh02StoryProgress::bind(UObject* world, int checkpoint, bool& backtrack)
    {
        const auto decision = session.bind(world, checkpoint, backtrack);
        backtrack = decision.backtrack;
        resume_entry = decision.resume;
    }

    auto Kh02StoryProgress::tower_retry_ready() const -> bool
    {
        return flags.value(L"gameflow_DW") == kh02_checkpoint::castle_tower_start &&
               flags.value(L"gameflow_DW_GEAR_GETCOUNT") == kh02_gear_counter::all_collected;
    }

    void Kh02StoryProgress::prepare_room(int area, bool rail_replay)
    {
        if (rail_replay)
        {
            flags.start_forest_rail_replay();
            return;
        }
        const int checkpoint = flags.value(L"gameflow_DW");
        const int resume =
            area == 10 ? kh02_islands_entry_checkpoint(checkpoint) : kh02_area_entry_checkpoint(area, checkpoint);
        if (resume != checkpoint)
        {
            auto restored = flags.values();
            restored["gameflow_DW"] = resume;
            flags.restore_mirror(restored);
        }
    }

    auto Kh02StoryProgress::bound_to_current_save() const -> bool
    {
        const auto saved = reconciliation::view();
        return saved && saved->kh02_progress_ready &&
               session.matches(saved->seed, saved->slot, saved->kh02_progress_revision);
    }

    auto Kh02StoryProgress::pending() const -> bool
    {
        return aqua_assets_pending || tracker.pending() || chests.pending() ||
               last_progress_epoch != reconciliation::epoch() ||
               last_shared_experience_revision != shared_experience_revision.load(std::memory_order_acquire);
    }

    void Kh02StoryProgress::tick(UObject* pawn, const Kh02GameplayBinding& gameplay, bool active,
                                 Kh02EntryAssets& assets)
    {
        const auto now = std::chrono::steady_clock::now();
        const auto epoch = reconciliation::epoch();
        if (epoch != last_progress_epoch)
        {
            aqua_asset_deadline = {};
        }
        last_progress_epoch = epoch;
        last_shared_experience_revision = shared_experience_revision.load(std::memory_order_acquire);
        // Castle Town uses an experimental DW host that the ordinary AP grant
        // gate excludes. Its entry routine already captured the possessed Sora
        // through GetPlayerPawn; keep using that weak, world-bound actor here.
        if (!is_uobject_valid_fast(pawn) || actor_owning_world(pawn) != gameplay.world.Get())
        {
            pawn = gameplay.pawn.Get();
        }
        const bool ready = active && bound_to_current_save();
        if (ready && aqua_asset_deadline == std::chrono::steady_clock::time_point{})
        {
            aqua_asset_deadline = now + std::chrono::seconds(15);
        }
        const bool aqua_ready = ready && aqua.prepare(pawn, assets);
        aqua_assets_pending = ready && !aqua_ready && now < aqua_asset_deadline;
        if (aqua_ready)
        {
            aqua.bind(pawn, session.revision(), flags);
            aqua.refresh_sora(pawn);
        }
        else if (!ready)
        {
            aqua.bind(nullptr, UINT64_MAX, flags);
        }
        tracker.bind(ready ? pawn : nullptr, ready ? gameplay.world.Get() : nullptr, session.revision());
        if (ready && tracker.pending() && tracker.tick())
        {
            session.publish();
        }
        if (ready && chests.pending())
        {
            chests.reconcile(gameplay.world.Get(), flags);
        }
    }

    void Kh02StoryProgress::clear_challenges()
    {
        tracker.bind(nullptr, nullptr, UINT64_MAX);
        states.clear();
        counts.clear();
        events.clear();
        chests.clear_world();
    }

    void Kh02StoryProgress::invalidate()
    {
        flags.reset();
        session.invalidate();
        resume_entry = false;
    }

    void Kh02StoryProgress::challenge_event(const Kh02GameplayBinding& gameplay, int id, bool enabled,
                                            std::wstring_view caller)
    {
        events[id] = enabled;
        tracker.bind(gameplay.pawn.Get(), gameplay.world.Get(), session.revision());
        tracker.event(id, enabled, caller);
    }

    void Kh02StoryProgress::award_experience(UObject* pawn, void* save_owner, int amount, Kh02EnemyStats& enemy_stats)
    {
        if (!bound_to_current_save())
        {
            throw std::runtime_error("kh02_aqua_experience_save_binding");
        }
        aqua.bind(pawn, session.revision(), flags);
        const auto levels = enemy_stats.experience_levels(pawn, aqua.sora_level(save_owner));
        aqua.award(pawn, save_owner, amount, levels.first, levels.second, flags);
    }

    void Kh02StoryProgress::record_mickey_link(UObject* pawn, const Kh02GameplayBinding& gameplay)
    {
        if (is_uobject_valid_fast(pawn) && kh02_story_player(pawn) == pawn &&
            actor_owning_world(pawn) == gameplay.world.Get() && bound_to_current_save() &&
            kh02_tracking::add(states, counts, kh02_challenge_id::coop_action))
        {
            session.publish();
        }
    }
} // namespace kh3ap
