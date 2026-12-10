# Workflow

How nitinol runs beside the legacy end-4 Quickshell shell (`qs -c ii`), what to do after a system upgrade, and how to deploy and roll back.

## Coexistence

Both shells run in one session. Each shared resource has exactly one owner. Defaults come from [`assets/nitinol-default.toml`](../assets/nitinol-default.toml); the per-item states are listed in [BASELINE.md](BASELINE.md#desktop-coexistence). Nitinol integration switches take effect on restart.

Quickshell-side changes go through `tools/legacy-sync.sh`, which builds the stripped `ii-legacy` copy from a read-only end-4 source and applies the patches switched `on` in `tools/legacy-patches/series.tsv` (or passed with `--patch <name>`). Ported panels are replaced by stubs that forward their IPC to `nitinol msg`. Panel ownership is recorded in `src/ii/panels.tsv`. "No patch" below means that the legacy side has no patch for it yet; disable it in the `ii` configuration or stop the external service instead.

When the bridge patches are enabled, nitinol requests a full legacy state snapshot after its IPC socket starts. If Quickshell dies afterward, the last pushed values remain until they change or nitinol restarts; there is no process-death monitor. To clear a stale lock flag after confirming the legacy shell has stopped, run `nitinol msg state set screenLocked false`. The first bar click while a Quickshell focus grab is active is still swallowed; resolving later toggles from pushed state does not restore that click.

| Resource | Owner now | Nitinol knob | Quickshell knob |
|---|---|---|---|
| Notification D-Bus name (`org.freedesktop.Notifications`) | qs | `notification.enable_daemon` (off) | Patch `notifications-no-server` (off) removes the `NotificationServer`. Turn it on at the same time as `enable_daemon`. |
| StatusNotifierWatcher and tray host | qs | `shell.integration.tray_service`, `shell.integration.tray_watcher` (both off). Host-only: enable the service and leave the watcher off. | No patch. |
| Polkit agent | qs | `shell.polkit_agent` (off) | No patch. Stop the `ii` polkit agent before enabling nitinol's. |
| Gamma (night light) | qs | `nightlight.enabled` (off) | No patch. Only one client can hold gamma control per output. |
| Idle (ext-idle-notify actions) | qs | Idle actions off; a passive heartbeat remains | No patch. |
| Clipboard | qs | `shell.clipboard_enabled`, `shell.clipboard_keep_from_closed_apps`, `shell.integration.clipboard_transport` (all off) | No patch. |
| Wallpaper layer | qs | `wallpaper.enabled`, `backdrop.enabled` (off) | No patch. |
| Session lock | qs | `lockscreen.enabled`, `lockscreen.lock_before_suspend` (off) | No patch. |
| Bar | nitinol (when a bar is configured) | The built-in bar is off. Enable an explicit bar in the user config. | Stub the matching panel by marking it `ported` in `src/ii/panels.tsv`, then rerun `tools/legacy-sync.sh`. |

Before switching a resource, turn the previous owner's knob off first, then enable the new owner and restart. Never enable both sides at once. Check `busctl --user list` for name owners and `hyprctl layers` for surfaces.

## After `pacman -Syu`

1. Note what changed: `grep -E 'upgraded (quickshell|qt6|wayland|sdbus-c\+\+|pipewire|cairo|pango|libpam|rust|clang|llvm|mold)' /var/log/pacman.log | tail`.
2. Rebuild from scratch when a library ABI moved: `just rebuild debug`. Rerun `just setup` if the Rust toolchain changed.
3. Run the suite: `ak host gate -- env NITINOL_TEST_REQUIRE_GL=1 meson test -C build-debug`. This requires headless GL and the Material Symbols Rounded font; without the switch, unavailable resources skip their tests. Fix failures before deploying.
4. Smoke test in the disposable VM, not on the real session: see [VM.md](VM.md).
5. Rebuild the Quickshell package if Qt or Quickshell changed (a Qt upgrade breaks the installed `qs` until it is rebuilt). Check `qs --version` and that `qs -c ii` still starts, since it is the fallback shell.
6. Rerun `tools/legacy-sync.sh` against the end-4 source so `ii-legacy` keeps matching.
7. Deploy (below) once steps 2 to 5 pass.

## Deploy and roll back

Deployment needs no root. Each version installs to its own prefix, so a rollback also restores the matching PAM helper (`<prefix>/libexec/nitinol/nitinol-pam-helper`, see [BASELINE.md](BASELINE.md)).

```bash
just deploy            # release build -> ~/.local/opt/nitinol/<git describe>, `current` switched atomically
just deploy-status     # current, previous, installed versions
just deploy-rollback   # current <-> previous
```

- `DEPLOY_ROOT` moves the install root; `UNIT_DIR` moves the unit directory (default `~/.config/systemd/user`).
- Deploy writes `nitinol.service` (from `assets/nitinol.service.in`) pointing at `<root>/current/bin/nitinol`. It does not reload, enable or start the unit. Run `systemctl --user daemon-reload` once, then `systemctl --user restart nitinol.service` to apply a deploy or a rollback.
- The unit uses `Restart=on-failure` with at most three starts per minute.
- `<root>/current/bin/nitinol-launch` is the session entry point (compositor `exec-once`). It starts the unit, retries, and falls back to `qs -c ii` when the unit cannot start (`NITINOL_LAUNCH_ATTEMPTS`, `NITINOL_LAUNCH_DELAY`, `NITINOL_LAUNCH_FALLBACK`).
- Old versions are kept. Remove unused ones by hand with `rm -rf <root>/<version>`, never the two that `current` and `previous` point to.
