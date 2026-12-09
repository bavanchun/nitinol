#pragma once

#include "app/shell_ui.h"

namespace ii {

  // The end-4 "ii" shell UI. It owns no surfaces until its first panel is ported.
  class IiShellUi final : public ShellUi {
  public:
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
  };

} // namespace ii
