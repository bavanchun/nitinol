#include "ii/kit/material_symbol.h"

#include <cmath>
#include <utility>

namespace ii::kit {

  namespace {

    float roundedFill(float fill) noexcept { return std::round(fill * 10.0F) / 10.0F; }

  } // namespace

  MaterialSymbol::MaterialSymbol(std::string iconName, float iconSize, float fill) : m_fill(roundedFill(fill)) {
    setText(std::move(iconName));
    setFontFamily(kDefaultFamily);
    setFontSize(iconSize);
    applyAxes();
  }

  void MaterialSymbol::setFill(float fill) {
    const float rounded = roundedFill(fill);
    if (rounded == m_fill) {
      return;
    }
    m_fill = rounded;
    applyAxes();
  }

  void MaterialSymbol::setIconSize(float iconSize) {
    if (iconSize == fontSize()) {
      return;
    }
    setFontSize(iconSize);
    applyAxes();
  }

  void MaterialSymbol::applyAxes() {
    setFontVariations({
        {.tag = "FILL", .value = m_fill},
        {.tag = "opsz", .value = fontSize()},
        {.tag = "wght", .value = kWeight},
    });
  }

} // namespace ii::kit
