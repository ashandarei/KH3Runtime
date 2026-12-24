#include "kh3ap/features/world/startup/config_preferences.h"
#include "kh3ap/bridge/serialization/json.h"
#include <cassert>

using namespace kh3ap::config_preferences;

int main()
{
    constexpr MenuFields initial{0xc3, 0x1f, 0x04, 0, 0, 50, 50};
    constexpr auto defaults = initial.preferences();
    constexpr Preferences custom{0x0b04fd, 2, 100, 1};
    static_assert(custom.valid() && defaults.valid());

    // The in-game sliders are ordered vertical then horizontal in the UI,
    // and horizontal then vertical in the native record.
    MenuFields fields{0xc3, 0x1f, 0xf4, 0, 0x42, 50, 50};
    assert(fields.preferences() == defaults);
    fields.apply(custom);
    assert(fields.preferences() == custom);
    assert(fields.horizontal == 100 && fields.vertical == 1 && fields.combo_cam == 2);
    assert(fields.high == 0xff && fields.middle == 6 && fields.pc_setting == 0x42);
    fields.apply({0, 0, 50, 50});
    assert(fields.high == 0xf4 && fields.middle == 2 && fields.pc_setting == 0x42);

    // A previously played seed can have a stale copy of the menu settings.
    // The last global edit must win even when going back to that seed.
    kh3ap::json::Value data;
    assert(kh3ap::json::parse(data, custom.encode()));
    assert(!data.contains("seeds"));
    kh3ap::json::Value older;
    assert(kh3ap::json::parse(older, defaults.encode()));
    older.erase("schema");
    data["seeds"] = {{"old/1", older}, {"other/2", older}};
    auto global = Preferences::decode(kh3ap::json::write(data));
    assert(global && *global == custom);
    fields.apply(*global);
    assert(fields.preferences() == custom);
    assert(kh3ap::json::parse(data, global->encode()));
    assert(!data.contains("seeds"));

    // Loading an old slot overwrites the live fields. Reapplying the latest
    // edit must restore both sliders and leave unrelated native fields alone.
    constexpr Preferences latest{defaults.flags, 1, 80, 60};
    const auto reload = Preferences::decode(latest.encode());
    assert(reload && *reload == latest);
    fields.apply(defaults);
    fields.apply(*reload);
    assert(fields.preferences() == latest && fields.pc_setting == 0x42);

    assert(!Preferences::decode("{"));
    assert(!Preferences::decode("{}"));
    const auto invalid = [&](const char* name, const kh3ap::json::Value& value)
    {
        auto bad = data;
        bad[name] = value;
        assert(!Preferences::decode(kh3ap::json::write(bad)));
    };
    invalid("schema", 2);
    invalid("combo_cam", 3);
    invalid("combo_cam", 1.5);
    invalid("horizontal_sensitivity", 0);
    invalid("vertical_sensitivity", 101);
    invalid("vertical_sensitivity", 4294967297LL);
    invalid("menu_flags", -1);
    invalid("menu_flags", 0x200);
    invalid("menu_flags", 0x40000);
}
