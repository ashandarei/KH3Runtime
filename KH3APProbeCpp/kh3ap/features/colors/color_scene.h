#pragma once

#include "kh3ap/features/colors/color_scene_registry.h"

#include <array>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace kh3ap
{
    class RuntimeColorScene
    {
        using Weak = RC::Unreal::FWeakObjectPtr;
        using Object = RC::Unreal::UObject;
        struct Slot
        {
            Weak component, material, original;
            int index;
        };
        struct Grade
        {
            Weak volume;
            std::wstring_view field;
            std::array<float, 4> original, applied;
            bool overridden;
        };
        struct Parameter
        {
            std::wstring name;
            std::array<float, 4> value;
        };
        struct StaticTint
        {
            Weak level, material;
        };
        struct MaterialPlan
        {
            Weak source;
            std::vector<Parameter> parameters;
            std::unordered_map<int, StaticTint> static_tints;
        };

        Weak world_{};
        std::wstring seed_;
        bool christmas_{};
        bool replay_{};
        std::vector<color_objects::SceneObject> deferred_;
        std::vector<Slot> slots_;
        std::vector<Grade> grades_;
        std::unordered_map<int, MaterialPlan> plans_;

        auto paint(color_objects::SceneObject entry) -> bool;
        void paint_slot(Object* mesh, int index, Object* static_level);
        void grade(Object* volume);

    public:
        auto needs_world() const -> bool;
        void start(Object* pawn, std::wstring seed, bool christmas);
        void tick();
        void reset();
    };
} // namespace kh3ap
