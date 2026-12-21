#include "party_tree_cleanup.h"
#include "party_catalog.h"
#include "party_helpers.h"
#include "kh3ap/core/memory/checked_process_read.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/platform/game_build.h"
#include "kh3ap/core/reflection/reflection_core.h"

#include <DynamicOutput/DynamicOutput.hpp>
#include "kh3ap/hooks/process_event_callbacks.h"
#include <Unreal/Property/FArrayProperty.hpp>
#include <Unreal/TArray.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/UObject.hpp>
#include <algorithm>

namespace kh3ap::party_tree
{
    using namespace RC;
    using namespace RC::Unreal;
    using party_native::read_object_like_property;

    namespace
    {
        FName unpossessed;

        // APawn sends this before AAIController cleans its brain. The pawn's
        // Controller field is already null, but OldController still owns Pawn.
        void before_unpossessed(UObject* pawn, UFunction* function, void* params)
        {
            if (!function || function->GetNamePrivate() != unpossessed ||
                !is_uobject_valid_fast(pawn))
            {
                return;
            }
            const auto name = pawn->GetClassPrivate()->GetName();
            const auto& definitions = party_catalog::custom_party_ai_definitions;
            const auto definition = std::find_if(definitions.begin(), definitions.end(),
                                                 [&](const auto& candidate)
                                                 {
                                                     return candidate.pawn_class_name == name;
                                                 });
            if (definition == definitions.end())
            {
                return;
            }

            auto* controller = try_read_function_object_param(function, params, L"OldController");
            if (read_object_like_property(controller, L"Pawn") != pawn)
            {
                return;
            }
            auto* brain = read_object_like_property(controller, L"BrainComponent");
            if (!brain || read_object_like_property(brain, L"AIOwner") != controller)
            {
                return;
            }
            auto* tree = read_object_like_property(pawn, L"MyAIBehavior");
            std::wstring full_name;
            if (!try_get_uobject_full_name_fast(tree, full_name) ||
                full_name != std::wstring(L"BehaviorTree ") + std::wstring(definition->tree_path))
            {
                return;
            }

            auto* nodes = brain->GetPropertyByNameInChain(L"NodeInstances");
            if (!nodes || !nodes->IsA<FArrayProperty>() || nodes->GetOffset_Internal() != 0x280)
            {
                return;
            }
            const auto arrays = try_read_current_process_value<InstanceArrays>(
                reinterpret_cast<uintptr_t>(brain) + 0x260);
            if (!arrays || !arrays->valid() ||
                try_read_current_process_value<uintptr_t>(arrays->known.data) !=
                    reinterpret_cast<uintptr_t>(tree))
            {
                return;
            }
            const auto address =
                arrays->known.data + (arrays->known.count - 1) * sizeof(KnownInstance);
            const auto tail = try_read_current_process_value<KnownInstance>(address);
            if (!tail)
            {
                return;
            }

            const bool stale = stale_tail(
                *arrays, *tail,
                [&](int i)
                {
                    return try_read_current_process_value<ActiveInstance>(
                        arrays->stack.data + i * sizeof(ActiveInstance));
                },
                [](uintptr_t root)
                {
                    return is_uobject_valid_fast(reinterpret_cast<UObject*>(root));
                });
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            Output::send<LogLevel::Normal>(STR("[KH3APProbeCpp] Party AI cleanup character={} "
                                               "active={} known={} bytes={} stale={}\n"),
                                           definition->display_name, arrays->stack.count,
                                           arrays->known.count, tail->memory.count, stale);
#endif
            if (!stale)
            {
                return;
            }

            // RemoveAllInstances revisits saved subtrees only when InstanceMemory.Num()
            // is nonzero. Leave the allocation and the entry owned by the engine,
            // which destroys both in KnownInstances.Reset() immediately afterward.
            static_assert(sizeof(TArray<uint8_t>) == sizeof(ArrayHeader));
            auto* memory =
                reinterpret_cast<TArray<uint8_t>*>(address + offsetof(KnownInstance, memory));
            memory->Reset();
            Output::send<LogLevel::Warning>(STR("[KH3APProbeCpp] Skipped stale party AI subtree "
                                                "character={} index={} bytes={}\n"),
                                            definition->display_name, arrays->known.count - 1,
                                            tail->memory.count);
        }
    } // namespace

    void install_cleanup_guard()
    {
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        if (native_build::identify(nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage) ==
            native_build::Build::Unsupported)
        {
            return;
        }
        unpossessed = FName(L"ReceiveUnpossessed", FNAME_Add);
        process_events::subscribe_pre(&before_unpossessed);
    }
} // namespace kh3ap::party_tree
