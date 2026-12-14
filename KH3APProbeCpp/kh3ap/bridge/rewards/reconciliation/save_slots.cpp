#include "kh3ap/bridge/rewards/reconciliation/save_slots.h"
#include <stdexcept>

namespace kh3ap::reconciliation
{
    using namespace protocol;
    auto SaveSlots::restore(const Json& j) -> void
    {
        for (const auto& row : array(field(j, "slots")))
        {
            const auto slot = number(field(row, "save_slot"));
            if (slot < 0 || slot > max_journal_save_slot || slots.contains(slot))
            {
                throw std::runtime_error("invalid_journal_slot");
            }
            slots.emplace(slot, receipts(field(row, "saved_receipts")));
            if (const auto& total = field(row, "sora_earned_experience"); !total.is_null())
            {
                experience.recover(slot, number(total));
            }
            loadout_slots.emplace(slot,
                                  character_loadouts::from_json(field(row, "character_loadouts")));
            const auto& progress = field(row, "kh02_progress");
            try
            {
                if (auto saved_progress = kh02_progress::from_json(progress))
                {
                    kh02.slots.emplace(slot, std::move(saved_progress));
                }
            }
            catch (const std::exception& e)
            {
                kh02_invalid_slots[slot] = e.what();
            }
        }
    }

    auto SaveSlots::records() const -> Json::array_t
    {
        Json::array_t records;
        for (const auto& [slot, r] : slots)
        {
            records.emplace_back(Json{
                {"save_slot", slot},
                {"saved_receipts", receipt_json(r)},
                {"sora_earned_experience", experience.saved(slot)},
                {"character_loadouts",
                 character_loadouts::to_json(loadout_slots.contains(slot) ? loadout_slots.at(slot)
                                                                          : nullptr)},
                {"kh02_progress", kh02_progress::to_json(
                                      kh02.slots.contains(slot) ? kh02.slots.at(slot) : nullptr)}});
        }
        return records;
    }
    auto SaveSlots::load(int64_t slot) -> Receipts
    {
        loaded_slot = slot;
        experience.load(slot);
        loaded = true;
        kh02.load(slot);
        kh02_error = kh02_invalid_slots.contains(slot) ? kh02_invalid_slots.at(slot) : "";

        return slots.contains(slot) ? slots.at(slot) : Receipts{};
    }
    auto SaveSlots::loadouts() const -> character_loadouts::SnapshotPtr
    {
        return loaded && loadout_slots.contains(loaded_slot) ? loadout_slots.at(loaded_slot)
                                                             : nullptr;
    }
    void SaveSlots::new_game()
    {
        kh02.new_game();
        kh02_error.clear();
        loaded = true;
        loaded_slot = 0;
        experience.new_game();
    }
} // namespace kh3ap::reconciliation
