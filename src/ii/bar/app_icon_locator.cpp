#include "ii/bar/app_icon_locator.h"

#include "system/app_identity.h"
#include "system/desktop_entry.h"
#include "util/string_utils.h"

#include <array>

namespace ii::bar {

  std::string AppIconLocator::pathFor(const std::string& appId, int size) {
    if (!appId.empty()) {
      if (const auto entry = app_identity::findDesktopEntry(appId, desktopEntries());
          entry.has_value() && !entry->icon.empty()) {
        if (const std::string& path = m_resolver.resolve(entry->icon, size); !path.empty()) {
          return path;
        }
      }

      std::array<std::string, 3> names{appId, StringUtils::toLower(appId), {}};
      if (const auto dot = appId.find_last_of('.'); dot != std::string::npos && dot + 1 < appId.size()) {
        names[2] = StringUtils::toLower(appId.substr(dot + 1));
      }
      for (const std::string& name : names) {
        if (name.empty()) {
          continue;
        }
        if (const std::string& path = m_resolver.resolve(name, size); !path.empty()) {
          return path;
        }
      }
    }
    return m_resolver.resolve("image-missing", size);
  }

} // namespace ii::bar
