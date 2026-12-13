#include "ii/bar/golden_geometry.h"

#include "render/scene/node.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <utility>

namespace ii::bar {

  namespace {

    long long roundHalfUp(float value) {
      if (!std::isfinite(value)) {
        return 0;
      }
      return static_cast<long long>(std::floor(static_cast<double>(value) + 0.5));
    }

    bool shown(const Node* node) {
      for (; node != nullptr; node = node->parent()) {
        if (!node->visible()) {
          return false;
        }
      }
      return true;
    }

    void writeToStderr(std::string_view line) {
      std::fprintf(stderr, "%.*s\n", static_cast<int>(line.size()), line.data());
      std::fflush(stderr);
    }

  } // namespace

  bool goldenGeometryRequested(const char* value) noexcept { return value != nullptr && std::strcmp(value, "1") == 0; }

  bool goldenGeometryEnabled() noexcept {
    static const bool enabled = goldenGeometryRequested(std::getenv("NITINOL_GOLDEN_GEOM"));
    return enabled;
  }

  std::string goldenGeometryLine(std::string_view name, float x, float y, float width, float height) {
    return std::format(
        "NITINOL_GEOM {} {} {} {} {}", name, roundHalfUp(x), roundHalfUp(y), roundHalfUp(width), roundHalfUp(height)
    );
  }

  GoldenGeometryLog::GoldenGeometryLog(Sink sink) : m_sink(sink ? std::move(sink) : Sink(writeToStderr)) {}

  void GoldenGeometryLog::report(std::span<const Item> items, float originX, float originY) {
    for (const Item& item : items) {
      std::string name(item.name);
      if (item.node == nullptr || !shown(item.node)) {
        m_last.erase(name);
        continue;
      }
      float x = 0.0F;
      float y = 0.0F;
      Node::absolutePosition(item.node, x, y);
      float height = item.node->height();
      if (item.height > 0.0F) {
        y += (height - item.height) / 2.0F;
        height = item.height;
      }
      std::string line = goldenGeometryLine(name, originX + x, originY + y, item.node->width(), height);
      auto [it, inserted] = m_last.try_emplace(std::move(name));
      if (!inserted && it->second == line) {
        continue;
      }
      m_sink(line);
      it->second = std::move(line);
    }
  }

} // namespace ii::bar
