#include "ii/bar/bar_panel.h"

#include "core/deferred_call.h"
#include "core/log.h"
#include "core/ui_phase.h"
#include "ii/kit/anim.h"
#include "ii/kit/tokens.h"
#include "render/render_context.h"
#include "wayland/wayland_connection.h"
#include "wayland/wayland_seat.h"

#include <algorithm>
#include <chrono>

namespace ii::bar {

  namespace {

    constexpr Logger kLog("ii-bar");

    bool outputEligible(const WaylandOutput& output) noexcept {
      return output.done && output.output != nullptr && output.hasUsableGeometry();
    }

    const WaylandOutput* findOutput(const WaylandConnection& wayland, wl_output* output) {
      for (const auto& candidate : wayland.outputs()) {
        if (candidate.output == output) {
          return &candidate;
        }
      }
      return nullptr;
    }

    std::vector<InputRect> toInputRects(const std::vector<BarRect>& rects) {
      std::vector<InputRect> result;
      result.reserve(rects.size());
      for (const auto& rect : rects) {
        result.push_back(InputRect{.x = rect.x, .y = rect.y, .width = rect.width, .height = rect.height});
      }
      return result;
    }

  } // namespace

  BarPanel::BarPanel(WaylandConnection& wayland, RenderContext* renderContext, const kit::Appearance& appearance)
      : m_wayland(wayland), m_renderContext(renderContext), m_appearance(appearance) {}

  BarPanel::~BarPanel() {
    *m_alive = false;
    m_hovered = nullptr;
    m_instances.clear();
  }

  void BarPanel::setOptions(const BarOptions& options) {
    if (m_options == options) {
      return;
    }
    m_options = options;
    if (!m_options.autoHide.showWhenPressingSuper) {
      m_superTimer.stop();
      m_superShow = false;
    }
    syncOutputs();
    for (auto& instance : m_instances) {
      instance->relayout = true;
      instance->surface->requestLayout();
      applyState(*instance, false);
    }
  }

  void BarPanel::setActive(bool active) {
    if (m_active == active) {
      return;
    }
    m_active = active;
    if (!active) {
      m_superTimer.stop();
      m_superShow = false;
    }
    syncOutputs();
  }

  void BarPanel::syncOutputs() {
    if (m_options.vertical && !m_warnedVertical) {
      kLog.warn("vertical ii bar is not supported until phase 2");
      m_warnedVertical = true;
    }
    if (!m_active || m_options.vertical) {
      releaseHover();
      m_instances.clear();
      return;
    }

    std::vector<const WaylandOutput*> wanted;
    for (const auto& output : m_wayland.outputs()) {
      if (outputEligible(output) && m_options.showsOn(output.connectorName)) {
        wanted.push_back(&output);
      }
    }

    std::erase_if(m_instances, [&](const std::unique_ptr<Instance>& instance) {
      if (instance->surface->isRunning() && std::ranges::any_of(wanted, [&](const auto* output) {
            return output->generation == instance->outputGeneration && output->output == instance->output;
          })) {
        return false;
      }
      if (m_hovered == instance.get()) {
        m_hovered = nullptr;
      }
      return true;
    });

    for (const WaylandOutput* output : wanted) {
      const auto existing = std::ranges::find_if(m_instances, [&](const auto& instance) {
        return instance->outputGeneration == output->generation && instance->output == output->output;
      });
      if (existing != m_instances.end()) {
        // The output may have changed size, which decides the shortened form.
        (*existing)->relayout = true;
        (*existing)->surface->requestLayout();
      } else {
        createInstance(*output);
      }
    }
  }

  void BarPanel::createInstance(const WaylandOutput& info) {
    wl_output* output = info.output;
    auto instance = std::make_unique<Instance>();
    instance->output = output;
    instance->outputGeneration = info.generation;
    auto* inst = instance.get();

    const bool hidden = isHidden(m_options, mustShow(*inst));
    instance->hidden = hidden;
    instance->appliedSpec = surfaceSpec(m_options, mustShow(*inst));
    const SurfaceSpec& spec = instance->appliedSpec;

    const auto width = static_cast<std::uint32_t>(std::max(info.effectiveLogicalWidth(), 1));

    instance->surface = std::make_unique<LayerSurface>(
        m_wayland,
        LayerSurfaceConfig{
            .nameSpace = kNamespace,
            .layer = LayerShellLayer::Top,
            .anchor = spec.anchor,
            .width = 0,
            .height = spec.height,
            .exclusiveZone = spec.exclusiveZone,
            .marginRight = spec.marginRight,
            .marginBottom = spec.marginBottom,
            .keyboard = LayerShellKeyboard::None,
            .defaultWidth = width,
            .defaultHeight = spec.height,
        }
    );
    instance->surface->setRenderContext(m_renderContext);
    instance->surface->setAnimationManager(&instance->animations);
    instance->surface->setClosedCallback([this, alive = std::weak_ptr<bool>(m_alive)] {
      DeferredCall::callLater([this, alive] {
        if (const auto guard = alive.lock(); guard && *guard) {
          syncOutputs();
        }
      });
    });
    instance->surface->setConfigureCallback([inst](std::uint32_t, std::uint32_t) { inst->surface->requestLayout(); });
    instance->surface->setPrepareFrameCallback([this, inst](bool, bool needsLayout) {
      prepareFrame(*inst, needsLayout);
    });
    instance->dispatcher.setHoverChangeCallback([inst](InputArea* /*previous*/, InputArea* next) {
      inst->sideHover.hoverChanged(next);
    });

    if (!instance->surface->initialize(output)) {
      kLog.warn("failed to initialize the bar surface");
      return;
    }
    m_instances.push_back(std::move(instance));
  }

