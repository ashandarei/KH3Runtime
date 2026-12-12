#pragma once
#include "kh02_story_flags.h"
#include "kh3ap/features/kh02/challenges/kh02_challenge_tracker.h"
#include "kh3ap/features/kh02/progress/kh02_aqua_progression.h"
#include "kh3ap/features/kh02/progress/kh02_progress_session.h"
#include "kh3ap/features/kh02/treasure/kh02_chest_observer.h"
#include "kh3ap/features/kh02/wardrobe/kh02_dressing_room.h"
#include <chrono>
#include <map>

namespace kh3ap
{
    struct Kh02GameplayBinding;
    class Kh02EnemyStats;

    // Own the objects borrowed by the progress session for its entire lifetime.
    // Live actors and entry assets are borrowed only for the current update.
    class Kh02StoryProgress
    {
      public:
        Kh02StoryProgress();
        Kh02StoryProgress(const Kh02StoryProgress&) = delete;
        auto operator=(const Kh02StoryProgress&) -> Kh02StoryProgress& = delete;

        void bind(RC::Unreal::UObject* world, int checkpoint, bool& backtrack);
        auto pending() const -> bool;
        void tick(RC::Unreal::UObject* pawn, const Kh02GameplayBinding& gameplay, bool active, Kh02EntryAssets& assets);
        void clear_challenges();
        void invalidate();
        auto tower_retry_ready() const -> bool;
        void prepare_room(int area, bool rail_replay);
        void award_experience(RC::Unreal::UObject* pawn, void* save_owner, int amount, Kh02EnemyStats& enemy_stats);
        void record_mickey_link(RC::Unreal::UObject* pawn, const Kh02GameplayBinding& gameplay);
        void challenge_event(const Kh02GameplayBinding& gameplay, int id, bool enabled, std::wstring_view caller);

        Kh02StoryFlags flags;
        std::map<int, int> states;
        std::map<int, int> counts;
        std::map<int, bool> events;
        Kh02DressingRoom wardrobe;
        Kh02ChallengeTracker tracker{states, counts};
        Kh02ProgressSession session{flags, wardrobe, tracker, states, counts, events};
        Kh02ChestObserver chests;
        Kh02AquaProgression aqua;
        bool resume_entry{};

      private:
        auto bound_to_current_save() const -> bool;
        int64_t last_progress_epoch{};
        uint64_t last_shared_experience_revision{};
        std::chrono::steady_clock::time_point aqua_asset_deadline{};
        bool aqua_assets_pending{};
    };
} // namespace kh3ap
