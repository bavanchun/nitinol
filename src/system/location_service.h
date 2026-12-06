#pragma once

#include "config/config_types.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

class ConfigService;
class HttpClient;

// Coordinates selected from IP geolocation, a geocoded address, or manual configuration.
struct ResolvedLocation {
  double latitude = 0.0;
  double longitude = 0.0;
  std::string name;        // display label, e.g. "Berlin, Germany"
  std::string sourceLabel; // i18n label describing how the location was resolved
};

// Owns "where am I" for the whole shell. Selects coordinates from IP geolocation,
// a geocoded address, or manual latitude/longitude and publishes them to consumers.
// Fixed sunrise/sunset schedules remain in LocationConfig. Runs independently of
// whether weather is enabled.
class LocationService {
public:
  using ChangeCallback = std::function<void()>;

  LocationService(ConfigService& configService, HttpClient& httpClient);

  void initialize();
  void addChangeCallback(ChangeCallback callback);

  int pollTimeoutMs() const { return -1; }
  void tick() {}

  // auto_locate is on, or an address is set: a network resolution is requested.
  bool networkResolutionConfigured() const noexcept;
  // Network resolution is requested but coordinates are not yet available.
  bool resolving() const noexcept;
  bool hasResolvedLocation() const noexcept;
  std::optional<ResolvedLocation> resolvedLocation() const noexcept;
  const std::string& error() const noexcept { return m_error; }

private:
  void onConfigReload();
  void notifyChanged();
  void clearResolved();
  void loadCache();
  bool resolvedCoordinatesValid() const noexcept;
  bool manualCoordinatesValid() const noexcept;
  static bool coordinatesValid(double latitude, double longitude) noexcept;

  static std::filesystem::path stateCacheFilePath();

  ConfigService& m_configService;
  LocationConfig m_config;
  std::vector<ChangeCallback> m_callbacks;

  bool m_resolved = false;
  double m_latitude = 0.0;
  double m_longitude = 0.0;
  std::string m_name;
  std::string m_sourceLabel;
  std::string m_error;

};
