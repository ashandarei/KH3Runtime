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

    Profile profile{custom, {}};
    const auto [first_value, first_seen] = profile.begin("old/1");
    assert(first_seen && first_value == custom);
    assert(profile.begin("fresh/1").second);
    // A later change on another seed becomes the next seed's default.
    profile.seeds.at("old/1") = defaults;
    profile.saved = defaults;
    auto reload = Profile::decode(profile.encode());
    assert(reload && reload->saved == defaults);
    const auto [return_value, returning_first] = reload->begin("fresh/1");
    assert(!returning_first && return_value == custom);
    assert(reload->begin("old/1").first == defaults);
    const auto [new_slot, new_slot_first] = reload->begin("fresh/2");
    assert(new_slot_first && new_slot == defaults);
    assert(reload->saved == defaults);

    assert(!Profile::decode("{"));
    assert(!Profile::decode("{}"));
    const auto invalid = [&](const char* name, const kh3ap::json::Value& value)
    {
        kh3ap::json::Value data;
        assert(kh3ap::json::parse(data, profile.encode()));
        data[name] = value;
        assert(!Profile::decode(kh3ap::json::write(data)));
    };
    invalid("schema", 2);
    invalid("seeds", {1, 2});
    invalid("seeds", {{"bad/1", nullptr}});
    invalid("seeds", {{"bad/1", {{"menu_flags", 2}}}});
    invalid("combo_cam", 3);
    invalid("combo_cam", 1.5);
    invalid("horizontal_sensitivity", 0);
    invalid("vertical_sensitivity", 101);
    invalid("vertical_sensitivity", 4294967297LL);
    invalid("menu_flags", -1);
    invalid("menu_flags", 0x200);
    invalid("menu_flags", 0x40000);
}
