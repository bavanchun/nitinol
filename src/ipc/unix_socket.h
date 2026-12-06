#pragma once

#include "app/shell_identity.h"

#include <cstdlib>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

namespace noctalia::ipc {

  inline const char* runtimeDirectory() {
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    return runtime != nullptr && runtime[0] == '/' ? runtime : nullptr;
  }

  inline std::string resolveSocketPath() {
    const char* runtime = runtimeDirectory();
    if (runtime == nullptr) {
      return {};
    }
    const char* display = std::getenv("WAYLAND_DISPLAY");
    if (display == nullptr || display[0] == '\0') {
      display = "wayland-0";
    }
    return std::string(runtime) + "/" NITINOL_NAME "-" + display + ".sock";
  }

  inline bool peerHasUid(int fd, uid_t uid) {
    ucred peer{};
    socklen_t length = sizeof(peer);
    return ::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &length) == 0 && length == sizeof(peer) && peer.uid == uid;
  }

} // namespace noctalia::ipc
