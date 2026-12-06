#include "launcher/dmenu_socket_path.h"
#include "ipc/unix_socket.h"
#include "app/shell_identity.h"

#include <cstdlib>

namespace noctalia::launcher {

  DmenuSocketPathResult resolveDmenuSocketPath() {
    const char* runtime = noctalia::ipc::runtimeDirectory();
    if (runtime == nullptr) {
      return {.path = {}, .error = "XDG_RUNTIME_DIR must be an absolute path"};
    }

    const char* display = std::getenv("WAYLAND_DISPLAY");
    if (display == nullptr || display[0] == '\0') {
      return {.path = {}, .error = "WAYLAND_DISPLAY is not set"};
    }

    return {.path = std::string(runtime) + "/" NITINOL_NAME "-dmenu-" + display + ".sock", .error = {}};
  }

} // namespace noctalia::launcher
