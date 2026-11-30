// Licensed Core containers and callbacks must use Unreal's allocator.
#include "HAL/UnrealMemory.h"
#include <algorithm>
#include <cstddef>

extern "C" void* kh3ap_unreal_malloc(size_t count, unsigned int alignment);
extern "C" void* kh3ap_unreal_realloc(void* data, size_t count, unsigned int alignment);
extern "C" void kh3ap_unreal_free(void* data);
extern "C" size_t kh3ap_unreal_quantize(size_t count, unsigned int alignment);

void* FMemory::Malloc(SIZE_T count, uint32 alignment)
{
    return kh3ap_unreal_malloc(count, alignment);
}

void* FMemory::Realloc(void* data, SIZE_T count, uint32 alignment)
{
    return kh3ap_unreal_realloc(data, count, alignment);
}

void FMemory::Free(void* data)
{
    kh3ap_unreal_free(data);
}

SIZE_T FMemory::QuantizeSize(SIZE_T count, uint32 alignment)
{
    return kh3ap_unreal_quantize(count, alignment);
}

void FGenericPlatformMemory::MemswapGreaterThan8(void* first, void* second, SIZE_T count)
{
    auto* a = static_cast<unsigned char*>(first);
    auto* b = static_cast<unsigned char*>(second);
    for (SIZE_T i = 0; i < count; ++i)
    {
        std::swap(a[i], b[i]);
    }
}
