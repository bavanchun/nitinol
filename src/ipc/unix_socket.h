#pragma once

#include "app/shell_identity.h"

#include <cstdlib>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace noctalia::ipc {

  // Why path is unusable as the runtime directory, or nullptr when it is acceptable: an absolute
  // directory owned by the effective user with no group or other permission bits. Anything weaker
  // lets another local user pre-create the socket and lock file names inside it.
  inline const char* runtimeDirectoryProblem(const char* path) {
    if (path == nullptr || path[0] != '/') {
      return "must be an absolute path";
    }
    struct stat st{};
    if (::stat(path, &st) != 0) {
      return "cannot be inspected";
    }
    if (!S_ISDIR(st.st_mode)) {
      return "is not a directory";
    }
    if (st.st_uid != ::geteuid()) {
      return "is not owned by the current user";
    }
    if ((st.st_mode & (S_IRWXG | S_IRWXO)) != 0) {
      return "must not be accessible by group or others (use mode 0700)";
    }
    return nullptr;
  }

  // XDG_RUNTIME_DIR when it passes runtimeDirectoryProblem(), otherwise nullptr (fail closed).
  inline const char* runtimeDirectory() {
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    return runtimeDirectoryProblem(runtime) == nullptr ? runtime : nullptr;
  }

  // Message for a log line or CLI error when runtimeDirectory() returned nullptr.
  inline std::string runtimeDirectoryError() {
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    if (runtime == nullptr) {
      return "XDG_RUNTIME_DIR is not set";
    }
    return std::string("XDG_RUNTIME_DIR ") + runtimeDirectoryProblem(runtime);
  }

  // Restricts the mode of files created in its scope to the owner; restores the old umask on exit.
  class ScopedOwnerOnlyUmask {
  public:
    ScopedOwnerOnlyUmask() : m_previous(::umask(0177)) {}
    ~ScopedOwnerOnlyUmask() { ::umask(m_previous); }
    ScopedOwnerOnlyUmask(const ScopedOwnerOnlyUmask&) = delete;
    ScopedOwnerOnlyUmask& operator=(const ScopedOwnerOnlyUmask&) = delete;

  private:
    mode_t m_previous;
  };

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
