#include "kh3ap/bridge/rewards/reconciliation/journal.h"
#include "kh3ap/bridge/rewards/reconciliation/reconciliation.h"
#include "kh3ap/bridge/rewards/reconciliation/protocol.h"
#include "kh3ap/bridge/transport/bounded_read.h"
#define NOMINMAX
#include <windows.h>
#include <fstream>
#include <stdexcept>

namespace kh3ap::reconciliation
{
    using namespace protocol;
    namespace
    {
        constexpr auto maximum_reconciliation_journal_bytes = 16 * 1024 * 1024;
    }
    auto read_journal(const std::filesystem::path& root, const std::string& seed, int64_t ap_slot)
        -> std::optional<Json>
    {
        std::error_code ec;
        if (!std::filesystem::exists(root / journal_file, ec))
        {
            if (ec)
            {
                throw std::runtime_error("journal_path_unreadable");
            }
            return std::nullopt;
        }
        if (std::filesystem::file_size(root / journal_file) > maximum_reconciliation_journal_bytes)
        {
            throw std::runtime_error("journal_size_limit");
        }
        std::ifstream file(root / journal_file, std::ios::binary);
        if (!file)
        {
            throw std::runtime_error("journal_read_failed");
        }
        const auto data = read_stream_bounded(file, maximum_reconciliation_journal_bytes);
        if (!data)
        {
            throw std::runtime_error("journal_read_failed");
        }
        auto j = decode(*data);
        if (text(field(j, "schema")) != "kh3ap.native_reconciliation.v4" ||
            !flag(field(j, "complete")) || text(field(j, "seed_name")) != seed ||
            number(field(j, "slot")) != ap_slot)
        {
            throw std::runtime_error("journal_identity_mismatch");
        }

        return j;
    }
    auto write_journal(const std::filesystem::path& root, const Json& document) -> void
    {
        const auto data = encode(document);
        if (data.size() > maximum_reconciliation_journal_bytes)
        {
            throw std::runtime_error("journal_size_limit");
        }
        const auto target = root / journal_file;
        const auto temporary = std::filesystem::path(target.wstring() + L".tmp");
        HANDLE f = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
        if (f == INVALID_HANDLE_VALUE)
        {
            throw std::runtime_error("journal_open_failed");
        }
        DWORD written{};
        const bool ok =
            WriteFile(f, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) &&
            written == data.size() && FlushFileBuffers(f);
        CloseHandle(f);
        if (!ok || !MoveFileExW(temporary.c_str(), target.c_str(),
                                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            throw std::runtime_error("journal_commit_failed");
        }
    }
} // namespace kh3ap::reconciliation
