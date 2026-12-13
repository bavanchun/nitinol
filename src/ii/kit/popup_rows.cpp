#include "ii/kit/popup_rows.h"

#include "ii/kit/tokens.h"
#include "render/core/renderer.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace ii::kit {

  namespace {

    constexpr float kIconSize = static_cast<float>(tokens::font_px::large);

    template <typename T> T* own(Node& parent, std::unique_ptr<T> child) {
      return static_cast<T*>(parent.addChild(std::move(child)));
    }

    std::unique_ptr<MaterialSymbol> makeIcon(const Appearance& appearance, std::string_view name) {
      auto icon = std::make_unique<MaterialSymbol>(std::string(name), kIconSize, 0.0F);
      icon->setColor(appearance.colors().colOnSurfaceVariant);
      return icon;
    }

    std::unique_ptr<StyledText> makeText(const Appearance& appearance, std::string_view text) {
      auto label = std::make_unique<StyledText>(appearance);
      label->setColor(appearance.colors().colOnSurfaceVariant);
      label->setText(text);
      return label;
    }

  } // namespace

  std::string toFixed(double value, int digits) {
    if (std::isnan(value)) {
      return "NaN";
    }
    if (std::isinf(value)) {
      return value > 0.0 ? "Infinity" : "-Infinity";
    }
    digits = std::clamp(digits, 0, 20);
    const double magnitude = std::fabs(value);
    const double scale = std::pow(10.0, digits);
    double rounded = magnitude;
    // std::format rounds an exact tie to even; toFixed picks the larger of the two candidates.
    const double scaled = magnitude * scale;
    if (std::isfinite(scaled)
        && scaled - std::floor(scaled) == 0.5
        && (std::floor(scaled) + 0.5) / scale == magnitude) {
      rounded = (std::floor(scaled) + 1.0) / scale;
    }
    std::string text = std::format("{:.{}f}", rounded, digits);
    return value < 0.0 ? "-" + text : text;
  }

  LayoutSize symbolSize(Renderer& renderer, const MaterialSymbol& symbol) {
    const TextMetrics metrics = renderer.measureText(symbol.text(), symbol.fontSize(), symbol.font());
    return LayoutSize{.width = metrics.width, .height = metrics.bottom - metrics.top};
  }

  void placeSymbol(Renderer& renderer, MaterialSymbol& symbol, float x, float y) {
    const TextMetrics metrics = renderer.measureText(symbol.text(), symbol.fontSize(), symbol.font());
    symbol.setPosition(x, y - metrics.top);
  }

  PopupHeaderRow::PopupHeaderRow(const Appearance& appearance, std::string_view icon, std::string_view label) {
    m_icon = own(*this, makeIcon(appearance, icon));
    auto text = makeText(appearance, label);
    text->setFontWeight(FontWeight::SemiBold); // Font.DemiBold
    text->setPixelSize(static_cast<float>(tokens::font_px::normal));
    m_label = own(*this, std::move(text));
  }

  void PopupHeaderRow::setSpacing(float spacing) {
    if (spacing != m_spacing) {
      m_spacing = spacing;
      markLayoutDirty();
    }
  }

  void PopupHeaderRow::doLayout(Renderer& renderer) {
    const LayoutSize icon = symbolSize(renderer, *m_icon);
    m_label->layout(renderer);
    const float height = std::max(icon.height, m_label->height());
    placeSymbol(renderer, *m_icon, 0.0F, (height - icon.height) / 2.0F);
    m_label->setPosition(icon.width + m_spacing, (height - m_label->height()) / 2.0F);
    setSize(icon.width + m_spacing + m_label->width(), height);
  }

  PopupValueRow::PopupValueRow(
      const Appearance& appearance, std::string_view icon, std::string_view label, std::string_view value
  ) {
    m_icon = own(*this, makeIcon(appearance, icon));
    m_label = own(*this, makeText(appearance, label));
    m_value = own(*this, makeText(appearance, value));
    m_value->setVisible(!value.empty());
  }

  void PopupValueRow::setFillWidth(float width) {
    if (width != m_fillWidth) {
      m_fillWidth = width;
      markLayoutDirty();
    }
  }

  void PopupValueRow::doLayout(Renderer& renderer) {
    const LayoutSize icon = symbolSize(renderer, *m_icon);
    m_label->layout(renderer);
    float height = std::max(icon.height, m_label->height());
    float width = icon.width + kSpacing + m_label->width();
    const bool hasValue = m_value->visible();
    if (hasValue) {
      m_value->layout(renderer);
      height = std::max(height, m_value->height());
      width += kSpacing + m_value->width();
    }
    m_implicitWidth = width;
    width = std::max(width, m_fillWidth);

    placeSymbol(renderer, *m_icon, 0.0F, (height - icon.height) / 2.0F);
    m_label->setPosition(icon.width + kSpacing, (height - m_label->height()) / 2.0F);
    if (hasValue) {
      // Layout.fillWidth with AlignRight: the value's cell runs to the row's end and the text sits at its right.
      m_value->setPosition(width - m_value->width(), (height - m_value->height()) / 2.0F);
    }
    setSize(width, height);
  }

  PopupColumn::PopupColumn(float spacing, bool stretchRows) : m_spacing(spacing), m_stretchRows(stretchRows) {}

  void PopupColumn::doLayout(Renderer& renderer) {
    const auto& nodes = children();
    float width = 0.0F;
    for (const auto& child : nodes) {
      if (!child->visible()) {
        continue;
      }
      auto* row = m_stretchRows ? dynamic_cast<PopupValueRow*>(child.get()) : nullptr;
      if (row != nullptr) {
        row->setFillWidth(0.0F);
      }
      child->layout(renderer);
      width = std::max(width, child->width());
    }

    float y = 0.0F;
    bool first = true;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
      Node& child = *nodes[i];
      if (!child.visible()) {
        continue;
      }
      if (auto* row = m_stretchRows ? dynamic_cast<PopupValueRow*>(&child) : nullptr; row != nullptr) {
        row->setFillWidth(width);
        row->layout(renderer);
      }
      if (!first) {
        y += m_spacing;
      }
      first = false;
      const bool centred = i < m_align.size() && m_align[i] == Align::Center;
      child.setPosition(centred ? (width - child.width()) / 2.0F : 0.0F, y);
      y += child.height();
    }
    setSize(width, y);
  }

} // namespace ii::kit
