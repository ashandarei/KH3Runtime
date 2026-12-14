#pragma once
#include "kh3ap/bridge/rewards/reconciliation/reconciliation.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <optional>
#include <thread>

namespace kh3ap::reconciliation
{
    inline constexpr auto vbonus_observation_capacity = 32;
    struct Job
    {
        std::string kind, data;
        int64_t slot{-1}, epoch{};
        uint64_t event{}, time{};
        bool success{};
        std::optional<kh02_progress::Update> kh02_update;
        std::optional<kh02_progress::Binding> kh02_reset;
        character_loadouts::SnapshotPtr loadouts;
        std::shared_ptr<std::promise<std::shared_ptr<const View>>> loadout_query;
        int native_experience{}, earned_experience{};
        bool experience_withheld{};

        std::array<uint8_t, vbonus_observation_capacity> bonuses{};
    };

    // The game thread reads immutable views and the small revision counters only.
    struct WorkerSignals
    {
        std::atomic<std::shared_ptr<const View>> snapshot{std::make_shared<const View>()};
        std::atomic<uint64_t> snapshot_revision{};
        std::atomic<uint64_t> adversary_revision{};
        std::atomic<int64_t> current_epoch{1};
        // Publish the small payout projection without rebuilding the entire
        // receipt view for every enemy defeated. Only the worker writes it.
        std::atomic<int> bank_total{};
        std::atomic<uint64_t> bank_revision{};
        std::atomic<bool> inventory_observer{};

        void publish_view(std::shared_ptr<const View> next);
    };
    class Worker
    {
    public:
        WorkerSignals signals;
        void start(const std::filesystem::path& path);
        void stop();
        void enqueue(Job job);

    private:
        void run();
        bool overflow{};
        std::mutex mutex;
        std::condition_variable changed;
        std::deque<Job> jobs;
        bool stopping{}, running{};
        std::thread thread;
        std::filesystem::path root;
    };
} // namespace kh3ap::reconciliation
