#include "app/noctalia_shell_ui.h"

void NoctaliaShellUi::registerIpc(IpcService& ipc) { m_bar.registerIpc(ipc); }

void NoctaliaShellUi::shutdown() { m_bar.closeAllInstances(); }

void NoctaliaShellUi::onOutputsChanged() { m_bar.onOutputChange(); }

void NoctaliaShellUi::onTopicChanged(ShellTopic topic) {
  switch (topic) {
  case ShellTopic::Workspaces:
    m_bar.onWorkspaceChanged();
    break;
  case ShellTopic::Toplevels:
    m_bar.scheduleSmartAutoHideReevaluation();
    break;
  default:
    break;
  }
  m_bar.refresh();
}

void NoctaliaShellUi::onAppearanceChanged() { m_bar.reload(); }

void NoctaliaShellUi::requestLayout() { m_bar.requestLayout(); }

void NoctaliaShellUi::requestRedraw() { m_bar.requestRedraw(); }

void NoctaliaShellUi::onSecondTick() { m_bar.onSecondTick(); }

bool NoctaliaShellUi::wantsSecondTicks() const { return m_bar.wantsSecondTicks(); }

bool NoctaliaShellUi::onPointerEvent(const PointerEvent& event) { return m_bar.onPointerEvent(event); }

bool NoctaliaShellUi::isVisible() const { return m_bar.isVisible(); }

LayerShellLayer NoctaliaShellUi::highestLayerForOutput(wl_output* output) const noexcept {
  return m_bar.highestLayerForOutput(output);
}

std::vector<wl_surface*> NoctaliaShellUi::idleInhibitAnchorSurfaces() const { return m_bar.caffeineAnchorSurfaces(); }
