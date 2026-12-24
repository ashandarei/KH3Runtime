#include "kh3ap/features/player/characters/character_bonus_policy.h"
#include <cassert>

using namespace kh3ap::character_bonuses;

int main()
{
    using kh3ap::PlayerId;
    using kh3ap::player_id_value;
    constexpr int mickey = player_id_value(PlayerId::KingMickey);
    for (const auto variant : {PlayerId::Sora, PlayerId::SoraCaribbean, PlayerId::SoraYozora})
    {
        const int player = player_id_value(variant);
        assert(hp_only_swap(player, mickey));
        assert(hp_only_swap(mickey, player));
        for (const auto ally : {PlayerId::Aqua, PlayerId::Riku, PlayerId::Kairi, PlayerId::Roxas})
        {
            assert(!hp_only_swap(player, player_id_value(ally)));
            assert(!hp_only_swap(player_id_value(ally), player));
        }
    }

    std::array<uint8_t, record_size> sora{}, alternate{};
    alternate[0] = 3;
    alternate[1] = 16;
    alternate[3] = 1;
    alternate[4] = 1;
    alternate[5] = 3;
    sora[bonus_offset + 3] = 3;
    sora[bonus_offset + 4] = 1;
    sora[bonus_offset + 9] = 1;
    sora[bonus_offset + 16] = 1;
    sora[bonus_offset + 17] = 2;
    sora[bonus_offset + 18] = 3;
    // Equipped IDs, consumable quantities, fixed/unseen flags and magic stay local.
    for (size_t i = 6; i < bonus_offset; ++i) { alternate[i] = 0xa4; }
    alternate[bonus_offset + 24] = 2;
    const auto resolve = [](int32_t difficulty, uint8_t kind, int32_t* hp, int32_t* mp)
    {
        assert(difficulty == 2 || difficulty == 3);
        assert((kind >= 1 && kind <= 5) || (kind >= 8 && kind <= 11));
        if (kind <= 5)
        {
            *hp = difficulty == 3 ? kind : 2 * kind;
        }
        else
        {
            *mp = kind - 7;
        }
    };
    const auto before = alternate;
    // Chapter Aqua has her own level, slots, consumables and abilities. Only
    // the HP/MP rows may change, even on a record reused after a KH3 swap.
    auto chapter = before;
    chapter[bonus_offset + 1] = 4;
    chapter[bonus_offset + 11] = 2;
    const auto chapter_before = chapter;
    const auto original_sora = sora;
    const auto totals = synchronize(chapter, sora, Scope::ChapterAqua, 2, resolve);
    assert(totals.hp == 26 && totals.mp == 2);
    for (size_t index = 0; index < record_size; ++index)
    {
        const bool hp_mp = (index >= bonus_offset + 1 && index <= bonus_offset + 5) ||
                           (index >= bonus_offset + 8 && index <= bonus_offset + 11);
        assert(chapter[index] == (hp_mp ? sora[index] : chapter_before[index]));
    }
    const auto bound = chapter;
    const auto revisit = synchronize(chapter, sora, Scope::ChapterAqua, 2, resolve);
    assert(revisit.hp == totals.hp && revisit.mp == totals.mp && chapter == bound);
    const auto critical = synchronize(chapter, sora, Scope::ChapterAqua, 3, resolve);
    assert(critical.hp == 13 && critical.mp == 2 && chapter == bound);
    assert(sora == original_sora);

    auto earlier = sora;
    earlier[bonus_offset + 3] = 0;
    earlier[bonus_offset + 4] = 0;
    earlier[bonus_offset + 9] = 0;
    const auto loaded = synchronize(chapter, earlier, Scope::ChapterAqua, 2, resolve);
    assert(loaded.hp == 0 && loaded.mp == 0 && chapter == before);

    bool overflow = false;
    try
    {
        synchronize(chapter, sora, Scope::ChapterAqua, 2,
                    [](int32_t, uint8_t, int32_t* hp, int32_t*) { *hp = INT32_MAX; });
    }
    catch (const std::runtime_error&)
    {
        overflow = true;
    }
    assert(overflow && chapter == before);

    synchronize(alternate, sora, Scope::CharacterSwap, 2, resolve);
    assert(alternate[bonus_offset + 3] == 3 && alternate[bonus_offset + 9] == 1);
    for (size_t group = 0; group < 3; ++group)
    {
        const std::array<size_t, 3> capacities{2, 3, 6};
        for (size_t slot = 0; slot < 8; ++slot)
        {
            assert(alternate[0x9c + group * 0x40 + slot * 8] ==
                   (slot < capacities[group] ? 0xa5 : 0xa4));
        }
    }
    for (size_t i = 0; i < record_size; ++i)
    {
        const bool shared = (i >= bonus_offset + 1 && i <= bonus_offset + 5) ||
                            (i >= bonus_offset + 8 && i <= bonus_offset + 11) ||
                            (i >= bonus_offset + 16 && i <= bonus_offset + 18);
        const bool availability = i >= 0x9c && i <= 0x154 && (i - 0x9c) % 8 == 0;
        if (!shared && !availability) { assert(alternate[i] == before[i]); }
    }
    const auto once = alternate;
    synchronize(alternate, sora, Scope::CharacterSwap, 2, resolve);
    assert(alternate == once);
    // Loading an earlier progression snapshot removes stale derived bonuses.
    sora[bonus_offset + 3] = 0;
    sora[bonus_offset + 16] = 0;
    sora[bonus_offset + 18] = 255;
    synchronize(alternate, sora, Scope::CharacterSwap, 2, resolve);
    assert(alternate[bonus_offset + 3] == 0);
    assert((alternate[0xa4] & 1) == 0);
    assert((alternate[0x154] & 1) == 1);
    // Invalid capacities cannot leave a partially updated record.
    alternate[4] = 9;
    const auto invalid = alternate;
    bool rejected = false;
    try { synchronize(alternate, sora, Scope::CharacterSwap, 2, resolve); }
    catch (const std::runtime_error&) { rejected = true; }
    assert(rejected && alternate == invalid);

    // The four consumables share the native counter, with no further item use.
    auto sora_boosts = permanent_boosts(std::span{sora});
    auto alternate_boosts = permanent_boosts(std::span{alternate});
    for (size_t index = 0; index < permanent_boost_count; ++index)
    {
        sora_boosts[index] = 13;
        share_consumed_boost(true, 12, sora_boosts[index], alternate_boosts[index]);
        assert(alternate_boosts[index] == 13);

        alternate_boosts[index] = 14;
        share_consumed_boost(true, 13, alternate_boosts[index], sora_boosts[index]);
        assert(sora_boosts[index] == 14);

        share_consumed_boost(false, 14, 15, sora_boosts[index]);
        share_consumed_boost(true, 100, 100, sora_boosts[index]);
        assert(sora_boosts[index] == 14);
    }
    assert(sora[0x97f] == 0 && sora[0x984] == 0);
    for (size_t index = 0; index < permanent_boost_count; ++index)
    {
        assert(sora[0x980 + index] == 14 && alternate[0x980 + index] == 14);
    }
}
