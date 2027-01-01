#include "kh3ap/features/kh02/challenges/kh02_damage_event_metadata.h"
#include "kh3ap/features/kh02/story/kh02_gear_damage.h"
#include "kh3ap/features/kh02/combat/kh02_wayfinder.h"
#include <cassert>
#include <climits>
#include <iostream>

int main()
{
    using kh3ap::kh02_classify_damage_event;
    using kh3ap::Kh02DamageEventMetadata;

    using kh3ap::kh02_wayfinder::suppress_offer;
    constexpr auto depths = L"/Game/Maps/APKH02Mirrors/APKH02Depths.APKH02Depths";
    constexpr auto islands = L"/Game/Maps/APKH02Mirrors/APKH02DestinyIslands.APKH02DestinyIslands";
    static_assert(suppress_offer(196, depths));
    static_assert(!suppress_offer(196, islands));
    static_assert(!suppress_offer(196, L""));
    static_assert(!suppress_offer(197, islands));
    static_assert(!suppress_offer(197, depths));
    static_assert(!suppress_offer(237, depths));

    // Wayfinder has its own Finish command and boss-specific damage row.
    using kh3ap::kh02_wayfinder::is_finish;
    static_assert(is_finish(168));
    static_assert(!is_finish(167)); // Spellweaver
    static_assert(!is_finish(154)); // Wayfinder style change
    static_assert(!is_finish(197)); // Light Chain opening
    using kh3ap::kh02_wayfinder::stale_gauge;
    static_assert(stale_gauge(0, 154));
    static_assert(!stale_gauge(154, 154));
    static_assert(!stale_gauge(153, 154));
    static_assert(!stale_gauge(0, 153));
    static_assert(!stale_gauge(0, 0));
    using kh3ap::kh02_wayfinder::pending_hold;
    static_assert(pending_hold(3, 10.0f));
    static_assert(pending_hold(3, 6.9f));
    static_assert(!pending_hold(2, 6.9f));
    static_assert(!pending_hold(4, 6.9f));
    static_assert(!pending_hold(3, 0.0f));
    static_assert(!pending_hold(3, -1.0f));
    static_assert(!pending_hold(3, 11.0f));
    const auto wayfinder = kh02_classify_damage_event({168, 7, 0, L"SCA2_FIN_BOSS"}, true);
    assert(!wayfinder.spellweaver);

    using kh3ap::kh02_gear_damage::combo_end;
    static_assert(!combo_end(L"SCA2_FIN_BOSS", 168, 7, true));
    static_assert(combo_end(L"SCAQ_FINISH", 0, 7, true));
    static_assert(!combo_end(L"SCAQ_FINISH", 167, 7, true));
    static_assert(!combo_end(L"SCAQ_FINISH", 0, 7, false));
    static_assert(!combo_end(L"SCAQ_FINISH", 0, 0, true));
    static_assert(!combo_end(L"SCAQ_ATTACK3", 27, 0, false));
    static_assert(!combo_end(L"SCAQ_CHANGE", 153, 7, false));
    static_assert(!combo_end(L"SCAQ_FIN_01", 0, 7, true));

    // Each supported element accepts only its own four native spell commands.
    for (int element = 1; element <= 3; ++element)
    {
        const int first_command = 29 + 4 * (element - 1);
        for (int command = first_command - 1; command <= first_command + 4; ++command)
        {
            const auto classified = kh02_classify_damage_event({command, element, 1, L"Magic"}, false);
            assert(classified.magic == (command >= first_command && command < first_command + 4));
        }
    }
    assert(!kh02_classify_damage_event({29, 1, 0, L"Magic"}, false).magic);
    assert(!kh02_classify_damage_event({29, 1, 2, L"Magic"}, false).magic);
    assert(kh02_classify_damage_event({29, 1, 3, L"Magic"}, false).magic);
    assert(!kh02_classify_damage_event({29, 0, 1, L"Magic"}, false).magic);
    assert(!kh02_classify_damage_event({29, INT_MAX, 1, L"Magic"}, false).magic);
    assert(!kh02_classify_damage_event({33, 1, 1, L"Magic"}, false).magic);

    for (int command : {5, 6, 7, 214, 215, 216, 217, 218})
    {
        assert(kh02_classify_damage_event({command, 0, 0, L"Counter"}, false).counter ==
               (command == 6 || (command >= 215 && command <= 217)));
    }

    // Aqua's Castle Town Counter Blast hit on a Shadow has no command ID.
    const Kh02DamageEventMetadata counter_blast{0, 7, 0, L"ATK_BARRIERCRACKER"};
    assert(kh02_classify_damage_event(counter_blast, true).counter);
    assert(!kh02_classify_damage_event(counter_blast, false).counter);
    assert(!kh02_classify_damage_event({0, 7, 0, L"ATK_BARRIERCRACKER_OTHER"}, true).counter);
    assert(!kh02_classify_damage_event({0, 7, 0, L"SCAQ_FINISH"}, true).counter);
    assert(!kh02_classify_damage_event({27, 7, 0, L"ATK_BARRIERCRACKER"}, true).counter);

    const Kh02DamageEventMetadata finish{167, 0, 0, L"SCAQ_FIN_01"};
    const auto aqua_finish = kh02_classify_damage_event(finish, true);
    assert(aqua_finish.style && aqua_finish.spellweaver);
    const auto sora_finish = kh02_classify_damage_event(finish, false);
    assert(!sora_finish.style && !sora_finish.spellweaver);
    const auto ordinary_style = kh02_classify_damage_event({166, 0, 0, L"SCAQ_FIN_01"}, true);
    assert(ordinary_style.style && !ordinary_style.spellweaver);
    const auto wrong_attack = kh02_classify_damage_event({167, 0, 0, L"SORA_FIN_01"}, true);
    assert(!wrong_attack.style && !wrong_attack.spellweaver);
    for (const auto* family : {L"SCDW", L"SCHM", L"SCYO", L"SCBZ", L"SCDR", L"SCSK", L"SCGM", L"SCSW",
                               L"SCWA", L"SCSH", L"SCCL", L"SCHL", L"SCFL", L"SCTF", L"SCDF", L"SCLF"})
    {
        const auto attack = std::wstring(family) + L"_ATTACK1";
        const auto sora_style = kh02_classify_damage_event({1, 0, 0, attack}, false);
        assert(sora_style.style && !sora_style.spellweaver);
        assert(!kh02_classify_damage_event({1, 0, 0, attack}, true).style);
    }
    for (const auto* attack : {L"ATTACK1", L"SCAQ_ATTACK1", L"SCA2_ATTACK1", L"SC_UNKNOWN", L"SCDW"})
    {
        assert(!kh02_classify_damage_event({1, 0, 0, attack}, false).style);
    }
    std::cout << "KH0.2 damage metadata classification passed\n";
}
