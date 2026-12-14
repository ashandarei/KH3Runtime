#include "kh3ap/bridge/rewards/reconciliation/save_transactions.h"
#include "kh3ap/bridge/rewards/reconciliation/protocol.h"
#include <stdexcept>
#include <utility>

namespace kh3ap::reconciliation
{
    namespace
    {
        constexpr auto max_save_transactions = 128;
        auto snapshot(int64_t slot, uint64_t time, SaveSource source) -> SaveSnapshot
        {
            return {slot,
                    source.active,
                    protocol::utc(time),
                    source.playable,
                    source.progress,
                    {},
                    source.experience.total()};
        }
    } // namespace

    void SaveTransactions::reset()
    {
        writes.clear();
        pending_autosave.reset();
        prepared_loadouts.reset();
    }

    void SaveTransactions::prepare(character_loadouts::SnapshotPtr loadouts, bool current_session,
                                   ExperienceCheckpoints& experience)
    {
        // Equipment and EXP belong to the same pre-serialization boundary.
        prepared_loadouts = current_session ? std::move(loadouts) : nullptr;
        experience.prepare(current_session);
    }

    void SaveTransactions::begin_autosave(uint64_t time, SaveSource source)
    {
        // Only a later save operation consumes this boundary. Asynchronous I/O has no timeout.
        pending_autosave = snapshot(0, time, source);
    }

    bool SaveTransactions::open(uint64_t event, int64_t slot, uint64_t time, bool success,
                                SaveSource source)
    {
        if (success && writes.contains(event))
        {
            return false;
        }
        if (writes.size() >= max_save_transactions)
        {
            throw std::runtime_error("save_transaction_capacity");
        }

        // A slot-zero write without pre-serialization proof cannot advance the disk checkpoint.
        // Every actual open attempt consumes the prepared records, including failed opens.
        const bool use_autosave = slot == 0 && pending_autosave.has_value();
        auto entry = use_autosave ? std::move(*pending_autosave) : snapshot(slot, time, source);
        if (slot == 0 && !use_autosave)
        {
            entry.correlated = false;
        }
        pending_autosave.reset();
        entry.loadouts = std::exchange(prepared_loadouts, {});
        entry.sora_earned_experience =
            source.experience.consume_prepared(entry.sora_earned_experience);
        if (success)
        {
            writes.emplace(event, std::move(entry));
        }
        return true;
    }

    auto SaveTransactions::close(uint64_t event, bool success) -> std::optional<SaveSnapshot>
    {
        auto entry = writes.extract(event);
        if (!success || entry.empty() || !entry.mapped().correlated)
        {
            return std::nullopt;
        }
        return std::move(entry.mapped());
    }
} // namespace kh3ap::reconciliation
