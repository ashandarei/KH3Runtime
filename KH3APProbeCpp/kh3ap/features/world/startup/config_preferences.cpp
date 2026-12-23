#include "kh3ap/features/world/startup/config_preferences.h"
#include "kh3ap/bridge/serialization/json.h"

namespace kh3ap::config_preferences
{
    auto Preferences::encode() const -> std::string
    {
        return json::write({{"schema", 1},
                            {"menu_flags", flags},
                            {"combo_cam", combo_cam},
                            {"horizontal_sensitivity", horizontal},
                            {"vertical_sensitivity", vertical}});
    }

    auto Preferences::decode(std::string_view text) -> std::optional<Preferences>
    {
        // The top-level values are the last Config settings saved across all seeds.
        json::Value data;
        if (!json::parse(data, text) || !data.is_object() ||
            !data["schema"].is_number_unsigned() || data["schema"] != 1)
            return std::nullopt;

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
