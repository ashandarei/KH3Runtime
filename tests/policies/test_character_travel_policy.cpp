#include "kh3ap/features/player/characters/character_travel_policy.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>

int main()
{
    using kh3ap::character_swap::final_world_requires_native_player;
    static_assert(final_world_requires_native_player(L"/Game/Levels/ew/ew_01/ew_01.ew_01"));
    static_assert(final_world_requires_native_player(L"/Game/Levels/ew/ew_02/ew_02.ew_02"));
    static_assert(final_world_requires_native_player(L"/Game/Levels/ew/ew_28/ew_28.ew_28"));
    static_assert(final_world_requires_native_player(L"/Game/Levels/ew_DLC/ew_04/ew_04.ew_04"));
    static_assert(!final_world_requires_native_player(L"/Game/Levels/kg/kg_01/kg_01.kg_01"));
    static_assert(!final_world_requires_native_player(L"/Game/Cutscene/Localization/ja/ew/cutscene_ew02_ew752"));
    using kh3ap::character_swap::is_tornado_freefall_cinematic;
    constexpr auto tornado = L"/Game/Levels/he/he_06/he_06.HE_06";
    constexpr auto dive_movie = L"/Game/Levels/he/he_06/umap/he_06_camera_ms130."
                                L"he_06_camera_ms130:PersistentLevel.ms130m";
    assert(is_tornado_freefall_cinematic(tornado, dive_movie));
    assert(!is_tornado_freefall_cinematic(tornado, L"ms130"));
    assert(!is_tornado_freefall_cinematic(tornado,
        L"/Game/Levels/he/he_06/umap/he_06_camera_ms130.he_06_camera_ms130:PersistentLevel.ms130s"));
    assert(!is_tornado_freefall_cinematic(L"/Game/Levels/he/he_03/he_03.he_03", dive_movie));
    using kh3ap::character_swap::can_prepare_arrival_under_cover;
    constexpr auto outside = L"/Game/Levels/he/he_02/he_02.he_02";
    assert(can_prepare_arrival_under_cover(outside, true, true));
    assert(can_prepare_arrival_under_cover(L"/Game/Levels/he/he_03/he_03.he_03", true, true));
    assert(can_prepare_arrival_under_cover(L"/Game/Levels/ts/ts_01/ts_01.ts_01", true, true));
    assert(can_prepare_arrival_under_cover(L"/Game/Levels/mi/mi_01/mi_01.mi_01", true, true));
    assert(can_prepare_arrival_under_cover(L"/Game/Levels/kg/kg_02/kg_02.kg_02", true, true));
    assert(can_prepare_arrival_under_cover(L"/Game/Maps/GardenOfAssemblage/umap/GoA_01.GoA_01", true, true));
    assert(!can_prepare_arrival_under_cover(outside, false, true));
    assert(!can_prepare_arrival_under_cover(outside, true, false));
    constexpr auto caribbean = L"/Game/Levels/ca/ca_01/ca_01.ca_01";
    assert(can_prepare_arrival_under_cover(caribbean, true, true));
    assert(!can_prepare_arrival_under_cover(L"/Game/Levels/bt_DLC/bt_51/bt_51.BT_51", true, true));
    constexpr auto tutorial = L"/Game/Levels/ew_DLC/ew_04/ew_04.ew_04";
    assert(!can_prepare_arrival_under_cover(tutorial, true, true));
    using kh3ap::character_swap::requires_native_story_handoff;
    constexpr auto mirror_scene = L"/Game/Levels/ew_DLC/ew_04/umap/ew_04_camera_ms060."
                                  L"ew_04_camera_ms060:PersistentLevel.ms060r";
    assert(requires_native_story_handoff(tutorial, mirror_scene));
    assert(!requires_native_story_handoff(outside, mirror_scene));
    assert(!requires_native_story_handoff(tutorial, L"ms060r"));
    constexpr auto ship_movie = L"/Game/Cutscene/Localization/ja/ca/cutscene_ca01_ca414."
                                L"cutscene_ca01_ca414:PersistentLevel.ca414";
    assert(requires_native_story_handoff(caribbean, ship_movie));
    assert(!requires_native_story_handoff(outside, ship_movie));
    assert(!requires_native_story_handoff(caribbean, L"ca414"));
    using kh3ap::character_swap::is_caribbean_boarding_retry;
    constexpr auto high_seas = L"/Game/Levels/ca/ca_02/ca_02.ca_02";
    constexpr auto boarding_movie = L"/Game/Levels/ca/ca_02/umap/ca_02_camera_ms070."
                                    L"ca_02_camera_ms070:PersistentLevel.ms070_Ride_Retry";
    assert(is_caribbean_boarding_retry(high_seas, L"ca_02_Lv_Retry_06"));
    assert(is_caribbean_boarding_retry(high_seas, L"TGS_ca_02_Lv_Retry_06"));
    assert(!is_caribbean_boarding_retry(high_seas, L"ca_02_Lv_Retry_05"));
    assert(!is_caribbean_boarding_retry(caribbean, L"ca_02_Lv_Retry_06"));
    assert(!requires_native_story_handoff(high_seas, boarding_movie));
    using kh3ap::character_swap::is_below_caribbean_boarding_start;
    assert(is_below_caribbean_boarding_start(-19.0f, 21.0f, -1184.0f));
    assert(!is_below_caribbean_boarding_start(-19.0f, 21.0f, 3.0f));
    assert(!is_below_caribbean_boarding_start(-350.0f, 21.0f, -1184.0f));
    assert(can_prepare_arrival_under_cover(L"/Game/Levels/ca/ca_02/ca_02.ca_02", true, true));
    assert(can_prepare_arrival_under_cover(L"/Game/Levels/ca/ca_03/ca_03.ca_03", true, true));
    assert(!can_prepare_arrival_under_cover(caribbean, false, true));
    assert(!can_prepare_arrival_under_cover(caribbean, true, false));
    assert(!can_prepare_arrival_under_cover(L"/Game/Levels/kg_DLC/kg_05/kg_05.kg_05", true, true));
    assert(!can_prepare_arrival_under_cover(L"/Game/Levels/wm/wm_01/wm_01.wm_01", true, true));
    assert(!can_prepare_arrival_under_cover(L"/Game/Levels/gm/gm_01/gm_01.gm_01", true, true));
    assert(!can_prepare_arrival_under_cover(L"/Game/Cutscene/Localization/ja/he/cutscene_he03_he107", true, true));
    assert(!can_prepare_arrival_under_cover(L"/Game/Maps/Title.Title", true, true));
    assert(!can_prepare_arrival_under_cover(L"", true, true));
    using kh3ap::character_swap::travel_adoption_is_current;
    assert(travel_adoption_is_current(true, true, 16, 16));
    assert(!travel_adoption_is_current(false, true, 16, 16));
    assert(!travel_adoption_is_current(true, false, 16, 16));
    assert(!travel_adoption_is_current(true, true, 0, 16));
    assert(!travel_adoption_is_current(true, true, -1, -1));
    using kh3ap::character_swap::travel_target_after_swap;
    using kh3ap::character_swap::is_scream_strike_exit_cinematic;
    constexpr auto door_vault = L"/Game/Levels/mi/mi_04/mi_04.mi_04";
    constexpr auto scream_exit = L"/Game/Cutscene/Localization/ja/mi/cutscene_mi04_mi358."
                                 L"cutscene_mi04_mi358:PersistentLevel.mi358";
    assert(is_scream_strike_exit_cinematic(door_vault, scream_exit));
    assert(!is_scream_strike_exit_cinematic(outside, scream_exit));
    assert(!is_scream_strike_exit_cinematic(door_vault, L"mi358"));
    assert(!is_scream_strike_exit_cinematic(door_vault,
        L"/Game/Cutscene/Localization/ja/mi/cutscene_mi04_mi357."
        L"cutscene_mi04_mi357:PersistentLevel.mi357"));
    assert(!is_scream_strike_exit_cinematic(door_vault,
        L"/Game/Cutscene/Localization/ja/mi/cutscene_mi04_mi358."
        L"cutscene_mi04_mi358:PersistentLevel.cutscene_mi04_mi358_C_0"));
    using kh3ap::character_swap::is_remind_maze_exit_cinematic;
    constexpr auto remind_skein = L"/Game/Levels/kg_DLC/kg_05/kg_05.kg_05";
    constexpr auto area_d_exit =
        L"/Game/Levels/kg/kg_02/umap/kg_02_camera_ms081.kg_02_camera_ms081:PersistentLevel.ms081_C-D";
    constexpr auto area_e_exit =
        L"/Game/Levels/kg/kg_02/umap/kg_02_camera_ms081.kg_02_camera_ms081:PersistentLevel.ms081_C-E";
    constexpr auto saix_exit =
        L"/Game/Levels/kg/kg_02/umap/kg_02_camera_ms091.kg_02_camera_ms091:PersistentLevel.ms091_D-E";
    assert(is_remind_maze_exit_cinematic(remind_skein, area_d_exit));
    assert(is_remind_maze_exit_cinematic(remind_skein, saix_exit));
    assert(!is_remind_maze_exit_cinematic(remind_skein, area_e_exit));
    assert(!is_remind_maze_exit_cinematic(L"/Game/Levels/kg/kg_02/kg_02.kg_02", area_d_exit));
    assert(!is_remind_maze_exit_cinematic(L"/Game/Levels/kg/kg_02/kg_02.kg_02", saix_exit));
    assert(!is_remind_maze_exit_cinematic(remind_skein, L"ms081_C-D"));
    assert(!is_remind_maze_exit_cinematic(remind_skein, L"ms091_D-E"));
    using kh3ap::character_swap::is_kg_area_b_camera;
    using kh3ap::character_swap::is_kg_area_b_movie;
    constexpr auto skein = L"/Game/Levels/kg/kg_02/kg_02.kg_02";
    constexpr auto phase_three = L"/Game/Levels/kg/kg_02/umap/kg_02_camera_ms060."
                                 L"kg_02_camera_ms060:PersistentLevel.ms060_Phase3_Short";
    assert(is_kg_area_b_camera(skein, phase_three));
    assert(!is_kg_area_b_camera(remind_skein, phase_three));
    assert(is_kg_area_b_camera(skein,
        L"/Game/Levels/kg/kg_02/umap/kg_02_camera_ms060."
        L"kg_02_camera_ms060:PersistentLevel.ms060_Phase3_Retry_2"));
    assert(!is_kg_area_b_camera(skein,
        L"/Game/Levels/kg/kg_02/umap/kg_02_camera_ms050."
        L"kg_02_camera_ms050:PersistentLevel.ms050_Phase3_Short"));
    constexpr auto luxord_movie = L"/Game/Cutscene/Localization/ja/kg/cutscene_kg02_kg863."
                                  L"cutscene_kg02_kg863:PersistentLevel.kg863";
    assert(is_kg_area_b_movie(skein, luxord_movie));
    assert(!is_kg_area_b_movie(remind_skein, luxord_movie));
    assert(!is_kg_area_b_movie(skein,
        L"/Game/Cutscene/Localization/ja/kg/cutscene_kg02_kg851."
        L"cutscene_kg02_kg851:PersistentLevel.kg851"));
    using kh3ap::character_swap::collapse_sora_role_is_inactive;
    constexpr auto thebes = L"/Game/Levels/he/he_03/he_03.he_03";
    constexpr auto collapse_one = L"/Game/Levels/he/he_03/umap/he_03_camera_ms024s."
                                 L"he_03_camera_ms024s:PersistentLevel.ms024s_01";
    constexpr auto collapse_two = L"/Game/Levels/he/he_03/umap/he_03_camera_ms024s."
                                 L"he_03_camera_ms024s:PersistentLevel.ms024s_02";
    assert(collapse_sora_role_is_inactive(thebes, collapse_one, 2, 2));
    assert(collapse_sora_role_is_inactive(thebes, collapse_two, 1, 1));
    assert(!collapse_sora_role_is_inactive(thebes, collapse_one, 2, 1));
    assert(!collapse_sora_role_is_inactive(thebes, collapse_one, 2, 0));
    assert(!collapse_sora_role_is_inactive(thebes, collapse_one, 0, 0));
    assert(!collapse_sora_role_is_inactive(thebes, collapse_one, 1, 2));
    assert(!collapse_sora_role_is_inactive(thebes, L"ms024s_01", 2, 2));
    assert(!collapse_sora_role_is_inactive(remind_skein, collapse_one, 2, 2));
    assert(!collapse_sora_role_is_inactive(thebes,
        L"/Game/Cutscene/Localization/ja/he/cutscene_he03_he107.cutscene_he03_he107:PersistentLevel.he107", 2, 2));
    int intent = travel_target_after_swap(-1, 16, 0, false);
    assert(intent == 16);
    // A native cinematic Sora handoff must not undo the player's choice.
    intent = travel_target_after_swap(intent, 2, 2, true);
    assert(intent == 16);
    intent = travel_target_after_swap(intent, 16, 2, true);
    assert(intent == 16);
    // An explicit return button does cancel automatic restoration.
    intent = travel_target_after_swap(intent, 2, 2, false);
    assert(intent == -1);
    assert(travel_target_after_swap(-1, 2, 2, true) == -1);
    assert(travel_target_after_swap(16, 17, 0, false) == 17);
    assert(travel_target_after_swap(-1, 10, 3, false) == 10);
}
