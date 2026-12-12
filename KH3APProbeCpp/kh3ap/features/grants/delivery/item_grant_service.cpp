#include "kh3ap/features/grants/delivery/item_grant_service.h"

#include <utility>

namespace kh3ap
{
    auto process_pending_native_traps(const RuntimeItemGrantPollDeps& deps) -> void;
    struct RuntimeItemGrantService::Impl
    {
        explicit Impl(RuntimeItemGrantServiceConfig config) : config_(std::move(config))
        {
        }

        auto make_apply_deps(std::wstring_view context_summary) -> RuntimeItemGrantApplyDeps
        {
            auto deps = config_.base_apply_deps(context_summary);
            deps.sora_current_state_cache = config_.sora_current_state_cache();
            deps.progressive_keyblade_level_applied = config_.progressive_keyblade_level_applied;
            return deps;
        }

        auto process_pending(std::wstring_view context_summary,
                             std::optional<std::filesystem::path> bridge_dir) -> void
        {
            auto deps = make_runtime_item_grant_poll_deps(
                config_.runtime_state, std::move(bridge_dir), context_summary,
                make_apply_deps(context_summary),
                config_.post_apply_observer_deps(context_summary));
            process_pending_native_traps(deps);
            process_pending_runtime_item_grant(deps);
        }

        auto process_pending_now(std::wstring_view context_summary) -> void
        {
            process_pending(context_summary, config_.bridge_dir_resolver());
        }

        RuntimeItemGrantServiceConfig config_;
    };

    RuntimeItemGrantService::RuntimeItemGrantService(RuntimeItemGrantServiceConfig config)
        : impl_(std::make_unique<Impl>(std::move(config)))
    {
    }

    RuntimeItemGrantService::~RuntimeItemGrantService() = default;
    RuntimeItemGrantService::RuntimeItemGrantService(RuntimeItemGrantService&&) noexcept = default;
    auto RuntimeItemGrantService::operator=(RuntimeItemGrantService&&) noexcept
        -> RuntimeItemGrantService& = default;

    auto RuntimeItemGrantService::make_apply_deps(std::wstring_view context_summary)
        -> RuntimeItemGrantApplyDeps
    {
        return impl_->make_apply_deps(context_summary);
    }

    auto RuntimeItemGrantService::process_pending(std::wstring_view context_summary,
                                                  std::optional<std::filesystem::path> bridge_dir)
        -> void
    {
        impl_->process_pending(context_summary, std::move(bridge_dir));
    }

    auto RuntimeItemGrantService::process_pending_now(std::wstring_view context_summary) -> void
    {
        impl_->process_pending_now(context_summary);
    }
} // namespace kh3ap
