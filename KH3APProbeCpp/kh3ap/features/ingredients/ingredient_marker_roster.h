#pragma once

#include "kh3ap/core/objects/uobject_validity.h"
#include "kh3ap/core/objects/uobject_weak.h"
#include <Unreal/FWeakObjectPtr.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UObjectArray.hpp>
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace kh3ap
{
    // Multiple actors can represent one pickup. Resolve their shared key on
    // roster changes, but let the first visible actor win on each map update.
    class IngredientMarkerGroups
    {
    public:
        void clear()
        {
            indices_.clear();
            groups_.clear();
        }

        auto add(std::wstring key, bool collected) -> size_t
        {
            const auto [it, inserted] = indices_.try_emplace(std::move(key), groups_.size());
            if (inserted)
            {
                groups_.push_back({collected});
            }
            return it->second;
        }

        void collect(const std::wstring& key)
        {
            if (const auto it = indices_.find(key); it != indices_.end())
            {
                groups_[it->second].collected = true;
            }
        }

        void begin_snapshot()
        {
            for (auto& group : groups_)
            {
                group.shown = false;
            }
        }

        bool available(size_t index) const
        {
            return !groups_[index].collected && !groups_[index].shown;
        }

        void shown(size_t index)
        {
            groups_[index].shown = true;
        }

    private:
        struct Group
        {
            bool collected{};
            bool shown{};
        };
        std::unordered_map<std::wstring, size_t> indices_;
        std::vector<Group> groups_;
    };

    // Create/delete callbacks may be off-thread. Only the game thread promotes
    // loaded actors and consumes the borrowed snapshot.
    class IngredientMarkerRoster
    {
        using Object = RC::Unreal::UObject;
        using Identity = const RC::Unreal::UObjectBase*;

    public:
        struct Snapshot
        {
            uint64_t revision;
            std::vector<Object*> actors;
        };

        void created(Object* object)
        {
            const std::lock_guard lock{mutex_};
            if (actors_.contains(object) || pending_.contains(object))
            {
                return;
            }
            if (auto* slot = object->GetObjectItem())
            {
                pending_.emplace(object, slot);
                loading_.store(true, std::memory_order_release);
            }
        }

        void deleted(Identity object)
        {
            const std::lock_guard lock{mutex_};
            if (pending_.erase(object))
            {
                loading_.store(!pending_.empty(), std::memory_order_release);
            }
            if (actors_.erase(object))
            {
                ++revision_;
            }
        }

        void clear()
        {
            const std::lock_guard lock{mutex_};
            pending_.clear();
            actors_.clear();
            loading_.store(false, std::memory_order_release);
            ++revision_;
        }

        auto changes_since(uint64_t observed) -> std::optional<Snapshot>
        {
            if (!loading_.load(std::memory_order_acquire) &&
                revision_.load(std::memory_order_acquire) == observed)
            {
                return {};
            }
            const std::lock_guard lock{mutex_};
            if (!pending_.empty())
            {
                promote_loaded();
            }
            if (revision_ == observed)
            {
                return {};
            }

            Snapshot result{};
            result.actors.reserve(actors_.size());
            std::erase_if(actors_,
                          [&](const auto& entry)
                          {
                              auto* actor = entry.second.Get();
                              if (!is_uobject_valid_fast(actor))
                              {
                                  ++revision_;
                                  return true;
                              }
                              result.actors.push_back(actor);
                              return false;
                          });
            std::ranges::sort(result.actors, {},
                              [](Object* actor)
                              {
                                  return actor->GetInternalIndex();
                              });
            result.revision = revision_;
            return result;
        }

    private:
        void promote_loaded()
        {
            using namespace RC::Unreal;
            constexpr auto flags = static_cast<EObjectFlags>(RF_NeedLoad | RF_NeedPostLoad |
                                                             RF_NeedPostLoadSubobjects);
            std::erase_if(pending_,
                          [&](const auto& entry)
                          {
                              auto* actor = entry.second->GetUObject();
                              if (!actor || actor != entry.first || !is_uobject_valid_fast(actor))
                              {
                                  return true;
                              }
                              if (actor->HasAnyFlags(flags))
                              {
                                  return false;
                              }
                              const auto weak = make_uobject_weak(actor);
                              if (weak.Get() != actor)
                              {
                                  return false;
                              }
                              actors_.emplace(entry.first, weak);
                              ++revision_;
                              return true;
                          });
            loading_.store(!pending_.empty(), std::memory_order_release);
        }

        std::mutex mutex_;
        std::unordered_map<Identity, const RC::Unreal::FUObjectItem*> pending_;
        std::unordered_map<Identity, RC::Unreal::FWeakObjectPtr> actors_;
        std::atomic<bool> loading_{};
        std::atomic<uint64_t> revision_{};
    };
} // namespace kh3ap
