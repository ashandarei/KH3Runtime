#include "kh02_wayfinder.h"
#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/objects/asset_load_helpers.h"
#include "kh3ap/core/reflection/reflected_function_call.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/features/kh02/core/kh02_profile.h"
#include "kh3ap/features/kh02/movies/kh02_menu_movie.h"
#include "kh3ap/features/party/party_helpers.h"
#include "kh3ap/features/player/player_animation_support.h"
#include <Unreal/Property/FArrayProperty.hpp>
#include <Unreal/TArray.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <array>
#include <cstring>
#include <stdexcept>
#define NOMINMAX
#include <Windows.h>

namespace kh3ap::kh02_wayfinder
{
    using namespace RC::Unreal;
    using kh02_native::Site;
    using player_animation_support::AnimationEntry;

    namespace
    {
        constexpr auto aqua_set = L"/Game/Zharacter/pc/p_ex002/anm/p_ex002_AnimSet.p_ex002_AnimSet";
        constexpr auto mickey_set = L"/Game/Zharacter/npc/n_dw003/anm/n_dw003_AnimSet.n_dw003_AnimSet";
        // The opening uses two motions on Aqua and one on Mickey. The pair
        // share 1616 (ordinary Finish) and 1617 (Demon Tide Finish).
        constexpr std::array aqua_motions{L"M_1601", L"M_1602", L"M_1616", L"M_1617"};
        constexpr std::array mickey_motions{L"M_1601", L"M_1616", L"M_1617"};

        template <typename T> auto array_field(UObject* object, const wchar_t* name) -> TArray<T>*
        {
            auto* field = is_uobject_valid_fast(object) ? object->GetPropertyByNameInChain(name) : nullptr;
            if (!field || !field->IsA<FArrayProperty>() ||
                static_cast<FArrayProperty*>(field)->GetInner()->GetElementSize() != sizeof(T))
            {
                throw std::runtime_error("kh02_wayfinder_animation_layout");
            }
            return field->ContainerPtrToValuePtr<TArray<T>>(object);
        }

        auto motion(UObject* set, FName name) -> UObject*
        {
            for (const auto& entry : *array_field<AnimationEntry>(set, L"Anims"))
            {
                if (entry.name == name && is_uobject_valid_fast(entry.asset))
                {
                    return entry.asset;
                }
            }
            return nullptr;
        }

        template <typename Function> auto method(void* object, size_t offset) -> Function
        {
            auto* table = *reinterpret_cast<uintptr_t**>(object);
            return reinterpret_cast<Function>(table[offset / sizeof(uintptr_t)]);
        }

        template <size_t Count>
        bool add_motions(UObject* pawn, const wchar_t* path, const std::array<const wchar_t*, Count>& motion_names)
        {
            using party_native::read_object_like_property;
            auto* mesh = read_object_like_property(pawn, L"MyMesh");
            auto* instance = read_object_like_property(mesh, L"AnimScriptInstance");
            auto* source = find_loaded_runtime_asset(path);
            if (!is_uobject_valid_fast(instance) || !is_uobject_valid_fast(source) ||
                !player_animation_support::supported_skeleton_layout())
            {
                return false;
            }

            auto* sets = array_field<UObject*>(instance, L"MyAnimSets");
            std::array<AnimationEntry, Count> missing{};
            size_t count = 0;
            for (const auto* key : motion_names)
            {
                FName name(key, FNAME_Add);
                if (sets->ContainsByPredicate([name](UObject* set)
                                              { return is_uobject_valid_fast(set) && motion(set, name); }))
                {
                    continue;
                }
                auto* asset = motion(source, name);
                if (!asset)
                {
                    return false;
                }
                missing[count] = {name, asset};
                ++count;
            }
            if (!count)
            {
                return true;
            }

            // Keep the original animation sets intact. The reflected array on this
            // instance owns both the transient set and its borrowed sequences.
            FStaticConstructObjectParameters parameters(source->GetClassPrivate(), instance);
            parameters.SetFlags = RF_Transient;
            auto* local = UObjectGlobals::StaticConstructObject(parameters);
            auto* entries = array_field<AnimationEntry>(local, L"Anims");
            for (size_t index = 0; index < count; ++index)
            {
                player_animation_support::allow_animation_skeleton(instance, missing[index].asset);
                entries->Add(missing[index]);
            }
            sets->Add(local);
            return true;
        }

    } // namespace

