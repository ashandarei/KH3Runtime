#pragma once
#include "Runtime.hpp"

namespace RC::Unreal
{
    struct FWeakObjectPtr
    {
        static inline thread_local size_t get_calls{};
        int32_t index{-1}, serial{};
        auto operator=(UObject* object) -> void
        {
            index = object ? object->index : -1;
            serial = object ? UObjectArray::items[index].serial : 0;
        }
        auto Get() const -> UObject*
        {
            ++get_calls;
            if (index < 0 || index >= UObjectArray::GetNumElements()) return nullptr;
            const auto& item = UObjectArray::items[index];
            return serial > 0 && item.alive && item.serial == serial ? item.object : nullptr;
        }
        auto SerialNumbersMatch(FUObjectItem* item) const -> bool
        { return item && item->serial == serial; }
    };
}
