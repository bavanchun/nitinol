#include "ii/bar/bar_widgets.h"

#include "ii/bar/active_window.h"
#include "ii/bar/workspaces.h"

#include <chrono>
#include <memory>
#include <nlohmann/json.hpp>

namespace ii::bar {

  namespace {

    template <typename Widget> Widget* findIn(const std::vector<std::unique_ptr<Node>>& nodes) {
      for (const auto& node : nodes) {
        if (auto* widget = dynamic_cast<Widget*>(node.get()); widget != nullptr) {
          return widget;
        }
      }
      return nullptr;
    }

  } // namespace

  BarWidgets::BarWidgets(const kit::Appearance& appearance, CompositorView* view)
      : m_appearance(appearance), m_compositor(view) {}

  BarWidgets::~BarWidgets() = default;

  bool BarWidgets::setConfig(const nlohmann::json& root) {
    const BarOptions bar = BarOptions::fromJson(root);
    const WorkspaceOptions workspaces = WorkspaceOptions::fromJson(root);

    m_clock.setOptions(ClockOptions::fromJson(root));
    m_superEnabled = bar.autoHide.showWhenPressingSuper;
    m_superDelayMs = bar.autoHide.superDelayMs;
    if (!m_superEnabled) {
      m_superTimer.stop();
      setSuperHeld(false);
    }

    const bool changed = !(workspaces == m_workspaces);
    m_workspaces = workspaces;
    return changed;
  }

  void BarWidgets::populate(const BarPanel::SceneContext& context) {
    const BarSlots& slots = context.slots;
    const ShortenedForm form = shortenedFormFor(context.outputWidth);

    if (context.created) {
      auto activeWindow = std::make_unique<ActiveWindow>(m_appearance, m_compositor, context.output);
      slots.left->addChild(std::move(activeWindow));

      auto workspaces = std::make_unique<Workspaces>(
          m_appearance, m_compositor, context.output, m_workspaces,
          [this](const std::string& appId, int size) { return m_icons.pathFor(appId, size); }
      );
      slots.middleCenter->addItem(std::move(workspaces));

      slots.rightCenter->addItem(std::make_unique<ClockWidget>(m_appearance, m_clock));
    }

    if (auto* activeWindow = findIn<ActiveWindow>(slots.left->children()); activeWindow != nullptr) {
      activeWindow->setShown(form == ShortenedForm::None);
    }
    if (auto* workspaces = findIn<Workspaces>(slots.middleCenter->items()); workspaces != nullptr) {
      workspaces->setOptions(m_workspaces);
      workspaces->setSuperHeld(m_superHeld);
      workspaces->setOnToggleOverview(m_toggleOverview);
    }
    if (auto* clock = findIn<ClockWidget>(slots.rightCenter->items()); clock != nullptr) {
      clock->setShowDate(context.options.verbose && form != ShortenedForm::HellaShortened);
    }
  }

  void BarWidgets::onCompositorChanged() { m_compositor.refresh(); }

  void BarWidgets::setSuperDown(bool down) {
    if (!m_superEnabled) {
      return;
    }
    if (down) {
      m_superTimer.start(std::chrono::milliseconds(m_superDelayMs), [this] { setSuperHeld(true); });
    } else {
      m_superTimer.stop();
      setSuperHeld(false);
    }
  }

  void BarWidgets::setSuperReleaseMightTrigger() { m_superTimer.stop(); }

  void BarWidgets::setSuperHeld(bool held) {
    if (held == m_superHeld) {
      return;
    }
    m_superHeld = held;
    requestRelayout();
  }

  void BarWidgets::requestRelayout() {
    if (m_relayout) {
      m_relayout();
    }
  }

} // namespace ii::bar
