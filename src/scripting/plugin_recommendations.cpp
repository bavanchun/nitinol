#include "scripting/plugin_recommendations.h"

#include "config/config_service.h"
#include "core/log.h"
#include "net/uri.h"
#include "scripting/plugin_id.h"
#include "scripting/plugin_manager.h"
#include "scripting/plugin_manifest.h"
#include "scripting/plugin_source_paths.h"
#include "security/secure_buffer.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <ctime>
#include <nlohmann/json.hpp>
#include <sodium.h>

namespace scripting {
  namespace {
    constexpr Logger kLog("plugin-recommendations");
    constexpr std::string_view kOwner = "plugin_store";

    bool validKey(std::string_view key) {
      const auto colon = key.find(':');
      return colon != std::string_view::npos
          && (key.substr(0, colon) == "official" || key.substr(0, colon) == "community")
          && isValidPluginId(key.substr(colon + 1));
    }

    std::string encodeToken(std::span<const std::uint8_t> bytes) {
      std::array<char, 44> encoded{};
      sodium_bin2base64(
          encoded.data(), encoded.size(), bytes.data(), bytes.size(), sodium_base64_VARIANT_URLSAFE_NO_PADDING
      );
      return encoded.data();
    }

    std::optional<std::uint64_t> parseCount(const nlohmann::json& value) {
      if (value.is_number_unsigned()) {
        return value.get<std::uint64_t>();
      }
      if (value.is_number_integer() && value.get<std::int64_t>() >= 0) {
        return static_cast<std::uint64_t>(value.get<std::int64_t>());
      }
      return std::nullopt;
    }

  } // namespace

  PluginRecommendations::PluginRecommendations(ConfigService& config, HttpClient& http, PluginManager& manager)
      : m_config(config), m_http(http), m_manager(manager) {}

  PluginRecommendations::~PluginRecommendations() { *m_alive = false; }

  std::optional<std::string> PluginRecommendations::pluginKey(const PluginSourceConfig& source, std::string_view id) {
    if (!source.enabled || source.kind != PluginSourceKind::Git || !isValidPluginId(id)) {
      return std::nullopt;
    }
    for (const auto& builtin : defaultPluginSources()) {
      if (source.name == builtin.name && source.location == builtin.location) {
        return source.name + ":" + std::string(id);
      }
    }
    return std::nullopt;
  }

  std::optional<std::string> PluginRecommendations::voterToken(std::string_view secret, std::string_view key) {
    if (!validKey(key) || secret.size() != 43 || !security::initializeSecurityPrimitives()) {
      return std::nullopt;
    }
    security::SecureBuffer bytes(32);
    std::size_t length = 0;
    if (sodium_base642bin(
            bytes.bytes().data(), bytes.size(), secret.data(), secret.size(), nullptr, &length, nullptr,
            sodium_base64_VARIANT_URLSAFE_NO_PADDING
        ) != 0
        || length != bytes.size()
        || encodeToken(bytes.bytes()) != secret) {
      return std::nullopt;
    }
    constexpr char prefix[] = "noctalia-recommend-v1\0";
    std::string message(prefix, sizeof(prefix) - 1);
    message += key;
    std::array<std::uint8_t, crypto_auth_hmacsha256_BYTES> digest{};
    crypto_auth_hmacsha256(
        digest.data(), reinterpret_cast<const unsigned char*>(message.data()), message.size(), bytes.bytes().data()
    );
    return encodeToken(digest);
  }

