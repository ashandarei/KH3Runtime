#include "kh3ap/features/party/party_tree_cleanup.h"
#include <array>
#include <cassert>
#include <optional>

int main()
{
    using namespace kh3ap::party_tree;

    // Steam 2.1.1 GoA -> dw_21. Three nodes, four saved entries, only the
    // last still had instance memory after StopTree. Addresses are stand-ins.
    InstanceArrays arrays{{1, 0, 4}, {2, 4, 4}, {3, 3, 4}};
    KnownInstance tail{4, 5, {6, 3, 8}, {7, 390, 448}, 3};
    std::array<ActiveInstance, 4> active{};
    for (uint8_t i = 0; i < active.size(); ++i)
    {
        active[i].id = i;
        active[i].root = 10 + i;
    }
    const auto stale = [&] {
        return stale_tail(arrays, tail,
                          [&](int i) { return std::optional{active.at(i)}; },
                          [](uintptr_t root) { return root != 5; });
    };
    assert(stale());
    arrays.stack.count = 3; // before StopTree, while following Sora
    assert(stale());
    assert(!stale_tail(arrays, tail, [](int) { return std::optional<ActiveInstance>{}; },
                       [](uintptr_t) { return false; }));
    arrays.stack.count = 4;
    assert(!stale()); // active ID, even if it has a newer root
    arrays.stack.count = 3;
    active[2].root = tail.root;
    assert(!stale());
    active[2].root = 12;
    tail.root = 8;
    assert(!stale()); // valid dormant entry
    tail.root = 5;
    tail.first_node = 2;
    assert(!stale()); // instantiated nodes still need lifecycle callbacks
    tail.first_node = 3;
    tail.memory.count = 0;
    assert(!stale());
    tail.memory.count = 449;
    assert(!stale());
    tail.memory.count = 390;
    arrays.known.count = 5;
    assert(!stale());
    arrays.known.count = 1;
    arrays.stack.count = 0;
    assert(!stale()); // never discard the top-level tree
}
