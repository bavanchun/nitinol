#include "ii/legacy_ipc.h"

#include "core/log.h"
#include "ii/legacy_state.h"
#include "ipc/ipc_arg_parse.h"
#include "ipc/ipc_service.h"

namespace ii {
  namespace {
    constexpr Logger kLog("ii-legacy");
  }
  void registerLegacyIpc(IpcService& ipc, LegacyState& state) {
    ipc.bind(
        noctalia::cli::msg::state,
        [&state](const std::string& args) -> std::string {
          const auto parts = noctalia::ipc::splitWords(args);
          if (parts.size() != 3 || parts[0] != "set") {
            return "error: state requires set <key> <value>\n";
          }
          const auto result = state.set(parts[1], parts[2]);
          if (!result.ok) {
            return "error: " + result.error + "\n";
          }
          if (result.changed) {
            kLog.debug("state changed: {}", parts[1]);
          }
          return "ok\n";
        },
        IpcService::HandlerOptions{.actionEditorVisibility = IpcService::ActionEditorVisibility::Hidden}
    );

    ipc.bind(
        noctalia::cli::msg::bar,
        [&state](const std::string& args) -> std::string {
          const auto parts = noctalia::ipc::splitWords(args);
          const auto action = parts.size() == 1 ? ii::parseLegacyBarAction(parts[0]) : std::nullopt;
          if (!action.has_value()) {
            return "error: bar requires <toggle|open|close>\n";
          }
          if (!state.requestBarAction(*action)) {
            return "error: the ii bar is not running\n";
          }
          return "ok\n";
        },
        IpcService::HandlerOptions{.actionEditorVisibility = IpcService::ActionEditorVisibility::Hidden}
    );
  }
} // namespace ii
