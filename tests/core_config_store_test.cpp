// The config service as C++ sees it: defaults, owned-key writes, wake on a rename-style rewrite by
// another writer (qs), and a malformed file that must keep the last good config and stay untouched.

#include "core_bridge/config_store.h"
#include "core_bridge/rust_poll_source.h"
#include "tests/test_check.h"

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <poll.h>
#include <sstream>
#include <string>
#include <vector>

using noctalia::core_bridge::ConfigStore;
using noctalia::core_bridge::RustPollSource;
namespace fs = std::filesystem;

namespace {

  struct TempDir {
    fs::path path;
    TempDir() {
      std::string pattern = (fs::temp_directory_path() / "nitinol-config-test-XXXXXX").string();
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

  std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  }

  // What another writer does: write a temp file next to the target and rename it over.
  void replaceFile(const fs::path& path, const std::string& content) {
    const fs::path temp = path.parent_path() / ".other-writer.tmp";
    {
      std::ofstream out(temp, std::ios::binary);
      out << content;
    }
    fs::rename(temp, path);
  }

  // Polls the core's wake fd and refreshes until `done` or the deadline; returns whether it was met.
  template <typename Done> bool waitFor(RustPollSource& source, ConfigStore& store, Done done) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
      std::vector<pollfd> fds;
      const std::size_t start = source.addPollFds(fds);
      ::poll(fds.data(), fds.size(), 100);
      source.dispatch(fds, start);
      store.refresh();
      if (done()) {
        return true;
      }
    }
    return false;
  }

  void defaultsOnMissingFile() {
    TempDir dir;
    ConfigStore store;
    TEST_CHECK(!store.isOpen());
    TEST_CHECK(store.set("tray.pinnedItems", nlohmann::json::array()) == -ENODEV);

    TEST_CHECK(store.open((dir.path / "config.json").string()));
    TEST_CHECK(store.status() == ConfigStore::Status::Defaults);
    TEST_CHECK(store.generation() >= 1);
    TEST_CHECK(!store.value<bool>("/bar/bottom", true));
    TEST_CHECK(store.value<std::string>("/osk/layout", "") == "qwerty_full");
    TEST_CHECK(store.value<int>("/no/such/key", 42) == 42);
    TEST_CHECK(store.value<int>("/osk/layout", 7) == 7); // wrong type: fallback
    TEST_CHECK(!fs::exists(dir.path / "config.json")); // reading never creates the file
    store.close();
    store.close();
  }

  void ownedKeyWritePreservesTheRest() {
    TempDir dir;
    const fs::path file = dir.path / "config.json";
    replaceFile(file, R"({"zeta":{"deep":[1,2]},"bar":{"bottom":true},"tray":{"pinnedItems":["a"]},"nums":[-1,1.5,4294967296]})");
    ConfigStore store;
    TEST_CHECK(store.open(file.string()));
    TEST_CHECK(store.status() == ConfigStore::Status::Loaded);
    TEST_CHECK(store.value<unsigned>("/nums/0", 9) == 9);
    TEST_CHECK(store.value<int>("/nums/1", 9) == 9);
    TEST_CHECK(store.value<int>("/nums/2", 9) == 9);
    TEST_CHECK(store.value<bool>("/bar/bottom", false));

    TEST_CHECK(store.set("tray.pinnedItems", nlohmann::json::array({"x", "y"})) == 0);
    TEST_CHECK(store.set("bar.bottom", false) == -EPERM);
    TEST_CHECK(store.value<std::vector<std::string>>("/tray/pinnedItems", {}) == std::vector<std::string>({"x", "y"}));

    const auto onDisk = nlohmann::json::parse(readFile(file));
    TEST_CHECK(onDisk["tray"]["pinnedItems"] == nlohmann::json::array({"x", "y"}));
    TEST_CHECK(onDisk["zeta"]["deep"] == nlohmann::json::array({1, 2}));
    TEST_CHECK(onDisk["bar"]["bottom"] == true);
  }

  void openingBeforeCoreStartSignalsPendingChanges() {
    TempDir dir;
    ConfigStore store;
    TEST_CHECK(store.open((dir.path / "config.json").string()));
    TEST_CHECK(store.set("osk.layout", "us") == 0);
    RustPollSource source;
    TEST_CHECK(source.start());
    std::vector<pollfd> fds;
    const auto start = source.addPollFds(fds);
    TEST_CHECK(::poll(fds.data(), fds.size(), 1000) > 0);
    source.dispatch(fds, start);
    TEST_CHECK(store.refresh().changed);
    source.stop();
    TEST_CHECK(!store.isOpen());
  }

  void otherWriterIsSeenAndMalformedIsKept() {
    TempDir dir;
    const fs::path file = dir.path / "config.json";
    replaceFile(file, R"({"bar":{"bottom":false}})");

    RustPollSource source;
    TEST_CHECK(source.start());
    ConfigStore store;
    TEST_CHECK(store.open(file.string()));
    TEST_CHECK(!store.value<bool>("/bar/bottom", true));

    replaceFile(file, R"({"bar":{"bottom":true}})");
    TEST_CHECK(waitFor(source, store, [&] { return store.value<bool>("/bar/bottom", false); }));
    const auto goodGeneration = store.generation();

    const std::string broken = "{ not json";
    replaceFile(file, broken);
    TEST_CHECK(waitFor(source, store, [&] { return store.status() == ConfigStore::Status::Malformed; }));
    TEST_CHECK(store.value<bool>("/bar/bottom", false)); // last good config stays
    TEST_CHECK(store.generation() >= goodGeneration);
    TEST_CHECK(store.set("osk.layout", "us") == -EBADMSG);
    TEST_CHECK(readFile(file) == broken); // the user's file is never overwritten

    replaceFile(file, R"({"bar":{"bottom":false}})");
    TEST_CHECK(waitFor(source, store, [&] { return store.status() == ConfigStore::Status::Loaded; }));
    TEST_CHECK(!store.value<bool>("/bar/bottom", true));

    // Stopping the core also stops the config service: the store is closed under it.
    source.stop();
    TEST_CHECK(!store.isOpen());
    TEST_CHECK(store.set("osk.layout", "us") == -ENODEV);
    store.close();
  }

} // namespace

int main() {
  defaultsOnMissingFile();
  ownedKeyWritePreservesTheRest();
  openingBeforeCoreStartSignalsPendingChanges();
  otherWriterIsSeenAndMalformedIsKept();
  return 0;
}
