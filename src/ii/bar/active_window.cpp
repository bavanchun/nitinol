#include "ii/bar/active_window.h"

#include "ii/kit/tokens.h"
#include "ii/kit/translation.h"
#include "render/core/renderer.h"

#include <algorithm>
#include <memory>

namespace ii::bar {

  ActiveWindow::ActiveWindow(const kit::Appearance& appearance, CompositorFeed& feed, OutputKey output)
      : m_feed(feed), m_output(output) {
    const auto& colors = appearance.colors();
    const auto make = [&](float size, const Color& color) {
      auto text = std::make_unique<kit::StyledText>(appearance);
      text->setPixelSize(size);
      text->setColor(color);
      text->setMaxLines(1);
      text->setEllipsize(TextEllipsize::End);
      text->setHitTestVisible(false);
      return text;
    };
    m_app =
        static_cast<kit::StyledText*>(addChild(make(static_cast<float>(tokens::font_px::smaller), colors.colSubtext)));
    m_title =
        static_cast<kit::StyledText*>(addChild(make(static_cast<float>(tokens::font_px::small), colors.colOnLayer0)));
    setHitTestVisible(false);
    subscribe();
  }

  void ActiveWindow::subscribe() {
    m_subscription = m_feed.subscribe([this](const CompositorSnapshot&) { apply(); });
    apply();
  }

  void ActiveWindow::apply() {
    const ActiveWindowModel model = buildActiveWindowModel(m_feed.snapshot(), m_output);
    const bool first = m_app->text().empty() && m_title->text().empty();
    if (model == m_model && !first) {
      return;
    }
    m_model = model;
    // The strings the QML translates are the fallbacks; a window's class and title are shown as they are.
    const bool appChanged = m_app->setText(model.appId.has_value() ? *model.appId : kit::tr("Desktop"));
    const bool titleChanged = m_title->setText(
        model.title.has_value() ? *model.title : kit::tr("Workspace") + " " + std::to_string(model.workspace)
    );
    if (appChanged || titleChanged) {
      markLayoutDirty();
    }
  }

  void ActiveWindow::setLeftMargin(float margin) {
    if (margin == m_leftMargin) {
      return;
    }
    m_leftMargin = margin;
    markLayoutDirty();
  }

  void ActiveWindow::setShown(bool shown) {
    if (shown == m_shown) {
      return;
    }
    m_shown = shown;
    setVisible(shown);
    if (shown) {
      subscribe();
    } else {
      m_subscription.reset();
    }
    markLayoutDirty();
  }

  void ActiveWindow::doLayout(Renderer& renderer) {
    const Node* slot = parent();
    const float available = slot != nullptr ? std::max(0.0F, slot->width() - m_leftMargin - kRightMargin) : 0.0F;
    const float height = slot != nullptr ? slot->height() : tokens::sizes::baseBarHeight;
    setPosition(m_leftMargin, 0.0F);
    setSize(available, height);

    for (kit::StyledText* text : {m_app, m_title}) {
      text->setMaxWidth(available);
    }
    const auto unconstrained = LayoutConstraints::unconstrained();
    const LayoutSize app = m_app->measure(renderer, unconstrained);
    const LayoutSize title = m_title->measure(renderer, unconstrained);
    const float total = app.height + title.height + kLineSpacing;
    const float top = (height - total) / 2.0F;
    m_app->arrange(
        renderer, LayoutRect{.x = 0.0F, .y = top, .width = std::min(app.width, available), .height = app.height}
    );
    m_title->arrange(
        renderer,
        LayoutRect{
            .x = 0.0F,
            .y = top + app.height + kLineSpacing,
            .width = std::min(title.width, available),
            .height = title.height,
        }
    );
  }

} // namespace ii::bar
