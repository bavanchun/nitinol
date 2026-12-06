#pragma once

#include "core/application_identity.h"

#include <string>
#include <string_view>

// The shell's identity, in one place. Everything the user or the system can see (XDG directories,
// log file, environment variables, runtime sockets and lock files, D-Bus names and object paths,
// secret-store attributes, the xdg app id) derives from the values below.
//
// The C++ namespace `noctalia::` and the library name `noctalia-ui` are internal and keep their
// upstream names; layer-shell namespaces are renamed later (see docs/BASELINE.md).

// String-literal forms, for sites that need a compile-time literal (sdbus constants, `const char*`).
#define NITINOL_NAME "nitinol"
#define NITINOL_DISPLAY_NAME "Nitinol"
#define NITINOL_ENV_PREFIX "NITINOL"
// Reverse-DNS prefix of every well-known bus name and interface the shell owns or exports.
#define NITINOL_DBUS_PREFIX "dev.nitinol"
// Object-path prefix matching NITINOL_DBUS_PREFIX.
#define NITINOL_DBUS_PATH_PREFIX "/dev/nitinol"
// xdg-shell app id of the settings window and the installed .desktop file stem.
#define NITINOL_APP_ID NITINOL_DBUS_PREFIX ".Nitinol"

namespace shell_identity {

  inline constexpr std::string_view kName = NITINOL_NAME;
  inline constexpr std::string_view kDisplayName = NITINOL_DISPLAY_NAME;
  inline constexpr std::string_view kEnvPrefix = NITINOL_ENV_PREFIX;
  inline constexpr std::string_view kDbusPrefix = NITINOL_DBUS_PREFIX;
  inline constexpr std::string_view kDbusPathPrefix = NITINOL_DBUS_PATH_PREFIX;
  inline constexpr std::string_view kAppId = NITINOL_APP_ID;

  // <kEnvPrefix>_<suffix>
  [[nodiscard]] inline std::string envVar(std::string_view suffix) {
    std::string out(kEnvPrefix);
    out += '_';
    out += suffix;
    return out;
  }

} // namespace shell_identity

// The shell's library identity: ~/.config/nitinol, nitinol.log, NITINOL_* environment variables.
inline ApplicationIdentity shellApplicationIdentity() {
  return {.name = std::string(shell_identity::kName), .envPrefix = std::string(shell_identity::kEnvPrefix)};
}
