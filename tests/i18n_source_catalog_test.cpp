// SourceCatalog: language picking, layered directories, the English fallback and the "/*keep*/" marker, on small
// fixture catalogs; then end-4's shipped catalogs (directory passed as argv[1]).

#include "i18n/source_catalog.h"
#include "tests/test_check.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

  using i18n::SourceCatalog;

  void write(const std::filesystem::path& path, const std::string& content) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path) << content;
  }

  void pickCase() {
    const std::vector<std::string> available = {"de_DE", "en_US", "pt_BR", "vi_VN", "zh_CN"};
    TEST_CHECK(SourceCatalog::pickLanguage("vi_VN", available) == "vi_VN");
    TEST_CHECK(SourceCatalog::pickLanguage("vi-VN", available) == "vi_VN");
    TEST_CHECK(SourceCatalog::pickLanguage("VI_vn.UTF-8", available) == "vi_VN");
    TEST_CHECK(SourceCatalog::pickLanguage("vi", available) == "vi_VN");
    TEST_CHECK(SourceCatalog::pickLanguage("pt_PT@euro", available) == "pt_BR"); // same language, other region
    TEST_CHECK(SourceCatalog::pickLanguage("xx_YY", available) == "en_US");
    TEST_CHECK(SourceCatalog::pickLanguage("", available) == "en_US");
    TEST_CHECK(SourceCatalog::pickLanguage("C.UTF-8", available) == "en_US");
  }

  void layersCase(const std::filesystem::path& root) {
    const auto shipped = root / "shipped";
    const auto generated = root / "generated";
    write(shipped / "en_US.json", R"({"Hello": "Hello", "Only English": "English text", "Blank": "Blank"})");
    write(
        shipped / "vi_VN.json",
        R"({"Hello": "Xin chao", "Mo": "T2/*keep*/", "Spaced": "Cach  /*keep*/", "Blank": "", "Number": 5})"
    );
    write(generated / "vi_VN.json", R"({"Hello": "ignored", "Generated": "Do nguoi dung"})");
    write(generated / "notes.txt", "not a catalog");

    SourceCatalog catalog;
    catalog.setDirectories({shipped, generated});
    const std::vector<std::string> languages = catalog.availableLanguages();
    TEST_CHECK((languages == std::vector<std::string>{"en_US", "vi_VN"}));

    catalog.setLanguage("vi_VN");
    TEST_CHECK(catalog.language() == "vi_VN");
    TEST_CHECK(!catalog.rtl());
    TEST_CHECK(catalog.tr("Hello") == "Xin chao");                 // the earlier directory wins
    TEST_CHECK(catalog.tr("Generated") == "Do nguoi dung");        // a later directory fills in
    TEST_CHECK(catalog.tr("Mo") == "T2");                          // marker removed
    TEST_CHECK(catalog.tr("Spaced") == "Cach");                    // and the whitespace before it
    TEST_CHECK(catalog.tr("Blank") == "Blank");                    // an empty value falls through to English
    TEST_CHECK(catalog.tr("Only English") == "English text");      // missing in vi: English catalog
    TEST_CHECK(catalog.tr("Not in any catalog") == "Not in any catalog");
    TEST_CHECK(catalog.tr("Number") == "Number");                  // non-string values are ignored
    TEST_CHECK(catalog.tr("").empty());

    catalog.setLanguage("fr_FR"); // no such catalog: English
    TEST_CHECK(catalog.language() == "en_US");
    TEST_CHECK(catalog.tr("Hello") == "Hello");

    catalog.setLanguage("vi");
    TEST_CHECK(catalog.language() == "vi_VN");
  }

  void invalidCatalogCase(const std::filesystem::path& root) {
    const auto directory = root / "broken";
    write(directory / "en_US.json", R"({"Hello": "Hello"})");
    write(directory / "vi_VN.json", "{ this is not json");
    SourceCatalog catalog;
    catalog.setDirectories({directory});
    catalog.setLanguage("vi_VN");
    TEST_CHECK(catalog.tr("Hello") == "Hello"); // the unreadable catalog is skipped, English answers

    SourceCatalog empty;
    empty.setDirectories({root / "does-not-exist"});
    empty.setLanguage("vi_VN");
    TEST_CHECK(empty.tr("Hello") == "Hello");
    TEST_CHECK(empty.availableLanguages().empty());
  }

  void shippedCase(const std::filesystem::path& translations) {
    SourceCatalog catalog;
    catalog.setDirectories({translations});
    const std::vector<std::string> languages = catalog.availableLanguages();
    TEST_CHECK(languages.size() == 14);
    for (const std::string& language : languages) {
      catalog.setLanguage(language);
      TEST_CHECK(catalog.language() == language);
      TEST_CHECK(catalog.tr("Delete") != "!!Delete!!");
    }
    catalog.setLanguage("de_DE");
    TEST_CHECK(catalog.tr("Delete") == "Löschen");
    catalog.setLanguage("he_HE");
    TEST_CHECK(catalog.rtl());
    catalog.setLanguage("ja_JP");
    TEST_CHECK(!catalog.rtl());
  }

} // namespace

int main(int argc, char* argv[]) {
  if (argc != 2) {
    std::fprintf(stderr, "i18n_source_catalog_test: expected the translations directory\n");
    return 1;
  }
  const auto root = std::filesystem::temp_directory_path() / ("nitinol-source-catalog-test-" + std::to_string(::getpid()));
  std::filesystem::remove_all(root);
  pickCase();
  layersCase(root);
  invalidCatalogCase(root);
  std::filesystem::remove_all(root);
  shippedCase(argv[1]);
  return 0;
}
