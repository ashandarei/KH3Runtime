#include "kh3ap/core/platform/steam_identity.h"
#include "kh3ap/core/platform/seed_save_path.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>

int main()
{
    using namespace kh3ap;
    assert(seed_save_folder("AP_123456789", 1) == L"AP_123456789-1");
    assert(seed_save_folder("123456789", 2) == L"AP_123456789-2");
    assert(seed_save_folder("../test", 1).empty() && seed_save_folder("1", 0).empty());
    for (const bool steam : {false, true})
    {
        const std::wstring target = L"C:/Local/KH3AP/Saves/test/AP_123456789-1/SaveGames";
        const std::wstring account = steam
            ? LR"(D:\My Games\KINGDOM HEARTS III\Steam\76561197960265729)"
            : LR"(D:\KINGDOM HEARTS III\Epic Games Store\0123456789abcdef0123456789abcdef)";
        const auto saves = account + L"\\SaveGames";
        assert(!redirect_seed_save_path(saves, {}, steam));
        assert(!redirect_seed_save_path(saves + L"/KHIII_system.bin", {}, steam));
        assert(!redirect_seed_save_path(saves + L"/RandomizerEvents.sav", {}, steam));
        assert(redirect_seed_save_path(saves, target, steam) == target);
        assert(redirect_seed_save_path(saves + L"/kh3sv2/data/KHIII_slot0.bin", target, steam)
               == target + L"/kh3sv2/data/KHIII_slot0.bin");
        assert(redirect_seed_save_path(saves + L"\\RandomizerLevelUp.sav", target, steam)
               == target + L"/RandomizerLevelUp.sav");
        assert(!redirect_seed_save_path(target, target, steam));
        assert(!redirect_seed_save_path(saves, target, !steam));
        assert(!redirect_seed_save_path(saves + L"Backup", target, steam));
        assert(!redirect_seed_save_path(saves + L"/../outside", target, steam));
        assert(!redirect_seed_save_path(account + L"/Config", target, steam));
    }

    assert(is_standard_steam_id64(L"76561197960265729"));
    assert(is_standard_steam_id64(L"76561202255233023"));
    assert(!is_standard_steam_id64(L"76561197960265728"));
    assert(!is_standard_steam_id64(L"76561202255233024"));
    assert(!is_standard_steam_id64(L"7656119796026572"));
    assert(!is_standard_steam_id64(L"7656119796026572x"));
    assert(!is_standard_steam_id64(L"machine-specific-fallback"));
    return 0;
}
