#include <Unreal/Runtime.hpp>
namespace RC::Unreal
{
    using UObjectBase = UObject;
}
#include "kh3ap/features/ingredients/ingredient_marker_roster.h"
#include <cassert>

using namespace RC::Unreal;
using namespace kh3ap;

auto kh3ap::make_uobject_weak(UObject* object) -> FWeakObjectPtr
{
    FWeakObjectPtr weak;
    if (is_uobject_valid_fast(object))
    {
        weak = object;
    }
    return weak;
}

int main()
{
    IngredientMarkerGroups groups;
    auto spot = groups.add(L"spot", false);
    auto duplicate = groups.add(L"spot", false);
    auto collected = groups.add(L"previously collected", true);
    groups.begin_snapshot();
    assert(groups.available(spot) && groups.available(duplicate));
    assert(!groups.available(collected));
    groups.shown(duplicate);
    assert(!groups.available(spot));
    groups.begin_snapshot();
    assert(groups.available(spot));
    groups.collect(L"spot");
    groups.begin_snapshot();
    assert(!groups.available(spot) && !groups.available(duplicate));
    groups.clear();
    assert(groups.available(groups.add(L"spot", false)));

    UObject first, second, delayed, cancelled, replacement;
    auto& slots = UObjectArray::items;
    for (auto* actor : {&first, &second, &delayed, &cancelled})
    {
        actor->index = UObjectArray::GetNumElements();
        slots.push_back({actor});
    }
    IngredientMarkerRoster roster;
    auto snapshot = roster.changes_since(UINT64_MAX);
    assert(snapshot && snapshot->actors.empty());
    roster.created(&second);
    roster.created(&first);
    roster.created(&second);
    snapshot = roster.changes_since(snapshot->revision);
    assert(snapshot && snapshot->actors == (std::vector<UObject*>{&first, &second}));

    // Neither duplicate events nor ordinary reads should walk the live actors.
    roster.created(&first);
    FWeakObjectPtr::get_calls = 0;
    for (int i = 0; i < 10000; ++i)
    {
        assert(!roster.changes_since(snapshot->revision));
    }
    assert(FWeakObjectPtr::get_calls == 0);

    delayed.flags = RF_NeedPostLoad;
    roster.created(&delayed);
    roster.created(&cancelled);
    roster.deleted(&cancelled);
    assert(!roster.changes_since(snapshot->revision));
    assert(FWeakObjectPtr::get_calls == 0);
    delayed.flags = 0;
    slots[delayed.index].serial = 0;
    assert(!roster.changes_since(snapshot->revision));
    slots[delayed.index].serial = 2;
    snapshot = roster.changes_since(snapshot->revision);
    assert(snapshot && snapshot->actors.size() == 3 && snapshot->actors.back() == &delayed);

    // A pending slot can be reused before the next visible-map update.
    roster.created(&cancelled);
    replacement.index = cancelled.index;
    slots[replacement.index] = {&replacement, true, 2};
    assert(!roster.changes_since(snapshot->revision));
    roster.deleted(&second);
    snapshot = roster.changes_since(snapshot->revision);
    assert(snapshot && snapshot->actors == (std::vector<UObject*>{&first, &delayed}));

    // A new pawn requests a fresh view even with an unchanged revision.
    auto bootstrap = roster.changes_since(UINT64_MAX);
    assert(bootstrap && bootstrap->actors == snapshot->actors);
    ++slots[first.index].serial;
    roster.deleted(&delayed);
    snapshot = roster.changes_since(snapshot->revision);
    assert(snapshot && snapshot->actors.empty());
    roster.created(&replacement);
    roster.clear();
    snapshot = roster.changes_since(snapshot->revision);
    assert(snapshot && snapshot->actors.empty());
    assert(!roster.changes_since(snapshot->revision));
}
