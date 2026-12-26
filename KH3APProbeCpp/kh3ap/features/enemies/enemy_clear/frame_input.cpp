#include "kh3ap/features/enemies/enemy_clear/service_impl.h"
#include "kh3ap/features/enemies/enemy_clear/support.h"
#include "kh3ap/core/input/controller_input.h"
#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/features/player/player_state_ids.h"
#include "kh3ap/features/grants/vbonus/vbonus_grant_call_helpers.h"
#include "kh3ap/features/player/controller_abilities/models.h"

#include <Unreal/UObject.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/FProperty.hpp>
#include <nlohmann/json.hpp>

#include <stdexcept>

namespace kh3ap
{
    using namespace RC::Unreal;
    using namespace enemy_clear_detail;

    namespace
    {
        using Json = nlohmann::json;
        using namespace frame_input;

        int bounded(const Json& value, int low, int high)
        {
            if (!value.is_number_integer() || value < low || value > high)
            {
                throw std::runtime_error("invalid_frame_integer");
            }
            return value.get<int>();
        }

        template <size_t N>
        std::optional<std::array<float, N>> vector_field(const Json& data, const char* name)
        {
            if (!data.contains(name))
            {
                return {};
            }
            const auto& field = data.at(name);
            if (!field.is_array() || field.size() != N)
            {
                throw std::runtime_error("invalid_frame_vector");
            }
            std::array<float, N> result{};
            for (size_t i = 0; i < N; ++i)
            {
                const float value = field[i].get<float>();
                if (!std::isfinite(value) || std::abs(value) > 1000000)
                {
                    throw std::runtime_error("invalid_frame_coordinate");
                }
                result[i] = value;
            }
            return result;
        }

        Step parse_step(const Json& item)
        {
            Step step;
            // Literal RLE rows are compact enough for long continuous movies.
            const auto& pad = item.is_object() ? item.at("pad") : item;
            if (!pad.is_array() || pad.size() != 6)
            {
                throw std::runtime_error("invalid_frame_pad");
            }
            step.frames = bounded(pad[0], 1, frame_limit);
            for (int i = 0; i < 4; ++i)
            {
                step.pad[i] = bounded(pad[i + 1], -1000, 1000);
            }
            step.pad[4] = bounded(pad[5], 0, (1 << buttons.size()) - 1);
            if (item.is_object())
            {
                step.walk = vector_field<3>(item, "walk");
                step.look = vector_field<3>(item, "look");
                step.aim = vector_field<2>(item, "aim");
                step.near_point = vector_field<5>(item, "near");
                step.altitude = vector_field<2>(item, "altitude");
                step.lock = item.value("lock", "");
                step.optional = item.value("optional", false);
                if (item.contains("min"))
                {
                    step.minimum = bounded(item.at("min"), 0, step.frames);
                }
                if (item.contains("state"))
                {
                    step.state = bounded(item.at("state"), 0, 1000000);
                }
                if (item.contains("leave"))
                {
                    step.leave = bounded(item.at("leave"), 0, 1000000);
                }
                if (item.contains("marker"))
                {
                    step.marker = bounded(item.at("marker"), 0, 16);
                }
                if (item.contains("time"))
                {
                    step.time = item.at("time").get<float>();
                    if (!std::isfinite(*step.time) || *step.time < 0 || *step.time > 3600)
                    {
                        throw std::runtime_error("invalid_frame_timer");
                    }
                }
                if ((step.walk && ((*step.walk)[2] < 0 || (*step.walk)[2] > 1000)) ||
                    (step.aim && (!step.look || (*step.aim)[0] <= 0 || (*step.aim)[1] <= 0)) ||
                    (step.near_point && ((*step.near_point)[3] < 0 || (*step.near_point)[4] < 0)) ||
                    (step.altitude && (*step.altitude)[0] > (*step.altitude)[1]) ||
                    (!step.lock.empty() && (step.optional || step.lock.size() > 256 || step.pad[4] != 4)))
                {
                    throw std::runtime_error("invalid_frame_condition");
                }
            }
            return step;
        }

        void send_buttons(UObject* controller, int& previous, int mask)
        {
            for (size_t i = 0; i < buttons.size(); ++i)
            {
                const auto bit = 1 << i;
                if ((previous ^ mask) & bit)
                {
                    runtime_controller_action_input(controller, buttons[i], (mask & bit) != 0);
                    previous ^= bit;
                }
            }
        }

