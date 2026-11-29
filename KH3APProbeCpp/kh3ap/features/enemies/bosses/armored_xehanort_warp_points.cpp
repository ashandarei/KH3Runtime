#include "kh3ap/features/enemies/bosses/encounter_repairs.h"

#include "kh3ap/core/objects/actor_owning_world.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include "kh3ap/core/reflection/reflected_function_call.h"
#include "kh3ap/core/reflection/reflection_core.h"
#include "kh3ap/features/enemies/boss_remap_policy.h"
#include "kh3ap/features/enemies/bosses/binding.h"

#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/AActor.hpp>
#include <Unreal/GameplayStatics.hpp>
#include <Unreal/Property/FEnumProperty.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <Unreal/Transform.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/UScriptStruct.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace kh3ap::enemy_remap_detail
{
    namespace
    {
        using Position = std::array<float, 3>;
        // ETresEnemyEEX773_POINT_KIND. The native warp actions look up each kind in the world.
        constexpr std::array<uint8_t, 2> warp_kinds{6, 7}; // Escape, return.
        constexpr float escape_height = 1160.f;
        constexpr float return_height = 270.f;
        constexpr float clearance_radius = 60.f;
        constexpr float clearance_start_height = clearance_radius + 25.f;

        struct ArenaWarpPoints
        {
            FWeakObjectPtr world;
            std::vector<FWeakObjectPtr> owners;
            std::array<FWeakObjectPtr, warp_kinds.size()> created;
        };

        // A world has one set of warp destinations. Multiple replacements in the
        // same encounter share it, and keep it alive until the last owner retires.
        std::vector<ArenaWarpPoints> arenas;

        void release_created_points(ArenaWarpPoints& arena)
        {
            for (const auto& point : arena.created)
            {
                if (auto* actor = point.Get(); is_uobject_valid_fast(actor))
                {
                    static_cast<AActor*>(actor)->K2_DestroyActor();
                }
            }
            arena.created = {};
        }

        void retire_unused_arenas(UObject* retired_pawn = nullptr)
        {
            std::erase_if(arenas, [retired_pawn](ArenaWarpPoints& arena)
            {
                std::erase_if(arena.owners, [retired_pawn](const FWeakObjectPtr& owner)
                {
                    auto* pawn = owner.Get();
                    return pawn == retired_pawn || !is_uobject_valid_fast(pawn);
                });
                if (arena.world.Get() && !arena.owners.empty())
                {
                    return false;
                }
                release_created_points(arena);
                return true;
            });
        }

        auto read_position(FProperty* property, void* container) -> std::optional<Position>
        {
            if (!property || !property->IsA<FStructProperty>() ||
                property->GetElementSize() != sizeof(Position))
            {
                return std::nullopt;
            }
            const auto position = *property->ContainerPtrToValuePtr<Position>(container);
            if (!std::all_of(position.begin(), position.end(),
                             [](float axis) { return std::isfinite(axis); }))
            {
                return std::nullopt;
            }
            return position;
        }

        auto floor_near(UObject* pawn, const Position& anchor, float horizontal_extent,
                        float vertical_extent) -> std::optional<Position>
        {
            ReflectedFunctionCall nav(L"/Script/Engine.Default__NavigationSystem",
                                      L"K2_ProjectPointToNavigation", "eclipse_floor", 128);
            nav.object(L"WorldContextObject", pawn);
            nav.vector(L"Point", anchor[0], anchor[1], anchor[2]);
            nav.vector(L"QueryExtent", horizontal_extent, horizontal_extent, vertical_extent);
            nav.run();
            const auto floor = nav.boolean_result()
                                   ? read_position(nav.param(L"ProjectedLocation"),
                                                   nav.parameters.data())
                                   : std::nullopt;
            if (!floor ||
                std::hypot((*floor)[0] - anchor[0], (*floor)[1] - anchor[1]) > horizontal_extent ||
                std::abs((*floor)[2] - anchor[2]) > vertical_extent)
            {
                return std::nullopt;
            }
            return floor;
        }

        auto trace_warp_clearance(UObject* pawn, const Position& start, const Position& end)
                -> std::optional<Position>
        {
            ReflectedFunctionCall trace(L"/Script/Engine.Default__KismetSystemLibrary",
                                        L"SphereTraceSingleByProfile", "eclipse_clearance", 512);
            trace.object(L"WorldContextObject", pawn);
            trace.vector(L"Start", start[0], start[1], start[2]);
            trace.vector(L"End", end[0], end[1], end[2]);
            trace.number(L"Radius", clearance_radius);
            trace.name(L"ProfileName", L"TresEnemyPawn");
            trace.boolean(L"bIgnoreSelf", true);
            trace.run();
            if (!trace.boolean_result())
            {
                return std::nullopt;
            }
            auto* out_hit = trace.param(L"OutHit");
            auto* hit_type = out_hit->IsA<FStructProperty>()
                                 ? static_cast<FStructProperty*>(out_hit)->GetStruct()
                                 : nullptr;
            if (!is_uobject_valid_fast(hit_type))
            {
                return start;
            }
            return read_position(find_struct_field_by_name(hit_type, L"Location"),
                         out_hit->ContainerPtrToValuePtr<void>(trace.parameters.data()))
                .value_or(start);
        }

        auto raise_warp_point(UObject* pawn, const Position& floor, float wanted_height) -> Position
        {
            const Position start{floor[0], floor[1], floor[2] + clearance_start_height};
            Position point{floor[0], floor[1], floor[2] + wanted_height};
            if (const auto hit = trace_warp_clearance(pawn, start, point))
            {
                // Location is the sphere center at impact. Leave a margin below it.
                point[2] = std::clamp((*hit)[2] - 25.f, start[2], point[2]);
            }
            return point;
        }

        auto nearby_escape_floor(UObject* pawn, const Position& home) -> Position
        {
            constexpr std::array directions{
                std::array{0.f, 1.f}, std::array{0.f, -1.f},
                std::array{1.f, 0.f}, std::array{-1.f, 0.f},
            };
            const Position home_clearance{home[0], home[1], home[2] + clearance_start_height};
            for (const float distance : {750.f, 300.f})
            {
                for (const auto& direction : directions)
                {
                    const Position candidate{home[0] + direction[0] * distance,
                                             home[1] + direction[1] * distance, home[2]};
                    const auto floor = floor_near(pawn, candidate, 90.f, 180.f);
                    if (!floor)
                    {
                        continue;
                    }
                    const Position escape_clearance{(*floor)[0], (*floor)[1],
                                                    (*floor)[2] + clearance_start_height};
                    if (!trace_warp_clearance(pawn, home_clearance, escape_clearance))
                    {
                        return *floor;
                    }
                }
            }
            return home;
        }

        auto choose_warp_positions(UObject* pawn, const Position& anchor)
                -> std::array<Position, warp_kinds.size()>
        {
            // The escape and return must be horizontally distinct when space
            // permits. Re Mind's full retreat distance does not fit smaller arenas.
            try
            {
                if (const auto floor = floor_near(pawn, anchor, 180.f, 2400.f))
                {
                    return {raise_warp_point(pawn, nearby_escape_floor(pawn, *floor), escape_height),
                            raise_warp_point(pawn, *floor, return_height)};
                }
            }
            catch (const std::exception&)
            {
                // Navigation and trace functions are optional for this placement.
            }
            // Aerial arenas may have no navigation floor near the boss. Both
            // warps can use the authored anchor, since Eclipse handles its own visibility.
            return {anchor, anchor};
        }

        auto spawn_warp_point(AActor* owner, UClass* point_class, FProperty* kind_property,
                              uint8_t kind, const Position& position) -> FWeakObjectPtr
        {
            const FTransform transform{FQuat{0, 0, 0, 1},
                                       FVector{position[0], position[1], position[2]},
                                       FVector{1, 1, 1}};
            auto* point = UGameplayStatics::BeginDeferredActorSpawnFromClass(
                owner, point_class, transform, ESpawnActorCollisionHandlingMethod::AlwaysSpawn,
                owner);
            if (!is_uobject_valid_fast(point))
            {
                return {};
            }
            *kind_property->ContainerPtrToValuePtr<uint8_t>(point) = kind;
            UGameplayStatics::FinishSpawningActor(point, transform);

            if (!is_uobject_valid_fast(point))
            {
                return {};
            }
            const auto actual = point->K2_GetActorLocation();
            const auto weak_point = make_uobject_weak(point);
            if (point->GetLevel() != owner->GetLevel() || weak_point.Get() != point ||
                *kind_property->ContainerPtrToValuePtr<uint8_t>(point) != kind ||
                !(std::abs(actual.X() - position[0]) <= 1 &&
                  std::abs(actual.Y() - position[1]) <= 1 &&
                  std::abs(actual.Z() - position[2]) <= 1))
            {
                point->K2_DestroyActor();
                return {};
            }
            return weak_point;
        }

        void install_missing_warp_points(ArenaWarpPoints& arena, UObject* entity, AActor* owner)
        {
            auto* point_class = UObjectGlobals::StaticFindObject<UClass*>(
                nullptr, nullptr, L"/Script/TresGame.TresActor_e_ex773_Point");
            auto* defaults = is_uobject_valid_fast(point_class)
                                 ? point_class->GetClassDefaultObject()
                                 : nullptr;
            auto* kind = is_uobject_valid_fast(defaults)
                             ? defaults->GetPropertyByNameInChain(L"m_PointKind")
                             : nullptr;
            if (!kind || !kind->IsA<FEnumProperty>() || kind->GetArrayDim() != 1 ||
                kind->GetElementSize() != 1)
            {
                Output::send<LogLevel::Warning>(
                    STR("[KH3APProbeCpp] Eclipse markers unavailable: point kind layout\n"));
                return;
            }

            std::array<bool, warp_kinds.size()> authored{};
            std::vector<AActor*> world_points;
            UGameplayStatics::GetAllActorsOfClass(owner, point_class, world_points);
            for (auto* point : world_points)
            {
                if (is_uobject_valid_fast(point) && actor_owning_world(point) == arena.world.Get())
                {
                    const auto point_kind = *kind->ContainerPtrToValuePtr<uint8_t>(point);
                    for (size_t i = 0; i < warp_kinds.size(); ++i)
                    {
                        authored[i] |= point_kind == warp_kinds[i];
                    }
                }
            }
            if (std::all_of(authored.begin(), authored.end(), [](bool present) { return present; }))
            {
                return;
            }

            const auto anchor = read_host_boss_arena_anchor(entity);
            if (!anchor)
            {
                Output::send<LogLevel::Warning>(STR("[KH3APProbeCpp] Eclipse markers unavailable: "
                                                   "missing host anchor entity={}\n"),
                                                entity->GetPathName());
                return;
            }
            const auto positions = choose_warp_positions(owner, anchor->position);
            for (size_t i = 0; i < warp_kinds.size(); ++i)
            {
                if (authored[i])
                {
                    continue;
                }
                arena.created[i] =
                    spawn_warp_point(owner, point_class, kind, warp_kinds[i], positions[i]);
                if (!arena.created[i].Get())
                {
                    release_created_points(arena);
                    Output::send<LogLevel::Warning>(
                        STR("[KH3APProbeCpp] Eclipse marker spawn failed kind={} entity={}\n"),
                        static_cast<unsigned>(warp_kinds[i]), entity->GetPathName());
                    return;
                }
            }
            Output::send<LogLevel::Normal>(
                STR("[KH3APProbeCpp] Eclipse markers prepared entity={} source={} "
                    "escape=({},{},{}) escape_spawned={} return=({},{},{}) return_spawned={}\n"),
                entity->GetPathName(),
                anchor->has_center_actor ? STR("CenterActor") : STR("host_spawn"),
                positions[0][0], positions[0][1], positions[0][2], !authored[0],
                positions[1][0], positions[1][1], positions[1][2], !authored[1]);
        }
    } // namespace

    void prepare_armored_xehanort_warp_points(UObject* pawn)
    {
        static const FName armored_xehanort{L"e_ex773_Pawn_C", FNAME_Add};
        auto* pawn_class = pawn->GetClassPrivate();
        if (!pawn_class || pawn_class->GetNamePrivate() != armored_xehanort)
        {
            return;
        }
        for (const auto& arena : arenas)
        {
            if (std::any_of(arena.owners.begin(), arena.owners.end(),
                            [pawn](const auto& owner) { return owner.Get() == pawn; }))
            {
                return;
            }
        }

        auto* entity = read_boss_owner_property(pawn, L"m_LevelEntity");
        std::wstring entity_path;
        if (!entity || entity->GetOuterPrivate() != pawn->GetOuterPrivate() ||
            pawn_class->GetPathName() != remind_armored_xehanort_class ||
            tracked_boss_entity_class(entity, &entity_path) != remind_armored_xehanort_class)
        {
            return;
        }
        const auto source = tracked_boss_source_class(entity_path);
        if (!source || *source == remind_armored_xehanort_class ||
            try_read_int32_object_property(pawn, L"m_HitPoint").value_or(0) <= 0)
        {
            return;
        }
        auto* world = actor_owning_world(pawn);
        const auto weak_world = make_uobject_weak(world);
        const auto weak_pawn = make_uobject_weak(pawn);
        if (!is_uobject_valid_fast(world) || weak_world.Get() != world || weak_pawn.Get() != pawn)
        {
            return;
        }

        retire_unused_arenas();
        const auto existing = std::find_if(arenas.begin(), arenas.end(), [world](const auto& arena)
        {
            return arena.world.Get() == world;
        });
        if (existing != arenas.end())
        {
            existing->owners.push_back(weak_pawn);
            return;
        }

        ArenaWarpPoints arena{.world = weak_world, .owners = {weak_pawn}, .created = {}};
        install_missing_warp_points(arena, entity, static_cast<AActor*>(pawn));
        arenas.push_back(std::move(arena));
    }

    void retire_armored_xehanort_warp_points(UObject* pawn)
    {
        if (!arenas.empty())
        {
            retire_unused_arenas(pawn);
        }
    }
} // namespace kh3ap::enemy_remap_detail

