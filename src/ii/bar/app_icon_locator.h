#pragma once

#include "system/icon_resolver.h"

#include <string>

namespace ii::bar {

  // AppSearch.guessIcon + Quickshell.iconPath: the icon image for a window's class. The desktop entry that matches the
  // class names the icon; failing that the class itself is tried as an icon name, as is, in lower case and its last
  // dot-separated part. An unknown class gets the theme's "image-missing" icon, as the QML does.
  class AppIconLocator {
  public:
    // `size` is the size the icon will be drawn at in buffer pixels, which picks among the theme's bitmaps. Empty
    // when the theme has nothing, not even a missing-icon image.
    [[nodiscard]] std::string pathFor(const std::string& appId, int size);

  private:
    IconResolver m_resolver;
  };

} // namespace ii::bar