        float world_time(UObject* pawn)
        {
            auto* library = UObjectGlobals::StaticFindObject<UObject*>(
                nullptr, nullptr, L"/Script/Engine.Default__GameplayStatics");
            Call query(library, L"GetTimeSeconds");
            auto* field = query.field(L"ReturnValue");
            if (field->GetClass().GetName() != L"FloatProperty" || field->GetElementSize() != sizeof(float) ||
                !write_object_function_param(query.function, query.params.data(), L"WorldContextObject", pawn))
            {
                throw std::runtime_error("frame_clock_unavailable");
            }
            query.invoke();
            return *field->ContainerPtrToValuePtr<float>(query.params.data());
        }

        UObject* story_manager(UObject* level)
        {
            static constexpr auto path = L"/Game/Levels/bx/bx_02/umap/bx_02_FlashTracer_Main."
                                         L"bx_02_FlashTracer_Main:PersistentLevel.g_bx_FlashTracerMgr_18";
            // The same package path is reused on Retry. A lookup by path alone
            // can still resolve the streamed level from the previous world.
            static thread_local FWeakObjectPtr cached;
            const auto matches = [level](UObject* actor) {
                return is_uobject_valid_fast(actor) && actor->GetName() == L"g_bx_FlashTracerMgr_18" &&
                       actor->GetPathName().starts_with(L"/Game/Levels/bx/bx_02/umap/bx_02_FlashTracer_Main.") &&
                       actor_owning_world(actor) == level;
            };
            auto* manager = cached.Get();
            if (!matches(manager))
            {
                manager = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, path);
            }
            if (!matches(manager))
            {
                std::vector<UObject*> actors;
                UObjectGlobals::FindAllOf(L"g_bx_FlashTracerMgr_C", actors);
                auto it = std::find_if(actors.begin(), actors.end(), matches);
                if (it == actors.end())
                {
                    throw std::runtime_error("flash_tracer_not_loaded");
                }
                manager = *it;
            }
            auto* course = manager->GetPropertyByNameInChain(L"CurrentCourse");
            if (!course || course->GetElementSize() != 1 ||
                (course->GetClass().GetName() != L"EnumProperty" && course->GetClass().GetName() != L"ByteProperty") ||
                *course->ContainerPtrToValuePtr<uint8_t>(manager) != 0)
            {
                throw std::runtime_error("requires_story_flash_tracer");
            }
            cached = manager;
            return manager;
        }

        float course_time(UObject* timer)
        {
            Call now(timer, L"GetNowTime");
            auto* field = now.field(L"ReturnValue");
            if (field->GetClass().GetName() != L"FloatProperty" || field->GetElementSize() != sizeof(float))
            {
                throw std::runtime_error("flash_tracer_timer_layout");
            }
            now.invoke();
            const auto seconds = *field->ContainerPtrToValuePtr<float>(now.params.data());
            if (!std::isfinite(seconds) || seconds < 0)
            {
                throw std::runtime_error("invalid_flash_tracer_timer");
            }
            return seconds;
        }

