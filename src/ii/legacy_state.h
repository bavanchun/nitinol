#pragma once

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ii {

  // Shell state that the legacy Quickshell process (`ii-legacy`) owns and pushes to nitinol with
  // `nitinol msg state set <key> <value>` (tools/legacy-patches/globalstates-push.patch and friends).
  // The key names are the wire names; they match the end-4 GlobalStates / Notifications / Hyprsunset
  // properties they mirror.
  enum class LegacyKey : std::size_t {
    ScreenLocked,             // bool, GlobalStates.screenLocked
    SidebarLeftOpen,          // bool, GlobalStates.sidebarLeftOpen
    SidebarRightOpen,         // bool, GlobalStates.sidebarRightOpen
    OverviewOpen,             // bool, GlobalStates.overviewOpen (the `search` panel)
    MediaControlsOpen,        // bool, GlobalStates.mediaControlsOpen
    OskOpen,                  // bool, GlobalStates.oskOpen
    SuperDown,                // bool, GlobalStates.superDown (qs `workspaceNumber` shortcut held)
    SuperReleaseMightTrigger, // bool, GlobalStates.superReleaseMightTrigger
    NotifSilent,              // bool, Notifications.silent
    NotifUnread,              // int >= 0, Notifications.unread
    HyprsunsetGamma,          // int 0..100, Hyprsunset.gamma
    Count,
  };

  inline constexpr std::size_t kLegacyKeyCount = static_cast<std::size_t>(LegacyKey::Count);

  // Wire names, in LegacyKey order. Also the argument choices of the `state` IPC command.
  inline constexpr std::array<std::string_view, kLegacyKeyCount> kLegacyKeyNames{
      "screenLocked", "sidebarLeftOpen",          "sidebarRightOpen", "overviewOpen", "mediaControlsOpen", "oskOpen",
      "superDown",    "superReleaseMightTrigger", "notifSilent",      "notifUnread",  "hyprsunsetGamma",
  };

  std::string_view legacyKeyName(LegacyKey key) noexcept;
  std::optional<LegacyKey> parseLegacyKey(std::string_view name) noexcept;

  // Outcome of LegacyState::set. On failure `error` is a one-line message and nothing changed.
  struct LegacyStateResult {
    bool ok = false;
    bool changed = false;
    std::string error;
  };

  // The `bar` IPC target of end-4 (`qs -c ii-legacy ipc call bar <fn>`, kept alive by the generated
  // ii-legacy stub, which relays it to `nitinol msg bar <fn>`).
  enum class LegacyBarAction { Toggle, Open, Close };
  std::optional<LegacyBarAction> parseLegacyBarAction(std::string_view name) noexcept;

  // Strictly parsed mirror of the legacy shell's state. Single-threaded: set() and the callbacks run
  // on the main loop. Reads give the value in force; before qs pushes anything they are the end-4
  // property defaults (everything false/0, superReleaseMightTrigger true, gamma 100).
  class LegacyState {
  public:
    // Called after the stored value changed (never for a no-op set), with the key that changed.
    // Callbacks may call get*/set; a callback added or removed while notifying takes effect on the
    // next change.
    using ChangeCallback = std::function<void(LegacyKey)>;
    using SubscriptionId = std::size_t;

    // Handler for `bar` relay requests. The bar wires this (see requestBarAction).
    using BarActionHandler = std::function<void(LegacyBarAction)>;

    LegacyState();

    // Parses and applies one `<key> <value>` pair. Bool values are exactly "true" or "false"; ints are
    // plain decimal digits within the key's range. An unknown key or a bad value is an error and
    // leaves the state untouched.
    LegacyStateResult set(std::string_view key, std::string_view value);

    bool flag(LegacyKey key) const noexcept;
    int integer(LegacyKey key) const noexcept;

    bool screenLocked() const noexcept { return flag(LegacyKey::ScreenLocked); }
    bool superDown() const noexcept { return flag(LegacyKey::SuperDown); }
    bool superReleaseMightTrigger() const noexcept { return flag(LegacyKey::SuperReleaseMightTrigger); }
    bool notifSilent() const noexcept { return flag(LegacyKey::NotifSilent); }
    int notifUnread() const noexcept { return integer(LegacyKey::NotifUnread); }
    int hyprsunsetGamma() const noexcept { return integer(LegacyKey::HyprsunsetGamma); }

    SubscriptionId subscribe(ChangeCallback callback);
    void unsubscribe(SubscriptionId id);

    // Hook for the bar: `screenLocked=true` means hide the bar surface, false means restore it.
    //   state.subscribe([&](ii::LegacyKey k) { if (k == ii::LegacyKey::ScreenLocked) hide(state.screenLocked()); });
    // is the whole contract; the bar also reads screenLocked() once at creation.

    // Relay for `qs ... ipc call bar <toggle|open|close>`. requestBarAction returns false (and does
    // nothing) while no handler is set.
    void setBarActionHandler(BarActionHandler handler);
    bool requestBarAction(LegacyBarAction action) const;

  private:
    struct Subscription {
      SubscriptionId id;
      ChangeCallback callback;
    };

    std::array<int, kLegacyKeyCount> m_values{};
    std::vector<Subscription> m_subscriptions;
    SubscriptionId m_nextId = 1;
    BarActionHandler m_barActionHandler;
  };

} // namespace ii