    bool prepare(UObject* pawn)
    {
        std::array<UObject*, 6> friends{};
        auto* manager = party_native::read_object_like_property(pawn, L"MyFrdMgr");
        if (!party_native::read_friend_slots(manager, friends))
        {
            return false;
        }
        for (auto* companion : friends)
        {
            if (is_uobject_valid_fast(companion) && companion->GetClassPrivate()->GetName() == L"n_dw003_Pawn_C" &&
                actor_owning_world(companion) == actor_owning_world(pawn))
            {
                return add_motions(companion, mickey_set, mickey_motions) && add_motions(pawn, aqua_set, aqua_motions);
            }
        }
        return false;
    }

    bool finish_hud_done(UObject* controller)
    {
        // On both hosts the active command and the command published to
        // the cockpit are separate. Finish clears only the former for A2.
        constexpr size_t active_command = 0xb38;
        constexpr size_t displayed_command = 0xb3c;
        auto* bytes = reinterpret_cast<const std::byte*>(controller);
        int active{};
        int displayed{};
        std::memcpy(&active, bytes + active_command, sizeof(active));
        std::memcpy(&displayed, bytes + displayed_command, sizeof(displayed));
        if (active == player_action_command_value(PlayerActionCommand::CHANGE_A2))
        {
            return false;
        }
        constexpr auto refresh = character_native::Site::style_refresh_hud;
        if (stale_gauge(active, displayed) && character_native::verify_sites({refresh}))
        {
            using party_native::read_object_like_property;
            auto* hud = read_object_like_property(controller, L"MyHUD");
            auto* cockpit = read_object_like_property(hud, L"TresCockpit");
            auto* menu = read_object_like_property(cockpit, L"m_pHudCommand");
            auto* movie = read_object_like_property(menu, L"m_pMoviePlayer");
            if (!movie || menu->GetClassPrivate()->GetName() != L"TresUIP_HudCommand" ||
                cockpit->GetClassPrivate()->GetName() != L"TresCockpit")
            {
                return true;
            }

            // Finish removes the timed entry before its gauge reaches zero.
            // Run the same movie callback as the native zero-time path.
            // Leave any newer action command and its gauge alone.
            constexpr size_t cockpit_command = 0x1d0;
            int published{};
            std::memcpy(&published, reinterpret_cast<const std::byte*>(cockpit) + cockpit_command, sizeof(published));
            if (published != displayed)
            {
                return true;
            }
            kh02menu::invoke_movie(movie, L"hideLogoGauge");
            const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
            using Refresh = void (*)(UObject*, int, float);
            reinterpret_cast<Refresh>(base + character_native::rva(refresh))(controller, active, -1.0f);
        }
        return true;
    }

