// The theme service as C++ sees it: built-in palette without a file, a palette written (and replaced by
// rename) by another process, wake on change, a malformed file that must keep the last good palette, and a
// directory that appears later.

#include "core_bridge/rust_poll_source.h"
#include "core_bridge/theme_store.h"
#include "tests/test_check.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <string>
#include <vector>

using noctalia::core_bridge::RustPollSource;
using noctalia::core_bridge::ThemeStore;
namespace fs = std::filesystem;

namespace {

  struct TempDir {
    fs::path path;
    TempDir() {
      std::string pattern = (fs::temp_directory_path() / "nitinol-theme-test-XXXXXX").string();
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

  // What matugen/switchwall do: write a temp file next to the target and rename it over.
  void replaceFile(const fs::path& path, const std::string& content) {
    const fs::path temp = path.parent_path() / ".writer.tmp";
    {
      std::ofstream out(temp, std::ios::binary);
      out << content;
    }
    fs::rename(temp, path);
  }

  // Polls the core's wake fd and refreshes until `done` or the deadline; returns whether it was met.
  template <typename Done> bool waitFor(RustPollSource& source, ThemeStore& store, Done done) {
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

  void builtinPaletteWithoutAFile() {
    TempDir dir;
    ThemeStore store;
    TEST_CHECK(!store.isOpen());
    TEST_CHECK(!store.argb("background").has_value());
    TEST_CHECK(!store.refresh().changed);

    TEST_CHECK(store.open((dir.path / "generated" / "colors.json").string()));
    TEST_CHECK(store.isOpen());
    TEST_CHECK(store.status() == ThemeStore::Status::Defaults);
    TEST_CHECK(store.generation() >= 1);
    TEST_CHECK(store.darkMode());
    TEST_CHECK(store.argb("background") == 0xff141313U);
    TEST_CHECK(store.argb("on_primary_fixed_variant") == 0xff49454bU);
    TEST_CHECK(!store.argb("no_such_role").has_value());
    TEST_CHECK(store.roles().size() >= 60);
    TEST_CHECK(!fs::exists(dir.path / "generated")); // reading never creates anything
    store.close();
    store.close();
  }

  void anotherWriterIsSeenAndMalformedIsKept() {
    TempDir dir;
    const fs::path file = dir.path / "colors.json";
    replaceFile(file, R"({"background":"#fef7ff","primary":"#6750a4","custom_role":"#010203"})");

    RustPollSource source;
    TEST_CHECK(source.start());
    ThemeStore store;
    TEST_CHECK(store.open(file.string()));
    TEST_CHECK(store.status() == ThemeStore::Status::Loaded);
    TEST_CHECK(!store.darkMode());
    TEST_CHECK(store.argb("primary") == 0xff6750a4U);
    TEST_CHECK(store.argb("custom_role") == 0xff010203U);
    TEST_CHECK(store.argb("error") == 0xffffb4abU); // missing from the file: the built-in value

    replaceFile(file, R"({"background":"#101010","primary":"#aabbcc"})");
    TEST_CHECK(waitFor(source, store, [&] { return store.argb("primary") == 0xffaabbccU; }));
    TEST_CHECK(store.darkMode());
    const auto goodGeneration = store.generation();

    const std::string broken = "{ not json";
    replaceFile(file, broken);
    TEST_CHECK(waitFor(source, store, [&] { return store.status() == ThemeStore::Status::Malformed; }));
    TEST_CHECK(store.argb("primary") == 0xffaabbccU); // last good palette stays
    TEST_CHECK(store.generation() >= goodGeneration);

    replaceFile(file, R"({"primary":"#112233"})");
    TEST_CHECK(waitFor(source, store, [&] { return store.status() == ThemeStore::Status::Loaded; }));
    TEST_CHECK(store.argb("primary") == 0xff112233U);

    // Stopping the core also stops the theme service: the store is closed under it.
    source.stop();
    TEST_CHECK(!store.isOpen());
    TEST_CHECK(!store.refresh().changed);
    store.close();
  }

  void directoryThatAppearsLater() {
    TempDir dir;
    const fs::path file = dir.path / "user" / "generated" / "colors.json";
    RustPollSource source;
    TEST_CHECK(source.start());
    ThemeStore store;
    TEST_CHECK(store.open(file.string()));
    TEST_CHECK(store.status() == ThemeStore::Status::Defaults);

    fs::create_directories(file.parent_path());
    replaceFile(file, R"({"primary":"#445566"})");
    TEST_CHECK(waitFor(source, store, [&] { return store.argb("primary") == 0xff445566U; }));
    source.stop();
  }

  void openingBeforeCoreStartSignalsPendingChanges() {
    TempDir dir;
    const fs::path file = dir.path / "colors.json";
    ThemeStore store;
    TEST_CHECK(store.open(file.string()));
    replaceFile(file, R"({"primary":"#778899"})");
    // The watcher may see it before the core starts; the start signals what is pending.
    RustPollSource source;
    TEST_CHECK(source.start());
    TEST_CHECK(waitFor(source, store, [&] { return store.argb("primary") == 0xff778899U; }));
    source.stop();
    TEST_CHECK(!store.isOpen());
  }

} // namespace

int main() {
  builtinPaletteWithoutAFile();
  anotherWriterIsSeenAndMalformedIsKept();
  directoryThatAppearsLater();
  openingBeforeCoreStartSignalsPendingChanges();
  return 0;
}
