#include "kh3ap/features/world/startup/fast_new_game_service.h"
#include "kh3ap/bridge/serialization/json.h"
#include "kh3ap/bridge/transport/bridge_io_helpers.h"
#include "kh3ap/bridge/utilities.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/UObject.hpp>
#include <stdexcept>

namespace kh3ap
{
    using namespace config_preferences;
    namespace
    {
        // Both Config menus copy the same record in the game instance's
        // system block. Only touch the fields owned by the menu controls.
        constexpr size_t config_offset = 0xb58;

        bool access_config(RC::Unreal::UObject* owner, Preferences& value, bool restore) noexcept
        {
            __try
            {
                auto* fields = reinterpret_cast<MenuFields*>(
                    reinterpret_cast<uintptr_t>(owner) + config_offset);
                if (restore)
                {
                    fields->apply(value);
                    return fields->preferences() == value;
                }
                value = fields->preferences();
                return value.valid();
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        auto profile_path() -> std::filesystem::path
        {
            wchar_t root[32768]{};
            const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", root, 32768);
            if (!length || length >= 32768)
                throw std::runtime_error("missing_local_app_data");
            return std::filesystem::path{root} / L"KH3AP" / L"game_config.json";
        }

        auto installed_seed_slot() -> std::string
        {
            const auto slot = json::read_seed_json("slot_data.json");
            const auto& identity = slot->at("kh3_seed");
            const auto seed = identity.at("seed_name").get<std::string>();
            const auto& player = identity.at("slot");
            if (seed.empty() || !player.is_number_unsigned() || player == 0)
                throw std::runtime_error("invalid_seed_identity");
            return seed + "/" + std::to_string(player.get<uint64_t>());
        }
    }

    void RuntimeFastNewGameService::initialize_config(RC::Unreal::UObject* title,
                                                      FastStartEligibility eligibility)
    {
        try
        {
            auto* owner = runtime_config_owner(title);
            if (!owner) return;
            config_pending_ = false;
            if (!access_config(owner, observed_, false))
                throw std::runtime_error("invalid_native_config");

            config_key_ = installed_seed_slot();
            config_path_ = profile_path();
            const bool exists = std::filesystem::exists(config_path_);
            if (exists)
            {
                const auto text = read_text_file(config_path_);
                const auto parsed = text ? Profile::decode(*text) : std::nullopt;
                if (!parsed) throw std::runtime_error("invalid_config_profile");
                profile_ = *parsed;
            }
            else
            {
                profile_.saved = observed_;
            }

            auto [selected, first] = profile_.begin(config_key_);
            const bool restore = selected != observed_;
            // Persist the one-shot decision before mutating the live record.
            if (first && !write_text_file_atomic_verified(config_path_, profile_.encode()))
                throw std::runtime_error("config_profile_write_failed");
            if (restore)
            {
                if (!access_config(owner, selected, true))
                    throw std::runtime_error("config_restore_failed");
                observed_ = selected;
            }
            config_owner_ = owner;
            config_load_ = exists ? ConfigLoad::restore : ConfigLoad::capture;
            RC::Output::send<RC::LogLevel::Normal>(
                L"[KH3APProbeCpp] Config preferences first={} existing_saves={} restored={} path={}\n",
                first, eligibility == FastStartEligibility::existing, restore,
                config_path_.wstring());
        }
        catch (const std::exception& error)
        {
            config_pending_ = false;
            const std::string reason = error.what();
            RC::Output::send<RC::LogLevel::Warning>(
                L"[KH3APProbeCpp] Config preferences skipped: {}\n",
                std::wstring(reason.begin(), reason.end()));
        }
    }

    void RuntimeFastNewGameService::finish_config_load()
    {
        // The first player controller replaces the title controller after
        // KH3 has copied the selected slot's system settings into the instance.
        const auto action = config_load_;
        config_load_ = ConfigLoad::none;
        auto* owner = config_owner_.Get();
        Preferences loaded;
        if (!is_uobject_valid_fast(owner) || !access_config(owner, loaded, false))
            return;
        observed_ = loaded;
        auto& selected = profile_.seeds.at(config_key_);
        if (loaded == selected)
            return;
        if (action == ConfigLoad::capture)
        {
            save_config(loaded);
            return;
        }
        if (action == ConfigLoad::restore && access_config(owner, selected, true))
        {
            observed_ = selected;
            RC::Output::send<RC::LogLevel::Normal>(
                L"[KH3APProbeCpp] Config preferences restored after slot load\n");
        }
    }

    void RuntimeFastNewGameService::system_save_completed(bool menu_active)
    {
        auto* owner = config_owner_.Get();
        Preferences current;
        if (!is_uobject_valid_fast(owner) || !access_config(owner, current, false) ||
            current == observed_)
            return;

        // A slot load can also replace the live record and save system data.
        // Track its baseline without exporting that seed's settings.
        if (!menu_active || current == profile_.seeds.at(config_key_))
        {
            observed_ = current;
            return;
        }

        save_config(current);
    }

    void RuntimeFastNewGameService::save_config(Preferences current)
    {
        const auto previous = profile_.saved;
        auto& selected = profile_.seeds.at(config_key_);
        const auto previous_selected = selected;
        selected = current;
        profile_.saved = current;
        if (write_text_file_atomic_verified(config_path_, profile_.encode()))
        {
            observed_ = current;
            RC::Output::send<RC::LogLevel::Normal>(L"[KH3APProbeCpp] Config preferences updated\n");
        }
        else
        {
            profile_.saved = previous;
            selected = previous_selected;
            RC::Output::send<RC::LogLevel::Warning>(L"[KH3APProbeCpp] Config preferences write failed\n");
        }
    }
}
