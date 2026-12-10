#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct hyprland_global_shortcut_v1;

// What a compositor-side global shortcut is called. The compositor owns the key binding; the client only names the
// action. Hyprland addresses it as "<appId>:<name>".
struct ShortcutSpec {
  std::string appId;
  std::string name;
  std::string description;
  // User-readable hint for how it is triggered, for clients that render it. May be empty.
  std::string triggerDescription;
};

enum class ShortcutAction : std::uint8_t { Pressed, Released };

struct ShortcutEvent {
  ShortcutAction action = ShortcutAction::Pressed;
  std::uint64_t seconds = 0;
  std::uint32_t nanoseconds = 0;
};

enum class ShortcutError : std::uint8_t {
  EmptyAppId,
  EmptyName,
  // appId or name contains ':' (ambiguous in "<appId>:<name>") or a control character.
  InvalidCharacter,
  Duplicate,
};

[[nodiscard]] std::string_view shortcutErrorMessage(ShortcutError error) noexcept;

// Combines the protocol's split timestamp (tv_sec_hi, tv_sec_lo, tv_nsec).
[[nodiscard]] ShortcutEvent makeShortcutEvent(
    ShortcutAction action, std::uint32_t secondsHigh, std::uint32_t secondsLow, std::uint32_t nanoseconds
);

// Wayland-free bookkeeping for registered shortcuts: validation, duplicate detection and event dispatch.
// Entries have stable addresses until removed, so their pointers can be handed to protocol listeners as user data.
class ShortcutRegistry {
public:
  using Callback = std::function<void(const ShortcutEvent&)>;

  struct Entry {
    ShortcutSpec spec;
    Callback callback;
    // Owned by GlobalShortcuts; null while the compositor offers no manager.
    hyprland_global_shortcut_v1* proxy = nullptr;
  };

  [[nodiscard]] static std::expected<void, ShortcutError> validate(const ShortcutSpec& spec);

  [[nodiscard]] std::expected<Entry*, ShortcutError> add(ShortcutSpec spec, Callback callback);
  // Returns the removed entry's proxy (possibly null) so the caller can destroy it; false when not registered.
  bool remove(std::string_view appId, std::string_view name, hyprland_global_shortcut_v1** proxy = nullptr);
  [[nodiscard]] Entry* find(std::string_view appId, std::string_view name) const;

  // Invokes the entry's callback, if it has one.
  static void dispatch(const Entry& entry, const ShortcutEvent& event);

  [[nodiscard]] const std::vector<std::unique_ptr<Entry>>& entries() const noexcept { return m_entries; }

private:
  std::vector<std::unique_ptr<Entry>> m_entries;
};
