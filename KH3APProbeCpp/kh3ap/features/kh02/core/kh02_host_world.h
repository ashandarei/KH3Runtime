#pragma once

#include <string_view>

namespace kh3ap
{
    // Keep the raw UWorld path and GetFullName forms distinct. Streamed
    // source maps and actors inside a host are not themselves KH0.2 worlds.
    constexpr bool is_kh02_host_map(std::wstring_view world)
    {
        return world == L"/Game/Maps/APKH02CastleTown/APKH02CastleTown.APKH02CastleTown" ||
               world == L"/Game/Maps/APKH02WorldWithin/APKH02WorldWithin.APKH02WorldWithin" ||
               world == L"/Game/Maps/APKH02Mirrors/APKH02Stairs.APKH02Stairs" ||
               world == L"/Game/Maps/APKH02Mirrors/APKH02Corridor.APKH02Corridor" ||
               world == L"/Game/Maps/APKH02Mirrors/APKH02Tunnel.APKH02Tunnel" ||
               world == L"/Game/Maps/APKH02Mirrors/APKH02Phantom.APKH02Phantom" ||
               world == L"/Game/Maps/APKH02Mirrors/APKH02Forest.APKH02Forest" ||
               world == L"/Game/Maps/APKH02Mirrors/APKH02Depths.APKH02Depths" ||
               world == L"/Game/Maps/APKH02Mirrors/APKH02DestinyIslands.APKH02DestinyIslands" ||
               world == L"/Game/Maps/APKH02Mirrors/APKH02Transition.APKH02Transition" ||
               world == L"/Game/Maps/APKH02Mirrors/APKH02Epilogue.APKH02Epilogue" ||
               world == L"/Game/Maps/APKH02Mirrors/APKH02MirrorChallenge.APKH02MirrorChallenge" ||
               world ==
                   L"/Game/Maps/APKH02Mirrors/APKH02MirrorChallengeSecond.APKH02MirrorChallengeSecond";
    }

    constexpr bool is_kh02_host_world(std::wstring_view world)
    {
        constexpr std::wstring_view prefix = L"World ";
        return world.substr(0, prefix.size()) == prefix && is_kh02_host_map(world.substr(prefix.size()));
    }
} // namespace kh3ap
