#pragma once

namespace kh3ap
{
    struct RuntimeMagicLinkGates
    {
        bool mp_enabled;
        bool magic_restricted;
        bool links_restricted;
    };

    constexpr auto resolve_runtime_magic_link_gates(
            bool magic_equipped, bool links_equipped,
            bool story_restricts_magic, bool story_restricts_links) -> RuntimeMagicLinkGates
    {
        return {
                magic_equipped || links_equipped,
                story_restricts_magic || !magic_equipped,
                story_restricts_links || !links_equipped,
        };
    }

    // Alternates share Sora's MP unlock, but never expose Links. Only lift
    // a Magic restriction we applied ourselves when the unlock arrives.
    constexpr auto resolve_alternate_magic_link_gates(
            bool magic_equipped, bool links_equipped, bool magic_restricted,
            bool restricted_by_unlock) -> RuntimeMagicLinkGates
    {
        return resolve_runtime_magic_link_gates(magic_equipped, links_equipped,
                                               magic_restricted && !restricted_by_unlock, true);
    }
}