        // The cast state precedes the projectile. Use a bounded lookup after the
        // windup, then follow only the weak handle until the effect expires.
        void sample_wind(FrameInputMovie& movie, Sample& sample)
        {
            movie.cast_frames = sample.state == player_state_ids::fire_magic ? movie.cast_frames + 1 : 0;
            if (movie.cast_frames == 24 || (movie.cast_frames == 40 && !movie.aero_frames))
            {
                std::vector<UObject*> spells;
                UObjectGlobals::FindAllOf(L"TresProj_MagAeroNml_C", spells);
                float nearest = 5000;
                movie.aero_frames = 0;
                for (auto* spell : spells)
                {
                    if (!is_uobject_valid_fast(spell) || actor_owning_world(spell) != movie.world.Get())
                    {
                        continue;
                    }
                    auto p = position(spell);
                    const auto distance = std::hypot(p[0] - sample.pos[0], p[1] - sample.pos[1], p[2] - sample.pos[2]);
                    if (distance < nearest)
                    {
                        nearest = distance;
                        movie.aero = spell;
                        movie.aero_frames = 240;
                        movie.wind_age = 0;
                        movie.launcher = FWeakObjectPtr{};
                    }
                }
            }
            if (movie.aero_frames > 0)
            {
                // The damage effect and the jump prompt have distinct actors.
                // Check for the latter only around a verified cast, including
                // its delayed final hit. Never infer a launch from proximity.
                const int age = movie.wind_age++;
                if (!is_uobject_valid_fast(movie.launcher.Get()) &&
                    (age == 0 || age == 40 || age == 80 || age == 100 || age == 115 || age == 135 || age == 165))
                {
                    std::vector<UObject*> launchers;
                    UObjectGlobals::FindAllOf(L"TresProj_MagAeroCylinder_C", launchers);
                    for (auto* effect : launchers)
                    {
                        if (is_uobject_valid_fast(effect) && actor_owning_world(effect) == movie.world.Get())
                        {
                            movie.launcher = effect;
                            break;
                        }
                    }
                }
                auto* spell = movie.aero.Get();
                if (is_uobject_valid_fast(spell) && actor_owning_world(spell) == movie.world.Get())
                {
                    sample.aero = position(spell);
                }
                auto* lift = movie.launcher.Get();
                if (is_uobject_valid_fast(lift) && actor_owning_world(lift) == movie.world.Get())
                {
                    sample.launcher = position(lift);
                }
                --movie.aero_frames;
            }
        }

