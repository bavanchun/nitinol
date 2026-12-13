#pragma once

#include "ii/kit/appearance.h"
#include "ii/kit/styled_text.h"
#include "render/core/color.h"
#include "render/scene/node.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class Renderer;
class CompositorPlatform;

namespace ii::bar {

  // HyprlandXkb.qml's mapping from the layout's description, which is what Hyprland reports ("English (US)"), to its
  // code ("us"; "us:dvorak" for a variant), read out of xkb's rules/base.lst. The file is read on the first lookup,
  // and a missing one resolves nothing.
  class XkbCodeResolver {
  public:
    static std::filesystem::path defaultBaseLst();

    explicit XkbCodeResolver(std::filesystem::path baseLst = defaultBaseLst());
    // A resolver over the given base.lst text (tests, or a caller that read the file itself).
    [[nodiscard]] static XkbCodeResolver fromText(std::string_view text);

    // The code of the layout or variant with this description; empty when base.lst has none.
    [[nodiscard]] std::string codeFor(std::string_view description) const;

  private:
    void load() const;

    std::filesystem::path m_path;
    mutable bool m_loaded = false;
    mutable std::unordered_map<std::string, std::string> m_codes;
  };

  // HyprlandXkbIndicator.qml's abbreviateLayoutCode: each ':'-separated part is cut at its first '-' and to four
  // characters, and the parts go on lines of their own ("us:dvorak" -> "us\ndvor").
  [[nodiscard]] std::string abbreviateLayoutCode(std::string_view fullCode);

  // What the indicator reads: whether there is more than one layout to tell apart, and the current layout's code.
  struct XkbState {
    bool active = false;
    std::string code;

    bool operator==(const XkbState&) const = default;
  };

  // The compositor's keyboard layouts as the indicator reads them. `active` is "more than one layout"
  // (HyprlandXkb.layoutCodes.length > 1); unknown names fall back to their first word.
  // Must outlive the indicator that reads it.
  class CompositorXkbSource {
  public:
    explicit CompositorXkbSource(const CompositorPlatform& platform, XkbCodeResolver resolver = XkbCodeResolver());

    CompositorXkbSource(
        std::function<std::vector<std::string>()> names, std::function<std::string()> current,
        XkbCodeResolver resolver = XkbCodeResolver()
    );
    [[nodiscard]] XkbState read();

  private:
    std::function<std::vector<std::string>()> m_names;
    std::function<std::string()> m_current;
    XkbCodeResolver m_resolver;
  };

  // HyprlandXkbIndicator.qml: the current layout code as text, 15 px, or 13 px when it has several lines. It shows
  // only while there is more than one layout; hidden, it is out of the layout.
  //
  // The colour is the right sidebar button's text colour, set by its owner (setColor). The slide-and-fade the QML
  // plays when the text changes (`animateChange`) is not ported; the text switches at once.
  //
  // Placement: in the right sidebar button's indicator row, after the microphone indicator and before the
  // notification count; the row gives it a 15 px right margin.
  class XkbIndicator : public Node {
  public:
    using Source = std::function<XkbState()>;

    XkbIndicator(const kit::Appearance& appearance, Source source);
    XkbIndicator(kit::Appearance&&, Source) = delete;
    XkbIndicator(const kit::Appearance&&, Source) = delete;

    // Reads the source and redraws if the state changed; call when the keyboard layout changed.
    void refresh();
    void setColor(const Color& color);

    [[nodiscard]] const XkbState& state() const noexcept { return m_state; }
    [[nodiscard]] bool shown() const noexcept { return m_state.active; }
    [[nodiscard]] const std::string& text() const noexcept { return m_label->text(); }

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    void apply();

    Source m_source;
    XkbState m_state;
    bool m_loaded = false;
    kit::StyledText* m_label = nullptr;
  };

} // namespace ii::bar
