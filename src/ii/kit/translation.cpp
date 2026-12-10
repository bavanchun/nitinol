#include "ii/kit/translation.h"

#include "core/files/resource_paths.h"
#include "core/log.h"

#include <cstdlib>
#include <exception>
#include <utility>

namespace ii::kit {

  namespace {
    constexpr Logger kLog("ii-translation");
  }

  Translation& Translation::instance() {
    static Translation s_instance;
    return s_instance;
  }

  std::vector<std::filesystem::path> Translation::defaultDirectories() {
    if (const char* dir = std::getenv("NITINOL_II_TRANSLATIONS_DIR"); dir != nullptr && dir[0] != '\0') {
      return {std::filesystem::path(dir)};
    }
    try {
      return {paths::assetPath("ii/translations")};
    } catch (const std::exception& e) {
      kLog.warn("no asset root for the ii translations: {}", e.what());
      return {};
    }
  }

  void Translation::init(std::string_view languageCode, std::vector<std::filesystem::path> directories) {
    m_catalog.setDirectories(std::move(directories));
    m_catalog.setLanguage(languageCode);
  }

  std::string substituteArgs(std::string_view text, std::initializer_list<std::string_view> args) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
      if (text[i] == '%' && i + 1 < text.size() && text[i + 1] >= '1' && text[i + 1] <= '9') {
        const auto index = static_cast<std::size_t>(text[i + 1] - '1');
        if (index < args.size()) {
          out.append(*(args.begin() + static_cast<std::ptrdiff_t>(index)));
          ++i;
          continue;
        }
      }
      out.push_back(text[i]);
    }
    return out;
  }

} // namespace ii::kit
