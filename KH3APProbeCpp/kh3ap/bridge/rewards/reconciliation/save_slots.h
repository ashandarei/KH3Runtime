#pragma once
#include "kh3ap/bridge/rewards/reconciliation/protocol.h"
#include "kh3ap/features/kh02/progress/kh02_progress_policy.h"
#include "kh3ap/bridge/rewards/reconciliation/save_transactions.h"
#include <utility>

namespace kh3ap::reconciliation
{
    inline constexpr auto max_journal_save_slot = 99;
    class SaveSlots
    {
        using Json = protocol::Json;
        std::map<int64_t, character_loadouts::SnapshotPtr> loadout_slots;
        std::map<int64_t, std::string> kh02_invalid_slots;

    public:
        bool loaded{};
        int64_t loaded_slot{};
        std::map<int64_t, Receipts> slots;
        ExperienceCheckpoints experience;
        kh02_progress::Bank kh02;
        std::string kh02_error;

        void restore(const Json& j);
        auto records() const -> Json::array_t;
        auto load(int64_t slot) -> Receipts;
        auto loadouts() const -> character_loadouts::SnapshotPtr;
        void new_game();

        // The journal callback must see all four parts of the same save.
        template <class Commit> void save(const SaveSnapshot& saved, Commit commit)
        {
            auto previous = slots.extract(saved.slot);
            auto previous_progress = kh02.slots.extract(saved.slot);
            auto previous_loadouts = loadout_slots.extract(saved.slot);
            try
            {
                slots.emplace(saved.slot, saved.snapshot);
                kh02.slots.emplace(saved.slot, saved.kh02_progress);
                loadout_slots.emplace(saved.slot, saved.loadouts);
                experience.save(saved.slot, saved.sora_earned_experience, commit);
            }
            catch (...)
            {
                slots.erase(saved.slot);
                kh02.slots.erase(saved.slot);
                loadout_slots.erase(saved.slot);
                slots.insert(std::move(previous));
                kh02.slots.insert(std::move(previous_progress));
                loadout_slots.insert(std::move(previous_loadouts));
                throw;
            }
        }
    };
} // namespace kh3ap::reconciliation
