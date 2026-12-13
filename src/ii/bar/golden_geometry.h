#pragma once

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

class Node;

namespace ii::bar {

  // Opt-in debug output for the golden captures (tools/golden-capture.sh): with NITINOL_GOLDEN_GEOM=1 in the
  // environment, the bar writes `NITINOL_GEOM <widget> x y w h` to stderr, in output coordinates rounded to whole
  // pixels, whenever a widget's rect changes. It is the nitinol side of the qs legacy patch
  // golden-resources-geometry. Off by default; when off, nothing is computed. Rendering is never affected.

  // Whether `value` (the environment variable's value, or null when unset) turns the output on: exactly "1".
  [[nodiscard]] bool goldenGeometryRequested(const char* value) noexcept;
  // NITINOL_GOLDEN_GEOM read from the environment once per process.
  [[nodiscard]] bool goldenGeometryEnabled() noexcept;

  // One line, without the newline: each coordinate rounded half up, as QML's Math.round.
  [[nodiscard]] std::string goldenGeometryLine(std::string_view name, float x, float y, float width, float height);

  // Remembers the last line of every widget and writes a widget's line again only when its rect changed. A widget
  // that is hidden (or absent) is forgotten, so it is written again when it reappears.
  class GoldenGeometryLog {
  public:
    using Sink = std::function<void(std::string_view line)>;

    struct Item {
      std::string_view name;
      const Node* node = nullptr;
      // When positive, the reported height, centred on the node: a QML widget whose implicit height is the bar height
      // overflows the 30 px inside of its group, so its rect is taller than the slot the nitinol node gets.
      float height = 0.0F;
    };

    // `sink` receives each line; by default they go to stderr.
    explicit GoldenGeometryLog(Sink sink = {});

    // Items whose node is null or not visible (itself or through an ancestor) are skipped. `originX`/`originY` is
    // where the scene's root sits on the output.
    void report(std::span<const Item> items, float originX, float originY);

  private:
    Sink m_sink;
    std::unordered_map<std::string, std::string> m_last;
  };

} // namespace ii::bar
