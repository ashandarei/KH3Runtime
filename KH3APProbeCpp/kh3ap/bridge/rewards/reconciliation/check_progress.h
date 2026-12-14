#pragma once
#include "kh3ap/bridge/rewards/reconciliation/session.h"
#include "kh3ap/bridge/transport/bridge_channels.h"
#include <array>
#include "kh3ap/bridge/rewards/reconciliation/protocol.h"
#include "kh3ap/features/kh02/progress/kh02_check_policy.h"
#include "kh3ap/bridge/checks/check_policy.h"
#include "kh3ap/features/grants/delivery/runtime_loot_policy.h"

namespace kh3ap::reconciliation
{
    class CheckProgress
    {
        using Json = protocol::Json;

    public:
        explicit CheckProgress(const Session& session) : session(session)
        {
        }
        struct Checkpoint
        {
            std::string_view channel, file, type;
        };
        // Keep recovery in the same filename order as the journal's original reader.
        static constexpr std::array checkpoints{
            Checkpoint{channels::runtime_chest_checks, "chest_progress.json", "treasure"},
            Checkpoint{channels::runtime_event_checks, "event_progress.json", "event"},
            Checkpoint{channels::runtime_level_up_checks, "level_up_progress.json", "level_up"},
            Checkpoint{channels::runtime_lucky_mark_checks, "lucky_mark_progress.json",
                       "lucky_mark"},
            Checkpoint{channels::runtime_vbonus_checks, "vbonus_progress.json", "vbonus"}};
        // A stale checkpoint still refreshes the published view, without resolving checks.
        enum class Result
        {
            Ignored,
            Unchanged,
            Observed
        };
        static auto accepts(std::string_view channel) -> bool;
        auto configure(const Json& value) -> void;
        auto restore(const Json& j) -> void;
        auto checkpoint(const Json& input, std::string_view type) -> Result;
        auto observe(std::string_view channel, std::string_view data, bool live) -> Result;
        auto observe_kh02(const kh02_progress::SnapshotPtr& snapshot) -> void;
        auto observe_loot(const Json& event, const std::string& key, int64_t epoch)
            -> runtime_loot::Decision;
        auto resolve(bool catalog_loaded, const std::set<int64_t>& received_item_ids)
            -> std::set<std::string>;
        runtime_loot::Policy loot;
        checks::Policy checks;
        std::set<std::wstring> kh02_ap_chests;
        std::map<std::string, int64_t> location_ids;
        bool adversary_checks{};
        std::map<std::string, runtime_loot::Location> locations;

    private:
        const Session& session;
        auto table_progress(const Json& input, std::string_view table, std::string_view member)
            -> Result;
        std::vector<kh02_checks::Condition> kh02_check_conditions;
        std::map<std::string, std::string> extra_triggers;
        struct Conditional
        {
            std::string key, trigger;
            int64_t unless_item{};
            std::vector<int64_t> required_items;
        };
        std::vector<Conditional> conditional_checks;
        int64_t ingredient_mode{}, classic_mode{}, coliseum_mode{};
        bool exclude_caribbean_ingredients{};
        std::map<std::pair<std::string, std::string>, std::string> progress_keys;
    };
} // namespace kh3ap::reconciliation
