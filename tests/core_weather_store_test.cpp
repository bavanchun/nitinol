// The weather service as C++ sees it, without any network: weather is off by default, follows the
// bar.weather.enable key of end-4's config live, and is Blocked (nothing sent) while the shell is offline. Fetching and parsing are covered by the Rust tests with an
// injected transport.

#include "core_bridge/config_store.h"
#include "core_bridge/rust_poll_source.h"
#include "core_bridge/weather_store.h"
#include "tests/test_check.h"

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <string>
#include <vector>

using noctalia::core_bridge::ConfigStore;
using noctalia::core_bridge::RustPollSource;
using noctalia::core_bridge::WeatherStore;
namespace fs = std::filesystem;

namespace {

  struct TempDir {
    fs::path path;
    TempDir() {
      std::string pattern = (fs::temp_directory_path() / "nitinol-weather-test-XXXXXX").string();
      TEST_CHECK(::mkdtemp(pattern.data()) != nullptr);
      path = pattern;
    }
    ~TempDir() {
      std::error_code ec;
      fs::remove_all(path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
  };

  // What qs does: write a temp file next to the target and rename it over.
  void replaceFile(const fs::path& path, const std::string& content) {
    const fs::path temp = path.parent_path() / ".writer.tmp";
    {
      std::ofstream out(temp, std::ios::binary);
      out << content;
    }
    fs::rename(temp, path);
  }

  // Polls the core's wake fd and refreshes both stores until `done` or the deadline.
  template <typename Done>
  bool waitFor(RustPollSource& source, ConfigStore& config, WeatherStore& weather, Done done,
               std::chrono::milliseconds limit = std::chrono::seconds(5)) {
    const auto deadline = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < deadline) {
      std::vector<pollfd> fds;
      const std::size_t start = source.addPollFds(fds);
      ::poll(fds.data(), fds.size(), 100);
      source.dispatch(fds, start);
      config.refresh();
      weather.refresh();
      if (done()) {
        return true;
      }
    }
    return false;
  }

  void needsTheConfigService() {
    WeatherStore weather;
    TEST_CHECK(!weather.isOpen());
    TEST_CHECK(weather.status() == WeatherStore::Status::Closed);
    TEST_CHECK(!weather.refresh());
    TEST_CHECK(!weather.setPolicy({"wttr.in"}, false));
    TEST_CHECK(!weather.requestRefresh());
    TEST_CHECK(!weather.open({"wttr.in"}, false)); // the config service is not open
    weather.close();
  }

  void offByDefaultAndBlockedByPolicy() {
    TempDir dir;
    const fs::path file = dir.path / "config.json";
    RustPollSource source;
    TEST_CHECK(source.start());
    ConfigStore config;
    TEST_CHECK(config.open(file.string()));
    WeatherStore weather;
    TEST_CHECK(weather.open({"wttr.in"}, false));
    TEST_CHECK(weather.open({"wttr.in"}, false)); // already open
    TEST_CHECK(weather.isOpen());
    // end-4's default is bar.weather.enable = false: nothing is requested.
    TEST_CHECK(weather.status() == WeatherStore::Status::Off);
    TEST_CHECK(weather.data().temp.empty());
    TEST_CHECK(weather.fetchedUnix() == 0);
    // A manual refresh is accepted while open and sends nothing while off.
    TEST_CHECK(weather.requestRefresh());

    // Enabling it while offline is blocked, even with an empty allowlist.
    TEST_CHECK(weather.setPolicy({}, true));
    replaceFile(file, R"({"bar":{"weather":{"enable":true,"city":"Rome"}}})");
    TEST_CHECK(waitFor(source, config, weather, [&] { return weather.status() == WeatherStore::Status::Blocked; }));
    TEST_CHECK(weather.data().temp.empty());

    // Offline mode blocks it even when the host is listed.
    TEST_CHECK(weather.setPolicy({"wttr.in"}, true));
    TEST_CHECK(!waitFor(
        source, config, weather, [&] { return weather.status() != WeatherStore::Status::Blocked; },
        std::chrono::milliseconds(400)));

    // Disabling it again goes back to Off.
    replaceFile(file, R"({"bar":{"weather":{"enable":false}}})");
    TEST_CHECK(waitFor(source, config, weather, [&] { return weather.status() == WeatherStore::Status::Off; }));

    // Closing the config service closes the weather service, which follows it.
    config.close();
    TEST_CHECK(!weather.isOpen());
    TEST_CHECK(!weather.setPolicy({"wttr.in"}, false));
    TEST_CHECK(!weather.requestRefresh());
    source.stop();
  }

  void stoppingTheCoreClosesIt() {
    TempDir dir;
    RustPollSource source;
    TEST_CHECK(source.start());
    ConfigStore config;
    TEST_CHECK(config.open((dir.path / "config.json").string()));
    WeatherStore weather;
    TEST_CHECK(weather.open({}, false));
    source.stop();
    TEST_CHECK(!weather.isOpen());
    TEST_CHECK(!config.isOpen());
    weather.close();
  }

} // namespace

int main() {
  needsTheConfigService();
  offByDefaultAndBlockedByPolicy();
  stoppingTheCoreClosesIt();
  return 0;
}
