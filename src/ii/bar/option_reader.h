#pragma once

#include <cmath>
#include <nlohmann/json.hpp>

namespace ii::bar::option_reader {

  // Typed reads out of end-4's config.json. A key that is missing, of the wrong type or out of range gives the
  // fallback, so a broken file never moves a widget away from its defaults.

  inline const nlohmann::json* find(const nlohmann::json& root, const char* pointer) {
    try {
      const nlohmann::json::json_pointer path(pointer);
      if (root.contains(path)) {
        return &root.at(path);
      }
    } catch (const nlohmann::json::exception&) {
    }
    return nullptr;
  }

  inline bool readBool(const nlohmann::json& root, const char* pointer, bool fallback) {
    const nlohmann::json* node = find(root, pointer);
    return node != nullptr && node->is_boolean() ? node->get<bool>() : fallback;
  }

  inline int readInt(const nlohmann::json& root, const char* pointer, int fallback, int minimum, int maximum) {
    const nlohmann::json* node = find(root, pointer);
    if (node == nullptr || !node->is_number()) {
      return fallback;
    }
    const double value = node->get<double>();
    if (!std::isfinite(value) || value < static_cast<double>(minimum) || value > static_cast<double>(maximum)) {
      return fallback;
    }
    return static_cast<int>(value);
  }

} // namespace ii::bar::option_reader
