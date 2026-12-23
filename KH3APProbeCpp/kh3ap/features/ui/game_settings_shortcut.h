#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace RC::Unreal { class UObject; }

namespace kh3ap {
namespace settings_shortcut_detail {
// The Gummiphone is a separate controller. Camp stays ready with no submenu
// even during Classic Kingdom, and the portal loses focus but stays open.
inline auto phone_owns_input(auto *manager, auto &properties, auto is_open) -> bool {
  auto *phone = properties.read_object(manager, L"m_MobilePortalController");
  return (phone && is_open(properties.read_object(phone, L"m_MobilePortal"))) ||
         is_open(properties.read_object(manager, L"m_LsiButtonSet"));
}
} // namespace settings_shortcut_detail

class RuntimeGameSettingsShortcut {
public:
  RuntimeGameSettingsShortcut();
  ~RuntimeGameSettingsShortcut();
  auto bind_viewport(RC::Unreal::UObject *viewport) -> void;
  // Translate Square/X to Escape only in the title or top-level camp menu.
  auto route(int32_t controller, const std::wstring &name, int32_t event) -> bool;
private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
} // namespace kh3ap
