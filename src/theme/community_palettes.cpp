#include "theme/community_palettes.h"

#include "app/shell_identity.h"
#include "core/log.h"
#include "theme/fixed_palette_json.h"
#include "util/file_utils.h"
#include "util/string_utils.h"

#include <algorithm>
#include <array>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace noctalia::theme {

  namespace {

    constexpr Logger kLog("community_palettes");
    // Requests name the newest palette format this build reads; the API converts newer palettes down for older builds.

    std::filesystem::path catalogCachePath() { return communityPaletteCacheDir() / ".catalog" / "palettes.json"; }

    std::string stringField(const nlohmann::json& obj, std::string_view key) {
      auto it = obj.find(std::string(key));
      if (it == obj.end() || !it->is_string()) {
        return {};
      }
      return it->get<std::string>();
    }

    std::string paletteNameFromJson(const nlohmann::json& item) {
      if (item.is_string()) {
        return item.get<std::string>();
      }
      if (!item.is_object()) {
        return {};
      }
      return stringField(item, "name");
    }

    AvailablePalette::PreviewMode palettePreviewFromJson(const nlohmann::json& item, std::string_view mode) {
      if (!item.is_object()) {
        return {};
      }
      auto modeIt = item.find(std::string(mode));
      if (modeIt == item.end() || !modeIt->is_object()) {
        return {};
      }

      static constexpr auto kPreviewFields = std::to_array<std::string_view>({
          "primary",
          "secondary",
          "tertiary",
          "error",
      });

      AvailablePalette::PreviewMode preview;
      preview.accents.reserve(kPreviewFields.size());
      preview.surface = stringField(*modeIt, "surface");
      for (const auto field : kPreviewFields) {
        std::string color = stringField(*modeIt, field);
        if (!color.empty()) {
          preview.accents.push_back(std::move(color));
        }
      }
      return preview;
    }

    std::vector<AvailablePalette> parseCatalogFile(const std::filesystem::path& path) {
      std::ifstream in(path);
      if (!in) {
        return {};
      }

      try {
        std::stringstream buf;
        buf << in.rdbuf();
        const auto root = nlohmann::json::parse(buf.str());
        const nlohmann::json* entries = &root;
        if (root.is_object()) {
          if (auto it = root.find("palettes"); it != root.end()) {
            entries = &*it;
          }
        }
        if (!entries->is_array()) {
          return {};
        }

        std::vector<AvailablePalette> out;
        out.reserve(entries->size());
        for (const auto& item : *entries) {
          AvailablePalette palette;
          palette.name = paletteNameFromJson(item);
          palette.md5 = item.is_object() ? stringField(item, "md5") : std::string{};
          palette.base = item.is_object() ? StringUtils::trim(stringField(item, "base")) : std::string{};
          palette.preview.dark = palettePreviewFromJson(item, "dark");
          palette.preview.light = palettePreviewFromJson(item, "light");
          if (!palette.name.empty()) {
            out.push_back(std::move(palette));
          }
        }
        std::ranges::sort(out, {}, &AvailablePalette::name);
        out.erase(std::ranges::unique(out, {}, &AvailablePalette::name).begin(), out.end());
        return out;
      } catch (const std::exception& e) {
        kLog.warn("failed to parse community palette catalog {}: {}", path.string(), e.what());
        return {};
      }
    }

  } // namespace

  std::vector<AvailablePalette> availableCommunityPalettes() { return parseCatalogFile(catalogCachePath()); }

  std::string communityPaletteCatalogMd5(std::string_view name) {
    const auto catalog = parseCatalogFile(catalogCachePath());
    auto it = std::ranges::find(catalog, name, &AvailablePalette::name);
    if (it == catalog.end()) {
      return {};
    }
    return it->md5;
  }

  // Stored under the state dir (not XDG cache): app-managed, re-fetchable data that
  // should persist between sessions and not be auto-reclaimed by cache cleaners.
  std::filesystem::path communityPaletteCacheDir() {
    const std::string state = FileUtils::stateDir();
    if (!state.empty()) {
      return std::filesystem::path(state) / "community-palettes";
    }
    return FileUtils::privateScratchDir(FileUtils::ScratchBase::Cache, "community-palettes");
  }

  std::filesystem::path communityPaletteCachePath(std::string_view name) {
    return communityPaletteCacheDir() / (StringUtils::urlEncode(name) + ".json");
  }

} // namespace noctalia::theme
