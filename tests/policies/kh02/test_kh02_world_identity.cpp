#include "kh3ap/features/kh02/core/kh02_world_identity.h"
#include <cassert>
#include <string>

int main()
{
    using kh3ap::kh02_world_identity::mirror_room;
    using kh3ap::kh02_world_identity::story_host;
    const auto castle = story_host(L"/Game/Maps/APKH02CastleTown/APKH02CastleTown.APKH02CastleTown");
    assert(castle.area == 2 && castle.castle() && !castle.mirror());
    assert(castle.uses_arrival_cover() && castle.allows_save(false, true));
    assert(!castle.records_visit(true, false));
    assert(castle.records_visit(true, true) && castle.records_visit(false, false));

    const auto hub = story_host(L"/Game/Maps/APKH02WorldWithin/APKH02WorldWithin.APKH02WorldWithin");
    assert(hub.area == 3 && !hub.castle() && hub.mirror());
    assert(hub.uses_arrival_cover() && hub.allows_save(false, false));
    assert(hub.records_visit(true, false));

    for (const auto* other : {L"", L"/Game/Maps/GardenOfAssemblage/umap/GoA_01.GoA_01",
                              L"/Game/Maps/APKH02CastleTown/APKH02CastleTown.APKH02CastleTown:PersistentLevel.Actor",
                              L"/Game/Maps/APKH02WorldWithin/APKH02WorldWithin.APKH02WorldWithin_0"})
    {
        const auto unknown = story_host(other);
        assert(!unknown.castle() && !unknown.mirror() && !unknown.uses_arrival_cover());
        assert(!unknown.records_visit(false, true) && !unknown.allows_save(true, false));
    }

    for (const auto& room : kh02mirror_metadata::rooms)
    {
        const std::wstring world = std::wstring(room.package) + L"." + room.name;
        assert(mirror_room(world) == &room);
        const auto host = story_host(world);
        assert(host.area == room.area && host.mirror() && !host.castle());
        assert(!host.allows_save(false, false) && !host.allows_save(true, true));
        assert(story_host(world + L":PersistentLevel.Actor_0").area == 0);
        // Phantom and Destiny Islands bypass the arrival cover. Challenge rooms
        // support saves without granting a visit. Transition and epilogue do neither.
        const bool cover = room.area == 4 || room.area == 5 || room.area == 6 || room.area == 8 || room.area == 9;
        const bool visit = cover || room.area == 7 || room.area == 10;
        const bool save = visit || room.area == 11 || room.area == 12;
        assert(host.uses_arrival_cover() == cover);
        assert(host.records_visit(false, true) == visit);
        assert(host.allows_save(true, false) == save);

        assert(mirror_room(room.package) == nullptr);
        assert(mirror_room(world + L":PersistentLevel.Actor_0") == nullptr);
        assert(mirror_room(world + L"_0") == nullptr);
        assert(mirror_room(L"prefix" + world) == nullptr);
        assert(mirror_room(std::wstring(room.package) + L"/" + room.name) == nullptr);
        assert(mirror_room(std::wstring(room.package) + L".OtherWorld") == nullptr);
        assert(mirror_room(std::wstring_view(world).substr(0, world.size() - 1)) == nullptr);
    }
    assert(mirror_room(L"") == nullptr);
    assert(mirror_room(L"/Game/Maps/GardenOfAssemblage/umap/GoA_01.GoA_01") == nullptr);
    assert(mirror_room(L"/Game/Maps/APKH02CastleTown/APKH02CastleTown.APKH02CastleTown") == nullptr);
    assert(mirror_room(L"/Game/Maps/APKH02WorldWithin/APKH02WorldWithin.APKH02WorldWithin") == nullptr);
}
