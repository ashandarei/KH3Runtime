#pragma once
#include "kh3ap/bridge/serialization/json.h"
#include <filesystem>
#include <optional>

namespace kh3ap::reconciliation
{

    // Only a missing journal represents a new run. Unreadable or foreign state must fail recovery.
    auto read_journal(const std::filesystem::path& root, const std::string& seed, int64_t ap_slot)
        -> std::optional<json::Value>;
    auto write_journal(const std::filesystem::path& root, const json::Value& document) -> void;
} // namespace kh3ap::reconciliation
