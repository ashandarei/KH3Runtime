#include "kh02_mirror_lighting.h"
#include "kh02_mirror_lighting_policy.h"
#include "kh3ap/core/objects/asset_load_helpers.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/reflection/reflected_function_call.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include <Unreal/UClass.hpp>
#include <Unreal/UObject.hpp>
#include <stdexcept>

namespace kh3ap::kh02_mirror_lighting
{
    using namespace RC::Unreal;

    namespace
    {
        struct MaterialCall : ReflectedFunctionCall
        {
            MaterialCall(UObject* object, const wchar_t* method)
                : ReflectedFunctionCall(object, method, "kh02_mirror_lighting", 2'048)
            {
            }
        };

        auto mesh_component(UObject* actor, const wchar_t* field) -> UObject*
        {
            auto* component = try_read_reflected_object_property_value(actor, field);
            if (!is_uobject_valid_fast(component) || component->GetOuterPrivate() != actor ||
                component->GetClassPrivate()->GetName() != L"StaticMeshComponent")
            {
                throw std::runtime_error("kh02_mirror_lighting_component");
            }
            return component;
        }

        auto surface_material(UObject* component, int index) -> UObject*
        {
            MaterialCall get(component, L"GetMaterial");
            get.integer(L"ElementIndex", index);
            get.run();
            return get.result();
        }

        void hide_component(UObject* component)
        {
            MaterialCall hide(component, L"SetVisibility");
            hide.boolean(L"bNewVisibility", false);
            hide.boolean(L"bPropagateToChildren", false);
            hide.run();
            if (try_read_object_bool_property(component, L"bVisible").value_or(true))
            {
                throw std::runtime_error("kh02_mirror_lighting_visibility");
            }
        }

        void stabilize_sign_lantern(UObject* actor)
        {
            auto* flame = mesh_component(actor, L"SM_dw_Pro_LightD");
            auto* current = surface_material(flame, 0);
            if (!is_uobject_valid_fast(current) ||
                current->GetPathName() !=
                    L"/Game/Zaps/dw/uasset/Materials/MI_dw_Pro_LightE_rot90.MI_dw_Pro_LightE_rot90")
            {
                return;
            }

            // Both additive fire variants can flare during the Water Core encounter.
            // Reuse the mine's steady emissive. If it hasn't loaded, omit only the
            // sprite. The candle, housing and point light stay intact.
            auto* steady = find_loaded_runtime_asset(
                L"/Game/Zaps/dw/uasset/Materials/M_dw_Pro_LightB_Emissive.M_dw_Pro_LightB_Emissive");
            if (!is_uobject_valid_fast(steady) || steady->GetClassPrivate()->GetName() != L"Material")
            {
                hide_component(flame);
                return;
            }
            MaterialCall set(flame, L"SetMaterial");
            set.integer(L"ElementIndex", 0);
            set.object(L"Material", steady);
            set.run();
        }

        void set_scalar(UObject* material, const wchar_t* parameter, float value)
        {
            MaterialCall set(material, L"SetScalarParameterValue");
            set.name(L"ParameterName", parameter);
            set.number(L"Value", value);
            set.run();
        }

        auto create_instance(UObject* component, int index, UObject* material) -> UObject*
        {
            MaterialCall create(component, L"CreateDynamicMaterialInstance");
            create.integer(L"ElementIndex", index);
            create.object(L"SourceMaterial", material);
            create.run();
            auto* instance = create.result();
            if (!is_uobject_valid_fast(instance))
            {
                throw std::runtime_error("kh02_mirror_lighting_instance");
            }
            return instance;
        }

        void stabilize_floor(UObject* actor)
        {
            auto* component = mesh_component(actor, L"StaticMeshComponent");
            auto* material = surface_material(component, 0);
            if (!is_uobject_valid_fast(material) || !is_floor_material(material->GetPathName()))
            {
                return;
            }

            // M_dw_MirrorFloor uses saturate((1 - shadow) * Metal_Int).
            // Its diffuse term can flare at pillar edges. Bound the mask just
            // below one so the whole plane stays metallic, retaining its
            // original reflection, normals, transparency and wear.
            auto* instance = create_instance(component, 0, material);
            set_scalar(instance, L"Metal_Int", floor_metallic_scale);
            set_scalar(instance, L"OShadow_RangeConst", floor_shadow_contrast);
        }

        void stabilize_glass(UObject* actor, int glass_slot)
        {
            auto* housing = mesh_component(actor, L"SM_dw_Pro_LightA");
            auto* glass = surface_material(housing, glass_slot);
            if (!is_uobject_valid_fast(glass) ||
                glass->GetPathName() != L"/Game/Zaps/dw/uasset/Materials/M_master_Glass.M_master_Glass")
            {
                return;
            }
            // The same diffuse lighting on the pane can flash green even with the flame hidden.
            auto* instance = create_instance(housing, glass_slot, glass);
            set_scalar(instance, L"Metallic", 1.0f);
        }

    } // namespace

    void on_begin_play(UObject* actor, UObject* world, std::wstring_view actor_class)
    {
        if (!is_uobject_valid_fast(world) || !is_uobject_valid_fast(actor))
        {
            return;
        }
        const auto world_name = world->GetPathName();
        if (world_name != corridor_world && world_name != tunnel_world)
        {
            return;
        }
        auto* level = actor->GetOuterPrivate();
        if (!is_uobject_valid_fast(level))
        {
            return;
        }
        const auto level_name = level->GetPathName();
        const auto actor_name = actor->GetName();
        if (is_mirror_floor(world_name, level_name, actor_class, actor_name))
        {
            stabilize_floor(actor);
        }
        else if (const auto glass_slot = lantern_glass_slot(world_name, level_name, actor_class))
        {
            if (is_sign_lantern(world_name, level_name, actor_class, actor_name))
            {
                stabilize_sign_lantern(actor);
            }
            stabilize_glass(actor, *glass_slot);
        }
    }
} // namespace kh3ap::kh02_mirror_lighting
