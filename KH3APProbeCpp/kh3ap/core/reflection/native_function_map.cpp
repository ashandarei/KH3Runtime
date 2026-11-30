#include "native_name_map.h"
#include <cstring>

using kh3ap::native_abi::NameKey;
using kh3ap::native_abi::NameMap;

extern "C" bool kh3ap_function_map_add(void* address, unsigned long long anchor_name, void* anchor,
                                      unsigned long long name, void* function)
{
    auto* map = static_cast<NameMap<void*>*>(address);
    NameKey old_key, new_key;
    std::memcpy(&old_key, &anchor_name, 8);
    std::memcpy(&new_key, &name, 8);
    if (map->Num() < 1 || map->Num() > 4096)
    {
        return false;
    }
    auto* old = map->Find(old_key);
    if (!old || *old != anchor)
    {
        return false;
    }
    for (const auto& entry : *map)
    {
        auto* value = map->Find(entry.Key);
        if (!value || *value != entry.Value)
        {
            return false;
        }
    }
    if (auto* current = map->Find(new_key))
    {
        return *current == function;
    }
    const auto before = map->Num();
    map->Add(new_key, function);
    auto* current = map->Find(new_key);
    if (map->Num() != before + 1 || !current || *current != function)
    {
        return false;
    }
    for (const auto& entry : *map)
    {
        auto* value = map->Find(entry.Key);
        if (!value || *value != entry.Value)
        {
            return false;
        }
    }
    return true;
}
