#include "kh02_darkside_targets.h"
#include "kh02_darkside_target_policy.h"
#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/reflection/reflected_property_cache.h"
#include "kh3ap/core/reflection/reflected_function_call.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include <Unreal/FProperty.hpp>
#include <Unreal/NameTypes.hpp>
#include <Unreal/Property/FBoolProperty.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UObject.hpp>
#include <stdexcept>

namespace kh3ap
{
    using namespace RC::Unreal;

    namespace
    {
        constexpr const wchar_t* permissions[] = {L"m_bPermissionLockOn", L"m_bPermissionShootFlow"};

        auto permission_for(UObject* head, const wchar_t* name) -> FBoolProperty*
        {
            static ReflectedPropertyCache<2> cache;
            auto* property = cache.resolve(head, name);
            return property && property->IsA<FBoolProperty>() ? static_cast<FBoolProperty*>(property) : nullptr;
        }

        auto target(UObject* actor, const wchar_t* field, const wchar_t* socket,
                    const wchar_t* type = L"TresLockonTargetComponent") -> UObject*
        {
            auto* component = try_read_reflected_object_property_value(actor, field);
            if (!is_uobject_valid_fast(component) || component->GetOuterPrivate() != actor ||
                component->GetClassPrivate()->GetName() != type)
            {
                return nullptr;
            }
            auto* attachment = component->GetPropertyByNameInChain(L"AttachSocketName");
            if (!attachment || attachment->GetClass().GetName() != L"NameProperty" ||
                attachment->GetElementSize() != sizeof(FName) ||
                attachment->ContainerPtrToValuePtr<FName>(component)->ToString() != socket)
            {
                return nullptr;
            }
            return component;
        }

        // TresGame maps ECC_GameTraceChannel10 to TresAtkCollision. Darkside II's
        // head ignores it even with m_bEnableDamage set. Match the hands' overlap
        // response only while the head is exposed, without touching other channels.
        constexpr int attack_channel = 23;
        constexpr int ignore = 0;
        constexpr int overlap = 1;

        auto attack_response(UObject* body) -> int64_t
        {
            ReflectedFunctionCall query(body, L"GetCollisionResponseToChannel", "kh02_darkside", 64);
            query.integer(L"Channel", attack_channel);
            query.run();
            return read_function_int_param(query.function, query.parameters.data(), L"ReturnValue").value_or(-1);
        }

        void set_head_collision(UObject* actor, bool enabled)
        {
            auto* body = target(actor, L"TresBodyCollPrimitive", L"atama", L"TresBodyCollPrimitive");
            if (!body)
            {
                throw std::runtime_error("kh02_darkside_head_body");
            }
            const auto response = attack_response(body);
            const int desired = enabled ? overlap : ignore;
            if (response == desired)
            {
                return;
            }
            if (response != ignore && response != overlap)
            {
                throw std::runtime_error("kh02_darkside_collision_response");
            }
            ReflectedFunctionCall change(body, L"SetCollisionResponseToChannel", "kh02_darkside", 64);
            change.integer(L"Channel", attack_channel);
            change.integer(L"NewResponse", desired);
            change.run();
            if (attack_response(body) != desired)
            {
                throw std::runtime_error("kh02_darkside_collision_readback");
            }
        }

        auto health_stat(UObject* actor, const wchar_t* method) -> int64_t
        {
            ReflectedFunctionCall query(actor, method, "kh02_darkside", 64);
            query.run();
            const auto value = read_function_int_param(query.function, query.parameters.data(), L"ReturnValue");
            if (!value)
            {
                throw std::runtime_error("kh02_darkside_health");
            }
            return *value;
        }
    } // namespace

    void Kh02DarksideTargets::damaged(const FWeakObjectPtr& victim)
    {
        boss = victim;
        dirty = true;
    }

    void Kh02DarksideTargets::state_changed(void* component)
    {
        if (component && component == state_component.Get())
        {
            dirty = true;
        }
    }

    auto Kh02DarksideTargets::pending() const -> bool
    {
        if (dirty || !watching_laser)
        {
            return dirty;
        }
        // The native hand switches occur inside one laser state, between Blueprint
        // callbacks. Only watch the cached targets during that animation.
        auto* head = laser_head.Get();
        auto* left = laser_left.Get();
        auto* right = laser_right.Get();
        if (!is_uobject_valid_fast(head) || !is_uobject_valid_fast(left) || !is_uobject_valid_fast(right))
        {
            return true;
        }
        for (const auto* name : permissions)
        {
            auto* permission = permission_for(head, name);
            if (!permission ||
                permission->GetPropertyValueInContainer(head) !=
                    (permission->GetPropertyValueInContainer(left) && permission->GetPropertyValueInContainer(right)))
            {
                return true;
            }
        }
        return false;
    }

    void Kh02DarksideTargets::sync(UObject* world)
    {
        auto* actor = boss.Get();
        *this = {};
        if (!is_uobject_valid_fast(actor) || !is_uobject_valid_fast(world) || actor_owning_world(actor) != world)
        {
            return;
        }
        const auto* fields =
            kh02_darkside::targets(world->GetPathName(), actor->GetPathName(), actor->GetClassPrivate()->GetPathName());
        if (!fields)
        {
            return;
        }
        auto* head = target(actor, fields->head, L"atama");
        auto* left = target(actor, fields->left, L"L_te");
        auto* right = target(actor, fields->right, L"R_te");
        if (!head || !left || !right || head->GetClassPrivate() != left->GetClassPrivate() ||
            head->GetClassPrivate() != right->GetClassPrivate())
        {
            throw std::runtime_error("kh02_darkside_target_layout");
        }
        const auto health = health_stat(actor, L"GetHitPoint");
        const auto maximum = health_stat(actor, L"GetMaxHitPoint");
        // Follow the native hand permissions independently for lock-on and Shotlock.
        // In particular, the second boss closes both during Big Roar Laser.
        bool exposed = false;
        for (const auto* name : permissions)
        {
            auto* permission = permission_for(head, name);
            if (!permission)
            {
                throw std::runtime_error("kh02_darkside_target_permission");
            }
            const bool enabled =
                kh02_darkside::head_available(health, maximum, permission->GetPropertyValueInContainer(left),
                                              permission->GetPropertyValueInContainer(right));
            exposed |= enabled;
            if (permission->GetPropertyValueInContainer(head) != enabled)
            {
                permission->SetPropertyValueInContainer(head, enabled);
            }
        }
        if (fields != &kh02_darkside::second)
        {
            return;
        }
        set_head_collision(actor, exposed);
        if (!kh02_darkside::head_phase(health, maximum))
        {
            return;
        }
        boss = make_uobject_weak(actor);
        state_component = make_uobject_weak(try_read_reflected_object_property_value(actor, L"MyStateComp"));
        auto* component = state_component.Get();
        auto* state = is_uobject_valid_fast(component)
                          ? try_read_reflected_object_property_value(component, L"m_pCurrentState")
                          : nullptr;
        if (is_uobject_valid_fast(state) && kh02_darkside::laser_state(state->GetName()))
        {
            laser_head = make_uobject_weak(head);
            laser_left = make_uobject_weak(left);
            laser_right = make_uobject_weak(right);
            watching_laser = laser_head.Get() && laser_left.Get() && laser_right.Get();
        }
    }
} // namespace kh3ap
