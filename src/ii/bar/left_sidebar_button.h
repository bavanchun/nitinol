#pragma once

#include "ii/kit/appearance.h"
#include "ii/kit/ripple_button.h"
#include "ui/controls/image.h"

#include <filesystem>
#include <functional>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <string_view>
#include <vector>

class Renderer;

namespace ii::bar {

  // The keys of config.json that shape LeftSidebarButton.qml.
  struct LeftSidebarButtonOptions {
    // policies.ai !== 0, sidebar.translator.enable, policies.weeb !== 0: the button shows while any is on.
    bool aiEnabled = true;
    bool translatorEnabled = false;
    bool animeEnabled = true;
    // bar.topLeftIcon: "distro" for the distribution's logo, else the name of an icon in end-4's assets/icons
    // (without its "-symbolic" suffix).
    std::string topLeftIcon = "spark";

    [[nodiscard]] bool shown() const noexcept { return aiEnabled || translatorEnabled || animeEnabled; }
    [[nodiscard]] static LeftSidebarButtonOptions fromJson(const nlohmann::json& root);
    bool operator==(const LeftSidebarButtonOptions&) const = default;
  };

  // SystemInfo.qml's distroIcon from the text of /etc/os-release: the icon of the ID (artix and arch share one, the
  // Ubuntu family another, ...), "nyarch-symbolic" when the file mentions Nyarch, "linux-symbolic" otherwise.
  [[nodiscard]] std::string distroIconFromOsRelease(std::string_view osRelease);
  // CustomIcon's source: the distribution's icon for "distro", else `<topLeftIcon>-symbolic`.
  [[nodiscard]] std::string leftSidebarIconName(const LeftSidebarButtonOptions& options, std::string_view distroIcon);
  // The first `<dir>/<name>.svg`, or `<dir>/<name>` as CustomIcon passes it, that exists; empty when none does or the
  // name could leave the directory.
  [[nodiscard]] std::filesystem::path
  findBarIcon(std::string_view name, const std::vector<std::filesystem::path>& directories);
  // Where end-4's assets/icons are: NITINOL_II_ICONS_DIR when set, the installed ii/icons assets, and the frozen
  // reference/end4/assets/icons of a development tree.
  [[nodiscard]] std::vector<std::filesystem::path> defaultBarIconDirectories();

  // LeftSidebarButton.qml: a round ripple button around the 19.5 px top-left icon (colourised to the layer 0 text
  // colour), 5 px of padding, toggled (secondary container colours) while the left sidebar is open. A press toggles
  // the left sidebar (setOnToggle). It is invisible, and out of the layout, when the AI chat, the translator and the
  // anime boorus are all off.
  //
  // The ping the QML shows after an AI or booru answer is not ported: those sidebars are out of scope.
  //
  // BarContent.qml gives it the left side area's hover colour as its idle background (setAreaHovered).
  //
  // Placement: the start of BarSlots::left, Appearance.rounding.screenRounding in, centred on the bar.
  class LeftSidebarButton : public kit::RippleButton {
  public:
    static constexpr float kIconSize = 19.5F;
    static constexpr float kPadding = 5.0F;
    static constexpr float kSize = kIconSize + 2.0F * kPadding;

    // `iconPath` is the file of the icon, or empty when it was not found (the button then shows no icon).
    LeftSidebarButton(const kit::Appearance& appearance, LeftSidebarButtonOptions options, std::string iconPath);
    LeftSidebarButton(kit::Appearance&&, LeftSidebarButtonOptions, std::string) = delete;
    LeftSidebarButton(const kit::Appearance&&, LeftSidebarButtonOptions, std::string) = delete;

    void setOptions(const LeftSidebarButtonOptions& options, std::string iconPath);
    // GlobalStates.sidebarLeftOpen.
    void setOpen(bool open) { setToggled(open); }
    void setOnToggle(std::function<void()> action) { m_onToggle = std::move(action); }
    // The pointer is in the left side area (barLeftSideMouseArea.hovered).
    void setAreaHovered(bool hovered);

    [[nodiscard]] bool shown() const noexcept { return m_options.shown(); }
    [[nodiscard]] bool areaHovered() const noexcept { return m_areaHovered; }
    [[nodiscard]] const std::string& iconPath() const noexcept { return m_iconPath; }

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    const kit::Appearance& m_appearance;
    LeftSidebarButtonOptions m_options;
    std::string m_iconPath;
    bool m_iconLoaded = false;
    bool m_areaHovered = false;
    Image* m_icon = nullptr;
    std::function<void()> m_onToggle;
  };

} // namespace ii::bar
