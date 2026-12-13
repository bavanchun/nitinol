#pragma once

#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "ii/kit/styled_text.h"
#include "render/scene/node.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class Renderer;

namespace ii::kit {

  // JavaScript's Number.prototype.toFixed(digits): the closest decimal, a tie going to the larger magnitude.
  // Non-finite values print as JavaScript prints them ("NaN", "Infinity", "-Infinity").
  [[nodiscard]] std::string toFixed(double value, int digits);

  // A value row as a popup shows it: symbol, label and value already translated and formatted.
  struct PopupRowText {
    std::string icon;
    std::string label;
    std::string value;
    bool visible = true;

    bool operator==(const PopupRowText&) const = default;
  };

  // The line box of a MaterialSymbol, which is the implicit size of the QML Text it stands for.
  [[nodiscard]] LayoutSize symbolSize(Renderer& renderer, const MaterialSymbol& symbol);
  // Puts the symbol's line box with its top-left corner at (x, y).
  void placeSymbol(Renderer& renderer, MaterialSymbol& symbol, float x, float y);

  // end-4 StyledPopupHeaderRow.qml: a Row of an unfilled symbol (large) and a demi-bold label (normal size), both in
  // the on-surface-variant colour and centred on each other, 5 px apart. The label is final text: the caller
  // translates it.
  class PopupHeaderRow : public Node {
  public:
    static constexpr float kSpacing = 5.0F;

    PopupHeaderRow(const Appearance& appearance, std::string_view icon, std::string_view label);
    PopupHeaderRow(Appearance&&, std::string_view, std::string_view) = delete;
    PopupHeaderRow(const Appearance&&, std::string_view, std::string_view) = delete;

    // The weather popup's header uses the same shape with other spacing and weight.
    void setSpacing(float spacing);

    [[nodiscard]] MaterialSymbol& icon() noexcept { return *m_icon; }
    [[nodiscard]] StyledText& label() noexcept { return *m_label; }
    [[nodiscard]] const std::string& labelText() const noexcept { return m_label->text(); }

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    float m_spacing = kSpacing;
    MaterialSymbol* m_icon = nullptr;
    StyledText* m_label = nullptr;
  };

  // end-4 StyledPopupValueRow.qml: a RowLayout of an unfilled symbol (large), a label and, when not empty, a value,
  // all in the on-surface-variant colour, 4 px apart and centred on each other. Inside a ColumnLayout the row fills
  // the column's width (setFillWidth) and the value sits at its right end; inside a plain Column it keeps its own
  // width. Texts are final: the caller translates them.
  class PopupValueRow : public Node {
  public:
    static constexpr float kSpacing = 4.0F;

    PopupValueRow(const Appearance& appearance, std::string_view icon, std::string_view label, std::string_view value);
    PopupValueRow(Appearance&&, std::string_view, std::string_view, std::string_view) = delete;
    PopupValueRow(const Appearance&&, std::string_view, std::string_view, std::string_view) = delete;

    // The width the row stretches to; at or below the implicit width the row keeps the implicit width.
    void setFillWidth(float width);
    // The row's own width (icon, label and value); valid after layout().
    [[nodiscard]] float implicitWidth() const noexcept { return m_implicitWidth; }

    [[nodiscard]] const std::string& iconName() const noexcept { return m_icon->text(); }
    [[nodiscard]] const std::string& labelText() const noexcept { return m_label->text(); }
    [[nodiscard]] const std::string& valueText() const noexcept { return m_value->text(); }
    [[nodiscard]] StyledText& value() noexcept { return *m_value; }

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    MaterialSymbol* m_icon = nullptr;
    StyledText* m_label = nullptr;
    StyledText* m_value = nullptr;
    float m_fillWidth = 0.0F;
    float m_implicitWidth = 0.0F;
  };

  // The two vertical stacks the popups use. As a ColumnLayout (`stretchRows`) every PopupValueRow child fills the
  // column's width, as RowLayouts do by default in QML; as a Column nothing stretches. Children are left-aligned
  // unless added centred (Layout.alignment: Qt.AlignHCenter). Invisible children take no room. The column is as wide
  // as its widest child.
  class PopupColumn : public Node {
  public:
    enum class Align : std::uint8_t { Left, Center };

    PopupColumn(float spacing, bool stretchRows);

    template <typename T> T* add(std::unique_ptr<T> child, Align align = Align::Left) {
      T* raw = child.get();
      m_align.push_back(align);
      addChild(std::move(child));
      return raw;
    }

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    float m_spacing;
    bool m_stretchRows;
    std::vector<Align> m_align;
  };

} // namespace ii::kit
