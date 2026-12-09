#include "app/shell_ui.h"

#include <algorithm>
#include <iterator>

ShellUiGroup::ShellUiGroup(std::initializer_list<ShellUi*> members) : m_members(members) {}

void ShellUiGroup::registerIpc(IpcService& ipc) {
  for (ShellUi* ui : m_members) {
    ui->registerIpc(ipc);
  }
}

void ShellUiGroup::shutdown() {
  for (ShellUi* ui : m_members) {
    ui->shutdown();
  }
}

void ShellUiGroup::onOutputsChanged() {
  for (ShellUi* ui : m_members) {
    ui->onOutputsChanged();
  }
}

void ShellUiGroup::onTopicChanged(ShellTopic topic) {
  for (ShellUi* ui : m_members) {
    ui->onTopicChanged(topic);
  }
}

void ShellUiGroup::onAppearanceChanged() {
  for (ShellUi* ui : m_members) {
    ui->onAppearanceChanged();
  }
}

void ShellUiGroup::requestLayout() {
  for (ShellUi* ui : m_members) {
    ui->requestLayout();
  }
}

void ShellUiGroup::requestRedraw() {
  for (ShellUi* ui : m_members) {
    ui->requestRedraw();
  }
}

void ShellUiGroup::onSecondTick() {
  for (ShellUi* ui : m_members) {
    ui->onSecondTick();
  }
}

bool ShellUiGroup::wantsSecondTicks() const {
  return std::ranges::any_of(m_members, [](const ShellUi* ui) { return ui->wantsSecondTicks(); });
}

bool ShellUiGroup::onPointerEvent(const PointerEvent& event) {
  return std::ranges::any_of(m_members, [&event](ShellUi* ui) { return ui->onPointerEvent(event); });
}

bool ShellUiGroup::isVisible() const {
  return std::ranges::any_of(m_members, [](const ShellUi* ui) { return ui->isVisible(); });
}

LayerShellLayer ShellUiGroup::highestLayerForOutput(wl_output* output) const noexcept {
  LayerShellLayer highest = LayerShellLayer::Top;
  for (const ShellUi* ui : m_members) {
    highest = std::max(highest, ui->highestLayerForOutput(output));
  }
  return highest;
}

std::vector<wl_surface*> ShellUiGroup::idleInhibitAnchorSurfaces() const {
  std::vector<wl_surface*> surfaces;
  for (const ShellUi* ui : m_members) {
    std::ranges::copy(ui->idleInhibitAnchorSurfaces(), std::back_inserter(surfaces));
  }
  return surfaces;
}
