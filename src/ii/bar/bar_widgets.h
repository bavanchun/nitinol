#pragma once

#include "core/timer_manager.h"
#include "ii/bar/app_icon_locator.h"
#include "ii/bar/bar_layout.h"
#include "ii/bar/bar_panel.h"
#include "ii/bar/clock.h"
#include "ii/bar/compositor_feed.h"
#include "ii/bar/compositor_model.h"
#include "ii/kit/appearance.h"

#include <functional>
#include <nlohmann/json_fwd.hpp>

namespace ii::bar {

  // The bar's widgets, placed as BarContent.qml places them, and what feeds them. Hook it to a panel with
  // `panel.setScenePopulator([&](const auto& context) { widgets.populate(context); })`.
  //
  // Placed so far: the active window (left section), the workspaces (middle group) and the clock (right group).
  // Each scene gets its own widgets. Data is pushed to them: the compositor snapshot when the application reports a
  // workspace or window change (onCompositorChanged), the clock's text on its own timer. Both are read only while a
  // scene exists. Auto-hidden bars retain their scenes and continue updating; dropped scenes stop listening.
  class BarWidgets {
  public:
    // `view` may be null (no compositor): the workspaces then show an empty group and do nothing when clicked.
    BarWidgets(const kit::Appearance& appearance, CompositorView* view);
    BarWidgets(kit::Appearance&&, CompositorView*) = delete;
    BarWidgets(const kit::Appearance&&, CompositorView*) = delete;
    ~BarWidgets();

    BarWidgets(const BarWidgets&) = delete;
    BarWidgets& operator=(const BarWidgets&) = delete;

    // Reads the widget options out of end-4's config.json (`bar.workspaces.*`, `time.*` and the super-key reveal).
    // True when a layout option changed, so the scenes have to be laid out again (see setRelayoutRequest).
    bool setConfig(const nlohmann::json& root);

    // Fills a scene on creation and keeps its widgets in line with the options afterwards.
    void populate(const BarPanel::SceneContext& context);

    // The compositor's workspaces, windows or focus changed.
    void onCompositorChanged();

    // GlobalStates.superDown: after the configured delay the workspaces show their numbers; release hides them.
    void setSuperDown(bool down);
    // GlobalStates.superReleaseMightTrigger: super is about to do something else (the overview), so the numbers stay
    // hidden.
    void setSuperReleaseMightTrigger();

    // Asks for the scenes to be laid out again (they call populate).
    void setRelayoutRequest(std::function<void()> request) { m_relayout = std::move(request); }
    // The workspaces' right-click: GlobalStates.overviewOpen = !overviewOpen.
    void setOnToggleOverview(std::function<void()> action) { m_toggleOverview = std::move(action); }

    [[nodiscard]] CompositorFeed& compositor() noexcept { return m_compositor; }
    [[nodiscard]] ClockSource& clock() noexcept { return m_clock; }
    [[nodiscard]] const WorkspaceOptions& workspaceOptions() const noexcept { return m_workspaces; }
    [[nodiscard]] bool superHeld() const noexcept { return m_superHeld; }

  private:
    void setSuperHeld(bool held);
    void requestRelayout();

    const kit::Appearance& m_appearance;
    CompositorFeed m_compositor;
    ClockSource m_clock;
    AppIconLocator m_icons;
    WorkspaceOptions m_workspaces;
    // bar.autoHide.showWhenPressingSuper.{enable, delay}
    bool m_superEnabled = true;
    int m_superDelayMs = 140;
    bool m_superHeld = false;
    Timer m_superTimer;
    std::function<void()> m_relayout;
    std::function<void()> m_toggleOverview;
  };

} // namespace ii::bar
