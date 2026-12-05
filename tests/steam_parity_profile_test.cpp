#define NOMINMAX
#include <Windows.h>
#include "kh3ap/core/platform/steam_parity_profile.h"
#include "kh3ap/features/enemies/bosses/vanitas_clone_burst_profile.h"
#include "kh3ap/features/grants/fast_deathlink_profile.h"
#include <cassert>
#include <cstring>
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>
using namespace kh3ap;

static void verify_game_over_and_clone_burst(const std::vector<uint8_t>& image,
                                            const IMAGE_NT_HEADERS64& pe) {
    const auto build = native_build::identify(pe.FileHeader.TimeDateStamp, pe.OptionalHeader.SizeOfImage);
    const auto* game_over = fast_deathlink::game_over_profile(build);
    assert(game_over && game_over->matches(image.data()));

    // The two fade setters have the same prologue. Verify their semantic order
    // in the actual screen-effects vtable as well as their command writes.
    const uintptr_t vtable = build == native_build::Build::Steam ? 0x6a26ba8 : 0x7c228b8;
    uint64_t slots[2];
    std::memcpy(slots, image.data() + vtable + 0x340, sizeof(slots));
    assert(slots[0] == pe.OptionalHeader.ImageBase + game_over->fade_out);
    assert(slots[1] == pe.OptionalHeader.ImageBase + game_over->fade_in);
    auto reversed = *game_over;
    std::swap(reversed.fade_out, reversed.fade_in);
    assert(!reversed.matches(image.data()));

    const auto* sites = vanitas_clone_burst::center_sites(build);
    assert(sites);
    for (const auto& site : *sites) {
        assert(site.matches(image.data()));
    }
}

int main(int argc,char** argv) {
    static_assert(!fast_deathlink::game_over_profile(native_build::Build::Unsupported));
    static_assert(!vanitas_clone_burst::center_sites(native_build::Build::Unsupported));
    assert(!steam_parity_native_profile(0,0));
    assert(!steam_parity_native_profile(0x66743f34,0xaebf000));
    assert(!steam_parity_native_profile(0x60547d11,0xa969000));
    assert(steam_parity_native_profile(0x60547d11,0xaebf000));
    assert(steam_parity_native_profile(0x66743f34,0xa969000));
    for(int arg=1;arg<argc;++arg) {
        std::ifstream file(argv[arg],std::ios::binary);assert(file);
        std::vector<uint8_t> disk{std::istreambuf_iterator<char>{file},{}};
        const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(disk.data());assert(dos->e_magic==IMAGE_DOS_SIGNATURE);
        const auto* pe=reinterpret_cast<const IMAGE_NT_HEADERS64*>(disk.data()+dos->e_lfanew);
        const auto* profile=steam_parity_native_profile(pe->FileHeader.TimeDateStamp,pe->OptionalHeader.SizeOfImage);assert(profile);
        std::vector<uint8_t> image(pe->OptionalHeader.SizeOfImage);
        const auto* sections=IMAGE_FIRST_SECTION(pe);
        for(unsigned i=0;i<pe->FileHeader.NumberOfSections;++i) {
            const auto& section=sections[i];assert(section.PointerToRawData+section.SizeOfRawData<=disk.size());
            assert(section.VirtualAddress+section.SizeOfRawData<=image.size());
            std::memcpy(image.data()+section.VirtualAddress,disk.data()+section.PointerToRawData,section.SizeOfRawData);
        }
        verify_game_over_and_clone_burst(image, *pe);
        for(const auto& site:{profile->adversary_writer,profile->adversary_store,profile->save_accessor,
                profile->counter_layout,profile->cuisine_query,profile->minimap_select,profile->minimap_compare}) {
            assert(site.rva+site.bytes.size()<image.size());
            assert(!std::memcmp(image.data()+site.rva,site.bytes.data(),site.bytes.size()));
        }
        const auto& directory=pe->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
        const auto* entries=reinterpret_cast<const RUNTIME_FUNCTION*>(image.data()+directory.VirtualAddress);
        bool found=false;
        for(unsigned i=0;i<directory.Size/sizeof(RUNTIME_FUNCTION);++i)
            if(entries[i].BeginAddress==profile->minimap_select.rva) {
                assert(entries[i].EndAddress==profile->minimap_end);found=true;
            }
        assert(found);
    }
}