    bool clear_hold(UObject* state, UObject* pawn)
    {
        using party_native::read_object_like_property;
        auto current_state = [](UObject* actor)
        { return read_object_like_property(read_object_like_property(actor, L"MyStateComp"), L"m_pCurrentState"); };
        if (!is_uobject_valid_fast(state) || !is_uobject_valid_fast(pawn) ||
            read_object_like_property(state, L"MyCharPawn") != pawn || current_state(pawn) != state)
        {
            return true;
        }
        auto* target = read_object_like_property(state, L"m_HomingTargetComponent");
        if (!target)
        {
            return false;
        }
        auto* boss = target->GetOuterPrivate();
        if (!is_uobject_valid_fast(boss) || boss->GetClassPrivate()->GetName() != L"e_dw401_Pawn_C" ||
            actor_owning_world(boss) != actor_owning_world(pawn))
        {
            return true;
        }
        auto* chain = current_state(boss);
        if (!chain || chain->GetClassPrivate()->GetName() != L"e_dw401_Action2_EventLightChain_C" ||
            read_object_like_property(chain, L"MyCharPawn") != boss ||
            !kh02_native::verify_sites({Site::tide_chain_update, Site::tide_chain_hold}))
        {
            return true;
        }
        constexpr size_t action_update = 0x3d0;
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        if (reinterpret_cast<uintptr_t>(method<bool (*)(UObject*, float)>(chain, action_update)) !=
            base + kh02_native::rva(Site::tide_chain_update))
        {
            return true;
        }

        // EventLightChain waits for BOTH the style to end and a minimum
        // hold that barely advances during Finish. Discharge only that hold.
        // The native style check keeps the core bound through the final hit
        // and the boss plays its own release animation and resumes its AI.
        constexpr size_t hold_seconds = 0xd0;
        constexpr size_t chain_stage = 0xd4;
        auto* bytes = reinterpret_cast<std::byte*>(chain);
        int stage{};
        float remaining{};
        std::memcpy(&stage, bytes + chain_stage, sizeof(stage));
        if (stage == 2)
        {
            return false;
        }
        std::memcpy(&remaining, bytes + hold_seconds, sizeof(remaining));
        if (pending_hold(stage, remaining))
        {
            constexpr float expired = 0.0f;
            std::memcpy(bytes + hold_seconds, &expired, sizeof(expired));
        }
        return true;
    }

    bool start(UObject* state, UObject* pawn)
    {
        // TresPlayerState_StyleFinish::Start omits FINISH_A2 from its
        // dispatch table. The native Wayfinder update and its timing notifies
        // still exist. Bind that update exactly as the other finishes do.
        constexpr size_t get_command = 0x1df8;
        constexpr size_t update_wayfinder = 0x488;
        constexpr size_t update_delegate = 0xd0;
        constexpr size_t begin_attack = 0x338;
        constexpr size_t initial_yaw = 0x1fc;
        constexpr size_t set_attack_flag = 0x2790;
        const auto command = method<int (*)(UObject*)>(pawn, get_command)(pawn);
        if (!is_finish(command))
        {
            return false;
        }
        auto* controller = party_native::read_object_like_property(pawn, L"Controller");
        if (!is_uobject_valid_fast(controller) || party_native::read_object_like_property(controller, L"Pawn") != pawn)
        {
            return false;
        }
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto update = reinterpret_cast<uintptr_t>(method<void (*)(UObject*)>(state, update_wayfinder));
        // Use Aqua's party dispatch so the game applies its normal friend
        // eligibility checks before queuing Mickey's matching action.
        constexpr size_t party_interface = 0x448;
        constexpr size_t notify_action = 0x168;
        using NotifyAction = void (*)(void*, int);
        auto* party = reinterpret_cast<std::byte*>(pawn) + party_interface;
        const auto notify = method<NotifyAction>(party, notify_action);
        if (update != base + kh02_native::rva(Site::wayfinder_update) ||
            reinterpret_cast<uintptr_t>(notify) != base + kh02_native::rva(Site::wayfinder_party_action))
        {
            return false;
        }

        ReflectedFunctionCall rotation(pawn, L"K2_GetActorRotation", "kh02_wayfinder", 64);
        rotation.run();
        const auto yaw = rotation.result_vector()[1];

        // MSVC member pointer for an unadjusted TresPlayerState receiver.
        struct alignas(16) Update
        {
            uintptr_t function;
            int32_t adjustment;
            int32_t padding;
        };

        const Update callback{update, 0, 0};
        using Bind = void (*)(void*, UObject*, const Update*);
        auto* bytes = reinterpret_cast<std::byte*>(state);
        auto bind = reinterpret_cast<Bind>(base + kh02_native::rva(Site::style_bind_update));
        bind(bytes + update_delegate, state, &callback);
        method<void (*)(UObject*, int)>(state, begin_attack)(state, command);
        std::memcpy(bytes + initial_yaw, &yaw, sizeof(yaw));
        method<void (*)(UObject*, bool)>(pawn, set_attack_flag)(pawn, false);
        // The command notification selects M_1617. The generic state
        // notification for StyleFinish instead selects Mickey's M_1618.
        notify(party, command);
        return true;
    }
} // namespace kh3ap::kh02_wayfinder
