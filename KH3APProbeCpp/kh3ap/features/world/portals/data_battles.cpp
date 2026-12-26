#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "kh3ap/features/world/portals/data_battle_policy.h"
#include "kh3ap/features/world/portals/portal_reflection.h"
#include "kh3ap/features/world/portals/portal_presentation.h"
#include "kh3ap/core/objects/asset_load_helpers.h"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/AActor.hpp>
#include <Unreal/World.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/GameplayStatics.hpp>
#include <Unreal/TArray.hpp>
#include <Unreal/Property/FBoolProperty.hpp>

namespace kh3ap::portals
{
    using namespace RC::Unreal;
    namespace
    {
        constexpr auto symbol_class =
            L"/Game/Blueprints/Gimmick/rg_DLC/g_rg_symbol/g_rg_symbolBase.g_rg_symbolBase_C";
        constexpr auto computer_class =
            L"/Game/Blueprints/Gimmick/rg_DLC/g_rg_Computer/g_rg_Computer_01.g_rg_Computer_01_C";
        constexpr auto blade_root =
            L"/Game/Maps/GardenOfAssemblage/uasset/Textures/PortalDormantImages/30Percent/";
        constexpr auto portal_font = L"/Game/Blueprints/GoA/UI/KHGummi_Font.KHGummi_Font";
        constexpr std::array<const wchar_t*, 13> titles{L"BT", L"DW", L"TT",   L"HE", L"CA",
                                                        L"FZ", L"RA", nullptr, L"KG", L"BX",
                                                        L"MI", L"TS", nullptr};

        UObject* mark_texture(UObject* mid)
        {
            Call get(mid, L"K2_GetTextureParameterValue");
            if (!write_name_or_string_function_param(get.field(L"ParameterName"), get.data.data(),
                                                     L"Mark_Texture"))
            {
                throw std::runtime_error("data_mark_parameter");
            }
            get.run();
            return try_read_function_object_param(get.function, get.data.data(), L"ReturnValue");
        }

        UObject* room_computer(UObject* context, UObject* symbol)
        {
            // Resolve the current instance on each visit. Only the playable symbols'
            // level should be affected, never the main Garden's travel computer.
            if (!is_uobject_valid_fast(symbol))
            {
                return nullptr;
            }
            auto* level = symbol->GetOuterPrivate();
            auto* klass = find_loaded_runtime_asset_class(computer_class);
            if (!is_uobject_valid_fast(level) || !klass)
            {
                return nullptr;
            }
            TArray<AActor*> computers;
            UGameplayStatics::GetAllActorsOfClass(context, klass, computers);
            for (auto* actor : computers)
            {
                if (is_uobject_valid_fast(actor) && actor->GetOuterPrivate() == level)
                {
                    return actor;
                }
            }
            return nullptr;
        }

        bool active(UObject* reactor)
        {
            Call query(reactor, L"BP_IsGimmickComponentActive");
            query.run();
            auto* result = query.field(L"ReturnValue");
            if (!result->IsA<FBoolProperty>())
            {
                throw std::runtime_error("data_reactor_layout");
            }
            return static_cast<FBoolProperty*>(result)->GetPropertyValueInContainer(
                query.data.data());
        }
    } // namespace

