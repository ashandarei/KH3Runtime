#include "kh3ap/features/player/characters/character_reaction_policy.h"
#include <cassert>
#include <array>
#include <utility>

int main()
{
    using namespace kh3ap;
    using character_reactions::move_encounter_listener;
    using character_reactions::actor_event;
    using character_reactions::player_event;
    using character_reactions::animation_event;
    constexpr auto xigbar = L"/Game/Levels/rg_DLC/rg_13/rg_13.rg_13";
    constexpr auto xigbar_camera = L"rg_13_camera_ms140_C";
    static_assert(move_encounter_listener(xigbar, xigbar_camera, animation_event));
    static_assert(!move_encounter_listener(xigbar, xigbar_camera, actor_event));
    static_assert(!move_encounter_listener(xigbar, xigbar_camera, player_event));
    static_assert(!move_encounter_listener(xigbar, L"rg_13_enemy_01_C", animation_event));
    static_assert(!move_encounter_listener(L"/Game/Levels/rg_DLC/rg_11/rg_11.rg_11", xigbar_camera, animation_event));
    static_assert(!move_encounter_listener(L"/Game/Levels/ca/ca_02/ca_02.ca_02", L"ca_02_camera_ms030_C", animation_event));
    constexpr auto city = L"/Game/Levels/bx/bx_02/bx_02.bx_02";
    constexpr auto corona = L"/Game/Levels/ra/ra_01/ra_01.ra_01";
    constexpr auto islands = L"/Game/Levels/ca/ca_02/ca_02.ca_02";
    constexpr auto ship = L"/Game/Levels/ca/ca_03/ca_03.ca_03";
    constexpr auto olympus = L"/Game/Levels/he/he_02/he_02.he_02";
    constexpr auto graveyard = L"/Game/Levels/kg/kg_01/kg_01.kg_01";
    static_assert(move_encounter_listener(city, L"bx_02_camera_ms050e_C", actor_event));
    static_assert(!move_encounter_listener(city, L"bx_02_camera_ms050s_C", actor_event));
    static_assert(!move_encounter_listener(city, L"bx_02_camera_ms050e_C", player_event));
    static_assert(move_encounter_listener(corona, L"ra_01_camera_ms160_C", actor_event));
    static_assert(!move_encounter_listener(city, L"ra_01_camera_ms160_C", actor_event));
    static_assert(move_encounter_listener(olympus, L"he_02_enemy_rocktitan_C", player_event));
    static_assert(move_encounter_listener(olympus, L"he_02_camera_ms070s_C", player_event));
    static_assert(!move_encounter_listener(olympus, L"he_02_camera_ms070s_C", actor_event));
    static_assert(move_encounter_listener(graveyard, L"kg_01_enemy_01_C", player_event));
    static_assert(move_encounter_listener(graveyard, L"kg_01_camera_ms011_C", player_event));
    static_assert(move_encounter_listener(islands, L"ca_02_camera_ms030_C", player_event));
    static_assert(move_encounter_listener(islands, L"ca_02_camera_ms030_C", actor_event));
    static_assert(move_encounter_listener(islands, L"ca_02_camera_ms040_C", actor_event));
    static_assert(!move_encounter_listener(islands, L"ca_02_camera_ms040_C", player_event));
    static_assert(move_encounter_listener(islands, L"ca_02_camera_ms056_C", player_event));
    static_assert(move_encounter_listener(islands, L"ca_02_camera_ms070_C", actor_event));
    static_assert(move_encounter_listener(islands, L"ca_02_camera_ms070_C", player_event));
    static_assert(move_encounter_listener(islands, L"ca_02_camera_ms300_C", player_event));
    static_assert(move_encounter_listener(ship, L"ca_03_camera_ms110_C", player_event));
    static_assert(move_encounter_listener(ship, L"ca_03_camera_ms120_C", actor_event));
    static_assert(move_encounter_listener(L"/Game/Levels/ca/ca_03/ca_03.CA_03", L"ca_03_camera_ms120_C", actor_event));
    static_assert(!move_encounter_listener(ship, L"ca_03_camera_ms120_C", player_event));
    static_assert(move_encounter_listener(L"/Game/Levels/ca/ca_05/ca_05.ca_05", L"ca_05_camera_ms020_C", player_event));
    // Only the four offered ship specials use the ship-state route. Boarding,
    // enemy-ship reactors and adjacent commands retain their own dispatch.
    for (int command = -1; command <= 255; ++command)
    {
        assert(character_reactions::special_ship_command(command) ==
               (command == 95 || command == 96 || command == 97 || command == 98));
    }
    using character_reactions::matches_reactor;
    // Prevent confusing UI reactor IDs with the unrelated player-action enum.
    assert(matches_reactor(player_action_command_value(PlayerActionCommand::TALK), 2));
    assert(matches_reactor(player_action_command_value(PlayerActionCommand::OPEN), 3));
    assert(matches_reactor(player_action_command_value(PlayerActionCommand::RESCUE), 6));
    assert(matches_reactor(player_action_command_value(PlayerActionCommand::VEHICLE), 7));
    assert(matches_reactor(player_action_command_value(PlayerActionCommand::CHECK), 4));
    assert(matches_reactor(player_action_command_value(PlayerActionCommand::TRICK), 15));
    // Shipping enum pairs from the reactor catalog, independent of command IDs.
    constexpr std::array pairs{
        std::pair{77, 2}, std::pair{78, 3}, std::pair{79, 4}, std::pair{81, 6},
        std::pair{82, 7}, std::pair{84, 9}, std::pair{88, 13}, std::pair{94, 14},
        std::pair{91, 15}, std::pair{92, 16}, std::pair{93, 17}, std::pair{100, 18},
        std::pair{102, 19}, std::pair{99, 26}, std::pair{247, 30}};
    for (int command = -1; command <= 255; ++command)
    {
        for (int reactor = 0; reactor <= 255; ++reactor)
        {
            bool expected = false;
            for (const auto& pair : pairs)
            {
                expected |= pair.first == command && pair.second == reactor;
            }
            assert(matches_reactor(command, static_cast<uint8_t>(reactor)) == expected);
        }
    }
    // Cover and combat commands must never be treated as arbitrary reactors.
    assert(!matches_reactor(player_action_command_value(PlayerActionCommand::COVERSLIDE), 15));
    assert(!matches_reactor(player_action_command_value(PlayerActionCommand::FINISH), 4));
    using character_reactions::shared_situation;
    for (auto player : {PlayerId::Aqua, PlayerId::Riku, PlayerId::Kairi, PlayerId::Roxas})
    {
        assert(shared_situation(186, player));
        assert(shared_situation(192, player));
        assert(shared_situation(208, player));
        assert(!shared_situation(127, player)); // No Sora formchange override.
        assert(!shared_situation(229, player)); // Dispel has its own owner gate.
        assert(!shared_situation(238, player)); // Aqua's native Blizzaga Board.
        assert(!shared_situation(255, player));
    }
    assert(!shared_situation(196, PlayerId::Aqua));
    assert(shared_situation(196, PlayerId::Roxas));
    assert(!shared_situation(213, PlayerId::Riku));
    assert(!shared_situation(241, PlayerId::Kairi));
    assert(!shared_situation(242, PlayerId::Kairi));
    for (int command = -1; command <= 255; ++command)
    {
        assert(!shared_situation(command, PlayerId::Sora));
        assert(!shared_situation(command, PlayerId::KingMickey));
    }
}
