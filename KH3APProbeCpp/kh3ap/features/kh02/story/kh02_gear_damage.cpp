#include "kh02_gear_damage.h"
#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/features/kh02/core/kh02_world_identity.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
#include <Unreal/Property/FBoolProperty.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UScriptStruct.hpp>

namespace kh3ap::kh02_gear_damage
{
    using namespace RC::Unreal;

    namespace
    {
        // A multicast delegate can reuse the same argument buffer for later
        // listeners. Borrow just the attribute for this synchronous BP call.
        struct HitScope
        {
            void* parameters{};
            uint8_t* attribute{};
            uint8_t original{};
        };

        thread_local HitScope hit;

        auto controlled_aqua_hit(UObject* gear, UFunction* function, void* parameters) -> bool
        {
            auto* controller = try_read_function_object_param(function, parameters, L"InstigatedBy");
            if (!is_uobject_valid_fast(controller) ||
                controller->GetClassPrivate()->GetName() != L"TresPlayerControllerAqua")
            {
                return false;
            }
            auto* pawn = kh02_story_player(nullptr);
            auto* world = actor_owning_world(gear);
            return is_uobject_valid_fast(pawn) && is_uobject_valid_fast(world) && actor_owning_world(pawn) == world &&
                   kh02_world_identity::story_host(world->GetPathName()).castle() &&
                   try_read_reflected_object_property_value(pawn, L"Controller") == controller;
        }
    } // namespace

    void before_hit(UObject* counter, UFunction* function, void* parameters)
    {
        if (hit.parameters || !parameters || !is_uobject_valid_fast(counter) ||
            counter->GetClassPrivate()->GetPathName() !=
                L"/Game/Zlueprints/Gimmick/TresPlanHitCount.TresPlanHitCount_C")
        {
            return;
        }
        auto* gear = counter->GetOuterPrivate();
        if (!is_uobject_valid_fast(gear) ||
            gear->GetClassPrivate()->GetPathName() != L"/Game/Zlueprints/Gimmick/dw/g_dw_Gear/g_dw_Gear.g_dw_Gear_C" ||
            !controlled_aqua_hit(gear, function, parameters))
        {
            return;
        }
        auto* field = find_function_param_by_name(function, L"DamageInfo");
        if (!field || !field->IsA<FStructProperty>())
        {
            return;
        }
        auto* schema = static_cast<FStructProperty*>(field)->GetStruct();
        if (!is_uobject_valid_fast(schema) || schema->GetName() != L"TresDamageInfo")
        {
            return;
        }
        auto* attack = schema->GetPropertyByNameInChain(L"m_AttackDataIDName");
        auto* command = schema->GetPropertyByNameInChain(L"m_CommandKind");
        auto* attribute = schema->GetPropertyByNameInChain(L"m_DamageAttribute");
        auto* finish = schema->GetPropertyByNameInChain(L"m_bIsFinishAttack");
        if (!attack || attack->GetClass().GetName() != L"NameProperty" || !command || command->GetElementSize() != 1 ||
            !attribute || attribute->GetElementSize() != 1 || !finish || !finish->IsA<FBoolProperty>())
        {
            return;
        }
        auto* info = field->ContainerPtrToValuePtr<void>(parameters);
        auto* element = attribute->ContainerPtrToValuePtr<uint8_t>(info);
        if (combo_end(attack->ContainerPtrToValuePtr<FName>(info)->ToString(),
                      *command->ContainerPtrToValuePtr<uint8_t>(info), *element,
                      static_cast<FBoolProperty*>(finish)->GetPropertyValueInContainer(info)))
        {
            // TresPlanHitCount requires both a physical hit and the finish bit.
            // Leave its hit count, timing, destruction and story events native.
            constexpr uint8_t physical = 0;
            hit = {parameters, element, *element};
            *element = physical;
        }
    }

    void after_event(UObject*, UFunction*, void* parameters)
    {
        if (hit.parameters && hit.parameters == parameters)
        {
            *hit.attribute = hit.original;
            hit = {};
        }
    }
} // namespace kh3ap::kh02_gear_damage
