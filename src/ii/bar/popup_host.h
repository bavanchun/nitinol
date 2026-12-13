#pragma once

#include "ii/bar/bar_layout.h"
#include "ii/kit/appearance.h"
#include "ii/kit/popup.h"
#include "render/scene/node.h"

#include <functional>
#include <memory>
#include <optional>
#include <utility>

class RenderContext;
class WaylandConnection;
struct WaylandOutput;
struct wl_output;

namespace ii::bar {

  // Where the popups of one bar open: the bar's output and how the bar sits on it.
  struct BarPopupFrame {
    wl_output* output = nullptr;
    // The scale the popup's surface renders at (the output's fractional configured scale), which the content is
    // measured at so text widths match the glyphs drawn.
    float scale = 1.0F;
    kit::PopupBarLayout layout{0.0F, 0.0F};
  };

  // The frame for a bar with `options` on an output of this logical size.
  [[nodiscard]] BarPopupFrame
  popupFrameFor(wl_output* output, const BarOptions& options, float outputWidth, float outputHeight, float scale);
  // The frame on `output`: its logical size (`fallbackWidth` and an unbounded height while it reports none) and its
  // configured scale, as the tooltip, notification and desktop widget hosts measure.
  [[nodiscard]] BarPopupFrame popupFrameFor(const WaylandOutput& output, const BarOptions& options, float fallbackWidth);

  // The hovered widget's box in its bar surface's coordinates (QsWindow.mapFromItem of the hover target).
  [[nodiscard]] kit::PopupTarget popupTargetOf(const Node& widget);

  // StyledPopup.qml's window around a content node: lays the content out, places the card for the frame and the
  // hovered item and shows it on the overlay layer. While shown, show() with new content swaps it in place.
  //
  // Without a Wayland connection or a render context nothing reaches the screen, but shown() still reports what
  // was asked, so the owner's logic runs the same in tests.
  class PopupHost {
  public:
    PopupHost(const kit::Appearance& appearance, WaylandConnection* wayland, RenderContext* renderContext);
    PopupHost(kit::Appearance&&, WaylandConnection*, RenderContext*) = delete;
    PopupHost(const kit::Appearance&&, WaylandConnection*, RenderContext*) = delete;
    ~PopupHost();

    PopupHost(const PopupHost&) = delete;
    PopupHost& operator=(const PopupHost&) = delete;

    void show(const BarPopupFrame& frame, const kit::PopupTarget& target, std::unique_ptr<Node> content);
    // New content in the frame and at the target of the last show(); nothing when hidden.
    void replace(std::unique_ptr<Node> content);
    void hide();

    [[nodiscard]] bool shown() const noexcept { return m_shown; }
    // The geometry of the last show() or replace() that could measure its content; none while hidden.
    [[nodiscard]] const std::optional<kit::PopupPlacement>& placement() const noexcept { return m_placement; }

  private:
    RenderContext* m_renderContext;
    std::unique_ptr<kit::Popup> m_popup;
    BarPopupFrame m_frame;
    kit::PopupTarget m_target;
    std::optional<kit::PopupPlacement> m_placement;
    bool m_shown = false;
  };

  // One popup of the bar: StyledPopup's LazyLoader, active while its widget is hovered. The content is built from
  // a value read through `Source`, so a refresh that reads the same value leaves the window alone, as unchanged QML
  // bindings do.
  template <typename Data> class BarPopup {
  public:
    using Source = std::function<Data()>;
    using Builder = std::function<std::unique_ptr<Node>(const Data&)>;

    BarPopup(
        const kit::Appearance& appearance, WaylandConnection* wayland, RenderContext* renderContext, Source source,
        Builder builder
    )
        : m_host(appearance, wayland, renderContext), m_source(std::move(source)), m_builder(std::move(builder)) {}

    void open(const BarPopupFrame& frame, const kit::PopupTarget& target) {
      m_data = read();
      m_host.show(frame, target, m_builder(m_data));
    }

    // Reads the source again and rebuilds the open popup when the value changed.
    void refresh() {
      if (!m_host.shown()) {
        return;
      }
      Data next = read();
      if (next == m_data) {
        return;
      }
      m_data = std::move(next);
      m_host.replace(m_builder(m_data));
    }

    void close() { m_host.hide(); }

    [[nodiscard]] bool isOpen() const noexcept { return m_host.shown(); }
    // What the popup shows (the last value read).
    [[nodiscard]] const Data& data() const noexcept { return m_data; }
    [[nodiscard]] const PopupHost& host() const noexcept { return m_host; }

  private:
    Data read() const { return m_source ? m_source() : Data{}; }

    PopupHost m_host;
    Source m_source;
    Builder m_builder;
    Data m_data{};
  };

} // namespace ii::bar
