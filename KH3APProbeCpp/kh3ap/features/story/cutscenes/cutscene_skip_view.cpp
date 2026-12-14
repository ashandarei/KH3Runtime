#include "kh3ap/core/objects/actor_owning_world.h"
#include <chrono>
#include "kh3ap/features/story/cutscenes/cutscene_skip_view.h"
#include "kh3ap/features/story/cutscenes/cutscene_skip_view_policy.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/core/input/sora_control_readiness.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/reflection/reflected_function_call.h"
#include "kh3ap/features/kh02/runtime/kh02_world_context.h"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/FProperty.hpp>
#include <stdexcept>
#include <cstring>

namespace kh3ap
{
    using namespace RC::Unreal;
    namespace
    {
        constexpr auto max_cutscene_view_parameter_bytes = 128;

        constexpr auto cutscene_hidden_opacity_threshold = 0.01f;
        constexpr auto cutscene_skip_fade_seconds = 0.3f;
        constexpr auto library_path = L"/Script/TresGame.Default__TresGameBlueprintLibrary";
        constexpr auto inspection_interval = std::chrono::milliseconds(100);
        constexpr auto handoff_timeout = std::chrono::seconds(30);
        constexpr int foreground_layer = 0;
        constexpr int skip_cover_layer =
            1; // PRE_FG leaves the game's FG skip callback independent.
        constexpr auto max_cover_hold = std::chrono::seconds(5);
        constexpr auto playable_settle = std::chrono::milliseconds(250);

        struct Call : ReflectedFunctionCall
        {
            Call(UObject* owner, const wchar_t* method)
                : ReflectedFunctionCall(owner, method, "cutscene_skip_view",
                                        max_cutscene_view_parameter_bytes)
            {
            }
        };

        float fade_amount(UObject* library, UObject* context, int layer)
        {
            Call amount(library, L"BPTresGetFadeAmount");
            amount.object(L"WorldContextObject", context);
            amount.integer(L"InLayer", layer);
            amount.run();
            auto* value = amount.param(L"ReturnValue");
            if (!value || value->GetClass().GetName() != L"FloatProperty" ||
                value->GetElementSize() != sizeof(float))
            {
                throw std::runtime_error("fade_amount_layout");
            }
            return *value->ContainerPtrToValuePtr<float>(amount.parameters.data());
        }

        bool fade_changing(UObject* library, UObject* context, int layer)
        {
            Call changing(library, L"BPTresIsFadeChange");
            changing.object(L"WorldContextObject", context);
            changing.integer(L"InLayer", layer);
            changing.run();
            return changing.boolean_result();
        }

        void reveal(UObject* library, UObject* context, int layer)
        {
            Call cancel(library, L"BPTresCancelFade");
            cancel.object(L"WorldContextObject", context);
            cancel.integer(L"InLayer", layer);
            cancel.number(L"InFadeTime", cutscene_skip_fade_seconds);
            cancel.boolean(L"InApplyGameSpeed", false);
            cancel.run();
        }

        void set_skip_cover(UObject* library, UObject* context, float opacity)
        {
            Call cover(library, L"BPTresSetFadeColorAndAmount");
            cover.object(L"WorldContextObject", context);
            cover.integer(L"InLayer", skip_cover_layer);
            cover.numbers(L"InFadeColor", {0.f, 0.f, 0.f, 1.f});
            cover.number(L"InAmount", opacity);
            cover.run();
        }

        UObject* controlled_pawn(UObject* library, UObject* world)
        {
            Call local(library, L"GetLocalTresPlayerPawnBase");
            local.object(L"WorldContextObject", world);
            local.run();
            auto* pawn = local.result();
            if (!is_uobject_valid_fast(pawn) || actor_owning_world(pawn) != world ||
                !runtime_sora_control_ready(pawn))
            {
                return nullptr;
            }
            return pawn;
        }

