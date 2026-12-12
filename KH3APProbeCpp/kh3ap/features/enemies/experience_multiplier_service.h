#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>

namespace RC::Unreal { class UObject; }

namespace kh3ap
{
    class RuntimeGoaSettingsService;

    struct RuntimeExperienceMultiplierStatus
    {
        int32_t multiplier_half_steps{2};
        int32_t seed_multiplier_half_steps{2};
        bool applied{};
    };

    struct RuntimeExperienceMultiplierConfig
    {
        RuntimeGoaSettingsService& goa_settings;
        std::wstring_view build_stamp{};
        std::function<RC::Unreal::UObject*()> sora;
    };

    class RuntimeExperienceMultiplierService
    {
    public:
        explicit RuntimeExperienceMultiplierService(
                RuntimeExperienceMultiplierConfig config);
        ~RuntimeExperienceMultiplierService();

        RuntimeExperienceMultiplierService(
                const RuntimeExperienceMultiplierService&) = delete;
        auto operator=(const RuntimeExperienceMultiplierService&)
                -> RuntimeExperienceMultiplierService& = delete;
        RuntimeExperienceMultiplierService(
                RuntimeExperienceMultiplierService&&) noexcept;
        auto operator=(RuntimeExperienceMultiplierService&&) noexcept
                -> RuntimeExperienceMultiplierService&;

        auto install_once() -> void;
        auto tick(uint64_t state_event) -> void;
        [[nodiscard]] auto status() const
                -> RuntimeExperienceMultiplierStatus;
        auto set_multiplier_half_steps(int32_t half_steps) -> bool;
        static auto owns_experience_modifier(uintptr_t address) -> bool;
        static auto limit_shared_sora_award(void* save_owner, int earned) -> int;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