        void read_course(FrameInputMovie& movie, Sample& sample)
        {
            auto* manager = movie.manager.Get();
            auto* timer = movie.timer.Get();
            if (!is_uobject_valid_fast(manager) || actor_owning_world(manager) != movie.world.Get() ||
                !is_uobject_valid_fast(timer) ||
                try_read_reflected_object_property_value(manager, L"MissionTimer") != timer)
            {
                throw std::runtime_error("flash_tracer_replaced");
            }
            sample.timer = course_time(timer);
            sample.started = property_bool(manager, L"Started", false);
            sample.marker = property_int(manager, L"LocationMarkerIndex");
            sample.score = property_int(manager, L"Score");
        }
    }

    UObject* RuntimeEnemyClearService::Impl::selected_flow_actor(UObject* controller, UObject* expected_world)
    {
        auto* spot = try_read_reflected_object_property_value(controller, L"m_pAthleticFlowStartPointDispComponent");
        if (!is_uobject_valid_fast(spot))
        {
            return nullptr;
        }
        Call query(spot, L"GetOwner");
        query.invoke();
        auto* owner = try_read_function_object_param(query.function, query.params.data(), L"ReturnValue");
        return is_uobject_valid_fast(owner) && actor_owning_world(owner) == expected_world ? owner : nullptr;
    }

    void RuntimeEnemyClearService::after_engine_frame() noexcept
    {
        ++impl_->movie.tick;
        if (impl_->movie.running())
        {
            impl_->play_input_frame();
        }
    }

    void RuntimeEnemyClearService::Impl::end_movie(const char* reason) noexcept
    {
        movie.active = false;
        movie.result = reason;
        movie.neutral = 2;
        auto* controller = movie.controller.Get();
        if (!is_uobject_valid_fast(controller))
        {
            movie.neutral = 0;
            return;
        }
        // Release each held button independently, even after an interrupted input.
        for (size_t i = 0; i < frame_input::buttons.size(); ++i)
        {
            if (movie.buttons_down & (1 << i))
            {
                try
                {
                    runtime_controller_action_input(controller, frame_input::buttons[i], false);
                    movie.buttons_down &= ~(1 << i);
                }
                catch (...)
                {
                    movie.result = "release_failed";
                }
            }
        }
        try
        {
            runtime_controller_stick_input(controller, 0, 0);
            runtime_controller_look_input(controller, 0, 0);
        }
        catch (...)
        {
            movie.result = "release_failed";
        }
    }

    void RuntimeEnemyClearService::Impl::play_input_frame() noexcept
    {
        try
        {
            auto* controller = movie.controller.Get();
            auto* pawn = movie.pawn.Get();
            auto* level = movie.world.Get();
            if (!movie.active)
            {
                --movie.neutral;
                if (is_uobject_valid_fast(controller) && is_uobject_valid_fast(pawn) &&
                    try_read_reflected_object_property_value(controller, L"Pawn") == pawn &&
                    actor_world(pawn) == level && is_uobject_valid_fast(level))
                {
                    send_buttons(controller, movie.buttons_down, 0);
                    runtime_controller_stick_input(controller, 0, 0);
                    runtime_controller_look_input(controller, 0, 0);
                }
                return;
            }
            const auto now = Clock::now();
            if (now >= movie.lease)
            {
                end_movie("expired");
                return;
            }
            if (!is_uobject_valid_fast(level) || !is_uobject_valid_fast(pawn) ||
                !is_uobject_valid_fast(controller) || actor_world(pawn) != level ||
                try_read_reflected_object_property_value(pawn, L"Controller") != controller ||
                controlled_combat_pawn() != pawn)
            {
                end_movie("ownership_changed");
                return;
            }
            frame_input::Sample sample;
            read_course(movie, sample);
            if (!movie.started && !sample.started)
            {
                if (now >= movie.wait_until)
                {
                    movie.active = false;
                    movie.result = "countdown_timeout";
                }
                return;
            }
            if (!config.special_battle_mode_active || config.special_battle_mode_active())
            {
                end_movie("battle");
                return;
            }
            if (movie.trace.empty())
            {
                movie.first = now;
            }
            movie.started = true;
            sample.tick = movie.tick;
            sample.us = std::chrono::duration_cast<std::chrono::microseconds>(now - movie.first).count();
            sample.seconds = world_time(pawn);
            sample.pos = position(pawn);
            sample_camera(controller, sample.camera, sample.rotation);
            sample.state = static_cast<int>(integer(pawn, L"GetStateID"));
            sample.facing = rotation(pawn)[1];
            sample_wind(movie, sample);
            if (!sample.started)
            {
                sample.row = movie.row;
                movie.trace.push_back(std::move(sample));
                end_movie("course_stopped");
                return;
            }
            if (!gameplay(pawn) || held_camera(pawn))
            {
                // The balloon dive runs a mandatory in-world sequence. Record
                // neutral frames without advancing the next controller row.
                if (!movie.suspended)
                {
                    movie.wait_until = now + std::chrono::seconds(15);
                }
                const bool dive = sample.marker >= 8 && sample.marker <= 11;
                const bool finish = sample.marker == 15 || sample.marker == 16;
                if ((!dive && !finish) || now >= movie.wait_until)
                {
                    end_movie("control_lost");
                    return;
                }
                if (!movie.suspended)
                {
                    send_buttons(controller, movie.buttons_down, 0);
                    runtime_controller_stick_input(controller, 0, 0);
                    runtime_controller_look_input(controller, 0, 0);
                    movie.suspended = true;
                }
                sample.row = -1;
                movie.trace.push_back(std::move(sample));
                if (movie.trace.size() >= frame_input::frame_limit)
                {
                    end_movie("frame_limit");
                }
                return;
            }
            movie.suspended = false;
            if ((movie.buttons_down & 4) || sample.state == player_state_ids::shooter_mode)
            {
                if (auto* owner = selected_flow_actor(controller, level))
                {
                    sample.lock = utf8(owner->GetName().c_str());
                }
            }
            while (movie.row < static_cast<int>(movie.steps.size()))
            {
                sample.row = movie.row;
                const auto decision = frame_input::evaluate(movie.steps[movie.row], movie.held, sample);
                if (decision == frame_input::Action::miss)
                {
                    sample.pad = {};
                    movie.trace.push_back(std::move(sample));
                    end_movie("condition_missed");
                    return;
                }
                if (decision == frame_input::Action::send)
                {
                    const auto& pad = sample.pad;
                    runtime_controller_stick_input(controller, pad[0] / 1000.0f, pad[1] / 1000.0f);
                    runtime_controller_look_input(controller, pad[2] / 1000.0f, pad[3] / 1000.0f);
                    send_buttons(controller, movie.buttons_down, pad[4]);
                    ++movie.held;
                    movie.trace.push_back(std::move(sample));
                    return;
                }
                ++movie.row;
                movie.held = 0;
            }
            sample.row = movie.row;
            sample.pad = {};
            movie.trace.push_back(std::move(sample));
            end_movie("complete");
        }
        catch (...)
        {
            if (movie.active)
            {
                end_movie("input_failed");
            }
            else
            {
                movie.result = "release_failed";
            }
        }
    }

    void RuntimeEnemyClearService::Impl::frame_command(const std::string& text)
    {
        const auto data = Json::parse(text);
        const auto id = data.at("movie_id").get<std::string>();
        const auto op = data.at("op").get<std::string>();
        if (op == "observe")
        {
            auto* pawn = controlled_combat_pawn();
            if (expected_world != L"/Game/Levels/bx/bx_02/bx_02.bx_02" || !is_uobject_valid_fast(pawn))
            {
                throw std::runtime_error("city_player_required");
            }
            auto* level = actor_world(pawn);
            if (!is_uobject_valid_fast(level) || level->GetPathName() != expected_world)
            {
                throw std::runtime_error("city_world_required");
            }
            auto* manager = story_manager(level);
            auto* timer = try_read_reflected_object_property_value(manager, L"MissionTimer");
            auto* controller = try_read_reflected_object_property_value(pawn, L"Controller");
            if (!is_uobject_valid_fast(timer) || !is_uobject_valid_fast(controller))
            {
                throw std::runtime_error("course_not_ready");
            }
            frame_input::Point camera{}, rotation{};
            sample_camera(controller, camera, rotation);
            Json response = {{"schema", "kh3ap.enemy_clear.v1"}, {"request_id", utf8(request_id.c_str())},
                             {"process_id", data.at("process_id")}, {"expires_unix_ms", expires},
                             {"command", "input_frames"}, {"status", "ready"}, {"reason", "course_readback"},
                             {"world", utf8(expected_world.c_str())}, {"pawn", utf8(pawn->GetPathName().c_str())},
                             {"tick", movie.tick}, {"pos", position(pawn)}, {"camera", camera}, {"rotation", rotation},
                             {"state", integer(pawn, L"GetStateID")}, {"timer", course_time(timer)},
                             {"marker", property_int(manager, L"LocationMarkerIndex")},
                             {"score", property_int(manager, L"Score")},
                             {"started", property_bool(manager, L"Started", false)},
                             {"control", gameplay(pawn)}, {"special_battle_mode_active",
                                 !config.special_battle_mode_active || config.special_battle_mode_active()},
                             {"wall_enabled", property_bool(pawn, L"m_bEnableWallRun", false)},
                             {"wall_ignored", property_bool(controller, L"m_bIgnoreWallRun", false) ||
                                              property_bool(pawn, L"m_bIgnoreWallRun", false)}};
            if (gameplay(pawn))
            {
                RuntimeSoraAbilityEntryState wall{};
                if (try_read_runtime_sora_ability_entry_state(controller_ability_detail::ability_id::wall_run, pawn, &wall))
                {
                    response["wall_owned"] = wall.owned;
                    response["wall_equipped"] = wall.equipped;
                }
            }
            diagnostic_pipe.complete(*pipe_ticket, response.dump());
            pipe_ticket.reset();
            return;
        }
        const auto expected = data.at("expected_pawn").get<std::string>();
        if (id.empty() || id.size() > 64 || expected.empty() || expected_world.empty())
        {
            throw std::runtime_error("missing_input_identity");
        }
        const bool fresh = op == "stage" || op == "play";
        if (!fresh && (id != movie.id || expected_world != movie.world_path ||
                       expected != utf8(movie.pawn_path.c_str())))
        {
            throw std::runtime_error("different_input_movie");
        }
        size_t offset = 0;
        if (op == "read" || op == "cancel")
        {
            // A completed capture remains readable after Sora loses control at the goal.
            offset = bounded(data.at("offset"), 0, static_cast<int>(movie.trace.size()));
            if (op == "cancel" && movie.active)
            {
                end_movie("cancelled");
            }
        }
        else
        {
            if (movie.running() || steer_until != Clock::time_point{} ||
                steer_neutral_until != Clock::time_point{} || camera_look || combo_active ||
                (!fresh && (movie.result != std::string_view("staged") || (op != "append" && op != "start"))))
            {
                throw std::runtime_error("movie_not_ready");
            }
            const bool countdown = data.value("countdown", false);
            auto* pawn = countdown ? controlled_combat_pawn() : config.playable_sora();
            if (!is_uobject_valid_fast(pawn) || pawn != controlled_combat_pawn() ||
                expected != utf8(pawn->GetPathName().c_str()) || (!countdown && !gameplay(pawn)) ||
                held_camera(pawn) || !config.special_battle_mode_active || config.special_battle_mode_active())
            {
                throw std::runtime_error("input_requires_playable_sora");
            }
            auto* level = actor_world(pawn);
            auto* controller = try_read_reflected_object_property_value(pawn, L"Controller");
            if (!is_uobject_valid_fast(level) || !is_uobject_valid_fast(controller) ||
                level->GetPathName() != expected_world || expected_world != L"/Game/Levels/bx/bx_02/bx_02.bx_02" ||
                (!fresh && (level != movie.world.Get() || pawn != movie.pawn.Get() ||
                            controller != movie.controller.Get())))
            {
                throw std::runtime_error("movie_requires_same_city_session");
            }
            const auto& rows = data.at("rows");
            const auto index = bounded(data.at("index"), 0, frame_input::step_limit);
            if (!rows.is_array() || index != (fresh ? 0 : static_cast<int>(movie.steps.size())) ||
                rows.size() + index > frame_input::step_limit || rows.size() + index == 0)
            {
                throw std::runtime_error("invalid_frame_sequence");
            }
            std::vector<frame_input::Step> entries;
            int budget = fresh ? 0 : movie.budget;
            for (const auto& row : rows)
            {
                auto entry = parse_step(row);
                budget += entry.frames;
                if (budget > frame_input::frame_limit)
                {
                    throw std::runtime_error("frame_limit");
                }
                entries.push_back(std::move(entry));
            }
            if (fresh)
            {
                const auto previous_tick = movie.tick;
                movie = {};
                movie.tick = previous_tick;
                movie.id = id;
                movie.world = level;
                movie.world_path = expected_world;
                movie.pawn = pawn;
                movie.pawn_path = pawn->GetPathName();
                movie.controller = controller;
                auto* manager = story_manager(level);
                movie.manager = manager;
                movie.timer = try_read_reflected_object_property_value(manager, L"MissionTimer");
                frame_input::Sample check;
                read_course(movie, check);
                if (countdown && (check.started || check.score != 0 ||
                    std::abs(position(pawn)[0] + 7743) > 350 || std::abs(position(pawn)[1] - 20720) > 350))
                {
                    throw std::runtime_error("missed_course_countdown");
                }
                if (!countdown && !check.started)
                {
                    throw std::runtime_error("course_not_started");
                }
            }
            movie.steps.insert(movie.steps.end(), entries.begin(), entries.end());
            movie.budget = budget;
            movie.result = "staged";
            if (op == "play" || op == "start")
            {
                movie.trace.reserve(budget + 1);
                movie.wait_until = Clock::now() + std::chrono::seconds(8);
                movie.active = true;
                movie.result = "playing";
            }
        }

        if (movie.active)
        {
            // A disconnected client cannot leave an unattended stick/button held.
            movie.lease = Clock::now() + std::chrono::seconds(3);
        }
        Json samples = Json::array();
        const auto stop = std::min(movie.trace.size(), offset + 240);
        for (size_t i = offset; i < stop; ++i)
        {
            const auto& s = movie.trace[i];
            samples.push_back(Json::array({s.tick, s.us, s.seconds, s.row, s.state, s.pos, s.camera,
                                           s.rotation, s.lock, s.pad, s.timer, s.marker, s.score, s.started,
                                           s.facing, s.aero ? Json(*s.aero) : Json(nullptr),
                                           s.launcher ? Json(*s.launcher) : Json(nullptr)}));
        }
        Json reply = {{"schema", "kh3ap.enemy_clear.v1"}, {"request_id", utf8(request_id.c_str())},
                      {"process_id", data.at("process_id")}, {"expires_unix_ms", expires},
                      {"command", "input_frames"}, {"status", "ready"}, {"reason", "movie_readback"},
                      {"world", utf8(movie.world_path.c_str())}, {"pawn", utf8(movie.pawn_path.c_str())},
                      {"movie_id", movie.id}, {"row", movie.row}, {"running", movie.running()},
                      {"result", movie.result}, {"size", movie.steps.size()}, {"budget", movie.budget},
                      {"count", movie.trace.size()}, {"offset", offset}, {"samples", std::move(samples)}};
        diagnostic_pipe.complete(*pipe_ticket, reply.dump());
        pipe_ticket.reset();
    }
} // namespace kh3ap
