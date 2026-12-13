#pragma once

#include "dbus/tray/tray_service.h"

#include <cstddef>
#include <cstdint>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace ii::bar {

  // The tray.* options of end-4's config.json, with the defaults of defaults/config.json.
  struct TrayOptions {
    bool monochromeIcons = true;
    bool showItemId = false;
    // Makes pinnedItems a whitelist for the overflow menu and a blacklist for the bar.
    bool invertPinnedItems = true;
    // Only string entries count: TrayService.qml matches them against the item ids with `includes`.
    std::vector<std::string> pinnedItems{"Fcitx"};
    bool filterPassive = true;

    [[nodiscard]] static TrayOptions fromJson(const nlohmann::json& root);
    bool operator==(const TrayOptions&) const = default;
  };

  // SystemTrayItem.id: the item's StatusNotifierItem `Id` property.
  [[nodiscard]] const std::string& trayItemId(const TrayItemInfo& item) noexcept;
  // SystemTrayItem.hasMenu: the item exports a dbusmenu.
  [[nodiscard]] bool trayItemHasMenu(const TrayItemInfo& item) noexcept;
  [[nodiscard]] bool trayItemPassive(const TrayItemInfo& item) noexcept;

  // TrayService.pinnedItems / unpinnedItems: the items the bar shows and those in the overflow menu, both in the
  // order of the tray. Passive items are left out of both when filterPassive is set.
  struct TraySplit {
    std::vector<TrayItemInfo> pinned;
    std::vector<TrayItemInfo> unpinned;
  };
  [[nodiscard]] TraySplit splitTrayItems(const std::vector<TrayItemInfo>& items, const TrayOptions& options);

  // TrayService.isPinned: the item is among those the bar shows (which, with invertPinnedItems, are the ones not in
  // the configured list).
  [[nodiscard]] bool trayItemShownPinned(const TraySplit& split, std::string_view id) noexcept;

  // TrayService.togglePin: the configured list with `id` added at the end, or every copy of it removed.
  [[nodiscard]] std::vector<std::string> togglePinnedItem(std::vector<std::string> pinnedItems, const std::string& id);

  // TrayService.getTooltipForItem: the tooltip title, else the title, else the id; then " • " and the tooltip
  // description when there is one; then the id on its own line when tray.showItemId is set.
  [[nodiscard]] std::string trayTooltip(const TrayItemInfo& item, const TrayOptions& options);

  // SysTray.qml's overflow grid: Math.ceil(Math.sqrt(count)) columns.
  [[nodiscard]] std::size_t overflowColumns(std::size_t count) noexcept;

  // The overflow button's expand_more rotation in degrees: (open ? 180 : 0) - 90 * vertical + 180 * invertSide.
  [[nodiscard]] float overflowArrowDegrees(bool open, bool vertical, bool invertSide) noexcept;

  // SystemTrayItem.icon: the attention icon while the item needs attention and has one, else the normal icon. The
  // name is the theme icon name (an absolute path is a file); the pixmap (ARGB32, network byte order) is used when no
  // name resolves.
  struct TrayIconChoice {
    std::string name;
    std::string themePath;
    const std::vector<std::uint8_t>* pixels = nullptr;
    std::int32_t width = 0;
    std::int32_t height = 0;

    [[nodiscard]] bool hasPixmap() const noexcept {
      return pixels != nullptr
          && !pixels->empty()
          && width > 0
          && height > 0
          && pixels->size() >= static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4U;
    }
  };
  [[nodiscard]] TrayIconChoice trayIconChoice(const TrayItemInfo& item) noexcept;

  // QsMenuButtonType and Qt::CheckState of a dbusmenu entry.
  enum class MenuButtonType : std::uint8_t { None, CheckBox, RadioButton };
  enum class MenuCheckState : std::uint8_t { Unchecked, PartiallyChecked, Checked };
  [[nodiscard]] MenuButtonType menuButtonType(const TrayMenuEntry& entry) noexcept;
  // dbusmenu toggle-state: 0 is unchecked, 1 checked, anything else (the default -1 included) indeterminate.
  [[nodiscard]] MenuCheckState menuCheckState(const TrayMenuEntry& entry) noexcept;

  // SysTrayMenu.qml's columns: an icon column when any entry has an icon, a check/radio column when any entry is a
  // check box or radio button. Every entry of the page reserves the columns its siblings need.
  struct MenuColumns {
    bool icon = false;
    bool interaction = false;
    bool operator==(const MenuColumns&) const = default;
  };
  [[nodiscard]] MenuColumns menuColumns(const std::vector<TrayMenuEntry>& entries) noexcept;
  [[nodiscard]] bool menuEntryHasIcon(const TrayMenuEntry& entry) noexcept;

} // namespace ii::bar
