#pragma once
#include <Unreal/FWeakObjectPtr.hpp>
#include <Unreal/FFrame.hpp>
#include <cstddef>
#include <vector>

namespace RC::Unreal
{
    class UObject;
}

namespace kh3ap
{
    // Unreal can resolve the registered functions after map travel and after
    // this handle goes out of scope. Their descriptors stay rooted.
    class NativeFunctionAliases
    {
      public:
        using Thunk = void (*)(RC::Unreal::UObject*, RC::Unreal::FFrame&, void*);
        void add(const wchar_t* owner, const wchar_t* name, const wchar_t* prototype, Thunk thunk = nullptr);
        void track_descriptor(RC::Unreal::UObject* object);
        auto empty() const -> bool;
        auto size() const -> std::size_t;

      private:
        std::vector<RC::Unreal::FWeakObjectPtr> descriptors;
    };
} // namespace kh3ap
