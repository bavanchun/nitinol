#pragma once

#include <cstdint>
#include <type_traits>
#include <utility>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

namespace noctalia::core_bridge {

  // C++ side of the Rust `config` service: end-4's ~/.config/illogical-impulse/config.json, read and
  // written in end-4's format while Quickshell (qs) keeps running and rewrites the same file.
  //
  // The Rust core watches the file and wakes the main loop; whoever handles that wake calls
  // refresh(), which pulls the new snapshot. If opened before the core starts, starting it
  // signals any pending events. After each
  // eventfd drain, call refresh() to consume the config events. Stopping the core closes the service.
  //
  // The snapshot is the end-4 defaults with the file merged on top, so a key missing from the file
  // reads as its default. A malformed file never replaces it: the last good snapshot stays and the
  // file is never written over. Content is only ever parsed as JSON data.
  class ConfigStore {
  public:
    // Where the config stands; mirrors the bridge's ConfigStatus.
    enum class Status : std::uint8_t { Defaults, Loaded, Malformed, Closed };

    // What changed since the previous refresh().
    struct Changes {
      bool changed = false;   // the effective configuration differs
      bool malformed = false; // the file was unusable; the last good configuration stays
    };

    ConfigStore() = default;
    ~ConfigStore();

    ConfigStore(const ConfigStore&) = delete;
    ConfigStore& operator=(const ConfigStore&) = delete;

    // Default location of the file (empty when neither XDG_CONFIG_HOME nor HOME is usable).
    [[nodiscard]] static std::string defaultPath();

    // Loads and starts watching `path`; an empty path means defaultPath(). The file may not exist yet.
    // Returns false (and logs) on failure. No-op returning true while already open.
    bool open(std::string path = {});
    // Stops watching. Idempotent; the last snapshot stays readable.
    void close();

    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] Status status() const noexcept { return m_status; }
    [[nodiscard]] std::uint64_t generation() const noexcept { return m_generation; }
    // The effective configuration: an object once open (empty before).
    [[nodiscard]] const nlohmann::json& json() const noexcept { return m_json; }

    // Value at a JSON pointer such as "/bar/bottom"; `fallback` when absent or of another type.
    template <typename T> [[nodiscard]] T value(std::string_view pointer, T fallback) const {
      try {
        if (const auto* node = find(pointer); node != nullptr) {
          if constexpr (std::is_same_v<T, int> || std::is_same_v<T, unsigned>) {
            if (node->is_number_unsigned()) {
              const auto n = node->get<std::uint64_t>();
              if (!std::in_range<T>(n)) return fallback;
            } else if (node->is_number_integer()) {
              const auto n = node->get<std::int64_t>();
              if (!std::in_range<T>(n)) return fallback;
            } else {
              return fallback;
            }
          }
          return node->get<T>();
        }
      } catch (const nlohmann::json::exception&) {
      }
      return fallback;
    }

    // Takes the pending events and, when the configuration changed, the new snapshot.
    Changes refresh();

    // Sets one key nitinol owns ("tray.pinnedItems", "osk.layout"; dotted path) and updates the
    // snapshot. Returns 0 or a negative errno (-EPERM key not owned, -EBADMSG the file is malformed
    // and was left untouched, -EAGAIN the file kept changing, -ENODEV not open, ...).
    int set(const std::string& dottedKey, const nlohmann::json& value);

  private:
    [[nodiscard]] const nlohmann::json* find(std::string_view pointer) const;
    void pullSnapshot();

    mutable bool m_open = false;
    Status m_status = Status::Closed;
    std::uint64_t m_generation = 0;
    nlohmann::json m_json = nlohmann::json::object();
  };

} // namespace noctalia::core_bridge
