#pragma once

#include "ii/kit/appearance.h"
#include "ui/controls/label.h"

#include <string>
#include <string_view>

namespace ii::kit {

  // end-4 StyledText.qml: text in the shell's main font at 15 px in the on-background colour. Digit-only text
  // switches to the numbers family and drops the variable axes, as the QML's `shouldUseNumberFont` does.
  // The box and the glyphs follow Qt's Text: each line is the font's ascender plus descender tall (the box rounded
  // up), and a variable font's optical size stays at its default rather than following the pixel size.
  //
  // Strings that come from the shell, rather than from data (a title, a clock, a percentage), are English source
  // text and go in through setSourceText(), which translates them. setText() takes text that is final.
  //
  // Not ported yet: `animateChange` (the text slides and fades out and in when it changes).
  class StyledText : public Label {
  public:
    explicit StyledText(const Appearance& appearance);
    StyledText(Appearance&&) = delete;
    StyledText(const Appearance&&) = delete;

    // Label::measure(renderer) would otherwise hide the layout protocol's measure(renderer, constraints).
    using Label::measure;
    using Node::measure;

    // Final text, shown as given.
    bool setText(std::string_view text);
    // English source text, translated through ii::kit::tr().
    bool setSourceText(std::string_view source);

    // The pixel size of the Appearance.font.pixelSize roles (smaller, small, normal, ...).
    void setPixelSize(float size) { setFontSize(size); }

    [[nodiscard]] static bool isNumberText(std::string_view text) noexcept;

  private:
    void applyFont(std::string_view text);

    const Appearance& m_appearance;
    std::string m_automaticFamily;
  };

} // namespace ii::kit
