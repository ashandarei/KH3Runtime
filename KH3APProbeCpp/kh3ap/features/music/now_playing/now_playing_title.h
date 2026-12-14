#pragma once
#include <algorithm>
#include <cwctype>
#include <string>
#include <string_view>
#include <utility>

namespace kh3ap {
// Asset names are stable across shuffle modes. Resolve the track actually on
// the slot, not the original world/target. Soundtrack spelling reference:
// https://www.jp.square-enix.com/music/sem/page/kh3/
inline auto catalog_song_title(std::wstring_view path) -> std::wstring_view {
    const auto separator=path.find_last_of(L"/.");
    std::wstring name{separator==path.npos?path:path.substr(separator+1)};
    std::transform(name.begin(),name.end(),name.begin(),[](wchar_t c){return std::towlower(c);});
    static constexpr std::pair<std::wstring_view,std::wstring_view> titles[]{
        {L"bgm_attraction", L"Hand in Hand -Attraction Flow Version-"},
        {L"bgm_battle_rg10", L"Forze dell'Oscurita -Xehanort-"},
        {L"bgm_battle_rg11", L"L'Eminenza Oscura I -Ansem-"},
        {L"bgm_battle_rg12", L"L'Oscurit\xe0 dell'Ignoto -Xemnas-"},
        {L"bgm_battle_rg13", L"The 13th Dilemma -Xigbar-"},
        {L"bgm_battle_rg14", L"The 13th Struggle -Luxord-"},
        {L"bgm_battle_rg15", L"The 13th Struggle -Larxene-"},
        {L"bgm_battle_rg16", L"Lord of the Castle -Marluxia-"},
        {L"bgm_battle_rg17", L"The 13th Dilemma -Sa\xefx-"},
        {L"bgm_battle_rg18", L"Dismiss -Terra-Xehanort-"},
        {L"bgm_battle_rg19", L"Forze Del Male -Dark Riku-"},
        {L"bgm_battle_rg20", L"Enter the Darkness"},
        {L"bgm_battle_rg21", L"L'Impeto Oscuro -Young Xehanort-"},
        {L"bgm_battle_rg22", L"Vector to the Heavens -Xion-"},
        {L"bgm_battle_yozora", L"Nachtfl\u00fcgel"},
        {L"bgm_bt902_battle", L"Edge of Existence"},
        {L"bgm_bx557_battle", L"Sinister Shadows"},
        {L"bgm_bx559_battle", L"Sinister Shadows"},
        {L"bgm_bx562_battle", L"Eye of the Storm"},
        {L"bgm_bx_battle", L"Robot Overdrive"},
        {L"bgm_bx_field", L"AR -Augmented Rhythm-"},
        {L"bgm_bx_field_2", L"Heroes' Gathering"},
        {L"bgm_ca406_battle", L"Vim and Vigor"},
        {L"bgm_ca412_battle", L"The Corrupted"},
        {L"bgm_ca416_battle", L"The Corrupted"},
        {L"bgm_ca_battle", L"Flags of Fury"},
        {L"bgm_ca_battle_2", L"Flags of Fury -Leviathan Awakened-"},
        {L"bgm_ca_field", L"A Pirate's Adventure"},
        {L"bgm_ca_field_2", L"Winds of Fate"},
        {L"bgm_ca_field_3", L"A Pirate's Freedom"},
        {L"bgm_chu_bat_boss_1", L"Skyward Striker"},
        // Short cooking cues without separate album titles.
        {L"bgm_cook_first", L"Le Grand Bistrot - Cooking"},
        {L"bgm_cook_jojo_first", L"Le Grand Bistrot - Cooking (Variation)"},
        {L"bgm_cook_menu", L"The Little Chef"},
        {L"bgm_dis_bat_boss_2", L"No Surrender!"},
        {L"bgm_dp653_battle", L"Enter the Darkness"},
        {L"bgm_dw152_battle", L"Hunter of the Dark"},
        {L"bgm_dw601_battle", L"Wave of Darkness I"},
        {L"bgm_dw602_battle", L"Aqua -Dark Dive-"},
        {L"bgm_ew751_cut", L"Stranded Beyond"},
        {L"bgm_ew_battle", L"Edge of Existence"},
        {L"bgm_ew_field", L"Scala ad Caelum"},
        {L"bgm_field_rg03", L"Cavern of Remembrance"},
        {L"bgm_flashtracer", L"Flash Tracer"},
        {L"bgm_fz457_mission", L"Apprehension"},
        {L"bgm_fz465a_battle", L"No Surrender!"},
        {L"bgm_fz_battle", L"Miracle on Ice"},
        {L"bgm_fz_battle_2", L"Miracle on Ice -Eternal Winter-"},
        {L"bgm_fz_field", L"Frozen Wonderland"},
        {L"bgm_fz_field_2", L"Frozen Wonderland -Eternal Winter-"},
        {L"bgm_gumi_battle", L"Engage!"},
        {L"bgm_gumi_battle_2", L"Lock, Load, and Blast!"},
        {L"bgm_gumi_edit", L"Shipmeisters' Shanty"},
        {L"bgm_gumi_field_1", L"First Flight"},
        {L"bgm_gumi_field_2", L"Star Explorer"},
        {L"bgm_gumi_field_3", L"The Star Fortress"},
        {L"bgm_han_bat_boss_1", L"Titanic Clash"},
        {L"bgm_han_bat_boss_ca", L"Titanic Clash"},
        {L"bgm_han_bat_boss_ca_2", L"Eye of the Storm"},
        {L"bgm_han_mission_1", L"Sky High Slider"},
        {L"bgm_han_mission_2", L"Zero Hour -The Chase-"},
        {L"bgm_han_mission_3", L"Go! Go! Rumble Racer"},
        {L"bgm_he110_battle", L"Vim and Vigor"},
        {L"bgm_he115_battle", L"Go for It! -Into the Clouds-"},
        {L"bgm_he116_battle_1", L"Titanic Clash"},
        {L"bgm_he116_battle_2", L"Titanic Clash"},
        {L"bgm_he_battle", L"Hero's Fanfare"},
        {L"bgm_he_battle_2", L"Go for It! -Into the Clouds-"},
        {L"bgm_he_field", L"Olympus Coliseum -The Shining Summit-"},
        {L"bgm_he_field_2", L"Mount Olympus"},
        {L"bgm_hless_bat_boss_1", L"Anger Unchained"},
        // This and the three XIII boss slots share the same tres_dummy_boss recording.
        {L"bgm_hless_bat_boss_2", L"Boss Battle"},
        {L"bgm_kg701_battle", L"Sinister Shadows"},
        {L"bgm_kg852a_battle", L"Wave of Darkness I & II"},
        {L"bgm_kg852b_battle", L"Rise of the Union"},
        {L"bgm_kg856_battle", L"Forze del Male"},
        {L"bgm_kg857_battle", L"The 13th Dilemma"},
        {L"bgm_kg861_battle", L"Lord of the Castle"},
        {L"bgm_kg867_battle", L"Dawn of Hope"},
        {L"bgm_kg867_battle_2", L"Dawn of Hope"},
        {L"bgm_kg871_battle", L"A Fight to the Death"},
        {L"bgm_kg872_battle", L"Hearts as One"},
        {L"bgm_kg874_battle", L"Forza Finale"},
        {L"bgm_kg874_battle_re", L"Forza Finale"},
        {L"bgm_kg_battlearead1", L"Hearts as One"},
        {L"bgm_kg_field", L"Graveyard Labyrinth"},
        {L"bgm_kg_xiii_a1_battle", L"Forze del Male"},
        {L"bgm_kg_xiii_a2_battle", L"The 13th Dilemma"},
        {L"bgm_kg_xiii_b1_battle", L"The 13th Struggle"},
        {L"bgm_kg_xiii_b2_battle", L"Lord of the Castle"},
        {L"bgm_kg_xiii_b3_battle", L"Lord of the Castle"},
        {L"bgm_kg_xiii_c_battle", L"Enter the Darkness"},
        {L"bgm_link_ariel", L"An Adventure in Atlantica -Link Version-"},
        {L"bgm_link_dream", L"Dream Eaters -Link Version-"},
        {L"bgm_link_ralph", L"8Bit Smasher -Link Version-"},
        {L"bgm_link_simba", L"Savannah Pride -Link Version-"},
        {L"bgm_link_stitch", L"M\u00e1kaukau? -Link Version-"},
        {L"bgm_lsi_menu", L"Pixel Hero"},
        {L"bgm_mi352_battle", L"Monster Smash!"},
        {L"bgm_mi371_battle", L"Unforgettable"},
        {L"bgm_mi_battle", L"Monster Smash!"},
        {L"bgm_mi_battle_2", L"Monster Smash! -Code 72-16-"},
        {L"bgm_mi_field", L"Monstropolis Now"},
        {L"bgm_mi_field_2", L"Monstropolis Now -Code 72-16-"},
        {L"bgm_mountcurling", L"Go! Go! Rumble Racer"},
        {L"bgm_poo_field", L"Winnie the Pooh"},
        {L"bgm_poo_mini", L"Bounce-O-Rama"},
        {L"bgm_portal_battle_1", L"Skyward Striker"},
        {L"bgm_portal_battle_2", L"Eye of the Storm"},
        {L"bgm_portal_battle_3", L"Anger Unchained"},
        {L"bgm_pudding_battle", L"Flantastic Fight"},
        {L"bgm_pudding_camera", L"Say Cheese!"},
        {L"bgm_pudding_he", L"Go! Go! Rumble Racer -Pudding Grand Prix-"},
        {L"bgm_ra310_battle", L"Tension Rising -Reaper's Revenge-"},
        {L"bgm_ra316_2_battle", L"Tension Rising -Reaper's Revenge-"},
        {L"bgm_ra320_battle", L"Tension Rising -Reaper's Revenge-"},
        {L"bgm_ra321_battle", L"Tension Rising -Reaper's Revenge-"},
        {L"bgm_ra323_battle", L"Anger Unchained"},
        {L"bgm_ra_battle", L"Swingin' Free"},
        {L"bgm_ra_battle_2", L"Swingin' Free -Into the Forest Deep-"},
        {L"bgm_ra_field", L"Happy Hair Day"},
        {L"bgm_ra_field_2", L"Happy Hair Day -Into the Forest Deep-"},
        {L"bgm_rocktitan_battle", L"The Deep End -Rock Titan's Rage-"},
        {L"bgm_shrouding_battle", L"Shrouding Dark Cloud -Gigas Blast-"},
        {L"bgm_theafter_field", L"The Afternoon Streets"},
        {L"bgm_ts261_battle", L"Tension Rising -Angelic Amber-"},
        {L"bgm_ts267_battle", L"Shrouding Dark Cloud -Gigas Blast-"},
        {L"bgm_ts_battle", L"Toy Box Jam"},
        {L"bgm_ts_field", L"You've Got a Friend in Me"},
        {L"bgm_tt202_battle", L"Wave of Darkness I"},
        {L"bgm_tt208_battle", L"Night of Fate"},
        {L"bgm_workingt", L"Working Together"},
        {L"bgm_world_field", L"Sky of Wonder"},
        {L"bgm_xeha_bat__boss_1", L"Replicas"},
        {L"bgm_xeha_bat__boss_2", L"Critical Crossroad"},
        {L"bgm_xeha_bat__boss_3", L"Dark Domination"},
        {L"bgm_xiii_bat_boss_1", L"Boss Battle"},
        {L"bgm_xiii_bat_boss_2", L"Boss Battle"},
        {L"bgm_xiii_bat_boss_3", L"Boss Battle"},
    };
    for (const auto& [key, title] : titles) {
        if (name == key) return title;
    }
    return {};
}

inline auto native_song_title(std::wstring_view path) -> std::wstring {
    if (const auto title = catalog_song_title(path); !title.empty()) {
        return std::wstring{title};
    }
    // Preserve the original case and numbers for unlisted cutscene cues.
    const auto separator = path.find_last_of(L"/.");
    std::wstring name{separator == path.npos ? path : path.substr(separator + 1)};
    if (name.starts_with(L"BGM_") || name.starts_with(L"bgm_")) name.erase(0, 4);
    std::replace(name.begin(), name.end(), L'_', L' ');
    return name;
}
}
