#pragma once

#include "core/timer_manager.h"
#include "ii/bar/bar_layout.h"
#include "ii/bar/bar_scene.h"
#include "ii/kit/appearance.h"
#include "render/animation/animation_manager.h"
#include "render/scene/input_dispatcher.h"
#include "shell/wayland/layer_surface.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class RenderContext;
class WaylandConnection;
struct PointerEvent;
struct WaylandOutput;
struct wl_output;
struct wl_surface;

namespace ii::bar {

  // end-4's Bar.qml: one layer surface per output, named like the QML's ("quickshell:bar") so the compositor's layer
  // rules treat it as they treat end-4's. Each holds a BarScene. The panel follows the `bar.*` options, hides when
  // told to (the bar is closed or the screen is locked), and slides away on auto-hide.
  //
  // The widgets hold the Appearance by reference. To change it, call dropScenes(), assign the new value, then
  // rebuild().
  class BarPanel {
  public:
    static constexpr const char* kNamespace = "quickshell:bar";

    // What the populator is told about the scene it is to fill.
    struct SceneContext {
      wl_output* output = nullptr;
      BarSlots slots;
      const BarOptions& options;
      // The output's logical width, which decides the shortened form of the bar's contents.
      float outputWidth = 0.0F;
      // True the first time for a scene; the slots are then empty.
      bool created = false;
    };

    // Called before every layout of a scene (and so on creation, rebuild, option change and resize), ahead of the
    // slots being measured, so widgets can be added on creation and kept in line with the options after.
    using ScenePopulator = std::function<void(const SceneContext& context)>;

    // Told whether a scene's bar is out of view (slid away by auto-hide) or in view: once for each new scene, after
    // it was populated, and on every change after that. Widgets that poll stop while their bar is hidden.
    using SceneVisibilityObserver = std::function<void(const BarSlots& slots, bool hidden)>;

    // Told after every frame preparation of a scene, with where the scene's top-left corner sits on the output
    // (computed from the anchors and margins, so it assumes no other exclusive zone pushes the bar). Debug hook for
    // the golden captures; unset, it costs nothing.
    using SceneGeometryObserver = std::function<void(const BarSlots& slots, float originX, float originY)>;

    BarPanel(WaylandConnection& wayland, RenderContext* renderContext, const kit::Appearance& appearance);
    BarPanel(WaylandConnection&, RenderContext*, kit::Appearance&&) = delete;
    BarPanel(WaylandConnection&, RenderContext*, const kit::Appearance&&) = delete;
    ~BarPanel();

    BarPanel(const BarPanel&) = delete;
    BarPanel& operator=(const BarPanel&) = delete;

    // The options in force; surfaces already up follow them.
    void setOptions(const BarOptions& options);
    [[nodiscard]] const BarOptions& options() const noexcept { return m_options; }

    // The bar is shown only while this is set (GlobalStates.barOpen and not screenLocked): clearing it destroys
    // every surface, setting it creates one per output.
    void setActive(bool active);
    [[nodiscard]] bool active() const noexcept { return m_active; }

    // Creates a surface for each output the bar belongs on and destroys the others; call when the outputs change.
    void syncOutputs();

    // GlobalStates.superDown: holding the super key reveals an auto-hidden bar after the configured delay.
    void setSuperDown(bool down);

    void dropScenes();
    void rebuild();

    void setScenePopulator(ScenePopulator populator) { m_populator = std::move(populator); }
    void setSceneVisibilityObserver(SceneVisibilityObserver observer) { m_visibilityObserver = std::move(observer); }
    void setSceneGeometryObserver(SceneGeometryObserver observer) { m_geometryObserver = std::move(observer); }

    void requestRedraw();
    void requestLayout();
    bool onPointerEvent(const PointerEvent& event);
    [[nodiscard]] bool hasSurfaces() const noexcept { return !m_instances.empty(); }
    [[nodiscard]] std::vector<wl_surface*> surfaces() const;
    [[nodiscard]] bool hasSurfaceOn(wl_output* output) const;

  private:
    struct Instance {
      wl_output* output = nullptr;
      std::uint64_t outputGeneration = 0;
      // Declared first so it outlives the surface and the scene that reference it.
      AnimationManager animations;
      std::unique_ptr<LayerSurface> surface;
      // Declared before the dispatcher, whose hover changes it follows, and the scene.
      SideHoverTracker sideHover;
      InputDispatcher dispatcher;
      std::unique_ptr<BarScene> scene;
      float builtWidth = 0.0F;
      bool hovered = false;
      bool hidden = false;
      // What the visibility observer was last told about this scene; empty until it was told.
      std::optional<bool> reportedHidden;
      bool relayout = false;
      SurfaceSpec appliedSpec;
      std::vector<BarRect> appliedRegion;
      bool regionApplied = false;
    };

    void createInstance(const WaylandOutput& output);
    void prepareFrame(Instance& instance, bool needsLayout);
    void configureScene(Instance& instance, float width, bool created);
    // Brings the surface's anchors, exclusive zone, margins and input region in line with the options and the
    // reveal state, and slides the content to match.
    void applyState(Instance& instance, bool animate);
    [[nodiscard]] bool mustShow(const Instance& instance) const noexcept { return instance.hovered || m_superShow; }
    [[nodiscard]] float outputWidth(const Instance& instance, float fallback) const;
    [[nodiscard]] Instance* instanceForSurface(wl_surface* surface) const;
    void releaseHover();

    WaylandConnection& m_wayland;
    RenderContext* m_renderContext;
    const kit::Appearance& m_appearance;
    BarOptions m_options;
    ScenePopulator m_populator;
    SceneVisibilityObserver m_visibilityObserver;
    SceneGeometryObserver m_geometryObserver;
    bool m_active = false;
    bool m_superShow = false;
    Timer m_superTimer;
    std::vector<std::unique_ptr<Instance>> m_instances;
    Instance* m_hovered = nullptr;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    bool m_warnedVertical = false;
  };

} // namespace ii::bar
