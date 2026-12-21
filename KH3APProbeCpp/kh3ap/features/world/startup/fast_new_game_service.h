#pragma once
#include "kh3ap/bridge/transport/request_file_watcher.h"
#include "kh3ap/features/world/startup/starter_options.h"
#include "kh3ap/features/world/startup/config_preferences.h"
#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <Unreal/FWeakObjectPtr.hpp>
namespace kh3ap {
class RuntimeFastNewGameService {
public:
    explicit RuntimeFastNewGameService(std::function<std::optional<std::filesystem::path>()> bridge)
        : bridge_(std::move(bridge)) {}
    void tick(bool initialized, bool title_active);
    void system_save_completed(bool menu_active);
    static int dispatched_difficulty() { return dispatched_difficulty_; }
private:
    struct Settings
    {
        StarterOptions options;
        int difficulty;
        bool setup, direct;
    };
    void refresh_settings();
    void initialize_config(RC::Unreal::UObject* title, FastStartEligibility eligibility);
    enum class ConfigLoad { none, capture, restore };
    ConfigLoad config_load_{ConfigLoad::none};
    void finish_config_load();
    void save_config(config_preferences::Preferences current);
    bool config_pending_{true};
    std::chrono::steady_clock::time_point config_deadline_{};
    RC::Unreal::FWeakObjectPtr config_owner_{};
    std::filesystem::path config_path_;
    std::string config_key_;
    config_preferences::Profile profile_;
    config_preferences::Preferences observed_{};

    inline static int dispatched_difficulty_{-1};
    std::function<std::optional<std::filesystem::path>()> bridge_;
    RequestFileWatcher settings_requests_{L"fast_new_game_settings.json"};
    std::chrono::steady_clock::time_point next_setup_{}, next_title_search_{};
    RC::Unreal::FWeakObjectPtr title_{};
    std::optional<std::string> content_;
    std::optional<Settings> settings_;
    std::string last_evidence_;
    bool new_game_dispatched_{}, movie_dismissed_{}, existing_saves_{};
};
}
