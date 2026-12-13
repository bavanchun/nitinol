#include "ii/bar/left_sidebar_button.h"

#include "core/files/resource_paths.h"
#include "ii/bar/option_reader.h"
#include "ii/kit/tokens.h"
#include "render/core/renderer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <system_error>
#include <utility>

namespace ii::bar {

  namespace {

    struct DistroIcon {
      std::string_view id;
      std::string_view icon;
    };

    constexpr DistroIcon kDistroIcons[] = {
        {"artix", "arch-symbolic"},      {"arch", "arch-symbolic"},
        {"manjaro", "manjaro-symbolic"}, {"endeavouros", "endeavouros-symbolic"},
        {"cachyos", "cachyos-symbolic"}, {"nixos", "nixos-symbolic"},
        {"fedora", "fedora-symbolic"},   {"linuxmint", "ubuntu-symbolic"},
        {"ubuntu", "ubuntu-symbolic"},   {"zorin", "ubuntu-symbolic"},
        {"popos", "ubuntu-symbolic"},    {"debian", "debian-symbolic"},
        {"raspbian", "debian-symbolic"}, {"kali", "debian-symbolic"},
        {"funtoo", "gentoo-symbolic"},   {"gentoo", "gentoo-symbolic"},
    };

    // `^ID=['"]?(.+?)['"]?$` on the first line that starts with "ID=".
    std::string_view osReleaseId(std::string_view text) {
      std::size_t start = 0;
      while (start < text.size()) {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        std::string_view line = text.substr(start, end - start);
        if (line.starts_with("ID=")) {
          line.remove_prefix(3);
          if (!line.empty() && (line.front() == '"' || line.front() == '\'')) {
            line.remove_prefix(1);
          }
          if (!line.empty() && (line.back() == '"' || line.back() == '\'')) {
            line.remove_suffix(1);
          }
          return line;
        }
        start = end + 1;
      }
      return {};
    }

    bool containsNyarch(std::string_view text) {
      std::string lower(text);
      std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return lower.find("nyarch") != std::string::npos;
    }

    // A name from config.json must stay a file name.
    bool safeIconName(std::string_view name) {
      return !name.empty()
          && name != "."
          && name != ".."
          && name.find('/') == std::string_view::npos
          && name.find('\0') == std::string_view::npos;
    }

  } // namespace

  LeftSidebarButtonOptions LeftSidebarButtonOptions::fromJson(const nlohmann::json& root) {
    LeftSidebarButtonOptions options;
    const auto policyOn = [&](const char* pointer, bool fallback) {
      const nlohmann::json* node = option_reader::find(root, pointer);
      return node != nullptr && node->is_number() ? node->get<double>() != 0.0 : fallback;
    };
    options.aiEnabled = policyOn("/policies/ai", options.aiEnabled);
    options.animeEnabled = policyOn("/policies/weeb", options.animeEnabled);
    options.translatorEnabled = option_reader::readBool(root, "/sidebar/translator/enable", options.translatorEnabled);
    if (const nlohmann::json* icon = option_reader::find(root, "/bar/topLeftIcon");
        icon != nullptr && icon->is_string()) {
      options.topLeftIcon = icon->get<std::string>();
    }
    return options;
  }

  std::string distroIconFromOsRelease(std::string_view osRelease) {
    if (containsNyarch(osRelease)) {
      return "nyarch-symbolic";
    }
    const std::string_view id = osReleaseId(osRelease);
    for (const auto& entry : kDistroIcons) {
      if (entry.id == id) {
        return std::string(entry.icon);
      }
    }
    return "linux-symbolic";
  }

  std::string leftSidebarIconName(const LeftSidebarButtonOptions& options, std::string_view distroIcon) {
    if (options.topLeftIcon == "distro") {
      return std::string(distroIcon);
    }
    return options.topLeftIcon + "-symbolic";
  }

  std::filesystem::path findBarIcon(std::string_view name, const std::vector<std::filesystem::path>& directories) {
    if (!safeIconName(name)) {
      return {};
    }
    for (const auto& directory : directories) {
      for (const std::string& file : {std::string(name) + ".svg", std::string(name)}) {
        std::error_code ec;
        const std::filesystem::path candidate = directory / file;
        if (std::filesystem::is_regular_file(candidate, ec)) {
          return candidate;
        }
      }
    }
    return {};
  }

  std::vector<std::filesystem::path> defaultBarIconDirectories() {
    std::vector<std::filesystem::path> directories;
    if (const char* dir = std::getenv("NITINOL_II_ICONS_DIR"); dir != nullptr && dir[0] != '\0') {
      directories.emplace_back(dir);
    }
    try {
      const auto shipped = paths::assetPath("ii/icons");
      directories.push_back(shipped);
      // A development build finds the frozen icons beside the source assets directory.
      directories.push_back(shipped.parent_path().parent_path().parent_path() / "reference/end4/assets/icons");
    } catch (const std::exception&) {
      // No asset root (tests without one): only the environment directory is searched.
    }
    return directories;
  }

  LeftSidebarButton::LeftSidebarButton(
      const kit::Appearance& appearance, LeftSidebarButtonOptions options, std::string iconPath
  )
      : kit::RippleButton(appearance), m_appearance(appearance), m_options(std::move(options)),
        m_iconPath(std::move(iconPath)) {
    const auto& c = appearance.colors();
    setColors(
        kit::RippleButton::Colors{
            .background = kit::color_utils::transparentize(c.colLayer1Hover, 1.0F),
            .backgroundHover = c.colLayer1Hover,
            .backgroundToggled = c.colSecondaryContainer,
            .backgroundToggledHover = c.colSecondaryContainerHover,
            .ripple = c.colLayer1Active,
            .rippleToggled = c.colSecondaryContainerActive,
        }
    );
    setButtonRadius(static_cast<float>(tokens::rounding::full));
    setSize(kSize, kSize);
    setOnDown([this] {
      if (m_onToggle) {
        m_onToggle();
      }
    });
    auto icon = std::make_unique<Image>();
    icon->setHitTestVisible(false);
    icon->setPosition(kPadding, kPadding);
    icon->setSize(kIconSize, kIconSize);
    m_icon = static_cast<Image*>(setContent(std::move(icon)));
    setVisible(m_options.shown());
  }

  void LeftSidebarButton::setOptions(const LeftSidebarButtonOptions& options, std::string iconPath) {
    m_options = options;
    setVisible(m_options.shown());
    if (iconPath != m_iconPath) {
      m_iconPath = std::move(iconPath);
      m_iconLoaded = false;
      markLayoutDirty();
    }
  }

  void LeftSidebarButton::doLayout(Renderer& renderer) {
    if (!m_iconLoaded) {
      m_iconLoaded = true;
      if (m_iconPath.empty()) {
        m_icon->clear(renderer);
      } else {
        m_icon->setSourceFile(
            renderer, m_iconPath,
            ImageSourceOptions{
                .targetSize = static_cast<int>(std::ceil(kIconSize)),
                .symbolicColor = m_appearance.colors().colOnLayer0,
            }
        );
      }
    }
    Node::doLayout(renderer);
  }

} // namespace ii::bar
