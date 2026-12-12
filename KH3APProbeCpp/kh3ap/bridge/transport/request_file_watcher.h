#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <atomic>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kh3ap
{
    // Kernel notifications wake the observer; only changes to named request
    // files dispatch work. Ordinary status/log writes leave handlers idle.
    class RequestFileWatcher
    {
        struct Signature
        {
            std::filesystem::file_time_type write{};
            uintmax_t size{};
            bool exists{};
            auto operator==(const Signature&) const -> bool = default;
        };
        struct Entry
        {
            std::wstring name;
            Signature signature;
        };
        // A one-shot wait only signals. All file access, rearming and request
        // handling stay on the game thread, including reconnects.
        PTP_WAIT wait_{};
        std::atomic<bool> signaled_{};

        static void CALLBACK wake(PTP_CALLBACK_INSTANCE, void* context, PTP_WAIT, TP_WAIT_RESULT)
        {
            static_cast<RequestFileWatcher*>(context)->signaled_.store(true,
                                                                       std::memory_order_release);
        }

        HANDLE changes_{INVALID_HANDLE_VALUE};
        std::optional<std::filesystem::path> directory_;
        std::vector<Entry> entries_;
        bool pending_{};
        bool session_bound_{};

        void close_notification() noexcept
        {
            if (changes_ != INVALID_HANDLE_VALUE)
            {
                if (wait_)
                {
                    SetThreadpoolWait(wait_, nullptr, nullptr);
                    WaitForThreadpoolWaitCallbacks(wait_, TRUE);
                    signaled_.store(false, std::memory_order_relaxed);
                }
                FindCloseChangeNotification(changes_);
                changes_ = INVALID_HANDLE_VALUE;
            }
        }
        bool open_notification()
        {
            changes_ = FindFirstChangeNotificationW(directory_->c_str(), FALSE,
                                                    FILE_NOTIFY_CHANGE_FILE_NAME |
                                                        FILE_NOTIFY_CHANGE_LAST_WRITE |
                                                        FILE_NOTIFY_CHANGE_SIZE);
            if (changes_ != INVALID_HANDLE_VALUE && wait_)
            {
                SetThreadpoolWait(wait_, changes_, nullptr);
            }
            return changes_ != INVALID_HANDLE_VALUE;
        }
        static Signature signature(const std::filesystem::path& path)
        {
            Signature result{};
            std::error_code error;
            result.exists = std::filesystem::is_regular_file(path, error);
            if (result.exists)
            {
                result.write = std::filesystem::last_write_time(path, error);
                result.size = std::filesystem::file_size(path, error);
            }
            return result;
        }

    public:
        enum class Wake
        {
            CheckHandle,
            Signal
        };

        RequestFileWatcher(std::initializer_list<std::wstring_view> names,
                           Wake mode = Wake::CheckHandle)
        {
            for (auto name : names)
            {
                entries_.push_back({std::wstring{name}, {}});
            }
            if (mode == Wake::Signal)
            {
                // If Windows cannot allocate a wait, retain synchronous delivery.
                wait_ = CreateThreadpoolWait(wake, this, nullptr);
            }
        }
        RequestFileWatcher(const RequestFileWatcher&) = delete;
        RequestFileWatcher& operator=(const RequestFileWatcher&) = delete;
        ~RequestFileWatcher()
        {
            close_notification();
            if (wait_)
            {
                CloseThreadpoolWait(wait_);
            }
        }

        // The transport binds its root once. Reuse the directory while the
        // notification handle reconnects, even if the client replaces it.
        template <typename Resolver>
        bool update_session(const Resolver& resolve, bool retry_pending = false)
        {
            if (!session_bound_)
            {
                const auto root = resolve();
                session_bound_ = true;
                return update(root, retry_pending);
            }
            return update_bound(retry_pending);
        }

        const std::optional<std::filesystem::path>& directory() const
        {
            return directory_;
        }

        auto update(const std::optional<std::filesystem::path>& root, bool retry_pending = false)
            -> bool
        {
            if (root != directory_)
            {
                close_notification();
                directory_ = root;
                for (auto& entry : entries_)
                {
                    entry.signature = {};
                }
                pending_ = false;
                return check_requests(retry_pending, true);
            }
            return update_bound(retry_pending);
        }

        bool update_bound(bool retry_pending = false)
        {
            return check_requests(retry_pending, false);
        }

    private:
        bool check_requests(bool retry_pending, bool notified)
        {
            // A client can create the selected bridge directory after startup.
            // Retry only the unfinished subscription; once connected, idle work
            // is a cheap event check with no recurring filesystem reads.
            if (directory_ && changes_ == INVALID_HANDLE_VALUE)
            {
                notified = open_notification() || notified;
            }
            if (changes_ != INVALID_HANDLE_VALUE &&
                (wait_ ? signaled_.load(std::memory_order_acquire)
                       : WaitForSingleObject(changes_, 0) == WAIT_OBJECT_0))
            {
                if (!FindNextChangeNotification(changes_))
                {
                    close_notification();
                }
                else if (wait_)
                {
                    signaled_.store(false, std::memory_order_relaxed);
                    SetThreadpoolWait(wait_, changes_, nullptr);
                }
                notified = true;
            }
            if (!directory_ || (!notified && !(retry_pending && pending_)))
            {
                return false;
            }
            bool changed = false;
            pending_ = false;
            for (auto& entry : entries_)
            {
                const auto next = signature(*directory_ / entry.name);
                changed = changed || entry.signature != next;
                entry.signature = next;
                pending_ = pending_ || next.exists;
            }
            return changed || (retry_pending && pending_);
        }
    };
} // namespace kh3ap