  void BarPanel::prepareFrame(Instance& instance, bool needsLayout) {
    auto& target = instance.surface->renderTarget();
    const std::uint32_t logicalWidth = target.logicalWidth() == 0 ? instance.surface->width() : target.logicalWidth();
    if (logicalWidth == 0) {
      return;
    }
    const auto width = static_cast<float>(logicalWidth);

    bool created = false;
    if (instance.scene == nullptr) {
      created = true;
      instance.scene = std::make_unique<BarScene>(m_appearance);
      instance.scene->setAnimationManager(&instance.animations);
      instance.surface->setSceneRoot(instance.scene.get());
      instance.dispatcher.setSceneRoot(instance.scene.get());
      instance.relayout = true;
    }
    if (instance.relayout || needsLayout || width != instance.builtWidth) {
      UiPhaseScope layoutPhase(UiPhase::Layout);
      configureScene(instance, width, created);
    }
    if (m_geometryObserver) {
      const SurfaceSpec& spec = instance.appliedSpec;
      float originY = 0.0F;
      const bool bottomOnly =
          (spec.anchor & LayerShellAnchor::Bottom) != 0 && (spec.anchor & LayerShellAnchor::Top) == 0;
      if (const WaylandOutput* info = findOutput(m_wayland, instance.output); bottomOnly && info != nullptr) {
        originY = static_cast<float>(info->effectiveLogicalHeight())
            - static_cast<float>(instance.surface->height())
            - static_cast<float>(spec.marginBottom);
      }
      m_geometryObserver(instance.scene->slots(), 0.0F, originY);
    }
  }

  void BarPanel::configureScene(Instance& instance, float width, bool created) {
    const float output = outputWidth(instance, width);
    if (m_populator) {
      m_populator(
          SceneContext{
              .output = instance.output,
              .slots = instance.scene->slots(),
              .options = m_options,
              .outputWidth = output,
              .created = created,
          }
      );
    }
    instance.scene->configure(instance.surface->renderTarget().renderer(), m_options, width, output);
    instance.builtWidth = width;
    instance.relayout = false;
    applyState(instance, false);
  }

  float BarPanel::outputWidth(const Instance& instance, float fallback) const {
    const WaylandOutput* info = findOutput(m_wayland, instance.output);
    return info != nullptr && info->effectiveLogicalWidth() > 0 ? static_cast<float>(info->effectiveLogicalWidth())
                                                                : fallback;
  }

  void BarPanel::applyState(Instance& instance, bool animate) {
    const bool show = mustShow(instance);
    const bool hidden = isHidden(m_options, show);
    instance.hidden = hidden;

    const SurfaceSpec spec = surfaceSpec(m_options, show);
    if (spec != instance.appliedSpec) {
      const SurfaceSpec& old = instance.appliedSpec;
      if (spec.anchor != old.anchor || spec.height != old.height) {
        instance.surface->setAnchorAndSize(spec.anchor, 0, spec.height);
      }
      if (spec.marginRight != old.marginRight || spec.marginBottom != old.marginBottom) {
        instance.surface->setMargins(0, spec.marginRight, spec.marginBottom, 0);
      }
      if (spec.exclusiveZone != old.exclusiveZone) {
        instance.surface->setExclusiveZone(spec.exclusiveZone);
      }
      instance.appliedSpec = spec;
    }

    if (instance.scene == nullptr) {
      return;
    }
    if (m_visibilityObserver && instance.reportedHidden != hidden) {
      instance.reportedHidden = hidden;
      m_visibilityObserver(instance.scene->slots(), hidden);
    }

    const auto region = inputRegion(m_options, static_cast<int>(instance.builtWidth), hidden);
    if (!instance.regionApplied || region != instance.appliedRegion) {
      instance.surface->setInputRegion(toInputRects(region));
      instance.appliedRegion = region;
      instance.regionApplied = true;
      instance.surface->requestRedraw();
    }

    const float target = hidden ? metricsFor(m_options).hiddenOffset : 0.0F;
    BarScene* scene = instance.scene.get();
    instance.animations.cancelForOwner(scene);
    if (!animate || scene->slide() == target) {
      scene->setSlide(target);
      instance.surface->requestRedraw();
      return;
    }
    instance.animations.animate(
        scene->slide(), target, static_cast<float>(tokens::anim::elementMoveFast::duration_ms),
        kit::bezier(tokens::anim::elementMoveFast::curve), [scene](float offset) { scene->setSlide(offset); }, {}, scene
    );
    instance.surface->requestRedraw();
  }

