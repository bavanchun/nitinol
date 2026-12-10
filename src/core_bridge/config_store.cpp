#include "core_bridge/config_store.h"

#include "core/log.h"
#include "core/nitinol_core.rs.h"

#include <cerrno>
#include <cstring>

namespace noctalia::core_bridge {

  namespace {
    constexpr Logger kLog("config");

    ConfigStore::Status toStatus(ConfigStatus status) {
      switch (status) {
      case ConfigStatus::Defaults:
        return ConfigStore::Status::Defaults;
      case ConfigStatus::Loaded:
        return ConfigStore::Status::Loaded;
      case ConfigStatus::Malformed:
        return ConfigStore::Status::Malformed;
      case ConfigStatus::Closed:
        break;
      }
      return ConfigStore::Status::Closed;
    }
  } // namespace

  ConfigStore::~ConfigStore() { close(); }

  std::string ConfigStore::defaultPath() { return std::string(config_default_path()); }

  bool ConfigStore::open(std::string path) {
    if (isOpen()) {
      return true;
    }
    m_open = false;
    if (path.empty()) {
      path = defaultPath();
    }
    if (path.empty()) {
      kLog.error("no config path: neither XDG_CONFIG_HOME nor HOME is usable");
      return false;
    }
    const int rc = config_open(path);
    if (rc < 0) {
      kLog.error("cannot open {}: {}", path, std::strerror(-rc));
      return false;
    }
    m_open = true;
    pullSnapshot();
    kLog.info("config {} (generation {})", path, m_generation);
    return true;
  }

  bool ConfigStore::isOpen() const {
    if (m_open && config_snapshot().status == ConfigStatus::Closed) {
      m_open = false;
    }
    return m_open;
  }

  void ConfigStore::close() {
    if (!m_open) {
      return;
    }
    if (isOpen()) {
      config_close();
    }
    m_open = false;
  }

  ConfigStore::Changes ConfigStore::refresh() {
    Changes changes;
    if (!isOpen()) {
      m_open = false;
      return changes;
    }
    const std::uint32_t events = config_take_events();
    changes.changed = (events & 1U) != 0;
    changes.malformed = (events & 2U) != 0;
    if (events != 0) {
      pullSnapshot();
    }
    return changes;
  }

  int ConfigStore::set(const std::string& dottedKey, const nlohmann::json& value) {
    if (!isOpen()) {
      m_open = false;
      return -ENODEV;
    }
    const int rc = config_set(dottedKey, value.dump());
    if (rc == 0) {
      // The pending change event stays queued: the next refresh() reports it, which is harmless.
      pullSnapshot();
    }
    return rc;
  }

  void ConfigStore::pullSnapshot() {
    ConfigSnapshot snapshot = config_snapshot();
    m_status = toStatus(snapshot.status);
    if (snapshot.generation == m_generation && !m_json.empty()) {
      return;
    }
    auto parsed = nlohmann::json::parse(std::string(snapshot.json), nullptr, false);
    if (!parsed.is_object()) {
      kLog.warn("config snapshot is not a JSON object; keeping the previous one");
      return;
    }
    m_json = std::move(parsed);
    m_generation = snapshot.generation;
  }

  const nlohmann::json* ConfigStore::find(std::string_view pointer) const {
    try {
      const nlohmann::json::json_pointer ptr{std::string(pointer)};
      return m_json.contains(ptr) ? &m_json.at(ptr) : nullptr;
    } catch (const nlohmann::json::exception&) {
      return nullptr;
    }
  }

} // namespace noctalia::core_bridge
