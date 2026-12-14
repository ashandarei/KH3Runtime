#pragma once
#include "kh3ap/bridge/rewards/reconciliation/protocol.h"
#include <filesystem>
namespace kh3ap::reconciliation
{
    struct Session
    {
        const std::filesystem::path& root;
        std::string seed, error;
        int64_t ap_slot{};
        int64_t epoch{1};
        auto matches(const protocol::Json& input) const -> bool
        {
            return protocol::text(protocol::field(input, "seed_name")) == seed &&
                   protocol::number(protocol::field(input, "slot")) == ap_slot;
        }
        auto bound(const protocol::Json& input) const -> bool;
    };
} // namespace kh3ap::reconciliation
