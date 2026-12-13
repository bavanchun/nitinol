#include "ii/bar/popup_host.h"

#include "core/log.h"
#include "render/render_target.h"
#include "wayland/wayland_connection.h"

#include <cmath>
#include <limits>

namespace ii::bar {

  namespace {
    constexpr Logger kLog("ii-bar-popup");
  } // namespace

  BarPopupFrame
  popupFrameFor(wl_output* output, const BarOptions& options, float outputWidth, float outputHeight, float scale) {
    BarPopupFrame frame;
    frame.output = output;
    frame.scale = std::isfinite(scale) && scale > 0.0F ? scale : 1.0F;
    frame.layout = kit::PopupBarLayout{outputWidth, outputHeight};
    frame.layout.vertical = options.vertical;
    frame.layout.bottom = options.bottom;
    frame.layout.barHeight = kit::Appearance::barHeight(options.cornerStyle);
    frame.layout.verticalBarWidth = kit::Appearance::verticalBarWidth(options.cornerStyle);
    return frame;
  }

  BarPopupFrame popupFrameFor(const WaylandOutput& output, const BarOptions& options, float fallbackWidth) {
    const std::int32_t width = output.effectiveLogicalWidth();
    const std::int32_t height = output.effectiveLogicalHeight();
    return popupFrameFor(
        output.output, options, width > 0 ? static_cast<float>(width) : fallbackWidth,
        height > 0 ? static_cast<float>(height) : std::numeric_limits<float>::max(), output.configuredScale()
    );
  }

  kit::PopupTarget popupTargetOf(const Node& widget) {
    float x = 0.0F;
    float y = 0.0F;
    Node::absolutePosition(&widget, x, y);
    return kit::PopupTarget{.x = x, .y = y, .width = widget.width(), .height = widget.height()};
  }

  PopupHost::PopupHost(const kit::Appearance& appearance, WaylandConnection* wayland, RenderContext* renderContext)
      : m_renderContext(renderContext) {
    if (wayland != nullptr) {
      m_popup = std::make_unique<kit::Popup>(*wayland, renderContext, appearance);
    }
  }

  PopupHost::~PopupHost() = default;

  void PopupHost::show(const BarPopupFrame& frame, const kit::PopupTarget& target, std::unique_ptr<Node> content) {
    if (m_shown && frame.output != m_frame.output && m_popup != nullptr) {
      // An open surface keeps its output: a show on another output starts a new one.
      m_popup->hide();
    }
    m_frame = frame;
    m_target = target;
    m_shown = true;
    replace(std::move(content));
  }

  void PopupHost::replace(std::unique_ptr<Node> content) {
    if (!m_shown || content == nullptr) {
      return;
    }
    if (m_renderContext == nullptr) {
      // Nothing can measure the text; the popup stays requested but off screen.
      return;
    }
    ScaledRenderer renderer(*m_renderContext, m_frame.scale);
    content->layout(renderer);
    m_placement = kit::placePopup(m_frame.layout, m_target, content->width(), content->height());
    if (m_popup == nullptr) {
      return;
    }
    if (m_frame.output == nullptr) {
      kLog.debug("popup without an output");
      return;
    }
    m_popup->show(m_frame.output, std::move(content), *m_placement);
  }

  void PopupHost::hide() {
    m_shown = false;
    m_placement.reset();
    if (m_popup != nullptr) {
      m_popup->hide();
    }
  }

} // namespace ii::bar
