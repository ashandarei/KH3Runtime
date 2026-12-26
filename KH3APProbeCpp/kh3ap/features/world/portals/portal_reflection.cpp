#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "kh3ap/features/world/portals/portal_reflection.h"
#include <Unreal/UObjectGlobals.hpp>

namespace kh3ap::portals
{
    using namespace RC::Unreal;

    UObject* object_property(UObject* o, const wchar_t* name)
    {
        auto* p = o->GetPropertyByNameInChain(name);
        if (!p || p->GetClass().GetName() != L"ObjectProperty" ||
            p->GetElementSize() != sizeof(UObject*))
        {
            return nullptr;
        }
        auto* value = *p->ContainerPtrToValuePtr<UObject*>(o);
        return is_uobject_valid_fast(value) ? value : nullptr;
    }
    UObject* library(const wchar_t* path)
    {
        auto* o = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, path);
        if (!is_uobject_valid_fast(o))
        {
            throw std::runtime_error("portal_library");
        }
        return o;
    }
    float read_scalar(UObject* material, const wchar_t* name)
    {
        Call c(material, L"K2_GetScalarParameterValue");
        if (!write_name_or_string_function_param(c.field(L"ParameterName"), c.data.data(),
                                                 name))
        {
            throw std::runtime_error("portal_scalar_read");
        }
        c.run();
        auto* p = c.field(L"ReturnValue");
        if (p->GetElementSize() != sizeof(float) || p->GetClass().GetName() != L"FloatProperty")
        {
            throw std::runtime_error("portal_scalar_read_layout");
        }
        return *p->ContainerPtrToValuePtr<float>(c.data.data());
    }
    void scalar(UObject* material, const wchar_t* name, float value)
    {
        Call c(material, L"SetScalarParameterValue");
        if (!write_name_or_string_function_param(c.field(L"ParameterName"), c.data.data(), name) ||
            !write_float_function_param(c.field(L"Value"), c.data.data(), value))
        {
            throw std::runtime_error("portal_scalar");
        }
        c.run();
    }
    void texture(UObject* material, const wchar_t* name, UObject* value)
    {
        Call c(material, L"SetTextureParameterValue");
        if (!write_name_or_string_function_param(c.field(L"ParameterName"), c.data.data(), name))
        {
            throw std::runtime_error("portal_texture");
        }
        c.object_arg(L"Value", value);
        c.run();
        Call read(material, L"K2_GetTextureParameterValue");
        if (!write_name_or_string_function_param(read.field(L"ParameterName"), read.data.data(),
                                                 name))
        {
            throw std::runtime_error("portal_texture_read");
        }
        read.run();
        if (try_read_function_object_param(read.function, read.data.data(), L"ReturnValue") !=
            value)
        {
            throw std::runtime_error("portal_texture_readback");
        }
    }
    void set_material(UObject* mesh, UObject* mat)
    {
        Call set(mesh, L"SetMaterial");
        set.index();
        if (!write_object_function_param(set.function, set.data.data(), L"Material", mat))
        {
            throw std::runtime_error("portal_material");
        }
        set.run();
    }
} // namespace kh3ap::portals
