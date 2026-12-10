#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace noctalia::core_bridge {

  // C++ side of the Rust `theme` service: the Material colors end-4 generates with matugen
  // (~/.local/state/quickshell/user/generated/colors.json), read-only. Quickshell (qs) keeps rewriting that
  // file on every wallpaper or mode change; the Rust core watches it and wakes the main loop.
  //
  // Whoever handles the wake calls refresh(), which pulls the new palette. After each eventfd drain, call
  // refresh() to consume the theme events. Stopping the core closes the service.
  //
  // The palette is end-4's built-in dark palette with every valid entry of the file laid over it, so a role
  // the file lacks keeps its built-in value. A malformed file never replaces it: the last good palette stays.
  class ThemeStore {
  public:
    // Where the palette stands; mirrors the bridge's ThemeStatus.
    enum class Status : std::uint8_t { Defaults, Loaded, Malformed, Closed };

    // What changed since the previous refresh().
    struct Changes {
      bool changed = false;   // the palette differs
      bool malformed = false; // the file was unusable; the last good palette stays
    };

    ThemeStore() = default;
    ~ThemeStore();

    ThemeStore(const ThemeStore&) = delete;
    ThemeStore& operator=(const ThemeStore&) = delete;

    // Default location of the file (empty when neither XDG_STATE_HOME nor HOME is usable).
    [[nodiscard]] static std::string defaultPath();

    // Loads and starts watching `path`; an empty path means defaultPath(). Neither the file nor its
    // directory needs to exist yet. Returns false (and logs) on failure. No-op returning true while open.
    bool open(std::string path = {});
    // Stops watching. Idempotent; the last palette stays readable.
    void close();

    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] Status status() const noexcept { return m_status; }
    [[nodiscard]] std::uint64_t generation() const noexcept { return m_generation; }
    // end-4's m3colors.darkmode: the HSL lightness of `background` is below 0.5.
    [[nodiscard]] bool darkMode() const noexcept { return m_darkMode; }

    // 0xAARRGGBB of a role by its matugen name without end-4's m3 prefix ("surface_container_low",
    // "on_primary"); empty for an unknown role. Before open() the palette is empty.
    [[nodiscard]] std::optional<std::uint32_t> argb(std::string_view role) const;
    [[nodiscard]] const std::map<std::string, std::uint32_t, std::less<>>& roles() const noexcept { return m_roles; }

    // Takes the pending events and, when the palette changed, the new snapshot.
    Changes refresh();

  private:
    void pullSnapshot();

    mutable bool m_open = false;
    Status m_status = Status::Closed;
    std::uint64_t m_generation = 0;
    bool m_darkMode = true;
    std::map<std::string, std::uint32_t, std::less<>> m_roles;
  };

} // namespace noctalia::core_bridge
