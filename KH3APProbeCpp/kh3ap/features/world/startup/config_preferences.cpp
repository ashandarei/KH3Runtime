#include "kh3ap/features/world/startup/config_preferences.h"
#include "kh3ap/bridge/serialization/json.h"

namespace kh3ap::config_preferences
{
    namespace
    {
        auto encode_preferences(Preferences value) -> json::Value
        {
            return {{"menu_flags", value.flags},
                    {"combo_cam", value.combo_cam},
                    {"horizontal_sensitivity", value.horizontal},
                    {"vertical_sensitivity", value.vertical}};
        }

        auto decode_preferences(const json::Value& data) -> std::optional<Preferences>
        {
            const auto bounded = [&](const char* key, uint32_t maximum)
            {
                const auto it = data.find(key);
                return it != data.end() && it->is_number_unsigned() && *it <= maximum;
            };
            if (!bounded("menu_flags", menu_mask) || !bounded("combo_cam", 2) ||
                !bounded("horizontal_sensitivity", 100) || !bounded("vertical_sensitivity", 100))
                return std::nullopt;

            Preferences value{data["menu_flags"].get<uint32_t>(), data["combo_cam"].get<uint8_t>(),
                              data["horizontal_sensitivity"].get<uint8_t>(),
                              data["vertical_sensitivity"].get<uint8_t>()};
            if (!value.valid()) return std::nullopt;
            return value;
        }
    }

    auto Profile::encode() const -> std::string
    {
        auto data = encode_preferences(saved);
        data["schema"] = 1;
        auto& records = data["seeds"] = json::Value::object();
        for (const auto& [key, value] : seeds)
            records[key] = encode_preferences(value);
        return json::write(data);
    }

    auto Profile::decode(std::string_view text) -> std::optional<Profile>
    {
        json::Value data;
        if (!json::parse(data, text) || !data.is_object() ||
            !data["schema"].is_number_unsigned() || data["schema"] != 1 ||
            !data["seeds"].is_object())
            return std::nullopt;

        const auto saved = decode_preferences(data);
        if (!saved) return std::nullopt;
        Profile profile{*saved, {}};
        for (const auto& [key, record] : data["seeds"].items())
        {
            const auto value = decode_preferences(record);
            if (key.empty() || !value) return std::nullopt;
            profile.seeds.emplace(key, *value);
        }
        return profile;
    }
}
