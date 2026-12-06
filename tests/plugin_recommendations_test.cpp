#include "config/config_service.h"
#include "config/state_store.h"
#include "core/deferred_call.h"
#include "scripting/plugin_api.h"
#include "scripting/plugin_manager.h"
#include "scripting/plugin_recommendations.h"
#include "scripting/plugin_source_paths.h"
#include "tests/test_check.h"
#include "util/file_utils.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <nlohmann/json.hpp>
#include <print>
#include <string>

namespace {
  using scripting::PluginRecommendations;
  using scripting::RecommendationError;
  using Clock = std::chrono::steady_clock;

  void protocolTests() {
    auto sources = defaultPluginSources();
    const std::string id = "CaseAuthor/Case.Plugin";
    const auto key = PluginRecommendations::pluginKey(sources[0], id);
    TEST_CHECK(key == "official:CaseAuthor/Case.Plugin");
    TEST_CHECK(PluginRecommendations::pluginKey(sources[1], id) == "community:CaseAuthor/Case.Plugin");
    sources[0].location += ".git";
    TEST_CHECK(!PluginRecommendations::pluginKey(sources[0], id).has_value());
    sources[1].name = "custom";
    TEST_CHECK(!PluginRecommendations::pluginKey(sources[1], id).has_value());
    TEST_CHECK(!PluginRecommendations::pluginKey(defaultPluginSources()[0], "author/plugin/extra").has_value());

    // Independent Python hmac/SHA256 vector: bytes 0..31, exact NUL-delimited domain and case-preserved key.
    constexpr std::string_view secret = "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8";
    TEST_CHECK(PluginRecommendations::voterToken(secret, *key) == "3O8AtAsynuUo7PrrWG-amxnGAZ34sRgI533XftCNGVU");
    TEST_CHECK(
        PluginRecommendations::voterToken(secret, *key)
        != PluginRecommendations::voterToken(secret, "community:CaseAuthor/Case.Plugin")
    );
    TEST_CHECK(!PluginRecommendations::voterToken(std::string(secret) + "=", *key).has_value());
    TEST_CHECK(!PluginRecommendations::voterToken("invalid", *key).has_value());
    TEST_CHECK(!PluginRecommendations::voterToken(secret, "custom:author/plugin").has_value());

    const std::string doc =
        R"({"schema":1,"generated_at":"2026-10-09T12:00:00Z","plugins":[{"key":"official:CaseAuthor/Case.Plugin","recommendations":0,"trending_score":1.23456789}]})";
    const auto metrics = PluginRecommendations::parseMetrics(doc);
    TEST_CHECK(metrics.has_value());
    TEST_CHECK(metrics->at(*key).recommendations == 0);
    TEST_CHECK(std::abs(metrics->at(*key).trendingScore - 1.23456789) <= std::numeric_limits<double>::epsilon());
    TEST_CHECK(!metrics->contains("community:CaseAuthor/Case.Plugin"));
    auto invalid = nlohmann::json::parse(doc);
    invalid["schema"] = 2;
    TEST_CHECK(!PluginRecommendations::parseMetrics(invalid.dump()).has_value());
    invalid["schema"] = 1;
    for (const auto& value : {nlohmann::json(nullptr), nlohmann::json(-1), nlohmann::json(1.5), nlohmann::json("1")}) {
      invalid["plugins"][0]["recommendations"] = value;
      TEST_CHECK(!PluginRecommendations::parseMetrics(invalid.dump()).has_value());
    }
    invalid = nlohmann::json::parse(doc);
    invalid["plugins"].push_back(invalid["plugins"][0]);
    TEST_CHECK(!PluginRecommendations::parseMetrics(invalid.dump()).has_value());
    TEST_CHECK(!PluginRecommendations::parseMetrics("<html>proxy failure</html>").has_value());
  }

} // namespace

int main() { protocolTests(); }
