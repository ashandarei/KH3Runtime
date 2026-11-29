#include "kh3ap/bridge/transport/bridge_channels.h"
#include "kh3ap/features/story/minigames/minigame_reward_service.h"
#include "kh3ap/features/story/minigames/pooh_reward_tracker.h"
#include "kh3ap/features/story/minigames/minigame_reward_rules.h"
#include "kh3ap/bridge/transport/bridge_io_helpers.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/features/grants/grant_internal_call_depth.h"
#include "kh3ap/bridge/serialization/json_fields.h"
#include "kh3ap/bridge/utilities.h"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/UScriptStruct.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <Unreal/Property/FArrayProperty.hpp>
#include <Unreal/FScriptArray.hpp>
#include <Unreal/NameTypes.hpp>
#include <Unreal/FFrame.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/UClass.hpp>
#include <cstring>
#include <stdexcept>
#include <vector>
#include <algorithm>
#include <map>
#include <set>
#include <sstream>
using namespace RC;
using namespace RC::Unreal;
namespace kh3ap
{
    namespace
    {

        constexpr auto hook_path = L"/Script/TresGame.TresRemunerationStatics:GetRemunerationData";
        constexpr auto state_file = channels::runtime_minigame_rewards_file;
    } // namespace
    struct RuntimeMinigameRewardService::Impl
    {
        using Thunk = void (*)(UObject*, FFrame&, void*);
        inline static Impl* instance{};
        std::function<std::optional<std::filesystem::path>()> bridge_dir;
        PoohRewardTracker pooh;
        Thunk original{};
        int crc_offset{}, array_offset{};
        struct Reward
        {
            std::wstring key;
            std::vector<std::wstring> tokens;
        };
        std::map<uint32_t, Reward> rewards;
        std::filesystem::path bridge;
        std::wstring seed;
        int64_t slot{};
        std::set<std::wstring> completed;
        explicit Impl(decltype(bridge_dir) dir, PoohRewardTracker::PlayableSora pawn)
            : bridge_dir(std::move(dir)), pooh(bridge_dir, std::move(pawn))
        {
        }
        ~Impl()
        {
            if (original)
            {
                auto* fn = UObjectGlobals::StaticFindObject<UFunction*>(UFunction::StaticClass(),
                                                                        nullptr, hook_path);
                if (is_uobject_valid_fast(fn) && fn->GetFuncPtr() == thunk)
                {
                    fn->SetFuncPtr(original);
                }
            }
            if (instance == this)
            {
                instance = nullptr;
            }
        }
        bool scope()
        {
            const auto dir = bridge_dir();
            if (!dir)
            {
                return false;
            }
            if (*dir == bridge)
            {
                return !rewards.empty();
            }
            auto document = JsonObject::read_seed(*dir / "slot_data.json");
            if (!document.valid())
            {
                return false;
            }
            const auto identity = document.object_field("kh3_seed");
            auto name = identity.string_field("seed_name").value_or(L"");
            auto player = identity.int64_field("slot").value_or(0);
            if (name.empty() || player < 1)
            {
                return false;
            }
            rewards.clear();
            completed.clear();
            bridge = *dir;
            seed = name;
            slot = player;
            for (const auto& row : document.object_field("bridge").objects_field("locations"))
            {
                if (row.string_field("type").value_or(L"") != L"minigame_reward")
                {
                    continue;
                }
                auto key = row.string_field("source_id").value_or(L"");
                if (minigame_reward_owner(key).empty())
                {
                    continue;
                }
                const auto crc = minigame_reward_crc(key);
                if (row.int64_field("minigame_reward_crc").value_or(-1) != crc)
                {
                    continue;
                }
                auto tokens = row.string_array_field("minigame_reward_tokens");
                if (tokens.empty() || tokens.size() > 8)
                {
                    continue;
                }
                rewards.emplace(crc, Reward{key, std::move(tokens)});
            }
            auto previous = read_text_file(bridge / state_file);
            if (previous &&
                JsonFieldReader::string_field(*previous, "schema").value_or(L"") ==
                    L"kh3ap.minigame_rewards.v1" &&
                JsonFieldReader::string_field(*previous, "seed_name").value_or(L"") == seed &&
                JsonFieldReader::int64_field(*previous, "slot").value_or(0) == slot &&
                JsonFieldReader::string_field(*previous, "source").value_or(L"") ==
                    L"remuneration_reward")
            {
                for (auto& key :
                     JsonFieldReader::string_array_field(*previous, "completed_rewards"))
                {
                    if (auto it = rewards.find(minigame_reward_crc(key));
                        it != rewards.end() && it->second.key == key)
                    {
                        completed.insert(key);
                    }
                }
            }
            return !rewards.empty();
        }
        bool persist()
        {
            std::ostringstream json;
            json << "{\"schema\":\"kh3ap.minigame_rewards.v1\",\"source\":\"remuneration_reward\","
                    "\"seed_name\":\""
                 << json_escape(seed) << "\",\"slot\":" << slot << ",\"completed_rewards\":[";
            bool first = true;
            for (auto& key : completed)
            {
                if (!first)
                {
                    json << ',';
                }
                first = false;
                json << '"' << json_escape(key) << '"';
            }
            json << "]}\n";
            return write_text_file_atomic_verified(bridge / state_file, json.str());
        }
        static std::vector<std::wstring> callers(FFrame& stack)
        {
            std::vector<std::wstring> names;
            auto* frame = reinterpret_cast<FFrame_50_AndBelow*>(&stack);
            for (int depth = 0; depth < 4 && frame; ++depth)
            {
                std::wstring name;
                if (try_get_uobject_full_name_fast(frame->Object, name))
                {
                    names.push_back(std::move(name));
                }
                if (frame->PreviousFrame == frame)
                {
                    break;
                }
                frame = frame->PreviousFrame;
            }
            return names;
        }
        static void thunk(UObject* context, FFrame& stack, void* result)
        {
            // Capture the Blueprint caller before the native thunk advances the VM.
            std::vector<std::wstring> owners;
            try
            {
                if (!RuntimeGrantInternalCallDepth::is_active())
                {
                    owners = callers(stack);
                }
            }
            catch (...)
            {
            }
            instance->original(context, stack, result);
            try
            {
                instance->award(owners, result);
            }
            catch (...)
            {
            }
        }
        void award(const std::vector<std::wstring>& owners, void* result)
        {
            if (!result || owners.empty() || !scope())
            {
                return;
            }
            auto* bytes = static_cast<std::byte*>(result);
            const auto it = rewards.find(*reinterpret_cast<uint32_t*>(bytes + crc_offset));
            if (it == rewards.end())
            {
                return;
            }
            const auto& reward = it->second;
            bool matched = false;
            for (auto& name : owners)
            {
                if (minigame_reward_caller_matches(reward.key, name))
                {
                    matched = true;
                    break;
                }
            }
            if (!matched)
            {
                return;
            }
            auto* array = reinterpret_cast<FScriptArray*>(bytes + array_offset);
            if (array->Num() != reward.tokens.size() || !array->GetData())
            {
                return;
            }
            auto* items = static_cast<FName*>(array->GetData());
            for (int i = 0; i < array->Num(); ++i)
            {
                if (items[i].ToString() != reward.tokens[i])
                {
                    return;
                }
            }
            // These specific Blueprint branches select prizes after scoring. Record
            // only that selection, never a global item grant or a table inspection.
            // Persist before suppressing the vanilla reward so an I/O error cannot
            // silently consume a check. Repeated tiers stay suppressed after reload.
            const bool added = completed.insert(reward.key).second;
            if (added && !persist())
            {
                completed.erase(reward.key);
                return;
            }
            for (int i = 0; i < array->Num(); ++i)
            {
                items[i] = FName{};
            }
            Output::send<LogLevel::Warning>(
                STR("[KH3APProbeCpp] Minigame reward={} new_check={} native_prize=suppressed\n"),
                reward.key, added);
        }
        void install_once()
        {
            if (original)
            {
                return;
            }
            pooh.initialize();
            auto* fn = UObjectGlobals::StaticFindObject<UFunction*>(UFunction::StaticClass(),
                                                                    nullptr, hook_path);
            if (!is_uobject_valid_fast(fn) || !(fn->GetFunctionFlags() & FUNC_Native) ||
                !fn->GetFuncPtr())
            {
                return;
            }
            auto* ret = find_function_param_by_name(fn, L"ReturnValue");
            if (!ret || ret->GetClass().GetName() != L"StructProperty")
            {
                return;
            }
            auto* structure = static_cast<FStructProperty*>(ret)->GetStruct();
            if (!is_uobject_valid_fast(structure) ||
                structure->GetName() != L"TresRemunerationData")
            {
                return;
            }
            auto* crc = find_struct_field_by_name(structure, L"Crc");
            auto* array = find_struct_field_by_name(structure, L"ItemKeyArray");
            if (!crc || crc->GetClass().GetName() != L"UInt32Property" ||
                crc->GetElementSize() != sizeof(uint32_t) || !array ||
                array->GetClass().GetName() != L"ArrayProperty" ||
                array->GetElementSize() != sizeof(FScriptArray))
            {
                return;
            }
            auto* inner = static_cast<FArrayProperty*>(array)->GetInner();
            if (!inner || inner->GetClass().GetName() != L"NameProperty" ||
                inner->GetElementSize() != sizeof(FName))
            {
                return;
            }
            crc_offset = crc->GetOffset_Internal();
            array_offset = array->GetOffset_Internal();
            if (crc_offset < 0 || array_offset < 0 ||
                crc_offset + sizeof(uint32_t) > ret->GetElementSize() ||
                array_offset + sizeof(FScriptArray) > ret->GetElementSize())
            {
                return;
            }
            original = fn->GetFuncPtr();
            instance = this;
            fn->SetFuncPtr(thunk);
            Output::send<LogLevel::Warning>(
                STR("[KH3APProbeCpp] Minigame item reward hook installed mode=event_driven\n"));
        }
    };
    RuntimeMinigameRewardService::RuntimeMinigameRewardService(
        std::function<std::optional<std::filesystem::path>()> dir, std::function<UObject*()> pawn)
        : impl_(std::make_unique<Impl>(std::move(dir), std::move(pawn)))
    {
    }
    RuntimeMinigameRewardService::~RuntimeMinigameRewardService() = default;
    void RuntimeMinigameRewardService::install_once()
    {
        impl_->install_once();
    }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
    UObject* RuntimeMinigameRewardService::diagnostic_controller()
    {
        auto* impl = Impl::instance;
        return impl ? impl->pooh.diagnostic_controller() : nullptr;
    }
#endif

    void RuntimeMinigameRewardService::tick()
    {
        impl_->pooh.tick();
    }
} // namespace kh3ap
