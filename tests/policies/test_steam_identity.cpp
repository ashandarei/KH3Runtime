#include "kh3ap/core/platform/steam_identity.h"
#include "kh3ap/core/platform/seed_save_path.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <chrono>
#include <fstream>

int main()
{
    using namespace kh3ap;
    assert(seed_save_folder("AP_123456789", 1) == L"AP_123456789-1");
    assert(seed_save_folder("123456789", 2) == L"AP_123456789-2");
    assert(seed_save_folder("../test", 1).empty() && seed_save_folder("1", 0).empty());
    const auto folder = seed_save_folder("123456789", 1);
    const auto pak = L"pakchunk9-Sora-randomizer-AP_123456789-1_99_P.pak";
    assert(seed_save_pak_matches(pak, folder));
    assert(!seed_save_pak_matches(pak, seed_save_folder("123456789", 2)));
    assert(!seed_save_pak_matches(pak, seed_save_folder("999999999", 1)));
    assert(!seed_save_pak_matches(pak, {}));
    assert(prepare_seed_save_directory("relative", false, folder).empty());

    namespace fs = std::filesystem;
    const auto temp = fs::temp_directory_path() /
        ("kh3-save-policy-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(temp));
    const auto conflict = temp / "blocked";
    std::ofstream(conflict) << "occupied";
    bool failed = false;
    try
    {
        prepare_seed_save_directory(conflict, false, folder);
    }
    catch (const fs::filesystem_error&)
    {
        failed = true;
    }
    assert(failed);
    fs::remove(conflict);
    for (const bool steam : {false, true})
    {
        const auto target = prepare_seed_save_directory(temp, steam, folder);
        const auto store = temp / (steam ? L"steam" : L"egs");
        assert(target == (store / folder / L"SaveGames").generic_wstring());
        assert(fs::is_directory(target));
        const std::wstring account = steam
            ? LR"(D:\My Games\KINGDOM HEARTS III\Steam\76561197960265729)"
            : LR"(D:\KINGDOM HEARTS III\Epic Games Store\0123456789abcdef0123456789abcdef)";
        const auto saves = account + L"\\SaveGames";
        assert(route_seed_save_path(saves, {}, steam).denied);
        assert(route_seed_save_path(saves + L"/KHIII_system.bin", {}, steam).denied);
        assert(route_seed_save_path(saves + L"/RandomizerEvents.sav", {}, steam).denied);
        assert(route_seed_save_path(saves, target, steam).redirected == target);
        assert(route_seed_save_path(saves + L"/kh3sv2/data/KHIII_slot0.bin", target, steam).redirected
               == target + L"/kh3sv2/data/KHIII_slot0.bin");
        assert(route_seed_save_path(saves + L"\\RandomizerLevelUp.sav", target, steam).redirected
               == target + L"/RandomizerLevelUp.sav");
        assert(route_seed_save_path(saves, target, !steam).denied);
        assert(route_seed_save_path(saves + L"/../outside", target, steam).denied);
        assert(route_seed_save_path(account + L"bad-id/SaveGames/file", target, steam).denied);
        assert(route_seed_save_path(account + L"/SaveGames/..", target, steam).denied);
        for (const auto& path : {target, saves + L"Backup", account + L"/Config"})
        {
            const auto route = route_seed_save_path(path, target, steam);
            assert(!route.denied && !route.redirected);
        }
        fs::remove(target);
        fs::remove(store / folder);
        fs::remove(store);
    }
    fs::remove(temp);

    assert(is_standard_steam_id64(L"76561197960265729"));
    assert(is_standard_steam_id64(L"76561202255233023"));
    assert(!is_standard_steam_id64(L"76561197960265728"));
    assert(!is_standard_steam_id64(L"76561202255233024"));
    assert(!is_standard_steam_id64(L"7656119796026572"));
    assert(!is_standard_steam_id64(L"7656119796026572x"));
    assert(!is_standard_steam_id64(L"machine-specific-fallback"));
    return 0;
}
