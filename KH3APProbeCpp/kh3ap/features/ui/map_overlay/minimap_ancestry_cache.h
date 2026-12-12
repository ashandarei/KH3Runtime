#pragma once
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include <Unreal/FWeakObjectPtr.hpp>
#include <array>
#include <chrono>

namespace kh3ap
{
    // Bindings only: callers still read every ancestor's display/visibility live.
    // Owner changes and collected weak nodes rebuild immediately. A short topology
    // validation deadline also detects AS reparenting inside an unchanged movie.
    class MinimapAncestryCache
    {
    public:
        using Clock = std::chrono::steady_clock;
        using Object = RC::Unreal::UObject;
        static constexpr size_t maximum_ancestors = 16;
        static constexpr auto topology_validation_interval = std::chrono::milliseconds{100};
        void clear()
        {
            *this = {};
        }
        template <class Parent, class Visit>
        auto visit(Object* head, Object* root, Clock::time_point now, Parent&& parent,
                   Visit&& visitor) -> bool
        {
            // Resolve each weak identity once. No borrowed pointer survives this call.
            std::array<Object*, maximum_ancestors> live;
            bool reuse = count_ && is_uobject_valid_fast(head) && is_uobject_valid_fast(root) &&
                         now < validate_ &&
                         nodes_[0].Get() == head && root_.Get() == root;
            live[0] = head;
            for (size_t i = 1; reuse && i < count_; ++i)
            {
                live[i] = nodes_[i].Get();
                reuse = is_uobject_valid_fast(live[i]);
            }
            if (!reuse)
            {
                count_ = 0;
                if (!head || !is_uobject_valid_fast(root))
                {
                    return false;
                }
                root_ = make_uobject_weak(root);
                if (root_.Get() != root)
                {
                    return false;
                }
                size_t count = 0;
                for (auto* node = head; node; node = parent(node))
                {
                    if (count == nodes_.size() || !is_uobject_valid_fast(node))
                    {
                        return false;
                    }
                    nodes_[count] = make_uobject_weak(node);
                    if (nodes_[count].Get() != node)
                    {
                        return false;
                    }
                    live[count++] = node;
                }
                count_ = count;
                validate_ = now + topology_validation_interval;
            }
            const auto count = count_;
            for (size_t i = 0; i < count; ++i)
            {
                if (!visitor(live[i]))
                {
                    return false;
                }
            }
            return true;
        }

    private:
        RC::Unreal::FWeakObjectPtr root_;
        std::array<RC::Unreal::FWeakObjectPtr, maximum_ancestors> nodes_{};
        size_t count_{};
        Clock::time_point validate_{};
    };
} // namespace kh3ap
