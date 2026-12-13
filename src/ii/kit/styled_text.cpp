#include "ii/kit/styled_text.h"

#include "ii/kit/tokens.h"
#include "ii/kit/translation.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace ii::kit {

  StyledText::StyledText(const Appearance& appearance) : m_appearance(appearance) {
    setFontSize(static_cast<float>(tokens::font_px::small));
    setColor(appearance.m3colors().onBackground);
    // Sized and shaped as Qt shapes a Text: one ascender plus descender per line, the opsz axis at the font default.
    setBaselineMode(LabelBaselineMode::LineBox);
    setOpticalSizing(false);
    applyFont({});
  }

  bool StyledText::isNumberText(std::string_view text) noexcept {
    return !text.empty() && std::ranges::all_of(text, [](unsigned char c) { return std::isdigit(c) != 0; });
  }

  void StyledText::applyFont(std::string_view text) {
    if (!m_automaticFamily.empty() && font().family != m_automaticFamily) return;
    if (isNumberText(text)) {
      m_automaticFamily = m_appearance.fonts().numbers;
      Label::setFontFamily(m_automaticFamily);
      setFontVariations({});
      return;
    }
    m_automaticFamily = m_appearance.fonts().main;
    Label::setFontFamily(m_automaticFamily);
    std::vector<FontVariation> axes;
    for (const auto& axis : tokens::font_axes::main) {
      axes.push_back({.tag = std::string(axis.tag), .value = axis.value});
    }
    setFontVariations(std::move(axes));
  }

  bool StyledText::setText(std::string_view text) {
    applyFont(text);
    return Label::setText(text);
  }

  bool StyledText::setSourceText(std::string_view source) { return setText(tr(source)); }

} // namespace ii::kit
