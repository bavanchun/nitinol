#include "ii/bar/sys_tray_model.h"

#include "ii/bar/option_reader.h"

#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>

namespace ii::bar {

  TrayOptions TrayOptions::fromJson(const nlohmann::json& root) {
    using option_reader::readBool;
    TrayOptions options;
    options.monochromeIcons = readBool(root, "/tray/monochromeIcons", options.monochromeIcons);
    options.showItemId = readBool(root, "/tray/showItemId", options.showItemId);
    options.invertPinnedItems = readBool(root, "/tray/invertPinnedItems", options.invertPinnedItems);
    options.filterPassive = readBool(root, "/tray/filterPassive", options.filterPassive);
    if (const nlohmann::json* list = option_reader::find(root, "/tray/pinnedItems");
        list != nullptr && list->is_array()) {
      options.pinnedItems.clear();
      for (const auto& entry : *list) {
        if (entry.is_string()) {
          options.pinnedItems.push_back(entry.get<std::string>());
        }
      }
    }
    return options;
  }

  const std::string& trayItemId(const TrayItemInfo& item) noexcept { return item.itemName; }

  bool trayItemHasMenu(const TrayItemInfo& item) noexcept {
    return !item.menuObjectPath.empty() && item.menuObjectPath != "/NO_DBUSMENU";
  }

  bool trayItemPassive(const TrayItemInfo& item) noexcept { return item.status == "Passive"; }

  TraySplit splitTrayItems(const std::vector<TrayItemInfo>& items, const TrayOptions& options) {
    TraySplit split;
    for (const TrayItemInfo& item : items) {
      if (options.filterPassive && trayItemPassive(item)) {
        continue;
      }
      const bool inList = std::ranges::contains(options.pinnedItems, trayItemId(item));
      (inList != options.invertPinnedItems ? split.pinned : split.unpinned).push_back(item);
    }
    return split;
  }

  bool trayItemShownPinned(const TraySplit& split, std::string_view id) noexcept {
    return std::ranges::any_of(split.pinned, [id](const TrayItemInfo& item) { return trayItemId(item) == id; });
  }

  std::vector<std::string> togglePinnedItem(std::vector<std::string> pinnedItems, const std::string& id) {
    if (std::ranges::contains(pinnedItems, id)) {
      std::erase(pinnedItems, id);
    } else {
      pinnedItems.push_back(id);
    }
    return pinnedItems;
  }

  std::string trayTooltip(const TrayItemInfo& item, const TrayOptions& options) {
    std::string result = !item.statusNotifierTitle.empty() ? item.statusNotifierTitle
        : !item.title.empty()                              ? item.title
                                                           : trayItemId(item);
    if (!item.statusNotifierDescription.empty()) {
      result += " • " + item.statusNotifierDescription;
    }
    if (options.showItemId) {
      result += "\n[" + trayItemId(item) + "]";
    }
    return result;
  }

  std::size_t overflowColumns(std::size_t count) noexcept {
    return static_cast<std::size_t>(std::ceil(std::sqrt(static_cast<double>(count))));
  }

  float overflowArrowDegrees(bool open, bool vertical, bool invertSide) noexcept {
    return (open ? 180.0F : 0.0F) - (vertical ? 90.0F : 0.0F) + (invertSide ? 180.0F : 0.0F);
  }

  TrayIconChoice trayIconChoice(const TrayItemInfo& item) noexcept {
    TrayIconChoice choice;
    choice.themePath = item.iconThemePath;
    const bool attention = item.needsAttention && (!item.attentionIconName.empty() || !item.attentionArgb32.empty());
    if (attention) {
      choice.name = item.attentionIconName;
      choice.pixels = &item.attentionArgb32;
      choice.width = item.attentionWidth;
      choice.height = item.attentionHeight;
    } else {
      choice.name = item.iconName;
      choice.pixels = &item.iconArgb32;
      choice.width = item.iconWidth;
      choice.height = item.iconHeight;
    }
    return choice;
  }

  MenuButtonType menuButtonType(const TrayMenuEntry& entry) noexcept {
    if (entry.radio) {
      return MenuButtonType::RadioButton;
    }
    return entry.checkmark ? MenuButtonType::CheckBox : MenuButtonType::None;
  }

  MenuCheckState menuCheckState(const TrayMenuEntry& entry) noexcept {
    switch (entry.toggleState) {
    case 0:
      return MenuCheckState::Unchecked;
    case 1:
      return MenuCheckState::Checked;
    default:
      return MenuCheckState::PartiallyChecked;
    }
  }

  bool menuEntryHasIcon(const TrayMenuEntry& entry) noexcept {
    return !entry.iconName.empty() || !entry.iconData.empty();
  }

  MenuColumns menuColumns(const std::vector<TrayMenuEntry>& entries) noexcept {
    MenuColumns columns;
    for (const TrayMenuEntry& entry : entries) {
      columns.icon = columns.icon || menuEntryHasIcon(entry);
      columns.interaction = columns.interaction || menuButtonType(entry) != MenuButtonType::None;
    }
    return columns;
  }

} // namespace ii::bar
