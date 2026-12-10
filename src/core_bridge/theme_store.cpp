#include "core_bridge/theme_store.h"

#include "core/log.h"
#include "core/nitinol_core.rs.h"

#include <cstring>

namespace noctalia::core_bridge {

  namespace {
    constexpr Logger kLog("theme");

    ThemeStore::Status toStatus(ThemeStatus status) {
      switch (status) {
      case ThemeStatus::Defaults:
        return ThemeStore::Status::Defaults;
      case ThemeStatus::Loaded:
        return ThemeStore::Status::Loaded;
      case ThemeStatus::Malformed:
        return ThemeStore::Status::Malformed;
      case ThemeStatus::Closed:
        break;
      }
      return ThemeStore::Status::Closed;
    }
  } // namespace

  ThemeStore::~ThemeStore() { close(); }

  std::string ThemeStore::defaultPath() { return std::string(theme_default_path()); }

  bool ThemeStore::open(std::string path) {
    if (isOpen()) {
      return true;
    }
    m_open = false;
    if (path.empty()) {
      path = defaultPath();
    }
    if (path.empty()) {
      kLog.error("no colors path: neither XDG_STATE_HOME nor HOME is usable");
      return false;
    }
    const int rc = theme_open(path);
    if (rc < 0) {
      kLog.error("cannot open {}: {}", path, std::strerror(-rc));
      return false;
    }
    m_open = true;
    pullSnapshot();
    kLog.info("colors {} (generation {})", path, m_generation);
    return true;
  }

  bool ThemeStore::isOpen() const {
    if (m_open && theme_snapshot().status == ThemeStatus::Closed) {
      m_open = false;
    }
    return m_open;
  }

  void ThemeStore::close() {
    if (!m_open) {
      return;
    }
    if (isOpen()) {
      theme_close();
    }
    m_open = false;
  }

  std::optional<std::uint32_t> ThemeStore::argb(std::string_view role) const {
    const auto it = m_roles.find(role);
    if (it == m_roles.end()) {
      return std::nullopt;
    }
    return it->second;
  }

  ThemeStore::Changes ThemeStore::refresh() {
    Changes changes;
    if (!isOpen()) {
      m_open = false;
      return changes;
    }
    const std::uint32_t events = theme_take_events();
    changes.changed = (events & 1U) != 0;
    changes.malformed = (events & 2U) != 0;
    if (events != 0) {
      pullSnapshot();
    }
    return changes;
  }

  void ThemeStore::pullSnapshot() {
    const ThemeSnapshot snapshot = theme_snapshot();
    m_status = toStatus(snapshot.status);
    if (snapshot.generation == m_generation && !m_roles.empty()) {
      return;
    }
    std::map<std::string, std::uint32_t, std::less<>> roles;
    for (const ThemeRole& role : snapshot.roles) {
      roles.emplace(std::string(role.name), role.argb);
    }
    m_roles = std::move(roles);
    m_darkMode = snapshot.dark_mode;
    m_generation = snapshot.generation;
  }

} // namespace noctalia::core_bridge
