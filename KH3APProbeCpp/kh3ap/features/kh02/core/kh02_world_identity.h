#pragma once

#include "kh02/mirror_host_metadata.h"
#include <string_view>

namespace kh3ap::kh02_world_identity
{
    // Compare package.object identities without constructing a string for every
    // candidate. Exact boundaries matter: streamed actors are not host worlds.
    inline auto mirror_room(std::wstring_view world) noexcept -> const kh02mirror_metadata::Room*
    {
        for (const auto& room : kh02mirror_metadata::rooms)
        {
            const std::wstring_view package = room.package;
            const std::wstring_view name = room.name;
            if (world.size() == package.size() + 1 + name.size() && world.starts_with(package) &&
                world[package.size()] == L'.' && world.substr(package.size() + 1) == name)
            {
                return &room;
            }
        }
        return nullptr;
    }

    // One exact host match drives music, arrival, visit credit and native save eligibility.
    struct StoryHost
    {
        int area{};

        auto castle() const -> bool
        {
            return area == 2;
        }

        auto mirror() const -> bool
        {
            return area >= 3;
        }

        auto uses_arrival_cover() const -> bool
        {
            return area >= 2 && area <= 9 && area != 7;
        }

        auto records_visit(bool first_castle_intro, bool intro_complete) const -> bool
        {
            return area >= 2 && area <= 10 && (!castle() || !first_castle_intro || intro_complete);
        }

        auto allows_save(bool mirror_initialized, bool mirror_failed) const -> bool
        {
            return castle() || area == 3 || (area >= 4 && area < 50 && mirror_initialized && !mirror_failed);
        }
    };

    inline auto story_host(std::wstring_view world) noexcept -> StoryHost
    {
        if (world == L"/Game/Maps/APKH02CastleTown/APKH02CastleTown.APKH02CastleTown")
        {
            return {2};
        }
        if (world == L"/Game/Maps/APKH02WorldWithin/APKH02WorldWithin.APKH02WorldWithin")
        {
            return {3};
        }
        const auto* room = mirror_room(world);
        return {room ? room->area : 0};
    }
} // namespace kh3ap::kh02_world_identity
