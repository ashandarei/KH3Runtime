#pragma once

#include <cstddef>
#include <cstdint>

namespace kh3ap::party_tree
{
    void install_cleanup_guard();

    // Shipping KH3 4.17 layout, relative to the reflected NodeInstances array.
    struct ArrayHeader
    {
        uintptr_t data;
        int32_t count;
        int32_t capacity;

        bool valid(int32_t limit) const
        {
            return count >= 0 && count <= capacity && capacity <= limit && (!capacity || data != 0);
        }
    };

    struct InstanceArrays
    {
        ArrayHeader stack;
        ArrayHeader known;
        ArrayHeader nodes;

        bool valid() const
        {
            return stack.valid(64) && known.valid(512) && nodes.valid(65536) &&
                   stack.count <= known.count && known.count > 1 && known.count <= 255;
        }
    };

    struct KnownInstance
    {
        uintptr_t tree;
        uintptr_t root;
        ArrayHeader path;
        ArrayHeader memory;
        int32_t first_node;
    };

    struct ActiveInstance
    {
        uintptr_t root;
        uintptr_t task;
        ArrayHeader auxiliary;
        ArrayHeader parallel;
        ArrayHeader memory;
        uint8_t id;
        uint8_t type;
    };

    static_assert(sizeof(ActiveInstance) == 72 && offsetof(ActiveInstance, id) == 64);
    static_assert(sizeof(KnownInstance) == 56 && offsetof(KnownInstance, memory) == 32);
    static_assert(sizeof(InstanceArrays) == 48);

    // Restrict recovery to a dormant subtree with no instanced nodes of its own.
    // StopTree owns active entries, including any re-entered under a new root.
    template <class ReadActive, class ValidRoot>
    bool stale_tail(const InstanceArrays& arrays, const KnownInstance& tail, ReadActive read_active,
                    ValidRoot valid_root)
    {
        if (!arrays.valid() || !tail.tree || !tail.root || !tail.path.valid(512) ||
            tail.path.count == 0 || !tail.memory.valid(131072) || tail.memory.count <= 0 ||
            tail.first_node != arrays.nodes.count)
        {
            return false;
        }
        for (int i = 0; i < arrays.stack.count; ++i)
        {
            const auto active = read_active(i);
            if (!active || !active->root || active->id >= arrays.known.count - 1 ||
                active->root == tail.root)
            {
                return false;
            }
        }
        return !valid_root(tail.root);
    }
} // namespace kh3ap::party_tree
