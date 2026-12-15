#include "kh3ap/features/kh02/combat/kh02_enemy_audio_policy.h"
#include <algorithm>
#include <cassert>
#include <limits>

int main()
{
    using namespace kh3ap::kh02_enemy_audio;
    static_assert(fluttering.size() == 16 && flame_core.size() == 27);
    assert(std::ranges::is_sorted(fluttering) && std::ranges::adjacent_find(fluttering) == fluttering.end());
    assert(std::ranges::is_sorted(flame_core) && std::ranges::adjacent_find(flame_core) == flame_core.end());
    assert(std::ranges::find(flame_core, 44) == flame_core.end());
    assert(cue_path(L"00407", fluttering.front()) == L"/Game/Zound/SE/enemy/00407/se00407_001.se00407_001");
    assert(cue_path(L"00415", flame_core.back()) == L"/Game/Zound/SE/enemy/00415/se00415_055.se00415_055");

    float normal = 1.f;
    float quiet = 0.5f;
    assert(reduce_volume(normal) && normal == 0.5f);
    assert(reduce_volume(quiet) && quiet == 0.25f);
    for (auto value : {0.f, -1.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
    {
        assert(!reduce_volume(value));
    }
}
