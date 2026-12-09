#pragma once

#include "app/shell_ui.h"
#include "shell/bar/bar.h"

// The upstream Noctalia bar as a ShellUi. Wiring that only the Noctalia UI
// needs (panel attachment, popup hosts, lock-screen widgets) reaches the bar
// through bar(); it goes away with this class.
class NoctaliaShellUi final : public ShellUi {
public:
  [[nodiscard]] Bar& bar() noexcept { return m_bar; }

  void registerIpc(IpcService& ipc) override;
  void shutdown() override;
  void onOutputsChanged() override;
  void onTopicChanged(ShellTopic topic) override;
  void onAppearanceChanged() override;
  void requestLayout() override;
  void requestRedraw() override;
  void onSecondTick() override;
  [[nodiscard]] bool wantsSecondTicks() const override;
  bool onPointerEvent(const PointerEvent& event) override;
  [[nodiscard]] bool isVisible() const override;
  [[nodiscard]] LayerShellLayer highestLayerForOutput(wl_output* output) const noexcept override;
  [[nodiscard]] std::vector<wl_surface*> idleInhibitAnchorSurfaces() const override;

private:
  Bar m_bar;
};
