#pragma once

#include "i18n/source_catalog.h"

#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace ii::kit {

  // end-4's Translation singleton: strings are keyed by their English text and loaded from the translations/
  // JSON files that ship with the QML shell, plus the ones the user generated. Every user-visible string of the
  // kit and the bar goes through tr() or trArgs().
  class Translation {
  public:
    static Translation& instance();

    // Directories searched for <language>.json, highest priority first. The default is
    // defaultDirectories().
    void init(std::string_view languageCode, std::vector<std::filesystem::path> directories);
    void init(std::string_view languageCode) { init(languageCode, defaultDirectories()); }

    // The optional override layers over installed catalogs, with the source catalogs as a development fallback.
    [[nodiscard]] static std::vector<std::filesystem::path> defaultDirectories();

    [[nodiscard]] const i18n::SourceCatalog& catalog() const noexcept { return m_catalog; }
    [[nodiscard]] std::string tr(std::string_view text) const { return m_catalog.tr(text); }

  private:
    i18n::SourceCatalog m_catalog;
  };

  // Translated text of `text` with Qt's string.arg() applied: %1 .. %9 are replaced by the arguments in order.
  // A placeholder without an argument stays as it is, as does any other '%'.
  [[nodiscard]] std::string substituteArgs(std::string_view text, std::initializer_list<std::string_view> args);

  [[nodiscard]] inline std::string tr(std::string_view text) { return Translation::instance().tr(text); }

  [[nodiscard]] inline std::string trArgs(std::string_view text, std::initializer_list<std::string_view> args) {
    return substituteArgs(Translation::instance().tr(text), args);
  }

} // namespace ii::kit
