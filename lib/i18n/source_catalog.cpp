#include "i18n/source_catalog.h"

#include "core/log.h"
#include "i18n/language_tag.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <nlohmann/json.hpp>
#include <set>
#include <utility>

namespace i18n {

  namespace {

    constexpr Logger kLog("i18n");
    constexpr std::string_view kKeepSuffix = "/*keep*/";

    std::string lower(std::string_view value) {
      std::string out(value);
      for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      }
      return out;
    }

    // "vi-VN.UTF-8@euro" -> "vi_vn".
    std::string canonical(std::string_view code) {
      code = code.substr(0, code.find_first_of(".@"));
      std::string out = lower(code);
      std::ranges::replace(out, '-', '_');
      return out;
    }

    std::string primary(std::string_view canonicalCode) { return std::string(canonicalCode.substr(0, canonicalCode.find('_'))); }

    std::string detectCode() {
      for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* value = std::getenv(name);
        if (value != nullptr && value[0] != '\0') {
          return value;
        }
      }
      return {};
    }

    bool readCatalog(const std::filesystem::path& path, Catalog& out) {
      std::ifstream file(path);
      if (!file.is_open()) {
        return false;
      }
      try {
        const auto json = nlohmann::json::parse(file);
        if (!json.is_object()) {
          kLog.warn("catalog {} is not a JSON object", path.string());
          return false;
        }
        for (auto it = json.begin(); it != json.end(); ++it) {
          if (it->is_string()) {
            out.insert_or_assign(it.key(), it->get<std::string>());
          }
        }
        return true;
      } catch (const std::exception& e) {
        kLog.error("failed to parse {}: {}", path.string(), e.what());
        return false;
      }
    }

    std::string stripKeep(std::string value) {
      if (value.ends_with(kKeepSuffix)) {
        value.resize(value.size() - kKeepSuffix.size());
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back())) != 0) {
          value.pop_back();
        }
      }
      return value;
    }

  } // namespace

  void SourceCatalog::setDirectories(std::vector<std::filesystem::path> directories) {
    m_directories = std::move(directories);
  }

  std::vector<std::string> SourceCatalog::availableLanguages() const {
    std::set<std::string> stems;
    for (const auto& directory : m_directories) {
      std::error_code error;
      for (const auto& entry : std::filesystem::directory_iterator(directory, error)) {
        if (entry.is_regular_file(error) && entry.path().extension() == ".json") {
          stems.insert(entry.path().stem().string());
        }
      }
    }
    return {stems.begin(), stems.end()};
  }

  std::string SourceCatalog::pickLanguage(std::string_view code, const std::vector<std::string>& available) {
    const std::string wanted = canonical(code);
    if (!wanted.empty()) {
      for (const std::string& candidate : available) {
        if (canonical(candidate) == wanted) {
          return candidate;
        }
      }
      const std::string wantedPrimary = primary(wanted);
      for (const std::string& candidate : available) {
        if (primary(canonical(candidate)) == wantedPrimary) {
          return candidate;
        }
      }
    }
    return std::string(kEnglish);
  }

  SourceCatalog::Layers SourceCatalog::loadLayers(std::string_view language) const {
    Layers layers;
    for (const auto& directory : m_directories) {
      Catalog catalog;
      if (readCatalog(directory / (std::string(language) + ".json"), catalog)) {
        layers.push_back(std::move(catalog));
      }
    }
    return layers;
  }

  void SourceCatalog::setLanguage(std::string_view code) {
    if (code.empty() || code == "auto") {
      code = {};
    }
    const std::string requested = code.empty() ? detectCode() : std::string(code);
    m_language = pickLanguage(requested, availableLanguages());
    m_english = loadLayers(kEnglish);
    m_active = m_language == kEnglish ? m_english : loadLayers(m_language);
    m_rtl = detail::isRtlLanguage(primary(canonical(m_language)));
    if (m_english.empty()) {
      kLog.warn("no English catalog in the configured directories");
    }
    kLog.info("ii language: {}", m_language);
  }

  std::string SourceCatalog::lookup(const Layers& layers, std::string_view text) {
    for (const Catalog& catalog : layers) {
      if (const auto it = catalog.find(text); it != catalog.end() && !it->second.empty()) {
        return stripKeep(it->second);
      }
    }
    return {};
  }

  std::string SourceCatalog::tr(std::string_view text) const {
    if (text.empty()) {
      return {};
    }
    if (std::string found = lookup(m_active, text); !found.empty()) {
      return found;
    }
    if (std::string found = lookup(m_english, text); !found.empty()) {
      return found;
    }
    return std::string(text);
  }

} // namespace i18n
