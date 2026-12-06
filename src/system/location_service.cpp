#include "system/location_service.h"

#include "app/shell_identity.h"
#include "config/config_service.h"
#include "core/log.h"
#include "i18n/i18n.h"
#include "util/file_utils.h"

#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <system_error>

namespace {

  constexpr Logger kLog("location");

  double readNumber(const nlohmann::json& json, const char* key) {
    const auto it = json.find(key);
    if (it == json.end() || !it->is_number()) {
      throw std::runtime_error(std::string("missing numeric key: ") + key);
    }
    return it->get<double>();
  }

  std::string readString(const nlohmann::json& json, const char* key) {
    const auto it = json.find(key);
    if (it == json.end() || !it->is_string()) {
      return {};
    }
    return it->get<std::string>();
  }

  bool readBool(const nlohmann::json& json, const char* key) {
    const auto it = json.find(key);
    if (it == json.end() || !it->is_boolean()) {
      return false;
    }
    return it->get<bool>();
  }

} // namespace

LocationService::LocationService(ConfigService& configService, HttpClient&) : m_configService(configService) {}

void LocationService::initialize() {
  m_config = m_configService.config().location;
  m_configService.addReloadCallback([this] { onConfigReload(); });
  loadCache();
  if (networkResolutionConfigured() && !m_resolved) {
    m_error = i18n::tr(
        m_config.autoLocate ? "location.errors.ip-geolocation-failed" : "location.errors.address-lookup-failed"
    );
  }
}

void LocationService::addChangeCallback(ChangeCallback callback) { m_callbacks.push_back(std::move(callback)); }

bool LocationService::networkResolutionConfigured() const noexcept {
  return m_config.autoLocate || !m_config.address.empty();
}

bool LocationService::resolving() const noexcept { return false; }

bool LocationService::hasResolvedLocation() const noexcept {
  return (m_resolved && resolvedCoordinatesValid()) || (!networkResolutionConfigured() && manualCoordinatesValid());
}

std::optional<ResolvedLocation> LocationService::resolvedLocation() const noexcept {
  if (m_resolved && resolvedCoordinatesValid()) {
    return ResolvedLocation{
        .latitude = m_latitude, .longitude = m_longitude, .name = m_name, .sourceLabel = m_sourceLabel
    };
  }
  if (networkResolutionConfigured() || !manualCoordinatesValid()) {
    return std::nullopt;
  }

  const double latitude = *m_config.latitude;
  const double longitude = *m_config.longitude;
  return ResolvedLocation{
      .latitude = latitude,
      .longitude = longitude,
      .name = std::format("{:.4f}, {:.4f}", latitude, longitude),
      .sourceLabel = i18n::tr("location.source.manual"),
  };
}

void LocationService::onConfigReload() {
  const LocationConfig next = m_configService.config().location;
  if (next == m_config) {
    return;
  }
  const bool resolutionInputsChanged = next.autoLocate != m_config.autoLocate || next.address != m_config.address;
  const bool manualCoordinatesChanged = next.latitude != m_config.latitude || next.longitude != m_config.longitude;
  m_config = next;

  if (resolutionInputsChanged) {
    clearResolved();
    m_error.clear();
    if (networkResolutionConfigured()) {
      loadCache();
      if (!m_resolved) {
        m_error = i18n::tr(
            m_config.autoLocate ? "location.errors.ip-geolocation-failed" : "location.errors.address-lookup-failed"
        );
      }
    }
    notifyChanged();
  } else if (!networkResolutionConfigured() && manualCoordinatesChanged) {
    notifyChanged();
  }
}

void LocationService::notifyChanged() {
  for (const auto& callback : m_callbacks) {
    callback();
  }
}

void LocationService::clearResolved() {
  m_resolved = false;
  m_name.clear();
  m_sourceLabel.clear();
  m_latitude = 0.0;
  m_longitude = 0.0;
}

bool LocationService::resolvedCoordinatesValid() const noexcept { return coordinatesValid(m_latitude, m_longitude); }

bool LocationService::manualCoordinatesValid() const noexcept {
  return m_config.latitude.has_value()
      && m_config.longitude.has_value()
      && coordinatesValid(*m_config.latitude, *m_config.longitude);
}

bool LocationService::coordinatesValid(double latitude, double longitude) noexcept {
  return std::isfinite(latitude)
      && std::isfinite(longitude)
      && latitude >= -90.0
      && latitude <= 90.0
      && longitude >= -180.0
      && longitude <= 180.0;
}

std::filesystem::path LocationService::stateCacheFilePath() {
  if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg != nullptr && xdg[0] != '\0') {
    return std::filesystem::path(xdg) / NITINOL_NAME / "location.json";
  }
  if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
    return std::filesystem::path(home) / ".cache" / NITINOL_NAME / "location.json";
  }
  return FileUtils::privateScratchDir(FileUtils::ScratchBase::Runtime, "location-state") / "location.json";
}

void LocationService::loadCache() {
  const auto path = stateCacheFilePath();
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    return;
  }
  try {
    std::ifstream file(path);
    const auto json = nlohmann::json::parse(file);
    const bool cachedAutoLocate = readBool(json, "auto_locate");
    const std::string cachedAddress = readString(json, "address");
    if (cachedAutoLocate != m_config.autoLocate) {
      return;
    }
    if (!cachedAutoLocate && cachedAddress != m_config.address) {
      return;
    }

    m_latitude = readNumber(json, "latitude");
    m_longitude = readNumber(json, "longitude");
    if (!resolvedCoordinatesValid()) {
      m_latitude = 0.0;
      m_longitude = 0.0;
      return;
    }
    m_name = readString(json, "name");
    m_sourceLabel = readString(json, "source_label");
    m_resolved = true;
    kLog.info("loaded cached location");
  } catch (const std::exception& e) {
    kLog.warn("failed to load location cache: {}", e.what());
  }
}