  void BarPanel::setSuperDown(bool down) {
    if (down && (!m_active || !m_options.autoHide.showWhenPressingSuper)) {
      return;
    }
    const auto reveal = [this](bool show) {
      m_superShow = show;
      for (auto& instance : m_instances) {
        applyState(*instance, true);
      }
    };
    if (down) {
      m_superTimer.start(std::chrono::milliseconds(m_options.autoHide.superDelayMs), [reveal] { reveal(true); });
    } else {
      m_superTimer.stop();
      reveal(false);
    }
  }

  void BarPanel::dropScenes() {
    for (auto& instance : m_instances) {
      instance->animations.cancelAll();
      instance->dispatcher.setSceneRoot(nullptr);
      instance->surface->setSceneRoot(nullptr);
      instance->scene.reset();
      instance->reportedHidden.reset();
      instance->builtWidth = 0.0F;
    }
  }

  void BarPanel::rebuild() {
    for (auto& instance : m_instances) {
      instance->relayout = true;
      instance->surface->requestLayout();
    }
  }

  void BarPanel::requestRedraw() {
    for (auto& instance : m_instances) {
      instance->surface->requestRedraw();
    }
  }

  void BarPanel::requestLayout() {
    for (auto& instance : m_instances) {
      instance->surface->requestLayout();
    }
  }

  std::vector<wl_surface*> BarPanel::surfaces() const {
    std::vector<wl_surface*> result;
    for (const auto& instance : m_instances) {
      if (instance->surface != nullptr && instance->surface->wlSurface() != nullptr) {
        result.push_back(instance->surface->wlSurface());
      }
    }
    return result;
  }

  bool BarPanel::hasSurfaceOn(wl_output* output) const {
    return std::ranges::any_of(m_instances, [output](const auto& instance) { return instance->output == output; });
  }

  BarPanel::Instance* BarPanel::instanceForSurface(wl_surface* surface) const {
    for (const auto& instance : m_instances) {
      if (instance->surface != nullptr && instance->surface->wlSurface() == surface) {
        return instance.get();
      }
    }
    return nullptr;
  }

  void BarPanel::releaseHover() {
    if (m_hovered != nullptr) {
      m_hovered->hovered = false;
      m_hovered->dispatcher.pointerLeave();
      m_hovered = nullptr;
    }
  }

  bool BarPanel::onPointerEvent(const PointerEvent& event) {
    bool consumed = false;
    switch (event.type) {
    case PointerEvent::Type::Enter: {
      Instance* entered = instanceForSurface(event.surface);
      if (m_hovered != nullptr && m_hovered != entered) {
        Instance* previous = m_hovered;
        releaseHover();
        applyState(*previous, true);
      }
      if (entered == nullptr) {
        break;
      }
      m_hovered = entered;
      entered->hovered = true;
      entered->dispatcher.pointerEnter(static_cast<float>(event.sx), static_cast<float>(event.sy), event.serial);
      // Entering the strip of a hidden bar reveals it.
      applyState(*entered, true);
      break;
    }
    case PointerEvent::Type::Leave: {
      Instance* left = m_hovered;
      if (left == nullptr || left->surface->wlSurface() != event.surface) {
        break;
      }
      m_hovered = nullptr;
      left->hovered = false;
      left->dispatcher.pointerLeave();
      applyState(*left, true);
      break;
    }
    case PointerEvent::Type::Motion:
      if (m_hovered != nullptr && m_hovered->surface->wlSurface() == event.surface) {
        m_hovered->dispatcher.pointerMotion(static_cast<float>(event.sx), static_cast<float>(event.sy), 0);
        m_hovered->sideHover.pointerMoved(static_cast<float>(event.sx), static_cast<float>(event.sy));
      }
      break;
    case PointerEvent::Type::Button:
      if (m_hovered != nullptr && m_hovered->surface->wlSurface() == event.surface) {
        consumed = m_hovered->dispatcher.pointerButton(
            static_cast<float>(event.sx), static_cast<float>(event.sy), event.button, event.pressed, event.serial,
            event.time, event.touch
        );
      }
      break;
    case PointerEvent::Type::Axis:
      if (m_hovered != nullptr && m_hovered->surface->wlSurface() == event.surface) {
        consumed = m_hovered->dispatcher.pointerAxis(
            static_cast<float>(event.sx), static_cast<float>(event.sy), event.axis, event.axisSource, event.axisValue,
            event.axisDiscrete, event.axisValue120, event.axisLines, event.axisGestureSerial
        );
      }
      break;
    }
    return consumed;
  }

} // namespace ii::bar