        bool cinematic_active(UObject* library, UObject* pawn)
        {
            Call cinematic(library, L"TresIsCinematicMode");
            cinematic.object(L"WorldContextObject", pawn);
            cinematic.run();
            return cinematic.boolean_result();
        }

        bool loading_closed_and_unpaused(UObject* library, UObject* world)
        {
            Call loading(library, L"TresUI_IsClosedLoadingScreen");
            loading.run();
            Call paused(require_loaded_object(L"/Script/Engine.Default__GameplayStatics"),
                        L"IsGamePaused");
            paused.object(L"WorldContextObject", world);
            paused.run();
            return loading.boolean_result() && !paused.boolean_result();
        }
    } // namespace

    void CutsceneSkipView::cover_auto_skip(UObject* world)
    {
        if (!is_uobject_valid_fast(world) || world != kh02_current_world() ||
            kh02_world_kind(world) == Kh02WorldKind::story)
        {
            return;
        }
        try
        {
            auto* instance = try_read_reflected_object_property_value(world, L"OwningGameInstance");
            if (!is_uobject_valid_fast(instance))
            {
                return;
            }
            auto* library = require_loaded_object(library_path);
            const auto opacity = fade_amount(library, world, skip_cover_layer);
            const auto changing = fade_changing(library, world, skip_cover_layer);
            const bool continuing_cover = cover_deadline && cover_instance.Get() == instance &&
                                          cutscene_skip_cover_owned(opacity, changing);
            if (!continuing_cover && (opacity != 0.f || changing))
            {
                return;
            }
            cover_instance = make_uobject_weak(instance);
            cover_world = make_uobject_weak(world);
            cover_deadline = std::chrono::steady_clock::now() + max_cover_hold;
            cover_next_check = {};
            playable_since.reset();
            if (opacity == 0.f)
            {
                set_skip_cover(library, world, cutscene_skip_cover_opacity);
                // A layer that rounds the value cannot distinguish our cover
                // from the game's next fade. Undo it while we still own this call.
                if (fade_amount(library, world, skip_cover_layer) != cutscene_skip_cover_opacity)
                {
                    set_skip_cover(library, world, 0.f);
                    cover_deadline.reset();
                }
            }
        }
        catch (const std::exception& error)
        {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[KH3APProbeCpp] Skip cover unavailable: {}\n"),
                std::wstring(error.what(), error.what() + std::strlen(error.what())));
        }
    }

    void CutsceneSkipView::update_cover(bool skip_pending)
    {
        if (!cover_deadline)
        {
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now < cover_next_check)
        {
            return;
        }
        cover_next_check = now + inspection_interval;
        auto* instance = cover_instance.Get();
        if (!is_uobject_valid_fast(instance))
        {
            cover_deadline = {};
            return;
        }
        try
        {
            auto* library = require_loaded_object(library_path);
            // The game instance outlives its world. Release through the same owner on travel.
            if (!cutscene_skip_cover_owned(fade_amount(library, instance, skip_cover_layer),
                                           fade_changing(library, instance, skip_cover_layer)))
            {
                cover_deadline = {};
                return;
            }
            auto* world = kh02_current_world();
            if (now < *cover_deadline && is_uobject_valid_fast(world) &&
                cover_world.Get() == world && loading_closed_and_unpaused(library, world))
            {
                auto* pawn = skip_pending ? nullptr : controlled_pawn(library, world);
                if (!pawn || cinematic_active(library, pawn))
                {
                    playable_since.reset();
                    return;
                }
                if (!playable_since)
                {
                    playable_since = now;
                }
                if (now - *playable_since < playable_settle)
                {
                    return;
                }
            }
            reveal(library, instance, skip_cover_layer);
            cover_deadline = {};
        }
        catch (const std::exception& error)
        {
            // Use the same setter that successfully placed the cover if a
            // readiness query or the animated reveal becomes unavailable.
            try
            {
                auto* library = require_loaded_object(library_path);
                if (cutscene_skip_cover_owned(fade_amount(library, instance, skip_cover_layer),
                                              fade_changing(library, instance, skip_cover_layer)))
                {
                    set_skip_cover(library, instance, 0.f);
                }
            }
            catch (const std::exception&)
            {
                if (now < *cover_deadline)
                {
                    return;
                }
            }
            RC::Output::send<RC::LogLevel::Warning>(STR("[KH3APProbeCpp] Skip cover cleanup: {}\n"),
                std::wstring(error.what(), error.what() + std::strlen(error.what())));
            cover_deadline = {};
        }
    }

    void CutsceneSkipView::reset()
    {
        pending = false;
        clearing = false;
        source_actor = {};
        source_world = {};
        source_name.clear();
    }

    void CutsceneSkipView::cancel()
    {
        reset();
        if (cover_deadline)
        {
            // Release just our marked PRE_FG cover if disabled mid-skip.
            cover_deadline = std::chrono::steady_clock::now();
            cover_next_check = {};
            update_cover(false);
        }
    }

    void CutsceneSkipView::arm(UObject* source)
    {
        reset();
        if (!is_uobject_valid_fast(source) ||
            !cutscene_skip_view_scene(source->GetClassPrivate()->GetPathName()))
        {
            return;
        }
        auto* world = actor_owning_world(source);
        if (!is_uobject_valid_fast(world) || world != kh02_current_world())
        {
            return;
        }
        source_actor = make_uobject_weak(source);
        source_world = make_uobject_weak(world);
        source_name = source->GetPathName();
        deadline = std::chrono::steady_clock::now() + handoff_timeout;
        next_check = {};
        pending = true;
    }

    void CutsceneSkipView::tick(bool skip_pending)
    {
        update_cover(skip_pending);
        // Only a real Skip marker arms this bounded transaction. Idle frames
        // perform no world, pawn, UI or fade discovery.
        if (!pending)
        {
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now < next_check)
        {
            return;
        }
        next_check = now + inspection_interval;
        auto* world = source_world.Get();
        if (!is_uobject_valid_fast(world) || world != kh02_current_world() || now > deadline)
        {
            reset();
            return;
        }
        if (is_uobject_valid_fast(source_actor.Get()))
        {
            return;
        }
        try
        {
            auto* library = require_loaded_object(library_path);
            auto* pawn = controlled_pawn(library, world);
            if (!pawn)
            {
                return;
            }
            Call loading(library, L"TresUI_IsClosedLoadingScreen");
            loading.run();
            Call paused(require_loaded_object(L"/Script/Engine.Default__GameplayStatics"),
                        L"IsGamePaused");
            paused.object(L"WorldContextObject", pawn);
            paused.run();
            if (!cutscene_skip_view_ready({true, true, true, loading.boolean_result(),
                                           paused.boolean_result(), cinematic_active(library, pawn)}))
            {
                return;
            }
            const float opacity = fade_amount(library, pawn, foreground_layer);
            const bool animating = fade_changing(library, pawn, foreground_layer);
            if (std::isfinite(opacity) && opacity <= cutscene_hidden_opacity_threshold &&
                !animating)
            {
                if (clearing)
                {
                    RC::Output::send<RC::LogLevel::Normal>(
                        STR("[KH3APProbeCpp] CutsceneSkipView verified source={}\n"), source_name);
                }
                reset();
                return;
            }
            if (!clearing && cutscene_skip_view_stuck(opacity, animating))
            {
                reveal(library, pawn, foreground_layer);
                clearing = true;
                RC::Output::send<RC::LogLevel::Normal>(
                    STR("[KH3APProbeCpp] CutsceneSkipView releasing retired-source fade "
                        "source={}\n"),
                    source_name);
            }
        }
        catch (const std::exception& error)
        {
            RC::Output::send<RC::LogLevel::Warning>(
                STR("[KH3APProbeCpp] CutsceneSkipView failed source={} reason={}\n"), source_name,
                std::wstring(error.what(), error.what() + std::strlen(error.what())));
            reset();
        }
    }
} // namespace kh3ap
