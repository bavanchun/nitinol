#pragma once

#include <cmath>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace ii::bar::json_read {

  // Readers for end-4's config.json: a key that is missing, of the wrong type or out of range gives the fallback.
  // `pointer` is a JSON pointer such as "/bar/workspaces/shown".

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

  inline std::string readString(const nlohmann::json& root, const char* pointer, const std::string& fallback) {
    const nlohmann::json* node = find(root, pointer);
    return node != nullptr && node->is_string() ? node->get<std::string>() : fallback;
  }

  // The string elements of an array; empty when the key is missing or not an array.
  inline std::vector<std::string> readStrings(const nlohmann::json& root, const char* pointer) {
    std::vector<std::string> result;
    const nlohmann::json* node = find(root, pointer);
    if (node == nullptr || !node->is_array()) {
      return result;
    }
    for (const auto& item : *node) {
      if (item.is_string()) {
        result.push_back(item.get<std::string>());
      }
    }
    return result;
  }

} // namespace ii::bar::json_read
