#include "kh3ap/bridge/serialization/json_fields.h"
#include "kh3ap/features/world/space/space_access.h"
#include "kh3ap/features/world/portals/portal_policy.h"
#include "kh3ap/features/world/portals/portal_access.h"
#include "kh3ap/bridge/transport/pipe_transport.h"
#include "kh3ap/bridge/utilities.h"
#include <cassert>
#include <fstream>
#include <map>
#include "mixed_portal_fixture.h"
#include "kh3ap/features/world/portals/data_battle_policy.h"

namespace
{
    // In-memory client publications; nonzero revisions include tombstones.
    std::map<std::filesystem::path, uint64_t> revisions;
    std::map<std::filesystem::path, std::string> snapshots;
    kh3ap::JsonObject pak_options;
    size_t reads{};
    size_t slot_reads{};
}
namespace kh3ap::pipe
{
    uint64_t input_revision(const std::filesystem::path& path) { return revisions[path]; }
}
namespace kh3ap
{
    const JsonObject& installed_seed_slot_data() { return pak_options; }
    std::optional<std::string> read_text_file(const std::filesystem::path& path)
    {
        ++reads;
        if(path.filename()=="slot_data.json")++slot_reads;
        const auto found = snapshots.find(path);
        return found == snapshots.end() ? std::nullopt : std::optional{found->second};
    }
}

