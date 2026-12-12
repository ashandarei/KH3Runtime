#pragma once

#include "kh3ap/features/enemies/experience_bank.h"
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <utility>

namespace kh3ap::reconciliation
{
    // Owned by the reconciliation worker. Slot values are total earned EXP,
    // while the active, retry and disk baselines can diverge during a fight.
    class ExperienceCheckpoints
    {
    public:
        int total() const { return active_; }

        void award(int native_experience, int earned)
        {
            active_ = experience_bank::record_award(active_, native_experience, earned);
        }

        void recover(int64_t slot, int64_t total)
        {
            if (total < 0 || total > experience_bank::maximum_experience)
            {
                throw std::runtime_error("invalid_sora_experience_checkpoint");
            }
            slots_.emplace(slot, static_cast<int>(total));
        }

        int saved(int64_t slot) const
        {
            const auto found = slots_.find(slot);
            return found == slots_.end() ? 0 : found->second;
        }

        void load(int64_t slot) { begin_session(saved(slot)); }
        void new_game() { begin_session(0); }
        void capture_retry() { retry_ = active_; }
        void restore_retry() { active_ = retry_; }
        void restore_disk() { active_ = disk_; }

        // Native payload construction can precede file open. Consume the
        // prepared total exactly once, even if the file open later fails.
        void prepare(bool current_session)
        {
            prepared_ = current_session ? std::optional{active_} : std::nullopt;
        }

        int consume_prepared(int fallback)
        {
            return std::exchange(prepared_, std::nullopt).value_or(fallback);
        }

        // The shared journal must see the new value during commit. Roll back
        // just this slot on failure and advance the disk baseline only for
        // a successful autosave. Manual saves never change the retry target.
        template <class Commit>
        void save(int64_t slot, int total, Commit commit)
        {
            const auto [it, inserted] = slots_.try_emplace(slot, total);
            const int previous = std::exchange(it->second, total);
            try
            {
                commit();
            }
            catch (...)
            {
                if (inserted)
                {
                    slots_.erase(it);
                }
                else
                {
                    it->second = previous;
                }
                throw;
            }
            if (slot == 0)
            {
                disk_ = total;
            }
        }

    private:
        void begin_session(int total)
        {
            prepared_.reset();
            active_ = total;
            disk_ = total;
            retry_ = 0;
        }

        std::map<int64_t, int> slots_;
        std::optional<int> prepared_;
        int active_{}, retry_{}, disk_{};
    };
}
