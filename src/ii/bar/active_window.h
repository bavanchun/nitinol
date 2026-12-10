#pragma once

#include "ii/bar/compositor_feed.h"
#include "ii/bar/compositor_model.h"
#include "ii/kit/appearance.h"
#include "ii/kit/styled_text.h"
#include "render/scene/node.h"

namespace ii::bar {

  // end-4 ActiveWindow.qml: the focused window's class (12 px, subtext colour) above its title (15 px), each cut
  // with an ellipsis, centred on the bar. On an output that does not have the focus, or with no window focused, it
  // shows the biggest window of the output's workspace; with none, "Desktop" and "Workspace N".
  //
  // The widget fills the width of its parent (the bar's left section) between a left and right margin.
  class ActiveWindow : public Node {
  public:
    static constexpr float kLeftMargin = 10.0F;
    static constexpr float kRightMargin = 23.0F; // Appearance.rounding.screenRounding
    static constexpr float kLineSpacing = -4.0F;

    ActiveWindow(const kit::Appearance& appearance, CompositorFeed& feed, OutputKey output);
    ActiveWindow(kit::Appearance&&, CompositorFeed&, OutputKey) = delete;
    ActiveWindow(const kit::Appearance&&, CompositorFeed&, OutputKey) = delete;

    // BarContent.qml gives it 10 px from the left sidebar button, or from the screen's rounding when the button is
    // not there.
    void setLeftMargin(float margin);
    // The widget is only there on a wide screen (BarContent's useShortenedForm === 0). While hidden it does not
    // follow the compositor.
    void setShown(bool shown);
    [[nodiscard]] bool shown() const noexcept { return m_shown; }

    [[nodiscard]] const std::string& appText() const noexcept { return m_app->text(); }
    [[nodiscard]] const std::string& titleText() const noexcept { return m_title->text(); }

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    void apply();
    void subscribe();

    CompositorFeed& m_feed;
    OutputKey m_output;
    kit::StyledText* m_app = nullptr;
    kit::StyledText* m_title = nullptr;
    float m_leftMargin = kLeftMargin;
    bool m_shown = true;
    bool m_applied = false;
    ActiveWindowModel m_model;
    Feed<CompositorSnapshot>::Subscription m_subscription;
  };

} // namespace ii::bar
