#pragma once

#include "i18n/i18n_service.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace i18n {

  // A catalog keyed by the English source sentence, as end-4's translations/<lang>.json files are: a flat
  // object whose keys are the English strings and whose values are the translation. Unlike Service, whose
  // keys are dotted identifiers and whose misses render as "!!key!!", a miss here returns the source text
  // itself, so an untranslated string reads as English.
  //
  // Several directories can contribute (the translations shipped with the shell, then the ones the user
  // generated); for one language the earlier directory wins. Lookup order: the active language, then English
  // (en_US), then the key. A value that ends in "/*keep*/" has the marker and the whitespace before it
  // removed; an empty value counts as missing.
  class SourceCatalog {
  public:
    static constexpr std::string_view kEnglish = "en_US";

    // Directories in priority order. Loads nothing by itself; call setLanguage() afterwards.
    void setDirectories(std::vector<std::filesystem::path> directories);

    // Language codes (file stems, e.g. "vi_VN") found in any directory, sorted and without duplicates.
    [[nodiscard]] std::vector<std::string> availableLanguages() const;

    // Picks the catalog for `code`: "" or "auto" detect it from $LC_ALL, $LC_MESSAGES, $LANG. See
    // pickLanguage() for how a code maps to a file. Always loads English as the fallback.
    void setLanguage(std::string_view code);

    // Stem of the language in use, e.g. "vi_VN"; "en_US" until setLanguage() finds something better.
    [[nodiscard]] const std::string& language() const noexcept { return m_language; }
    [[nodiscard]] bool rtl() const noexcept { return m_rtl; }

    [[nodiscard]] std::string tr(std::string_view text) const;

    // Chooses among `available` for a requested code. Separators ('-' or '_') and case are ignored, as are
    // an encoding (".UTF-8") and a modifier ("@euro"): an exact match wins, then the first language with the
    // same primary subtag ("vi" and "vi-VN" both give "vi_VN"), then English.
    [[nodiscard]] static std::string pickLanguage(std::string_view code, const std::vector<std::string>& available);

  private:
    using Layers = std::vector<Catalog>;

    [[nodiscard]] Layers loadLayers(std::string_view language) const;
    [[nodiscard]] static std::string lookup(const Layers& layers, std::string_view text);

    std::vector<std::filesystem::path> m_directories;
    Layers m_active;
    Layers m_english;
    std::string m_language{kEnglish};
    bool m_rtl = false;
  };

} // namespace i18n
