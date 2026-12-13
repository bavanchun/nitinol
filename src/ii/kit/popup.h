#pragma once

#include "ii/kit/appearance.h"
#include "render/scene/box_shadow_node.h"
#include "render/scene/node.h"
#include "render/scene/rect_node.h"

#include <cstdint>
#include <memory>

class LayerSurface;
class RenderContext;
class WaylandConnection;
struct wl_output;

namespace ii::kit {

  // Where the bar sits, which decides where a popup opens.
  struct PopupBarLayout {
    PopupBarLayout(float width, float height) : outputWidth(width), outputHeight(height) {}
    bool vertical = false;
    bool bottom = false;
    // Appearance::barHeight() / verticalBarWidth() for the bar's corner style.
    float barHeight = 40.0F;
    float verticalBarWidth = 46.0F;
    // Output dimensions in logical pixels; callers supply these to constrain placement.
    float outputWidth;
    float outputHeight;
  };

  // The item that was hovered to open the popup, in the bar surface's coordinates.
  struct PopupTarget {
    float x = 0.0F;
    float y = 0.0F;
    float width = 0.0F;
    float height = 0.0F;
  };

  // The layer surface of a StyledPopup.qml window: which edges it hugs, how far it sits from them and how big it is.
  // `cardX`..`cardHeight` is the card inside the window, which is also its input region (the window is mostly
  // transparent room for the shadow).
  struct PopupPlacement {
    std::uint32_t anchor = 0; // LayerShellAnchor bits
    std::int32_t marginTop = 0;
    std::int32_t marginRight = 0;
    std::int32_t marginBottom = 0;
    std::int32_t marginLeft = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    float cardX = 0.0F;
    float cardY = 0.0F;
    float cardWidth = 0.0F;
    float cardHeight = 0.0F;
  };

  // StyledPopup.qml's geometry for a card of `contentWidth` x `contentHeight` (plus the card's 10 px padding).
  // Horizontal bar: the window hugs the top (bottom when the bar is at the bottom) and the left edge, with its
  // left margin the target's centre less half the card, which puts the card one elevation margin right of
  // centre, as the QML does. Vertical bar: it hugs the bar's side; the top margin is the target's top (the QML
  // maps its centring offset into x, so the y it reads back is the target's own). `backgroundMargin` adds room on
  // the sides that do not touch the bar, for popups that grow a menu beside the card.
  // The card is cut to fit the output less the bar, so the window never outgrows the output.
  // Positions are rounded to the nearest integer, with half pixels away from zero.
  [[nodiscard]] PopupPlacement placePopup(
      const PopupBarLayout& bar, const PopupTarget& target, float contentWidth, float contentHeight,
      float backgroundMargin = 0.0F
  );

  // The scene of a popup window: shadow, then the card (surface container fill, 1 px layer 0 border, radius
  // `small`) with the content inside 10 px of padding, all inside a transparent margin of one elevation unit.
  class PopupCard : public Node {
  public:
    static constexpr float kPadding = 10.0F;

    explicit PopupCard(const Appearance& appearance);
    PopupCard(Appearance&&) = delete;
    PopupCard(const Appearance&&) = delete;

    // Takes the content, whose own size must already be set, and lays the card out around it for `placement`'s
    // card rectangle; the whole node is the window size.
    void setContent(std::unique_ptr<Node> content, const PopupPlacement& placement);

  private:
    const Appearance& m_appearance;
    BoxShadowNode* m_shadow = nullptr;
    RectNode* m_card = nullptr;
    Node* m_content = nullptr;
  };

  // Hosts a PopupCard on an overlay layer surface named like the QML's ("quickshell:popup"), so the compositor's
  // layer rules treat it as they treat end-4's popups. show() builds the surface, hide() destroys it; nothing is
  // kept while hidden.
  class Popup {
  public:
    static constexpr const char* kNamespace = "quickshell:popup";

    Popup(WaylandConnection& wayland, RenderContext* renderContext, const Appearance& appearance);
    Popup(WaylandConnection&, RenderContext*, Appearance&&) = delete;
    Popup(WaylandConnection&, RenderContext*, const Appearance&&) = delete;
    ~Popup();

    Popup(const Popup&) = delete;
    Popup& operator=(const Popup&) = delete;

    [[nodiscard]] bool visible() const noexcept { return m_surface != nullptr; }

    // Opens the popup with `content` (its size set) at `placement`, on `output`. Updates the content and placement when already open.
    void show(wl_output* output, std::unique_ptr<Node> content, const PopupPlacement& placement);
    // Swaps in new content and geometry on the open popup.
    void update(std::unique_ptr<Node> content, const PopupPlacement& placement);
    void hide();

  private:
    WaylandConnection& m_wayland;
    RenderContext* m_renderContext;
    const Appearance& m_appearance;
    std::unique_ptr<LayerSurface> m_surface;
    std::unique_ptr<PopupCard> m_root;
  };

} // namespace ii::kit
