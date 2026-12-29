#pragma once
#include <Unreal/FWeakObjectPtr.hpp>

namespace kh3ap
{
    class Kh02DarksideTargets
    {
      public:
        void damaged(const RC::Unreal::FWeakObjectPtr& victim);
        void state_changed(void* component);
        auto pending() const -> bool;
        void sync(RC::Unreal::UObject* world);

      private:
        RC::Unreal::FWeakObjectPtr boss;
        RC::Unreal::FWeakObjectPtr state_component;
        RC::Unreal::FWeakObjectPtr laser_head, laser_left, laser_right;
        bool dirty{};
        bool watching_laser{};
    };
} // namespace kh3ap
