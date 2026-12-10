#pragma once

class IpcService;

namespace ii {
  class LegacyState;
  void registerLegacyIpc(IpcService& ipc, LegacyState& state);
} // namespace ii
