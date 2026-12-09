#include "ii/ii_shell_ui.h"

namespace ii {

  void IiShellUi::registerIpc(IpcService& /*ipc*/) {}

  void IiShellUi::shutdown() {}

  void IiShellUi::onOutputsChanged() {}

  void IiShellUi::onTopicChanged(ShellTopic /*topic*/) {}

  void IiShellUi::onAppearanceChanged() {}

  void IiShellUi::requestLayout() {}

  void IiShellUi::requestRedraw() {}

  void IiShellUi::onSecondTick() {}

  bool IiShellUi::wantsSecondTicks() const { return false; }

  bool IiShellUi::onPointerEvent(const PointerEvent& /*event*/) { return false; }

  bool IiShellUi::isVisible() const { return false; }

  LayerShellLayer IiShellUi::highestLayerForOutput(wl_output* /*output*/) const noexcept {
    return LayerShellLayer::Top;
  }

  std::vector<wl_surface*> IiShellUi::idleInhibitAnchorSurfaces() const { return {}; }

} // namespace ii
