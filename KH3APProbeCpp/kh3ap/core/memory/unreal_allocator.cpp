#include <Unreal/FMemory.hpp>
#include <cstddef>

extern "C" void* kh3ap_unreal_malloc(size_t count, unsigned int alignment)
{
    return RC::Unreal::FMemory::Malloc(count, alignment);
}

extern "C" void* kh3ap_unreal_realloc(void* data, size_t count, unsigned int alignment)
{
    return RC::Unreal::FMemory::Realloc(data, count, alignment);
}

extern "C" void kh3ap_unreal_free(void* data)
{
    RC::Unreal::FMemory::Free(data);
}

extern "C" size_t kh3ap_unreal_quantize(size_t count, unsigned int alignment)
{
    return RC::Unreal::FMemory::QuantizeSize(count, alignment);
}
