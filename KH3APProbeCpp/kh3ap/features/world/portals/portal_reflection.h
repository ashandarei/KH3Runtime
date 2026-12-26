#pragma once
#include "kh3ap/core/reflection/reflection_core.h"
#include <Unreal/UObject.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace kh3ap::portals
{
    inline constexpr float portal_parameter_tolerance = .0001f;
    inline constexpr int portal_portrait_material_slot = 2;
    inline constexpr int max_portal_parameter_bytes = 4096;

    struct Call
    {
        RC::Unreal::UObject* object;
        RC::Unreal::UFunction* function;
        std::vector<std::byte> data;
        Call(RC::Unreal::UObject* o, const wchar_t* name) : object(o)
        {
            if (!is_uobject_valid_fast(o))
            {
                throw std::runtime_error("portal_object");
            }
            function = o->GetFunctionByNameInChain(name);
            if (!is_uobject_valid_fast(function) ||
                function->GetParmsSize() > max_portal_parameter_bytes)
            {
                throw std::runtime_error("portal_function");
            }
            data.resize(std::max<int>(1, function->GetParmsSize()));
        }
        RC::Unreal::FProperty* field(const wchar_t* name)
        {
            auto* p = find_function_param_by_name(function, name);
            if (!p || p->GetOffset_Internal() < 0 ||
                p->GetOffset_Internal() + p->GetElementSize() > function->GetParmsSize())
            {
                throw std::runtime_error("portal_parameter");
            }
            return p;
        }
        void index()
        {
            auto* p = field(L"ElementIndex");
            if (p->GetElementSize() != sizeof(float))
            {
                throw std::runtime_error("portal_index");
            }
            *p->ContainerPtrToValuePtr<int>(data.data()) = portal_portrait_material_slot;
        }
        void run()
        {
            object->ProcessEvent(function, data.data());
        }
        void object_arg(const wchar_t* name, RC::Unreal::UObject* value)
        {
            if (!write_object_function_param(function, data.data(), name, value))
            {
                throw std::runtime_error("portal_object_parameter");
            }
        }
        void integer(const wchar_t* name, int value)
        {
            auto* p = field(name);
            if (p->GetClass().GetName() != L"IntProperty" || p->GetElementSize() != sizeof(int32_t))
            {
                throw std::runtime_error("portal_integer_parameter");
            }
            *p->ContainerPtrToValuePtr<int>(data.data()) = value;
        }
        template <size_t N> void floats(const wchar_t* name, const std::array<float, N>& values)
        {
            auto* p = field(name);
            if (!p->IsA<RC::Unreal::FStructProperty>() || p->GetElementSize() != sizeof(values))
            {
                throw std::runtime_error("portal_float_struct");
            }
            std::memcpy(p->ContainerPtrToValuePtr<void>(data.data()), values.data(),
                        sizeof(values));
        }
    };

    RC::Unreal::UObject* object_property(RC::Unreal::UObject* object, const wchar_t* name);
    RC::Unreal::UObject* library(const wchar_t* path);
    float read_scalar(RC::Unreal::UObject* material, const wchar_t* name);
    void scalar(RC::Unreal::UObject* material, const wchar_t* name, float value);
    void texture(RC::Unreal::UObject* material, const wchar_t* name, RC::Unreal::UObject* value);
    void set_material(RC::Unreal::UObject* mesh, RC::Unreal::UObject* material);
} // namespace kh3ap::portals
