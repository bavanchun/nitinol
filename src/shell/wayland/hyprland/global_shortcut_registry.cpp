#include "shell/wayland/hyprland/global_shortcut_registry.h"

#include <algorithm>
#include <utility>

namespace {

  bool hasControlCharacter(std::string_view text) {
    return std::ranges::any_of(text, [](char c) {
      const auto u = static_cast<unsigned char>(c);
      return u < 0x20 || u == 0x7f;
    });
  }

} // namespace

std::string_view shortcutErrorMessage(ShortcutError error) noexcept {
  switch (error) {
  case ShortcutError::EmptyAppId:
    return "app id is empty";
  case ShortcutError::EmptyName:
    return "shortcut name is empty";
  case ShortcutError::InvalidCharacter:
    return "app id or shortcut name contains ':' or a control character";
  case ShortcutError::Duplicate:
    return "shortcut is already registered";
  }
  return "unknown error";
}

ShortcutEvent makeShortcutEvent(
    ShortcutAction action, std::uint32_t secondsHigh, std::uint32_t secondsLow, std::uint32_t nanoseconds
) {
  return ShortcutEvent{
      .action = action,
      .seconds = (static_cast<std::uint64_t>(secondsHigh) << 32) | secondsLow,
      .nanoseconds = nanoseconds,
  };
}

std::expected<void, ShortcutError> ShortcutRegistry::validate(const ShortcutSpec& spec) {
  if (spec.appId.empty()) {
    return std::unexpected(ShortcutError::EmptyAppId);
  }
  if (spec.name.empty()) {
    return std::unexpected(ShortcutError::EmptyName);
  }
  if (spec.appId.contains(':')
      || spec.name.contains(':')
      || hasControlCharacter(spec.appId)
      || hasControlCharacter(spec.name)) {
    return std::unexpected(ShortcutError::InvalidCharacter);
  }
  return {};
}

std::expected<ShortcutRegistry::Entry*, ShortcutError> ShortcutRegistry::add(ShortcutSpec spec, Callback callback) {
  if (auto valid = validate(spec); !valid) {
    return std::unexpected(valid.error());
  }
  if (find(spec.appId, spec.name) != nullptr) {
    return std::unexpected(ShortcutError::Duplicate);
  }
  auto entry = std::make_unique<Entry>();
  entry->spec = std::move(spec);
  entry->callback = std::move(callback);
  return m_entries.emplace_back(std::move(entry)).get();
}

bool ShortcutRegistry::remove(std::string_view appId, std::string_view name, hyprland_global_shortcut_v1** proxy) {
  const auto it = std::ranges::find_if(m_entries, [&](const std::unique_ptr<Entry>& entry) {
    return entry->spec.appId == appId && entry->spec.name == name;
  });
  if (it == m_entries.end()) {
    return false;
  }
  if (proxy != nullptr) {
    *proxy = (*it)->proxy;
  }
  m_entries.erase(it);
  return true;
}

ShortcutRegistry::Entry* ShortcutRegistry::find(std::string_view appId, std::string_view name) const {
  const auto it = std::ranges::find_if(m_entries, [&](const std::unique_ptr<Entry>& entry) {
    return entry->spec.appId == appId && entry->spec.name == name;
  });
  return it == m_entries.end() ? nullptr : it->get();
}

void ShortcutRegistry::dispatch(const Entry& entry, const ShortcutEvent& event) {
  auto callback = entry.callback;
  if (callback) {
    callback(event);
  }
}