  std::optional<std::unordered_map<std::string, PluginMetric>>
  PluginRecommendations::parseMetrics(std::string_view body) {
    const auto doc = nlohmann::json::parse(body, nullptr, false);
    if (!doc.is_object()
        || !doc.contains("schema")
        || !doc["schema"].is_number_integer()
        || doc["schema"] != 1
        || !doc.contains("generated_at")
        || !doc["generated_at"].is_string()
        || !doc.contains("plugins")
        || !doc["plugins"].is_array()) {
      return std::nullopt;
    }
    std::unordered_map<std::string, PluginMetric> metrics;
    for (const auto& item : doc["plugins"]) {
      if (!item.is_object()
          || !item.contains("key")
          || !item["key"].is_string()
          || !item.contains("recommendations")
          || !item.contains("trending_score")
          || !item["trending_score"].is_number()) {
        return std::nullopt;
      }
      const auto key = item["key"].get<std::string>();
      const auto count = parseCount(item["recommendations"]);
      const auto trending = item["trending_score"].get<double>();
      if (!validKey(key)
          || !count.has_value()
          || !std::isfinite(trending)
          || trending < 0
          || !metrics.emplace(key, PluginMetric{*count, trending}).second) {
        return std::nullopt;
      }
    }
    return metrics;
  }

  bool PluginRecommendations::metricsAvailable() const {
    return m_metricsAvailable && !m_config.config().shell.offlineMode;
  }

  std::optional<PluginMetric> PluginRecommendations::metric(std::string_view key) const {
    if (metricsAvailable()) {
      if (const auto it = m_metrics.find(std::string(key)); it != m_metrics.end()) {
        return it->second;
      }
    }
    return std::nullopt;
  }

  std::optional<std::uint64_t> PluginRecommendations::count(std::string_view key) const {
    if (!m_config.config().shell.offlineMode) {
      if (const auto it = m_counts.find(std::string(key)); it != m_counts.end()) {
        return it->second;
      }
      if (const auto value = metric(key)) {
        return value->recommendations;
      }
    }
    return std::nullopt;
  }

  bool PluginRecommendations::loadState() {
    if (m_stateLoaded) {
      return m_stateValid;
    }
    m_stateLoaded = true;
    if (!m_config.stateParseError().empty() || !m_config.stateOwnerValid(kOwner)) {
      kLog.warn("invalid recommendation state");
      return false;
    }
    const auto keys = m_config.stateStringArray(kOwner, "recommended_plugin_keys");
    if (!keys.has_value() && m_config.stateContains(kOwner, "recommended_plugin_keys")) {
      return false;
    }
    if (keys.has_value()) {
      for (const auto& key : *keys) {
        if (!validKey(key)) {
          kLog.warn("invalid recommendation key in local state");
          return false;
        }
        m_recommended.insert(key);
      }
    }
    m_stateValid = true;
    return true;
  }

  std::vector<std::string> PluginRecommendations::recommendedKeys() {
    if (!loadState()) {
      return {};
    }
    std::vector<std::string> keys(m_recommended.begin(), m_recommended.end());
    std::ranges::sort(keys);
    return keys;
  }

  RecommendationState PluginRecommendations::state(std::string_view key) {
    RecommendationState result;
    if (!loadState()) {
      result.error = RecommendationError::State;
      return result;
    }
    if (const auto it = m_states.find(std::string(key)); it != m_states.end()) {
      result = it->second;
    }
    result.recommended = m_recommended.contains(std::string(key));
    return result;
  }

  std::optional<std::string> PluginRecommendations::ensureToken(std::string_view key) {
    auto secret = m_config.stateString(kOwner, "recommendation_secret");
    if (!secret.has_value()) {
      if (m_config.stateContains(kOwner, "recommendation_secret") || !m_recommended.empty()) {
        return std::nullopt;
      }
      if (!security::initializeSecurityPrimitives()) {
        return std::nullopt;
      }
      auto random = security::SecureKey::generate();
      if (!random.has_value()) {
        return std::nullopt;
      }
      secret = encodeToken(random->bytes());
      if (!m_config.setStateString(kOwner, "recommendation_secret", *secret)) {
        return std::nullopt;
      }
    }
    return voterToken(*secret, key);
  }

  void PluginRecommendations::changed() {
    if (m_onChanged) {
      m_onChanged();
    }
  }

  void PluginRecommendations::fetchMetrics() {}

  void PluginRecommendations::setRecommended(const PluginSourceConfig&, const std::string&, bool) {}

} // namespace scripting
