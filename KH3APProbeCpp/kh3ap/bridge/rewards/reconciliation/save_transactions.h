#pragma once
#include "kh3ap/bridge/rewards/experience_checkpoints.h"
#include "kh3ap/bridge/rewards/receipts.h"
#include "kh3ap/features/kh02/progress/kh02_progress_state.h"
#include "kh3ap/features/player/characters/character_loadout_state.h"
#include <map>
#include <optional>
#include <string>

namespace kh3ap::reconciliation
{
    struct SaveSnapshot
    {
        int64_t slot{};
        Receipts snapshot;
        std::string at;
        bool correlated{};
        kh02_progress::SnapshotPtr kh02_progress;
        character_loadouts::SnapshotPtr loadouts;
        int sora_earned_experience{};
    };

    // References are only borrowed while handling the current FIFO event.
    struct SaveSource
    {
        const Receipts& active;
        const kh02_progress::SnapshotPtr& progress;
        ExperienceCheckpoints& experience;
        bool playable;
    };

    class SaveTransactions
    {
    public:
        void reset();
        void prepare(character_loadouts::SnapshotPtr loadouts, bool current_session,
                     ExperienceCheckpoints& experience);
        void begin_autosave(uint64_t time, SaveSource source);
        bool open(uint64_t event, int64_t slot, uint64_t time, bool success, SaveSource source);
        auto close(uint64_t event, bool success) -> std::optional<SaveSnapshot>;

    private:
        std::map<uint64_t, SaveSnapshot> writes;
        std::optional<SaveSnapshot> pending_autosave;
        character_loadouts::SnapshotPtr prepared_loadouts;
    };
} // namespace kh3ap::reconciliation