    void PortalPresentation::tick_data_battles(Clock::time_point now, const FWeakObjectPtr& pawn,
                                               const GardenClears& clears)
    {
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        if (!data_pending && !access.space.bridge.empty() &&
            diagnostic_requests.update(access.space.bridge) && is_uobject_valid_fast(pawn.Get()))
        {
            capture_canvases(pawn.Get());
        }
#endif
        if (!data_pending || now < data_next_check)
        {
            return;
        }
        data_pending = false;
        auto* context = pawn.Get();
        if (!is_uobject_valid_fast(context))
        {
            return;
        }
        if (data_deadline == Clock::time_point{})
        {
            data_deadline = now + std::chrono::seconds(15);
        }
        ++step;
        if (std::any_of(symbols.begin(), symbols.end(),
                        [](auto& s)
                        {
                            return !s.actor.Get();
                        }))
        {
            // The cutscene sublevel owns duplicate 01/13 models with no playable reaction.
            if (auto* klass = find_loaded_runtime_asset_class(symbol_class))
            {
                TArray<AActor*> actors;
                UGameplayStatics::GetAllActorsOfClass(context, klass, actors);
                for (auto* actor : actors)
                {
                    if (!is_uobject_valid_fast(actor) ||
                        actor->GetFullName().find(
                            L"rg_03_gimmick.rg_03_gimmick:PersistentLevel.g_rg_symbol_") ==
                            std::wstring::npos)
                    {
                        continue;
                    }
                    const auto name = actor->GetClassPrivate()->GetName();
                    for (int id = 1; id <= 13; ++id)
                    {
                        if (name == std::wstring{L"g_rg_symbol_"} + (id < 10 ? L"0" : L"") +
                                        std::to_wstring(id) + L"_C")
                        {
                            symbols[id - 1].actor = make_uobject_weak(actor);
                        }
                    }
                }
            }
        }

        auto* computer = room_computer(context, symbols.front().actor.Get());
        auto* interaction = computer ? object_property(computer, L"TresReactor") : nullptr;
        if (interaction && active(interaction))
        {
            Call(interaction, L"BP_DeactivateGimmickComponent").run();
        }
        const bool computer_disabled = interaction && !active(interaction);
        bool complete = computer_disabled;
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        unsigned enabled_mask = 0;
#endif
        const bool ready = access.space.access_ready;
        const bool oath = access.space.items.contains(L"Oathkeeper");
        const bool oblivion = access.space.items.contains(L"Oblivion");
        for (int id = 1; id <= 13; ++id)
        {
            auto& symbol = symbols[id - 1];
            auto* actor = symbol.actor.Get();
            auto* reactor =
                is_uobject_valid_fast(actor) ? object_property(actor, L"TresReactor") : nullptr;
            if (!reactor)
            {
                complete = false;
                continue;
            }
            const bool open = ready && clears.unlocked(id, oath, oblivion);
            if (active(reactor) != open)
            {
                Call(actor, open ? L"BP_ActivateGimmick" : L"BP_DeactivateGimmick").run();
                Call(reactor,
                     open ? L"BP_ActivateGimmickComponent" : L"BP_DeactivateGimmickComponent")
                    .run();
                symbol.enabled.reset();
                if (active(reactor) != open)
                {
                    complete = false;
                }
            }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
            if (open)
            {
                enabled_mask |= 1u << (id - 1);
            }
#endif
            auto* mid = object_property(actor, L"temp_DynMat_01");
            auto* rim = object_property(actor, L"temp_DynMat_02");
            if (!mid || !rim)
            {
                complete = false;
                continue;
            }
            if (symbol.material.Get() != mid)
            {
                auto* original = mark_texture(mid);
                if (!is_uobject_valid_fast(original))
                {
                    complete = false;
                    continue;
                }
                symbol.original_bump_offset = read_scalar(mid, L"Mark_BumpOffset");
                symbol.material = make_uobject_weak(mid);
                symbol.original_mark = make_uobject_weak(original);
                symbol.enabled.reset();
            }
            if (symbol.enabled == open)
            {
                continue;
            }
            auto* mark = symbol.original_mark.Get();
            if (!open)
            {
                scalar(mid, L"Switch_Black", .94f);
                scalar(rim, L"Switch_Black", 1.f);
                scalar(mid, L"Switch_Mark", 0.f);
                if (id == xion)
                {
                    const std::wstring base{blade_root};
                    auto* light = load(context, base + L"Oathkeeper.Oathkeeper");
                    auto* dark = load(context, base + L"Oblivion.Oblivion");
                    mark = light && dark ? canvas(context, light, L"CrossedBlades", .5f, dark)
                                         : nullptr;
                }
                else if (id == saix)
                {
                    auto* font = load(context, portal_font);
                    mark = font ? canvas(context, font, saix_mark, .5f) : nullptr;
                }
                else
                {
                    const auto name = std::wstring{L"MenuWorldTitle"} + titles[id - 1];
                    auto* title =
                        load(context, L"/Game/UI/Icon/MenuWorldTitle/" + name + L"." + name);
                    // The title-screen Re Mind logo is overridden by the randomizer.
                    // Label the retail Scala artwork with the actual milestone instead.
                    const bool remind = id == 1;
                    auto* caption = remind ? load(context, portal_font) : nullptr;
                    mark = title && (!remind || caption)
                               ? canvas(context, title, name, .5f, caption)
                               : nullptr;
                }
            }
            if (!is_uobject_valid_fast(mark))
            {
                complete = false;
                continue;
            }
            // Stock depth shifts the title behind the rim when seen from either side.
            // Keep requirements centered and restore the original depth for open portals.
            scalar(mid, L"Mark_BumpOffset", open ? symbol.original_bump_offset : 0.f);
            texture(mid, L"Mark_Texture", mark);
            scalar(mid, L"Switch_Black", open ? 0.f : .94f);
            scalar(rim, L"Switch_Black", open ? 0.f : 1.f);
            scalar(mid, L"Switch_Mark", 1.f);
            symbol.enabled = open;
        }
        if (!complete && now < data_deadline)
        {
            data_pending = true;
            data_next_check = now + std::chrono::milliseconds(100);
            return;
        }
#if KH3AP_ENABLE_PERFORMANCE_DIAGNOSTICS
        RC::Output::send<RC::LogLevel::Normal>(
            STR("[KH3APProbeCpp] Data portals ready={} clears={} enabled_mask={} oathkeeper={} "
                "oblivion={} marks={} computer_disabled={} computer={}\n"),
            complete, clears.count(), enabled_mask, oath, oblivion, canvases.size(),
            computer_disabled,
            is_uobject_valid_fast(computer) ? computer->GetFullName() : L"missing");
#endif
        if (!complete)
        {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[KH3APProbeCpp] Data portal setup timed out\n"));
        }
    }
} // namespace kh3ap::portals