int main()
{
    using kh3ap::RuntimeSpaceAccess;
    const auto root = std::filesystem::current_path() / "space-access-fixture";
    std::filesystem::create_directories(root);
    std::optional<std::filesystem::path> directory = root;
    const std::string protocol = R"("protocol_name":"kh3_ap_file_bridge","protocol_version":1,)";
    const auto status = "{" + protocol + R"("seed_name":"seed","received_item_count":1})";
    const auto slot = "{" + protocol + R"("kh3_seed":{"seed_name":"seed","slot":7},"include_space":1})";
    const auto items = "{" + protocol + R"("items":[{"index":0,"item_name":"Nano Gear"}]})";
    for (const auto& [name, text] : std::map<std::string, std::string>{
        {"ap_status.json", status}, {"slot_data.json", slot}, {"ap_items.json", items}})
        std::ofstream(root / name) << text;
    // Pak options work before the client publishes any bridge slot data.
    pak_options = kh3ap::JsonObject{slot};

    RuntimeSpaceAccess access([&] { return directory; });
    std::wstring reward_seed;
    bool rewards_enabled{};
    int configurations{};
    const auto configure = [&](const auto& path, const auto& seed, int64_t player, bool enabled) {
        assert(path == root);
        // A verified slot remains selected when space checks are disabled.
        assert(player == (seed.empty() ? 0 : 7));
        reward_seed = seed;
        rewards_enabled = enabled;
        ++configurations;
    };
    access.refresh(configure);
    assert(access.access_ready && access.allowed == std::set<std::wstring>{L"bx"});
    assert(rewards_enabled && reward_seed == L"seed" && reads == 0);
    const auto configured = configurations;
    access.refresh(configure);
    assert(configurations == configured); // unchanged offline bootstrap is cached

    for (const auto& name : {"ap_status.json", "slot_data.json", "ap_items.json"}) {
        revisions[root / name] = 1;
    }
    snapshots[root / "ap_status.json"] = status;
    snapshots[root / "slot_data.json"] = slot;
    // DELETE before the first live read must not resurrect Nano Gear from disk.
    access.refresh(configure);
    assert(!access.access_ready && access.allowed.empty());
    assert(rewards_enabled); // receipt resync must not restore vanilla rewards

    snapshots[root / "ap_items.json"] = items;
    revisions[root / "ap_items.json"]++;
    access.refresh(configure);
    assert(access.access_ready && access.allowed.contains(L"bx"));
    const auto read_count = reads;
    access.refresh(configure);
    assert(reads == read_count);
    // Normal check/status and receipt updates must not reread the much larger
    // static seed catalog. The changing status/receipts stay authoritative.
    const auto slot_read_count = slot_reads;
    snapshots[root / "ap_status.json"] = "{" + protocol + R"("seed_name":"seed","received_item_count":2})";
    revisions[root / "ap_status.json"]++;
    access.refresh(configure);
    assert(!access.access_ready && slot_reads == slot_read_count);
    snapshots[root / "ap_status.json"] = status;
    revisions[root / "ap_status.json"]++;
    access.refresh(configure);
    assert(access.access_ready && slot_reads == slot_read_count);
    revisions[root / "ap_items.json"]++;
    access.refresh(configure);
    assert(access.access_ready && slot_reads == slot_read_count);

    // Level Lock follows logical farming access. Gate Openers bypass door
    // ownership, but do not supply the normal portal receipt or route.
    const auto check_farms = [&](std::initializer_list<std::string> names, int expected) {
        std::string rows;
        int index = 0;
        for (const auto& name : names)
        {
            if (index) rows += ",";
            rows += R"({"index":)" + std::to_string(index++) + R"(,"item_name":")" + name + R"("})";
        }
        snapshots[root / "ap_items.json"] = "{" + protocol + R"("items":[)" + rows + "]}";
        snapshots[root / "ap_status.json"] = "{" + protocol + R"("seed_name":"seed","received_item_count":)" +
                                             std::to_string(index) + "}";
        ++revisions[root / "ap_items.json"];
        ++revisions[root / "ap_status.json"];
        access.refresh(configure);
        assert(access.access_ready && access.level_lock_world_count == expected);
    };
    check_farms({"Gate Opener", "Shooting Star", "Hero's Origin", "Oblivion"}, 0);
    check_farms({"Favorite Deputy", "Wheel of Fate"}, 1);
    check_farms({"Wheel of Fate", "Magic: Blizzard"}, 0);
    kh3ap::portals::PortalAccess doors([&] { return directory; });
    assert(doors.refresh() && doors.owned(5));
    const auto before_route = doors.level_lock_revision;
    assert(!doors.refresh() && doors.level_lock_revision == before_route);
    check_farms({"Wheel of Fate", "Magic: Blizzard", "Unlock: Magic"}, 1);
    // The route changes Level Lock without changing any door or portrait.
    assert(!doors.refresh() && doors.level_lock_revision == before_route + 1);
    assert(doors.owned(5) && doors.space.level_lock_world_count == 1);
    for (const auto* route : {"Ability: Air Slide", "Ability: Dodge Roll", "Ability: Glide"})
    {
        check_farms({"Wheel of Fate", route}, 1);
    }
    check_farms({"Favorite Deputy", "Wheel of Fate", "Nano Gear", "Crystal Snow",
                 "Ever After", "Happy Gear", "Ability: Glide", "Gate Opener"}, 6);
    snapshots[root / "ap_status.json"] = status;
    ++revisions[root / "ap_status.json"];

    // Garden gating/portraits and Gummi landings use the same single-character
    // policy. Companion receipts and Keyblades cannot substitute in party mode.
    pak_options = kh3ap::JsonObject{ "{" + protocol + R"("kh3_seed":{"seed_name":"seed","slot":7},"include_space":1,"portal_unlocks":1})"};
    access = RuntimeSpaceAccess([&] { return directory; });
    revisions[root / "slot_data.json"]++;
    struct PortalCase {
        int id;
        std::wstring_view code, required, portrait;
        std::string_view companion, keyblade, receipt;
    };
    for (const auto& test : {
        PortalCase{4, L"he", L"Party Member: Hercules", L"MenuFaceHeHercules",
                   "Party Member: Donald", "Hero's Origin", "Party Member: Hercules"},
        PortalCase{13, L"tt", L"Party Member: Roxas", L"MenuFaceExRoxas",
                   "Party Member: Lea", "Shooting Star", "Party Member: Roxas"},
        PortalCase{7, L"ra", L"Party Member: Rapunzel", L"MenuFaceRaRapunzel",
                   "Party Member: Flynn Rider", "Ever After", "Party Member: Rapunzel"},
        PortalCase{11, L"mi", L"Party Member: Sulley", L"MenuFaceMiSulley",
                   "Party Member: Mike", "Happy Gear", "Party Member: Sulley"},
        PortalCase{12, L"ts", L"Party Member: Woody", L"MenuFaceTsWoody",
                   "Party Member: Buzz Lightyear", "Favorite Deputy", "Party Member: Woody"},
        PortalCase{6, L"fz", L"Party Member: Marshmallow", L"MenuFaceFzMarshmallow",
                   "Party Member: Xion", "Crystal Snow", "Party Member: Marshmallow"},
        PortalCase{5, L"ca", L"Party Member: Captain Jack Sparrow", L"MenuFaceCaJackSparrow",
                   "Party Member: Goofy", "Wheel of Fate", "Party Member: Captain Jack Sparrow"},
        PortalCase{10, L"bx", L"Party Member: Baymax", L"MenuFaceBxBaymax",
                   "Party Member: Hiro", "Nano Gear", "Party Member: Baymax"},
        PortalCase{3, L"kg", L"Party Member: Ventus", L"MenuFaceExVentus",
                   "Party Member: Terra", "Starlight", "Party Member: Ventus"},
    }) {
        const auto* definition = kh3ap::portals::by_id(test.id);
        assert(definition && definition->code == test.code && definition->first == test.required);
        assert(definition->second.empty() && definition->portrait_b.empty());
        assert(definition->portrait_a == test.portrait);
        for (const auto receipt : {test.companion, test.keyblade, test.receipt}) {
            snapshots[root / "ap_items.json"] = "{" + protocol +
                R"("items":[{"index":0,"item_name":")" + std::string{receipt} + R"("}]})";
            revisions[root / "ap_items.json"]++;
            access.refresh(configure);
            assert(access.access_ready && access.party_portals.contains(test.id));
            const auto has = [&](std::wstring_view name) { return access.items.contains(std::wstring{name}); };
            const bool expected = receipt == test.receipt;
            assert(kh3ap::portals::allowed(*definition, has) == expected);
            const auto expected_worlds = expected
                ? std::set<std::wstring>{L"ss", std::wstring{test.code}}
                : std::set<std::wstring>{L"ss"};
            assert(access.allowed == expected_worlds);
        }

        // Turning off space checks does not turn off character world gates.
        pak_options = kh3ap::JsonObject{ "{" + protocol + R"("kh3_seed":{"seed_name":"seed","slot":7},"include_space":0,"portal_unlocks":1})"};
        access = RuntimeSpaceAccess([&] { return directory; });
        revisions[root / "slot_data.json"]++;
        access.refresh(configure);
        assert(access.access_ready && access.party_portals.contains(test.id) && !access.include_space);
        assert((access.allowed == std::set<std::wstring>{L"ss", std::wstring{test.code}}));

        // Switch the setting with the same receipts: the character alone must
        // no longer open this world; its Keyblade now owns access.
        pak_options = kh3ap::JsonObject{ "{" + protocol + R"("kh3_seed":{"seed_name":"seed","slot":7},"include_space":1,"portal_unlocks":0})"};
        access = RuntimeSpaceAccess([&] { return directory; });
        revisions[root / "slot_data.json"]++;
        access.refresh(configure);
        assert(access.access_ready && access.party_portals.empty() && access.allowed.empty());
        snapshots[root / "ap_items.json"] = "{" + protocol +
            R"("items":[{"index":0,"item_name":")" + std::string{test.keyblade} + R"("}]})";
        revisions[root / "ap_items.json"]++;
        access.refresh(configure);
        assert((access.allowed == std::set<std::wstring>{std::wstring{test.code}}));
        pak_options = kh3ap::JsonObject{ "{" + protocol + R"("kh3_seed":{"seed_name":"seed","slot":7},"include_space":1,"portal_unlocks":1})"};
        access = RuntimeSpaceAccess([&] { return directory; });
        revisions[root / "slot_data.json"]++;
        access.refresh(configure);
        assert(access.access_ready && access.party_portals.contains(test.id) && access.allowed == std::set<std::wstring>{L"ss"});
    }

    const auto mixed_settings = "{" + protocol +
        R"("kh3_seed":{"seed_name":"seed","slot":7},"portal_unlocks":2,"kh02_enabled":1)";
    pak_options = kh3ap::JsonObject{mixed_settings + ",\"mixed_portal_unlocks\":" + mixed_portal_fixture + "}"};
    access = RuntimeSpaceAccess([&] { return directory; });
    for (const auto& [receipt, code] : std::map<std::string, std::wstring>{
        {"Party Member: Hercules", L"he"}, {"Hero's Origin", L""},
        {"Party Member: Woody", L""}, {"Favorite Deputy", L"ts"},
        {"Party Member: Aqua", L"dw"}, {"Oblivion", L""}}) {
        snapshots[root / "ap_items.json"] = "{" + protocol +
            R"("items":[{"index":0,"item_name":")" + receipt + R"("}]})";
        revisions[root / "ap_items.json"]++;
        access.refresh(configure);
        assert((access.access_ready && access.party_portals == std::set<int>{4, 8}));
        std::set<std::wstring> expected{L"ss"};
        if (!code.empty()) expected.insert(code);
        assert(access.allowed == expected);
        assert(kh3ap::portals::kh02_access(access.access_ready, access.kh02_enabled,
                                           access.allowed.contains(L"dw")).unlocked == (code == L"dw"));
    }
    // Exercise the same access decisions made by the Blueprint callbacks and renderer.
    snapshots[root / "ap_items.json"] = items;
    ++revisions[root / "ap_items.json"];
    kh3ap::portals::PortalAccess mixed([&] { return directory; });
    // The entrance works before the receipt snapshot and has no lock mark.
    assert(mixed.owned(9) && !mixed.show_portrait(9));
    assert(kh3ap::portals::allowed(L"rg", [](std::wstring_view) { return false; }));
    assert(!mixed.show_portrait(4) && !mixed.gate_candidate(4));
    assert(mixed.refresh());
    assert(mixed.show_portrait(4) && mixed.overrides_stock_unlock(4));
    assert(!mixed.show_portrait(10) && !mixed.overrides_stock_unlock(10) && mixed.owned(10));
    assert(mixed.show_portrait(8) && !mixed.dark_world_available());
    assert(!mixed.gate_candidate(8) && !mixed.gate_candidate(14));
    assert(mixed.gate_candidate(4));
    assert(mixed.overrides_stock_unlock(9) && !mixed.gate_candidate(9));
    assert(mixed.owned(9) && !mixed.show_portrait(9));
    kh3ap::portals::GardenClears clears;
    assert(!clears.unlocked(13, false, false));
    assert(!clears.unlocked(13, true, false));
    assert(!clears.unlocked(13, false, true));
    assert(clears.unlocked(13, true, true));
    constexpr int expected_portal_ids[]{4,3,12,7,11,6,5,10,2,9,1};
    for (size_t index = 0; index < clears.worlds.size(); ++index) {
        clears = {};
        clears.worlds[index] = true;
        assert(clears.count() == 1 && clears.count(true) == (index < 9));
        for (int id = 1; id <= 13; ++id)
            assert(clears.unlocked(id, false, false) == (id == expected_portal_ids[index]));
    }
    clears.worlds[9] = true;
    assert(!clears.unlocked(8, false, false));
    clears.worlds[3] = true;
    assert(clears.unlocked(8, false, false) && clears.count(true) == 1);
    kh3ap::portals::PortalGateSchedule schedule;
    using GateWork = kh3ap::portals::PortalGateSchedule::Work;
    assert(schedule.due(0) == GateWork::Refresh);
    schedule.updated(0, false);
    assert(schedule.due(0) == GateWork::RetryInventory);
    assert(schedule.due(1) == GateWork::Refresh);
    schedule.updated(0, true);
    assert(schedule.due(0) == GateWork::Idle);
    assert(schedule.due(1) == GateWork::Refresh);
    schedule.updated(1, true);
    assert(schedule.due(1) == GateWork::Idle);
    assert(schedule.due(2) == GateWork::Refresh);
    schedule = {}; // Same publication with a new access binding.
    assert(schedule.due(1) == GateWork::Refresh);
    kh3ap::gate_opener::State ledger;
    assert(!ledger.consume(9, {1}));
    assert(ledger.consume(4, {1}));
    const auto before_gate = mixed.level_lock_revision;
    assert(mixed.sync_gates(L"seed", 7, 1, ledger));
    assert(mixed.owned(4) && !mixed.show_portrait(4) && !mixed.gate_candidate(4));
    assert(!mixed.sync_gates(L"seed", 7, 1, ledger));
    // Even identical receipts from another slot must release the override once.
    assert(mixed.sync_gates(L"seed", 8, 1, ledger));
    assert(!mixed.owned(4) && mixed.show_portrait(4));
    assert(!mixed.sync_gates(L"seed", 8, 1, ledger));
    assert(mixed.sync_gates(L"seed", 7, 1, ledger) && mixed.owned(4));
    assert(mixed.sync_gates(L"other", 7, 1, ledger) && !mixed.owned(4));
    assert(!mixed.sync_gates(L"other", 7, 1, ledger));
    assert(mixed.level_lock_revision == before_gate);

    pak_options = kh3ap::JsonObject{mixed_settings + "}"};
    access = RuntimeSpaceAccess([&] { return directory; });
    access.refresh(configure);
    assert(!access.access_ready && access.allowed.empty());

    // Dark World and the imported chapter share the selected portal unlock.
    // Neither the other mode's item nor optional challenges can bypass it.
    for (const int enabled : {0, 1}) {
        for (const int challenges : {0, 1}) {
            for (const int party : {0, 1}) {
                pak_options = kh3ap::JsonObject{"{" + protocol +
                    R"("kh3_seed":{"seed_name":"seed","slot":7},"include_space":1,"kh02_enabled":)" +
                    std::to_string(enabled) + R"(,"kh02_challenges":)" + std::to_string(challenges) +
                    R"(,"portal_unlocks":)" + std::to_string(party) + "}"};
                access = RuntimeSpaceAccess([&] { return directory; });
                for (const std::string receipt : {"Potion", "Oblivion", "Party Member: Aqua"}) {
                    snapshots[root / "ap_items.json"] = "{" + protocol +
                        R"("items":[{"index":0,"item_name":")" + receipt + R"("}]})";
                    revisions[root / "ap_items.json"]++;
                    access.refresh(configure);
                    assert(access.access_ready && access.kh02_enabled == (enabled == 1));
                    const bool expected = receipt == (party ? "Party Member: Aqua" : "Oblivion");
                    assert(access.allowed.contains(L"dw") == expected);
                    const auto chapter = kh3ap::portals::kh02_access(
                        access.access_ready, access.kh02_enabled, access.allowed.contains(L"dw"));
                    assert(chapter.enabled == (enabled == 1));
                    assert(chapter.unlocked == (enabled && expected));
                }
                // A revoked receipt must close the gate on the next publication.
                snapshots[root / "ap_items.json"] = items;
                revisions[root / "ap_items.json"]++;
                access.refresh(configure);
                assert(access.access_ready && !access.allowed.contains(L"dw"));
            }
        }
    }

    snapshots[root / "ap_items.json"] = "{" + protocol + R"("items":[{"index":1,"item_name":"Nano Gear"}]})";
    revisions[root / "ap_items.json"]++;
    access.refresh(configure);
    assert(!access.access_ready && access.allowed.empty() && rewards_enabled);
    snapshots[root / "ap_items.json"] = items;
    // Conflicting and deleted loose options cannot change the installed seed.
    snapshots[root / "slot_data.json"] = "{" + protocol + R"("kh3_seed":{"seed_name":"other","slot":7},"include_space":0})";
    revisions[root / "slot_data.json"]++;
    access.refresh(configure);
    assert(access.access_ready && rewards_enabled && reward_seed == L"seed");
    snapshots.erase(root / "slot_data.json");
    revisions[root / "slot_data.json"]++;
    access.refresh(configure);
    assert(access.access_ready && rewards_enabled);
    assert(slot_reads == 0);
    // Live AP status still must match the pak, even with valid receipts.
    snapshots[root / "ap_status.json"] = "{" + protocol + R"("seed_name":"other","received_item_count":1})";
    revisions[root / "ap_status.json"]++;
    access.refresh(configure);
    assert(!access.access_ready && !rewards_enabled && reward_seed.empty());
    directory.reset();
    access.refresh(configure);
    assert(!access.access_ready && access.allowed.empty());

    // Remove only the three randomizer-owned fixture files created above.
    for (const auto& name : {"ap_status.json", "slot_data.json", "ap_items.json"})
        std::filesystem::remove(root / name);
    std::filesystem::remove(root);
}
