// ii::kit::Translation over end-4's shipped catalogs (directory passed as argv[1]): lookup, the fallback to the
// English source text, the "/*keep*/" marker and Qt-style %N arguments.

#include "ii/kit/translation.h"
#include "tests/test_check.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <cstdlib>
#include <unistd.h>

namespace {

  using ii::kit::substituteArgs;
  using ii::kit::tr;
  using ii::kit::trArgs;
  using ii::kit::Translation;

  void lookupCase(const std::filesystem::path& directory) {
    Translation::instance().init("vi_VN", {directory});
    TEST_CHECK(Translation::instance().catalog().language() == "vi_VN");
    TEST_CHECK(tr("Delete") == "Xóa");
    TEST_CHECK(tr("Mo") == "T2"); // "T2/*keep*/" in the file
    TEST_CHECK(trArgs("Unknown function call: %1", {"foo"}) == "Hàm không xác định: foo");

    // A string no catalog has is its own English text, for the QML shell and for us.
    TEST_CHECK(tr("A string nobody translated") == "A string nobody translated");
    TEST_CHECK(tr("Material cookie") == "Material cookie"); // in en_US only, which maps it to itself

    Translation::instance().init("de-DE", {directory});
    TEST_CHECK(tr("Delete") == "Löschen");
    Translation::instance().init("vi", {directory});
    TEST_CHECK(Translation::instance().catalog().language() == "vi_VN");
  }

  void fallbackCase(const std::filesystem::path& directory) {
    Translation::instance().init("xx_YY", {directory}); // no such language
    TEST_CHECK(Translation::instance().catalog().language() == "en_US");
    TEST_CHECK(tr("Delete") == "Delete");
    TEST_CHECK(trArgs("Unknown function call: %1", {"foo"}) == "Unknown function call: foo");

    Translation::instance().init("vi_VN", {directory / "missing"}); // unreadable directory: source text everywhere
    TEST_CHECK(tr("Delete") == "Delete");
  }

  void argsCase() {
    TEST_CHECK(substituteArgs("%1 of %2", {"3", "10"}) == "3 of 10");
    TEST_CHECK(substituteArgs("%2 before %1", {"a", "b"}) == "b before a");
    TEST_CHECK(substituteArgs("%1 and %1", {"x"}) == "x and x");
    TEST_CHECK(substituteArgs("%3 is missing", {"a"}) == "%3 is missing");
    TEST_CHECK(substituteArgs("100% sure", {"a"}) == "100% sure");
    TEST_CHECK(substituteArgs("%1", {}) == "%1");
    TEST_CHECK(substituteArgs("trailing %", {"a"}) == "trailing %");
  }

} // namespace

int main(int argc, char* argv[]) {
  if (argc != 2) {
    std::fprintf(stderr, "ii_translation_test: expected the translations directory\n");
    return 1;
  }
  const std::filesystem::path directory(argv[1]);
  const auto overrideDir = std::filesystem::temp_directory_path() / ("nitinol-ii-translation-" + std::to_string(::getpid()));
  std::filesystem::create_directories(overrideDir);
  std::ofstream(overrideDir / "vi_VN.json") << R"({"Delete":"Override"})";
  ::setenv("NITINOL_II_TRANSLATIONS_DIR", overrideDir.c_str(), 1);
  Translation::instance().init("vi_VN");
  TEST_CHECK(tr("Delete") == "Override");
  TEST_CHECK(tr("Mo") == "T2");
  ::unsetenv("NITINOL_II_TRANSLATIONS_DIR");
  std::filesystem::remove_all(overrideDir);
  Translation::instance().init("vi_VN");
  TEST_CHECK(tr("Delete") == "Xóa");
  lookupCase(directory);
  fallbackCase(directory);
  argsCase();
  return 0;
}
