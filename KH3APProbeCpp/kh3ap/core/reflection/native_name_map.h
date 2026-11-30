#pragma once

#include "HAL/UnrealMemory.h"
// Select the legacy header's decltype(auto) branch on modern MSVC.
#undef USING_CODE_ANALYSIS
#define USING_CODE_ANALYSIS 1
#include "Templates/Tuple.h"
#undef USING_CODE_ANALYSIS
#define USING_CODE_ANALYSIS 0
#include "Containers/Map.h"

namespace kh3ap::native_abi
{
    // Non-case-preserving FName has this trivial key representation. Its native
    // hash is ComparisonIndex+Number. Use the matching UE4 container implementation
    // for insertion rather than treating a sparse TMap as a flat array.
    // Shipping FName's comparison union is 8-byte aligned. This matters for
    // TMap<FName,int32>: a set element is 24 bytes, with HashNextId at +0x10.
    // The pointer-valued maps happened to have the same stride without this.
    struct alignas(8) NameKey
    {
        uint32 comparison, number;

        bool operator==(const NameKey& other) const
        {
            return comparison == other.comparison && number == other.number;
        }
    };

    inline uint32 GetTypeHash(const NameKey& key)
    {
        return key.comparison + key.number;
    }

    template <typename Value> using NameMap = TMap<NameKey, Value>;

    static_assert(sizeof(NameMap<void*>) == 80 && sizeof(NameKey) == 8);
} // namespace kh3ap::native_abi
