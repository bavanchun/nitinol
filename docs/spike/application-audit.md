# Application audit: surfaces, side effects, network, identity, plugins

Scope: a read-only audit of the hard fork at Noctalia v5.6.0, done to plan the "nitinol" phase 1. Nothing was built or run. Every claim cites `file:line` relative to the repository root. Items marked **UNCERTAIN** were inferred and not fully traced.

Phase 1 is read as follows. Nitinol runs **only a bar**, the end-4-style bar. Quickshell keeps ownership of notifications, lock, polkit, wallpaper and OSD. Under that reading every other surface, D-Bus claim, agent and outbound call should be off. If "end-4 bar" was meant to say that Quickshell draws the bar and nitinol draws nothing, then the Bar row also becomes "off". In that case the work reduces to a `NullShellUi`, described in section C.

Legend for the "Switch" column:
- **YES**: a config key turns the item off.
- **DEFAULT-OFF**: a key exists and is already off by default.
- **NO**: no off switch. These rows are flagged with `[NO SWITCH]`.
- **HACK**: only an indirect workaround exists.

---

## A. Surfaces and side effects owned by `Application`

Members are declared in `src/app/application.h:260-452`. Startup order is in `src/app/application.cpp:160-250`: `initEarlySessionBusAndTray` runs first at :169, then services, plugins at :171-181, UI at :182, plugin services at :183-200, IPC at :221, hooks "started" at :225-226, the telemetry check at :229 and the polkit timer at :247.

TOML keys are given as `section.key`. Defaults come from `src/config/config_types.h` unless stated otherwise.

### A.1 Session-bus and system-bus claims and agents

| # | Member / type | What it does | Default / TOML key | Switch | Phase-1 |
|---|---|---|---|---|---|
| 1 | `TrayService` (`application.h:338`), created in `initEarlySessionBusAndTray` (`application_services.cpp:1709-1734`, :1721) | Claims `org.kde.StatusNotifierWatcher` (`src/dbus/tray/tray_service.cpp:23`, request at :685). If the claim fails it registers the host `org.kde.StatusNotifierHost-<pid>` (:711-713). This happens before anything else in `run()` (`application.cpp:169`). | Always on | **NO** `[NO SWITCH]` | OFF. Two watchers race; the bar tray widget would need host-only mode. |
| 2 | `NotificationDBus` / `syncNotificationDaemon` (`application_services.cpp:163-233`) | Claims `org.freedesktop.Notifications` with AllowReplacement\|DoNotQueue, plus ReplaceExisting on KDE (`src/dbus/notification/notification_service.cpp:49-54`). Server info is ("noctalia","noctalia-dev") at :625. Falls back to `KdeNotificationClient` (:208). A NameOwnerChanged watch re-syncs (:235-255). | true, `notification.enable_daemon` (`config_types.h:902`, schema `config_schema_notifications.cpp:114`) | YES | OFF (`false`) |
| 3 | `ScreenSaverService` (`application_ui.cpp:873`) | Claims `org.freedesktop.ScreenSaver` on its own connection (`src/dbus/screensaver/screensaver_service.cpp:15`, :36) and implements the inhibit API. | Always on | **NO** `[NO SWITCH]` | OFF. It conflicts with any other inhibit owner. |
| 4 | `MprisService` (`application_services.cpp:1749`) | Is an MPRIS client and also requests the name `dev.noctalia.Mpris` (`src/dbus/mpris/mpris_service.cpp:45,61-62`, request at :1369). | Always on | **NO** `[NO SWITCH]` | Keep the client for the media widget. The name claim is harmless but should be renamed (see E). |
| 5 | `DebugService` (`application_services.cpp:1741`) | Owns `dev.noctalia.Debug` (`src/dbus/debug/debug_service.cpp:11-13,25`). | Always on | **NO** `[NO SWITCH]` | OFF or rename |
| 6 | `PolkitAgent` / `syncPolkitAgent` (`application_services.cpp:387-472`) | Registers a polkit authentication agent at `/org/noctalia/PolkitAuthenticationAgent` (`src/dbus/polkit/polkit_agent.cpp:32`). A request opens the "polkit" panel (:465). A 1 s init timer runs at `application.cpp:247`. | false, `shell.polkit_agent` (`config_schema_shell.cpp:453`) | DEFAULT-OFF | OFF |
| 7 | `NetworkSecretAgent` (`application_services.cpp:1466`) | Registers the NM secret agent `org.noctalia.SecretAgent` with RegisterWithCapabilities (`src/dbus/network/network_secret_agent.cpp:34,133`). It also spawns VPN auth dialogs (:262). | Always on when NM is present | **NO** `[NO SWITCH]` | OFF. Quickshell or nm-applet may own this. |
| 8 | `IwdSecretAgent` (`application_services.cpp:1475`) | Registers an iwd agent (`src/dbus/network/iwd_secret_agent.cpp:100`). | Always on when iwd is present | **NO** `[NO SWITCH]` | OFF |
| 9 | `BluetoothAgent` (`application_services.cpp:1513`) | Calls RegisterAgent and **RequestDefaultAgent** at `/org/noctalia/BluetoothAgent` (`src/dbus/bluetooth/bluetooth_agent.cpp:20,228,231`). Pairing opens the control center (`application_services.cpp:1521`). | Always on when BlueZ is present | **NO** `[NO SWITCH]` | OFF. It steals the default agent. |
| 10 | `LogindService`: lock-before-suspend (`application_services.cpp:1202-1301`) | Subscribes to PrepareForSleep (`src/dbus/login/logind_service.cpp:68-75`) and takes a **sleep delay inhibitor** ("noctalia","Lock before sleep", :214). On sleep it calls `m_lockScreen.lock()` (`application_services.cpp:1244`), gated by `shouldLockBeforeSuspend` (:1225, `config_types.h:645-649`). It re-acquires the inhibitor on resume (:1266). | true, `lockscreen.lock_before_suspend` (`config_types.h:617`) | YES | OFF |
| 11 | `LogindService`: Lock/Unlock signals (`application_ui.cpp:404-411`) | `loginctl lock-session` locks via the nitinol lock screen (`logind_service.cpp:94,99`). Gated by `isLockScreenEnabled`. | true, `lockscreen.enabled` | YES | OFF |
| 12 | `LogindService`: SetLockedHint plus ScreenSaver ActiveChanged (`application_ui.cpp:358-399`, :367, :370) | Writes the session LockedHint (`logind_service.cpp:146`) and emits ScreenSaver ActiveChanged when the lock state changes. | Follows the lock screen | YES (via `lockscreen.enabled`) | OFF |
| 13 | `IdleInhibitor` (`application.h:301`) | Creates a Wayland idle inhibitor on bar surfaces (`src/idle/idle_inhibitor.cpp:109`) plus a logind idle inhibitor ("noctalia","Caffeine", `logind_service.cpp:169`). Anchored on bar surfaces (`application_ui.cpp:958`). | Off until toggled (caffeine widget / IPC) | DEFAULT-OFF | Keep (user-driven) |
| 14 | `KwinActiveWindow` (`application_services.cpp:1817`) | KDE only. Owns a D-Bus name and loads KWin scripts (`src/compositors/kde/kwin_active_window.cpp:21-24,290,516,553,586`). | Auto on KDE | **NO** `[NO SWITCH]` | N/A on Hyprland/niri. Flag it for KDE. |

### A.2 Wayland surfaces

| # | Member / type | What it does | Default / TOML key | Switch | Phase-1 |
|---|---|---|---|---|---|
| 15 | `Bar m_bar` (`application.h:375`) | Draws a layer-shell bar per output and bar config (namespace `noctalia-bar-<name>`, `src/shell/bar/bar.cpp:2514`). Self-registers a config reload (:1521). | A default bar exists. `[[bar]]` custom root (`config_sections.cpp:90-100`) | YES (bar config / IPC `bar-hide`) | **ON** (the only phase-1 surface) |
| 16 | `Dock m_dock` (`application.h:376`) | Dock surfaces (`src/shell/dock/dock.cpp:607`) | false, `dock.enabled` (`config_types.h:758`) | DEFAULT-OFF | OFF |
| 17 | `DesktopWidgetsController` (`application.h:377`) | Desktop widget layer surfaces (`desktop_widgets_controller.cpp:339`) | **true**, `desktop_widgets.enabled` (`config_types.h:841`; parsed at `config_service.cpp:1984-1987`) | YES | OFF |
| 18 | `LockScreen` (`application.h:378`) | ext-session-lock surfaces with PAM auth (`lock_screen.cpp:173,443,1007`) | **true**, `lockscreen.enabled` (`config_types.h:614`) | YES | OFF |
| 19 | `LockscreenWidgetsController` (`application.h:379`) | Widgets on the lock surface | false, `lockscreen_widgets.enabled` (`config_types.h:850`) | DEFAULT-OFF | OFF |
| 20 | `PanelManager m_panelManager` (`application.h:381`) | Panels created on demand: control-center, launcher, clipboard, session, wallpaper, tray-drawer, polkit, setup-wizard, test (`application_ui.cpp:636-785`). It also draws a click shield (`panel_click_shield.cpp:165`) and runs an output probe on labwc (`compositor_platform.cpp:836-844`). | No surface until a panel opens | **NO** (always constructed) `[NO SWITCH]` | Keep. Bar widgets open panels. |
| 21 | Setup wizard first-run (`application_ui.cpp:787-789`) | Opens the "setup-wizard" panel automatically when the marker is missing (marker at `stateDir/.setup-complete`, `config_service.cpp:616-628`). | **true**, `shell.setup_wizard_enabled` (`config_schema_shell.cpp:447`) | YES | OFF |
| 22 | `NotificationToast` (`application.h:395`) | Toast surfaces (`notification_toast.cpp:2358`). Even with `enable_daemon=false`, **internal** notifications still toast via `addInternal` (`notification_manager.cpp:499-519`). Examples are the battery warning (`application_services.cpp:1359`) and bluetooth/network events. Per-app filters (`notification.filter.<name>.show_toast`) apply only to external dispatch (`notification_manager.cpp:828-845`). | Always on | **NO** `[NO SWITCH]` (partial: `battery.warning_threshold=0`, `bluetooth.connection_notifications=false`) | OFF. Needs a code switch. |
| 23 | `OsdOverlay` plus 7 OSD controllers (`application.h:396-403`) | Volume, brightness, keyboard-backlight, media, lock-keys, keyboard-layout and privacy OSD (`osd_overlay.cpp:239,321,470`; namespace :617) | **true**, `osd.enabled` (`config_types.h:880`, per-kind :858-878) | YES | OFF |
| 24 | `IdleGraceOverlay` (`application.h:304`) | Overlay shown before an idle action (`application_ui.cpp:825,849`) | Only when idle behaviors are enabled | DEFAULT-OFF | OFF |
| 25 | `IdleManager` (`application.h:302`) | ext-idle-notify behaviors (`idle_manager.cpp:161,288`). It **always** registers a heartbeat idle notification (`idle_manager.cpp:200-215`). | Behaviors are off (`config_types.cpp:133-160`). Heartbeat always on. | DEFAULT-OFF / heartbeat **NO** | Keep. The heartbeat is passive. |
| 26 | `Wallpaper` (`application.h:407`) | Background layer surfaces (`wallpaper.cpp:440,1282`). Wallpaper automation (`config_schema_desktop.cpp:93`). On KDE, a wallpaper change spawns `plasma-apply-wallpaperimage` (`application_services.cpp:1100-1105`). | **true**, `wallpaper.enabled` (`config_types.h:582`) | YES | OFF |
| 27 | `Backdrop` (`application.h:408`) | Backdrop surface (`backdrop.cpp:28,52,243`) | false, `backdrop.enabled` (`config_types.h:606`) | DEFAULT-OFF | OFF |
| 28 | `ScreenCorners` (`application.h:405`) | Rounded screen-corner overlays (`screen_corners.cpp:57,95,134`) | false, `shell.screen_corners.enabled` (`config_types.h:1264`) | DEFAULT-OFF | OFF |
| 29 | `HotCorners` (`application.h:404`) | Hot-corner input surfaces (`hot_corners.cpp:69`). Their layer is taken from the bar (`application_services.cpp:1933-1935`). | false, `hot_corners.enabled` (`config_types.h:2005`) | DEFAULT-OFF | OFF |
| 30 | `WindowSwitcher` (`application.h:393`) | Alt-tab overlay (`window_switcher.cpp:1738`), opened by IPC or keybind | No surface until invoked | NO (on demand) | Keep idle |
| 31 | `OverviewLauncherCapture` (`application.h:394`) | Captures keyboard input during niri/umbriel overview (`overview_launcher_capture.cpp:131`; `application_ui.cpp:739-774`) | false, `shell.niri_*` / `shell.umbriel_*` overview keys (`config_schema_shell.cpp:448-452`) | DEFAULT-OFF | OFF |
| 32 | `TrayMenu` (`application.h:406`) | Tray context menu popup | On demand | NO (on demand) | Keep (bar tray) |
| 33 | `SettingsWindow` plus 4 dialog popups (`application.h:409-414`) | xdg-toplevel settings window with app id `dev.noctalia.Noctalia` (`settings_window.cpp:104,517`) | On demand | NO (on demand) | Keep idle |
| 34 | `PluginLayerHost` (`application.h:387`) | Plugin-defined layer surfaces (`plugin_layer.cpp:141`) | Only when plugins are enabled | YES (via `plugins.enabled`) | OFF |
| 35 | `TooltipManager` singleton (`application_ui.cpp:815`) | Tooltip popups | On demand | NO | Keep |
| 36 | Screenshot / annotation overlays (`application.h:309`; `screenshot_region_overlay.cpp:436`, `annotation_overlay.cpp:810`) | Region-select and annotate surfaces | On demand (IPC) | NO (on demand) | Keep idle |

### A.3 Other Wayland protocol use (not surfaces)

| # | Member / type | What it does | Default / TOML key | Switch | Phase-1 |
|---|---|---|---|---|---|
| 37 | `ClipboardService` (`application.h:265`) | Binds ext/wlr **data-control** at all times (`clipboard_globals.cpp:28,41`; `clipboard_service.cpp:198-270`). History is persisted (encrypted). The live transport is always on (`application_services.cpp:486`). | true, `shell.clipboard_enabled` (`config_schema_shell.cpp:464`) | YES (history). The data-control bind is **NO**. | OFF |
| 38 | Clipboard keep-from-closed-apps (`application_services.cpp:491`; `clipboard_service.cpp:1217`) | **Takes over the selection** when the source app exits. | **true**, `shell.clipboard_keep_from_closed_apps` (`config_schema_shell.cpp:465`) | YES | OFF. It fights cliphist/Quickshell. |
| 39 | `GammaService` (`application.h:308`) | wlr-gamma-control night light (`gamma_service.cpp:161-166,311`) | false, `nightlight.enabled` (`config_types.h:1659`) | DEFAULT-OFF | OFF |
| 40 | `VirtualKeyboardService` (`application.h:267`) | Lazily binds virtual-keyboard and writes a `/tmp` keymap (`virtual_keyboard_service.cpp:102-110,155`) | Lazy (clipboard paste) | NO (lazy) | Keep idle |
| 41 | `TextInput` (`application.h:266`) | text-input for panels | Passive | NO | Keep |

### A.4 Writes to shared desktop state, files and processes

| # | Member / type | What it does | Default / TOML key | Switch | Phase-1 |
|---|---|---|---|---|---|
| 42 | `syncGSettingsColorScheme` (`application_services.cpp:115-131`; after-apply at :755-762, toggle at :796-808) | Spawns `gsettings`/`dconf` to write `org.gnome.desktop.interface color-scheme` | **true**, `theme.sync_color_scheme` (`config_types.h:1882`) | YES | OFF. It fights end-4's matugen pipeline. |
| 43 | `TemplateApplyService` (`application.h:274`) | Renders theme templates into app config files (GTK, terminal and others; `template_apply_service.cpp:54`) | `theme.templates.enable_builtin_templates` true (`config_types.h:1863`), but `builtin_ids` is empty | YES / effectively idle | OFF (`false`) |
| 44 | `StorageKeyProvider` (`application.h:264`; `application_services.cpp:509-515`) | At startup `configure()` calls `lookupKey()`. On NotFound with no encrypted data it **creates a keyring item** "Noctalia encrypted storage key" (`storage_key_provider.cpp:217-255`), with service attribute `dev.noctalia.Secret` (`src/security/secret_store.h:16`) and application "noctalia" (`secret_store.cpp:540`). | `storage.key_source = "secret-service"` | **HACK** (see B) | OFF (needs code) |
| 45 | Secret-service name and collection watches (`application_services.cpp:257-347`) | Watches the keyring owner and retries | Always | NO | Harmless; goes with #44 |
| 46 | `ScreenTimeService` (`application.h:359`) | Records app usage to state (`screen_time_service.cpp:106`) | false, `shell.screen_time_enabled` (`config_schema_shell.cpp:470`) | DEFAULT-OFF | OFF |
| 47 | Greeter appearance sync (`application_ui.cpp:181-291`) | Writes greeter theme files (`greeter_appearance_sync.cpp:68-75,313,363,958`) | false, `shell.greeter_sync.auto_sync` | DEFAULT-OFF | OFF |
| 48 | `HookManager` (`application.h:306`; `application.cpp:225-226`; `application_services.cpp:1009-1021`) | Runs user shell commands on events, with `NOCTALIA_*` env vars | Empty, `[hooks]` (`config_sections.cpp:72`; `HooksConfig` `config_types.h:1728`) | DEFAULT-OFF | OFF (leave empty) |
| 49 | `SoundPlayer` (`application_services.cpp:1632`) | Plays UI sounds through a PipeWire stream (`sound_player.cpp:183,380`) | **true**, `audio.enable_sounds` (`config_types.h:1556`) | YES | OFF |
| 50 | `SingleInstanceLock` (`src/main.cpp:231-236`) | Lock file `$XDG_RUNTIME_DIR/noctalia-<display>.lock` (`single_instance_lock.cpp:56-66`, /tmp fallback at :59) | Always | **NO** `[NO SWITCH]` | Rename (it collides with real Noctalia) |
| 51 | `IpcService` (`application.h:435`; `application_ipc.cpp:58-59`) | Unix socket `$XDG_RUNTIME_DIR/noctalia-<display>.sock` (`ipc_service.cpp:317-326`). It unlinks any existing file before bind (:79). | Always | **NO** `[NO SWITCH]` | Keep, but rename and restrict (see F) |
| 52 | `DmenuIpc` (`application.h:437`; `application_ipc.cpp:65-67`) | Second Unix socket (`dmenu_socket_path.cpp:18`; `dmenu_ipc.cpp:65-73`) | Always | **NO** `[NO SWITCH]` | OFF or rename |
| 53 | `triggerShellAction` (`application_services.cpp:1937-1949`) | Spawns `niri msg action toggle-overview` (:1945) and toggles panels | On request | n/a | Keep |

### A.5 Network-backed services (details in D)

| # | Member / type | What it does | Default / TOML key | Switch | Phase-1 |
|---|---|---|---|---|---|
| 54 | `CommunityPaletteService` (`application.h:271`) | Downloads the palette catalog **unconditionally at startup** (`application_services.cpp:613`; `community_palettes.cpp:128-135`) | Always | **NO** (only `shell.offline_mode`) `[NO SWITCH]` | OFF |
| 55 | `CommunityTemplateService` (`application.h:272`) | Downloads the templates catalog at startup and per-template files (`community_templates.cpp:732-746,804,897`) | **true**, `theme.templates.enable_community_templates` (`config_types.h:1865`) | YES | OFF |
| 56 | `PluginManager` plus auto-update timer (`application.h:277,452`; `application.cpp:175-180`) | Runs `git clone`/`git fetch` of github.com plugin repos at startup and every 6 h (see D, F) | Default sources: official and community (`config_types.cpp:62-71`). `plugins.auto_update = "all"` (`config_types.h:1975`) | YES (`plugins.source = []`, `auto_update = "none"`) | OFF |
| 57 | `PluginServiceHost` (`application.h:279`; `application.cpp:189`) | Starts Luau service plugins | Only enabled plugins (`plugins.enabled`) | YES | OFF |
| 58 | `PluginRecommendations` (`application.h:278`) | Plugin-store metrics and votes against api.noctalia.dev | Only from the settings store UI | Indirect (`offline_mode`) | OFF |
| 59 | `TelemetryService` (`application.h:358`; `application.cpp:229`) | POST to `api.noctalia.dev/ping` (`telemetry_service.cpp:98,128`) | false, `shell.telemetry_enabled` (`config_schema_shell.cpp:446`) | DEFAULT-OFF | OFF |
| 60 | `ExternalIpService` (`application.h:316`) | GET `api.noctalia.dev/ip` on network changes (`external_ip_service.cpp:37,110`; `application_services.cpp:1444`) | false, `shell.external_ip_enabled` (`config_schema_shell.cpp:445`) | DEFAULT-OFF | OFF |
| 61 | `LocationService` (`application.h:438`) | Geolocates or geocodes via api.noctalia.dev (`location_service.cpp:69-70,186,195`) | `location.auto_locate=false`, `location.address=""` (`config_types.h:1672`) | DEFAULT-OFF | OFF |
| 62 | `WeatherService` (`application.h:439`) | Calls open-meteo (`weather_service.cpp:510,523`) | **true**, `weather.enabled` (`config_types.h:1410`). Needs coordinates. | YES | OFF (or ON if the bar shows weather) |
| 63 | `CalendarService` (`application.h:283`) | Google, CalDAV and ICS accounts (`application.cpp:108`) | false, `calendar.enabled` (`config_types.h:1465`) | DEFAULT-OFF | OFF |
| 64 | Launcher `MathProvider` (`application_ui.cpp:686`) | Fetches exchange rates when the launcher panel initializes at startup (`math_provider.cpp:57-62,120-155`; `launcher_panel.cpp:1514`) | **true**, `shell.launcher.fetch_exchange_rates` (`config_schema_shell.cpp:181`, `config_types.h:1233`) | YES | OFF |

### A.6 Passive D-Bus clients and data services (no surfaces)

| # | Member / type | What it does | Default / TOML key | Switch | Phase-1 |
|---|---|---|---|---|---|
| 65 | UPower, PowerProfiles, AccountsService, NetworkManager, Bluetooth, ModemManager clients (`application_services.cpp:1313-1539`) | Read state and call methods only when the user acts. Bluetooth `connect_when_enabled` is false. | Always | NO (passive) | Keep (bar widgets) |
| 66 | `BrightnessService` (`application_services.cpp:1558`) | Backlight via sysfs/logind. ddcutil is opt-in. | `brightness.enable_ddcutil=false` | DEFAULT-OFF (ddc) | Keep |
| 67 | PipeWire / WirePlumber / EasyEffects / Spectrum / Umbriel audio (`application_services.cpp:1593-1603`) | Audio clients. Umbriel needs `shell.umbriel_audio_provider_enabled` (`config_schema_shell.cpp:450`). Spectrum capture is **UNCERTAIN**: it appears to start only for a listener. | Always (clients) | NO (passive) | Keep |
| 68 | `SystemMonitorService` (`application_services.cpp:1142`) | Polls /proc and sysfs | true, `system.monitor.enabled` | YES | ON only if the bar uses sysmon widgets |
| 69 | `LockKeysService` (`application_internal.h:19`) | Watches lock keys and feeds the OSD | Always | NO (passive) | Keep |

**Totals for A:** 69 items. **18 have no off switch**: #1, 3, 4, 5, 7, 8, 9, 14, 20, 22, 37 (data-control bind), 44 (hack only), 45, 50, 51, 52, 54, and the IdleManager heartbeat in #25. This count leaves out the passive clients #65, #67 and #69 and the on-demand surfaces #30, #32, #33, #35 and #36, which create nothing until invoked.

---

## B. `nitinol-default.toml`

Where it lives matters. All `*.toml` files in the config dir merge in sorted order (`src/config/config_merge.cpp`), together with `/etc/xdg/noctalia`. The config dir derives from `ApplicationIdentity{name="noctalia"}` (`src/app/shell_identity.h:6`, `lib/util/file_utils.h:385-407`). **Until the identity is renamed, nitinol reads `~/.config/noctalia/*.toml` and writes `~/.local/state/noctalia/settings.toml`.** Use `NOCTALIA_CONFIG_HOME` / `NOCTALIA_STATE_HOME` for now, or rename the identity first (see E).

```toml
# nitinol-default.toml : phase 1 = bar only; Quickshell owns notifications,
# lock, polkit, wallpaper, OSD.

[shell]
offline_mode = true                     # blocks every HttpClient entry point (not git, not plugin sh)
telemetry_enabled = false
external_ip_enabled = false
setup_wizard_enabled = false
polkit_agent = false
clipboard_enabled = false
clipboard_keep_from_closed_apps = false
screen_time_enabled = false
umbriel_audio_provider_enabled = false

[shell.launcher]
fetch_exchange_rates = false

[shell.screen_corners]
enabled = false

[shell.greeter_sync]
auto_sync = false

[storage]
# HACK: keeps the startup lookup from creating a keyring item. In "file" mode the
# key is only read; a missing file gives MissingKey and nothing is written
# (storage_key_provider.cpp:146-162). Encrypted history/cache is then unavailable.
# UNCERTAIN: the schema may reject a non-existent path (config_schema_system.cpp:474-483
# only checks that it is absolute).
key_source = "file"
key_file = "/nonexistent/nitinol-storage.key"

[notification]
enable_daemon = false

[osd]
enabled = false

[wallpaper]
enabled = false

[backdrop]
enabled = false

[lockscreen]
enabled = false
lock_before_suspend = false
dnd = false

[lockscreen_widgets]
enabled = false

[desktop_widgets]
enabled = false

[dock]
enabled = false

[hot_corners]
enabled = false

[nightlight]
enabled = false

[weather]
enabled = false          # set true only if the bar shows weather (then also set location)

[location]
auto_locate = false
address = ""

[calendar]
enabled = false

[audio]
enable_sounds = false

[battery]
warning_threshold = 0    # stops the internal low-battery toast

[bluetooth]
connect_when_enabled = false
connection_notifications = false

[theme]
sync_color_scheme = false

[theme.templates]
enable_builtin_templates = false
enable_community_templates = false

[plugins]
source = []              # explicit empty array suppresses the default github sources
enabled = []
auto_update = "none"

[system.monitor]
enabled = true           # only if the bar uses CPU/RAM/temp widgets

# [hooks] : leave absent.
# [idle]  : behaviors default to disabled (config_types.cpp:133-160); leave absent.
```

Section and key names were checked against:
- `config_sections.cpp:40-72`
- `config_schema_shell.cpp:181,443-489`
- `config_schema_desktop.cpp:15-139`
- `config_schema_system.cpp:24,38,51,100,131,161-190,292,451-485`
- `config_schema_notifications.cpp:45,114`
- `config_schema_theme.cpp:219-221,275`
- `config_schema_plugins.cpp:35-61,96-98`

`[plugins] source = []` disables the default sources (`config_service.cpp:959,1927`).

### B.2 What still needs a code change (config cannot do it)

1. **StatusNotifierWatcher claim** (`application_services.cpp:1709-1734`; `tray_service.cpp:685`). Add a `shell.tray_watcher` switch or run as host-only. Today it runs before config-driven services.
2. **`org.freedesktop.ScreenSaver` claim** (`application_ui.cpp:873`; `screensaver_service.cpp:36`). Gate construction.
3. **NM secret agent / iwd agent** (`application_services.cpp:1466,1475`). Gate both.
4. **BlueZ agent with RequestDefaultAgent** (`application_services.cpp:1513`; `bluetooth_agent.cpp:231`). Gate it.
5. **`dev.noctalia.Debug` and `dev.noctalia.Mpris` names** (`debug_service.cpp:11-13`; `mpris_service.cpp:61`). Gate or rename.
6. **Internal notification toasts** (`notification_manager.cpp:499`; toast `application_ui.cpp:793`). Add `notification.toasts_enabled`, or do not construct `NotificationToast` in the phase-1 UI.
7. **Keyring item creation** (`storage_key_provider.cpp:230-255`). Add `storage.key_source = "none"`, so that `configure()` never calls `lookupKey()`.
8. **Community palette catalog** (`application_services.cpp:613`). Add a switch; today only `offline_mode` stops it.
9. **Plugin git spawns** ignore `offline_mode` (`plugin_git.cpp:128,207`; `plugin_manager.cpp:365-379,442-479,804-835`). Gate them on `offline_mode`, or compile out (see F).
10. **Data-control is always bound** (`clipboard_globals.cpp:28,41`). Skip binding when `clipboard_enabled=false`.
11. **Single-instance lock, IPC socket, dmenu socket** names are hard-coded "noctalia" (`single_instance_lock.cpp:65`; `ipc_service.cpp:325`; `ipc_client.cpp:28`; `dmenu_socket_path.cpp:18`). Derive them from the identity.
12. **IPC peer-credential check** (`ipc_service.cpp:165`; `dmenu_ipc.cpp:146`). See F.
13. **`ShellUi` seam** (section C). This is needed to construct only the bar instead of all 30-plus UI owners.
14. **KDE paths** (`plasma-apply-wallpaperimage` at `application_services.cpp:1100-1105`; KWin scripts). Gate them, if nitinol is ever run on KDE.
15. **Setup marker / settings writes.** Settings-UI overrides go to `stateDir/settings.toml`, and IPC `config-set` writes there too (`config_service.cpp:2090`). Nothing to switch, but it lands in Noctalia's state dir until the identity is renamed.

---

## C. UI coupling: `m_bar` / `m_dock` / `m_panelManager` / OSD uses

Counts are method-call sites in `src/app/*.cpp` (including `main_loop.cpp`), from a grep of `m_x.method` / `m_x->method`. Declarations are excluded. Pass-by-reference handoffs are listed separately.

| Group | Call sites | Plus reference handoffs | Total |
|---|---|---|---|
| `m_bar` | 67 | 2 (`application.cpp:249` MainLoop, `application_ui.cpp:1091` lockscreen widgets) | **69** |
| `m_dock` | 12 | 1 (`application_ui.cpp:1092`) | **13** |
| `m_panelManager` | 115 | 4 (`application_ui.cpp:683` `&m_panelManager`, `:739`, `application_ipc.cpp:66`, plus the static `PanelManager::instance()` at `application_ui.cpp:788`) | **119** |
| OSD (`m_osdOverlay` 20 + audio 8 + brightness 6 + kbd-backlight 3 + media 2 + lock-keys 3 + kbd-layout 4 + privacy 4) | 50 | 0 | **50** |
| **Headline total** | | | **251** |

For comparison, all UI owners together come to 545 method-call sites in `src/app`. Beyond the four groups above these are:
- lock screen: 54 lines
- settings window: 68
- desktop widgets: 33
- lockscreen widgets: 26
- toast: 11
- wallpaper: 12
- backdrop: 10
- window switcher: 11
- overview capture: 10
- tray menu: 11
- 4 dialog popups: 8 each
- idle grace: 8
- plugin layer: 6
- launcher panel: 6
- hot/screen corners: 4 each

### C.1 `m_bar` (grouped)

- **Refresh (33).** `m_bar.refresh()`:
  - `application_ipc.cpp:116,451,464,473,481`
  - `application_services.cpp:141,503,588,958,962,974,989,999,1025,1119,1165,1328,1372,1386,1445,1456,1488,1539,1565,1580,1723,1789,1903,1910`
  - `application_ui.cpp:769,918,1183,1205`
- **Reload / layout / redraw (5).**
  - `reload`: `application.cpp:207`, `application_events.cpp:44`, `application_ui.cpp:319`
  - `requestLayout`: `application_ui.cpp:1144`
  - `requestRedraw`: `application_events.cpp:124`
- **Lifecycle (4).**
  - `initialize`: `application_ui.cpp:929`
  - `onOutputChange`: `application_services.cpp:908`
  - `closeAllInstances`: `main_loop.cpp:689`
  - `registerIpc`: `application_ipc.cpp:699`
- **Compositor events (3).**
  - `onWorkspaceChanged`: `application_services.cpp:956`
  - `scheduleSmartAutoHideReevaluation`: `application_services.cpp:972`, `application_ui.cpp:753`
- **Ticks and input (3).**
  - `onSecondTick`: `application_ui.cpp:1169`
  - `wantsSecondTicks`: `application_ui.cpp:1223`
  - `onPointerEvent`: `application_ui.cpp:482`
- **Panel-to-bar attachment (13).**
  - `setAttachedPanelGeometry`: `application_ui.cpp:967`
  - `surfaceRectsForOutput`: `:971`
  - `allBarSurfaces`: `:973`
  - `canAttachPanelToBar`: `:975`
  - `configForBar`: `:978`
  - `setAttachedPanelOpen`: `:981`
  - `isAttachedPanelBarSettled`: `:984`
  - `setAutoHideSuppressionCallback`: `:986`
  - `revealAutoHideForAttachedPanel`: `:759`
  - `rearmTooltipForHoveredWidget`: `:766`
  - `reevaluateAutoHide`: `:767`
  - `reevaluateAutoHideAfterPopup`: `:927`
- **Popup hosting (4).**
  - `popupParentContextForSurface`: `application_ui.cpp:1025`
  - `beginAttachedPopup`: `:1026`
  - `endAttachedPopup`: `:1027`
  - `preferredPopupParentContext`: `:1029`
- **Queries from non-UI code (3).**
  - `isVisible`: `application_ipc.cpp:75` (IPC `status`)
  - `highestLayerForOutput`: `application_services.cpp:1934` (hot corners)
  - `caffeineAnchorSurfaces`: `application_ui.cpp:958` (idle inhibitor)

### C.2 `m_dock`

- `initialize`: `application_ui.cpp:1056`
- `onOutputChange`: `application_services.cpp:909`
- `onWorkspaceChanged`: `:957`
- `scheduleSmartAutoHideReevaluation`: `:973`, `application_ui.cpp:754`
- `refresh`: `application_services.cpp:975`
- `requestLayout`: `application_ui.cpp:320,1145`
- `requestRedraw`: `application_events.cpp:125`
- `onIconThemeChanged`: `application_events.cpp:45`
- `onPointerEvent`: `application_ui.cpp:485`
- `registerIpc`: `application_ipc.cpp:707`

### C.3 `m_panelManager` (grouped)

- **refresh (30).**
  - `application_ipc.cpp:118,173,190,201`
  - `application_services.cpp:143,467,505,593,861,942,1001,1027,1080,1168,1315,1330,1363,1377,1447,1458,1490,1519,1541,1567,1582,1796,1906,1916`
  - `application_ui.cpp:1186,1207`
- **refreshPanel**: `application_services.cpp:1724`
- **isOpenPanel (22).**
  - `application_ipc.cpp:117,172,189,200`
  - `application_services.cpp:142,448,450,460,463,480,497,860,926,941,1007,1079,1189,1518,1555,1737`
  - `application_ui.cpp:743,1054`
- **Open, close and toggle (11).**
  - `openPanel`: `application_services.cpp:465` (polkit), `application_ui.cpp:589,746`
  - `togglePanel`: `application_services.cpp:718,1521` (bluetooth pairing), `:1939,1941` (`triggerShellAction`)
  - `close`: `application_services.cpp:451,498`, `application_ui.cpp:619`
  - `closePanel`: `application_ui.cpp:626`
  - `openPluginSettings`: `application_services.cpp:748`
- **Registration (11).**
  - `registerPanel`: `application_ui.cpp:636,638,639,675,708,775,781,782,785`, `application_plugins.cpp:110`
  - `unregisterPanel`: `application_plugins.cpp:90`
- **State queries (9).**
  - `isActivePanelContext`: `application.cpp:124`, `application_services.cpp:860,1518`
  - `isOpen`: `application_ipc.cpp:72`
  - `activePanelId`: `:79`
  - `isAttachedOpen`: `application_ui.cpp:758,990`
  - `attachedSourceBarName`: `:760,990`
  - `attachedPanelOutput`: `:760`
- **Lifecycle, input and rendering (10).**
  - `initialize`: `application_ui.cpp:570`
  - `onConfigReloaded`: `:994`
  - `onIconThemeChanged`: `application_events.cpp:46`
  - `requestLayout`: `application_services.cpp:592`, `application_ui.cpp:323,1148`
  - `requestRedraw`: `application_events.cpp:127`
  - `onPointerEvent`: `application_ui.cpp:488`
  - `onKeyboardEvent`: `:559`
  - `registerIpc`: `application_ipc.cpp:702`
- **Wiring callbacks (16).**
  - `application_ui.cpp:571,574,575,582` (settings window and desktop-widget editor)
  - `:756,764` (panel opened/closed)
  - `:959,962` (widget and plugin settings)
  - `:965,970,973,974,977,980,983` (bar attachment)
  - The 16th is `setOpenPluginSettingsCallback`, already counted at `:962`.
- **Popups (4).**
  - `popupParentContextForSurface`: `application_ui.cpp:1019`
  - `beginAttachedPopup`: `:1020`
  - `endAttachedPopup`: `:1021`
  - `fallbackPopupParentContext`: `:1022`

### C.4 OSD

- **`m_osdOverlay`**
  - `initialize`: `application_ui.cpp:816`
  - `onConfigReload`: `:819`
  - `onOutputChange`: `application_services.cpp:920`
  - `registerIpc`: `application_ipc.cpp:511`
  - `requestLayout`: `application_services.cpp:591`, `application_ui.cpp:326,1151`
  - `requestRedraw`: `application_events.cpp:129`
  - `show` (12): `application_events.cpp:181,200,222`; `application_ipc.cpp:143,152,499,503,507,722`; `application_services.cpp:997,1032`; `application_ui.cpp:822`
- **Audio**
  - `bindOverlay`: `application_ui.cpp:897`
  - `setSoundPlayer`: `:898`
  - `onAudioStateChanged`: `:1189,1194`
  - `showInput`: `:1197`
  - `showOutput`: `:1199`
  - `showOutputValue`: `application_ipc.cpp:570`
  - `showInputValue`: `:594`
- **Brightness**
  - `bindOverlay`: `application_ui.cpp:900`
  - `primeFromService`: `:902`
  - `onBrightnessChanged`: `application_services.cpp:1563`
  - `beginBatch` / `endBatch`: `application_ipc.cpp:516,518`
  - `showValue`: `:546`
- **Keyboard backlight**
  - `bindOverlay`: `application_ui.cpp:904`
  - `onBrightnessChanged`: `application_services.cpp:1399`
  - `showValue`: `application_ipc.cpp:534`
- **Media**
  - `bindOverlay`: `application_ui.cpp:911`
  - `onMprisChanged`: `application_services.cpp:1791`
- **Lock keys**
  - `bindOverlay`: `application_ui.cpp:906`
  - `primeFromService`: `:907`
  - `onLockKeysChanged`: `application_services.cpp:986`
- **Keyboard layout**
  - `bindOverlay`: `application_ui.cpp:909`
  - `prime`: `:910`
  - `onLayoutChanged`: `application_services.cpp:964`
  - `onTrayChanged`: `:1726`
- **Privacy**
  - `bindOverlay`: `application_ui.cpp:912`
  - `configure`: `:913`
  - `onConfigReload`: `:917`
  - `onPrivacyStateChanged`: `:1190`

### C.5 Proposed `ShellUi` interface

The design rule: `Application` keeps services, D-Bus, Wayland connection, config, IPC socket and input routing. `ShellUi` owns every layer surface. `Application` tells the UI *what changed*, not which widget to refresh.

```cpp
// src/app/shell_ui.h
enum class ShellTopic : std::uint32_t {           // replaces 33 m_bar.refresh + 30 m_panelManager.refresh
  Audio, Brightness, KbdBacklight, Network, Bluetooth, Modem, Power, PowerProfile,
  Mpris, Weather, Location, Tray, Notifications, Clipboard, SystemMonitor,
  IdleInhibit, NightLight, Workspaces, Toplevels, KeyboardLayout, LockKeys,
  Privacy, Theme, Plugins, WorkspaceAlerts, CornerRadius, Accounts,
};

enum class OsdKind { Volume, MicVolume, Brightness, KbdBacklight, Media, LockKeys,
                     KbdLayout, Privacy, Wifi, Bluetooth, PowerProfile, NightLight,
                     Caffeine, Dnd, Custom };

struct ShellUiStatus { bool barVisible; bool panelOpen; std::string activePanel; };

struct ShellUiServices {            // superset of BarServices (src/shell/bar/bar_services.h:36-64)
  BarServices bar;                  // reuse as-is
  WaylandConnection& wayland;
  RenderContext& render;
  NotificationManager& notifications;
  IpcService& ipc;
  LayerPopupHostRegistry& popupHosts;
  std::function<void(std::string_view action)> triggerShellAction; // replaces Application::triggerShellAction
  std::function<bool(const std::string&)> runShellCommand;
};

class ShellUi {
public:
  virtual ~ShellUi() = default;

  // lifecycle
  virtual bool initialize(ShellUiServices& services) = 0;   // replaces initUi .. initWidgetControllersAndCallbacks
  virtual void registerIpc(IpcService& ipc) = 0;             // bar/dock/panel/osd/widgets IPC
  virtual void shutdown() = 0;                               // MainLoop: replaces Bar::closeAllInstances

  // events
  virtual void onOutputsChanged() = 0;                       // reconcileOutputSurfaces UI half
  virtual void onTopicChanged(ShellTopic topic) = 0;
  virtual void onConfigReloaded() = 0;
  virtual void onFontChanged() = 0;
  virtual void onIconThemeChanged() = 0;
  virtual void onThemeChanged() = 0;
  virtual void onSecondTick() = 0;
  virtual bool wantsSecondTicks() const = 0;
  virtual void requestRedrawAll() = 0;
  virtual void prepareForGraphicsReset() = 0;
  virtual void restoreAfterGraphicsReset() = 0;

  // input (Application keeps ordering for lock screen / dialogs that stay outside)
  virtual bool onPointerEvent(const PointerEvent& e) = 0;
  virtual bool onKeyboardEvent(const KeyboardEvent& e) = 0;
  virtual void onKeyboardModifiers(std::uint32_t mods) = 0;

  // requests from services
  virtual void showOsd(OsdKind kind, const OsdContent& content) = 0;   // no-op in phase 1
  virtual bool openPanel(std::string_view id, const PanelOpenRequest& r = {}) = 0;
  virtual bool togglePanel(std::string_view id, const PanelOpenRequest& r = {}) = 0;
  virtual void closePanel(std::string_view id) = 0;
  virtual bool isPanelOpen(std::string_view id) const = 0;

  // queries Application needs
  virtual ShellUiStatus status() const = 0;                                    // IPC status
  virtual LayerShellLayer highestLayerForOutput(wl_output* o) const = 0;       // hot corners
  virtual std::vector<wl_surface*> idleInhibitAnchorSurfaces() const = 0;      // IdleInhibitor
  virtual bool isActivePanelContext() const = 0;                               // application.cpp:124
};
```

`MainLoop` becomes `MainLoop(WaylandConnection&, ShellUi&, PollSourcesProvider)`. Only `main_loop.h:22,127`, `main_loop.cpp:7,309-310,689` change.

### C.6 Awkward call sites

1. **`MainLoop` holds `Bar&`** (`main_loop.h:22`) and includes `shell/bar/bar.h` (`main_loop.cpp:7`), only to call `closeAllInstances()` at :689. It is easy, but it is the first thing to cut.
2. **Bar-to-panel attachment** (`application_ui.cpp:959-991`, 13 bar methods and 8 panel callbacks). This is UI-internal glue and should move *inside* the Noctalia `ShellUi` implementation, not through the interface.
3. **Singletons that bypass `Application`.** `PanelManager::instance()` is used by the bar (`bar.cpp:256,2808-2812,3374,4399`), by widgets (`notification_widget.cpp:88`, `taskbar_widget.cpp:3004`) and at `application_ui.cpp:788`. Other singletons include `TooltipManager::instance()` (`application_ui.cpp:815`, bar x4), `PluginRegistry::instance()` and `PluginIpcRouter::instance()` in the bar. The static presenters are set at `application_ui.cpp:1044-1050`, cleared at `application.cpp:144-147`, and joined by `ContextMenuPopup::dispatchKeyboardEvent` (`application_ui.cpp:513`). A second UI cannot replace these without code changes inside `src/shell`.
4. **Config reload self-registration.** Bar (`bar.cpp:1521`), dock (`dock.cpp:245`), wallpaper (`wallpaper.cpp:430`) and the widget controllers subscribe to `ConfigService` directly, so `onConfigReloaded` is only partly under `Application`'s control.
5. **Input-dispatch ordering** (`application_ui.cpp:432-566`). The lock screen, switcher, dialogs, screenshot, plugin layer, widgets, wallpaper, tray menu and settings are tried *before* `m_bar.onPointerEvent` (:482). The keyboard chain then goes through toast, panel (:559) and switcher (:562). A UI-owned chain must keep that priority. The lock screen is UI but must win first.
6. **Services that open UI.** Polkit (`application_services.cpp:465`), bluetooth pairing (:1521), `triggerShellAction` (:1937-1949) and `DmenuIpc::setPanelManager` (`application_ipc.cpp:66`).
7. **`LockscreenWidgetsController` takes `Bar&` and `Dock&` by reference** (`application_ui.cpp:1088-1094`).
8. **`reconcileOutputSurfaces`** (`application_services.cpp:899-923`) orders 17 owners: backdrop, wallpaper, bar, dock, widgets... The order matters for stacking.
9. **The launcher panel owns a network side effect** (MathProvider, `application_ui.cpp:686`). Constructing the panel set triggers a fetch.
10. **IPC status** reads `m_bar.isVisible()` (`application_ipc.cpp:75`), and five workspace-alert IPC handlers call `m_bar.refresh()` (:451-481).

### C.7 How `BarServices` is built

`m_bar.initialize({...})` at `application_ui.cpp:929-957` fills the 27 fields of `struct BarServices` (`src/shell/bar/bar_services.h:36-64`) from `Application` members. Only `platform` and `config` are references; the rest are raw pointers. Pointers for D-Bus services such as UPower, network and bluetooth may be null when the service is absent. `scriptApi` (`bar_services.h:63`) gives every bar widget a path into the Luau scripting context.

### C.8 What a second UI implementation needs

- Implement `ShellUi` and accept `ShellUiServices`. `BarServices` can be reused as the data plane.
- Provide no-op OSD and panel methods if it has none (a `NullShellUi` is about 60 lines and is a useful headless test harness).
- Stop relying on `PanelManager::instance()` / `TooltipManager::instance()`, or provide them. Today bar widgets reach panels only through the singleton.
- Register its own IPC verbs. Today `bar-*`, `dock-*`, `panel-*`, `osd-*` and `desktop-widgets-*` are registered from `application_ipc.cpp:699-727`.
- Provide `idleInhibitAnchorSurfaces()`, or return empty; the idle inhibitor then needs another anchor surface. **UNCERTAIN**: whether an inhibitor without a visible surface works on every compositor.
- Provide `highestLayerForOutput()` for hot corners, or return `Top`.

---

## D. Outbound network

All HTTP goes through `HttpClient` (`src/net/http_client.h:52-184`, curl multi). No other `curl_easy_init` exists (`http_client.cpp:211,288,340,427` only). Every `::socket` outside it is AF_UNIX.

| # | Caller (file:line) | Host | Trigger | Off switch | Recommendation |
|---|---|---|---|---|---|
| 1 | `src/calendar/google_oauth.cpp:12` (requests :27,:59,:97; body client "noctalia-shell" :26) | api.noctalia.dev `/v1/calendar/oauth/google` | User links a Google calendar | `calendar.enabled=false` / offline | Block; replace the broker later |
| 2 | `src/calendar/google_client.cpp:191,250` (requests :257,:280) | www.googleapis.com | Calendar sync | `calendar.enabled` | Block in phase 1 |
| 3 | `src/calendar/caldav_client.cpp:249` | User CalDAV host | Calendar sync | `calendar.enabled` | Allow user-configured hosts later |
| 4 | `src/calendar/caldav_discovery.cpp:311,335,358`; `calendar_service.cpp:45` | User host / caldav.icloud.com | Account setup | `calendar.enabled` | Same as 3 |
| 5 | `src/calendar/calendar_service.cpp:1006` | User ICS URL | Calendar sync | `calendar.enabled` | Same as 3 |
| 6 | `src/dbus/mpris/mpris_art.cpp:197` (i.ytimg.com at :97; cache `/tmp/noctalia-media-art` :215). Callers: `media_widget.cpp:386`, `home_tab.cpp:1645`, `lock_surface.cpp:1930`, `desktop_media_player_widget.cpp:646`, `media_tab.cpp:936` | Any player-supplied `artUrl` host, plus i.ytimg.com | Track change with a remote art URL | **only `offline_mode`** | Bar media widget: allow only https, or drop remote art |
| 7 | `src/dbus/network/external_ip_service.cpp:110` (request :114) | api.noctalia.dev `/ip` | Network change | `shell.external_ip_enabled` (gate :37) | Off |
| 8 | `src/scripting/plugin_recommendations.cpp:23,276,360` | api.noctalia.dev `/v1/plugin-metrics`, `PUT /v1/plugins/...` | Settings plugin store (`settings_window_popups.cpp:2480`, `plugin_store_content.cpp:1071`) | offline only | Remove in fork |
| 9 | `src/launcher/math_provider.cpp:151` (gate :125-127) | libqalculate exchange-rate URLs. **UNCERTAIN** hosts: ECB and others defined by libqalculate | **Startup** (launcher panel init, `launcher_panel.cpp:1514`) | `shell.launcher.fetch_exchange_rates`, offline | Off |
| 10 | `src/shell/notification/notification_toast.cpp:3310` (cache `/tmp/noctalia-notification-icons` :546) | Any remote icon URL in a notification | Notification with an http(s) icon | **only offline** (and only when nitinol is the daemon) | Off (daemon off) |
| 11 | `src/system/location_service.cpp:186` | api.noctalia.dev `/geolocate` | `auto_locate` | `location.auto_locate` (:69-70) | Off |
| 12 | `src/system/location_service.cpp:195` | api.noctalia.dev `/geocode?city=` | `address` set | `location.address=""` | Off |
| 13 | `src/system/telemetry_service.cpp:128` | api.noctalia.dev `/ping` (POST) | Startup (`application.cpp:229`) | `shell.telemetry_enabled` (:98) | Off; delete in fork |
| 14 | `src/system/weather_service.cpp:510,523` | api.open-meteo.com | Periodic, when coordinates exist | `weather.enabled` | Allowlist if the bar shows weather |
| 15 | `src/theme/community_palettes.cpp:29-30,134`; `src/theme/theme_service.cpp:289` | api.noctalia.dev `/palettes`, `/palette` | **Startup, unconditional** (`application_services.cpp:613`) and theme reloads (:614-620) | **only offline** | Code switch; off |
| 16 | `src/theme/community_templates.cpp:32,746,804,897` | api.noctalia.dev `/templates` and `/templates/<id>/<file>` | Startup (`application_services.cpp:628`) | `theme.templates.enable_community_templates` (gate :735) | Off |
| 17 | `src/scripting/luau_host.cpp:3147` (request), `:3172` (download), `:3376` (stream) | Any host a plugin chooses | Plugin code | `plugins.enabled=[]` / offline | Off |
| 18 | `src/scripting/plugin_git.cpp:128` (`git clone`), `:207` (`git fetch origin`); driven by `plugin_manager.cpp:365-379,442-479` (startup materialize) and `:804-835,1011-1017` (auto-update, every 6 h, `application.cpp:179-180`) | github.com/noctalia-dev/{official,community}-plugins (`config_types.cpp:62-71`), plus any user git source | **Startup** and every 6 h | `plugins.source=[]` + `auto_update="none"`. **Ignores `offline_mode`.** | Off; compile out |

**Destination summary.** There are 18 caller rows. They reach **6 fixed hosts**: api.noctalia.dev (8 endpoints), www.googleapis.com, caldav.icloud.com, api.open-meteo.com, i.ytimg.com and github.com. On top of those come the libqalculate exchange-rate hosts (UNCERTAIN) and **5 open-ended classes**: user calendar hosts, player art URLs, notification icon URLs, plugin Luau hosts and user plugin git remotes.

The User-Agent is `noctalia/<version>` (`http_client.cpp:18`).

### D.1 Allowlist choke point

- **Entry points.** `HttpClient` has four: `download` (offline check at `http_client.cpp:187`), `post` (:282), `request` (:334) and `startStream` (:421). All of them pass through `applyCommonOptions` (:118, declared `http_client.h:167`).
- **Where to check.** Put a host allowlist next to each offline check, or once in `applyCommonOptions` with a failing early return. Restrict schemes to https.
- **Redirects.** `FOLLOWLOCATION` is enabled at `:224`, `:370` (when `followRedirects`) and `:460`. A redirect can therefore leave the allowlist. Either disable automatic following and re-check each `Location`, or validate `effectiveUrl` (`http_client.h:41`) after the fact. Note that the second option only detects the redirect; the request has already been made. Restricting redirect protocols is a libcurl option; verify the exact option names against the libcurl docs for the version in use.

### D.2 Bypasses (not stopped by `offline_mode` or an `HttpClient` allowlist)

1. **Plugin git**: `plugin_git.cpp:128,166-205,207` spawns `git`, which has its own network stack. This is the biggest bypass.
2. **Plugin shell exec**: `luau_host.cpp:3292` runs `/bin/sh -c`; there is another spawn at `luau_host.cpp:163`.
3. **Hooks**: `[hooks]` commands run in a shell (`application_services.cpp:785-787,1085`).
4. **Screenshot `--pipe-command`**: `/bin/sh -lc` (`screenshot_service.cpp:755,360-361`), reachable over IPC.
5. **NM VPN auth dialogs**: `network_secret_agent.cpp:262` spawns external helpers. These are local, but they act on behalf of the network.
6. **libqalculate** may have its own fetch paths outside `MathProvider` (**UNCERTAIN**, library-internal).

---

## E. Identity strings

`src/app/shell_identity.h:6` defines `{.name = "noctalia", .envPrefix = "NOCTALIA"}`. It is installed by `configureSharedLibrary()` (`src/main.cpp:267`, `shell_library.cpp`). **Only these derive from it:**
- XDG config, state, data and cache dirs, plus the `<PREFIX>_CONFIG_HOME` / `_STATE_HOME` / `_DATA_HOME` / `_CACHE_HOME` overrides (`lib/util/file_utils.h:385-407`)
- the library log prefix `noctalia-ui:` (`lib/core/application_identity.cpp:21`)

**Everything below is hard-coded and does NOT derive from `shell_identity.h`.** In total, src and lib contain 1792 case-insensitive lines with "noctalia", and 143 lines start a string literal with `"noctalia`.

| Category | Sites | Derives? |
|---|---|---|
| Build / install | `meson.build:1` (project); `:310` (`NOCTALIA_PAM_HELPER` = `<libexecdir>/noctalia/noctalia-pam-helper`); `:1088` (executable `noctalia`, block ends :1099); `:1101-1110` (`noctalia.service` from `assets/noctalia.service.in`, into `<datadir>/noctalia/assets`); `:1115` (lib assets into `<datadir>/noctalia`); `:1121,1130` (`noctalia-pam-helper` into `<libexecdir>/noctalia`); `:1132-1141` (assets dir, and `dev.noctalia.Noctalia.desktop` / `.Annotator.desktop` into applications); `:1145` (`noctalia.svg`). PAM service: `meson_options.txt:2` (`login`), used at `pam_helper_main.cpp:153`. | No |
| PAM | `src/auth/pam_authenticator.cpp:31` `kHelperName = "noctalia-pam-helper"` (the brief cited :33; the literal is at **:31**); `:23-24` requires `NOCTALIA_PAM_HELPER`; `:138-150` env `NOCTALIA_PAM_HELPER_PATH`; `:169-172` default path. The brief's `:186` is the password-size check, `:198-214` is pipe creation and `fork()`, `:204` is argv[0], and `:222` is `execv`. | No |
| Lock / sockets | `src/app/single_instance_lock.cpp:65` `noctalia-<display>.lock` (/tmp fallback :59); `src/ipc/ipc_service.cpp:325` `noctalia-<display>.sock`; `src/ipc/ipc_client.cpp:28` (same); `src/launcher/dmenu_socket_path.cpp:18` | No |
| D-Bus names / paths | `tray_service.cpp:711-713` (host name, not noctalia but pid-based); `mpris_service.cpp:45,61,62` `dev.noctalia.Mpris`; `debug_service.cpp:11-13` `dev.noctalia.Debug`; `polkit_agent.cpp:32` `/org/noctalia/PolkitAuthenticationAgent`; `network_secret_agent.cpp:34` `org.noctalia.SecretAgent`; `bluetooth_agent.cpp:20` `/org/noctalia/BluetoothAgent`; `notification_service.cpp:625` server info ("noctalia","noctalia-dev"); `logind_service.cpp:169,214` inhibitor "who" = "noctalia"; `kwin_active_window.cpp:21-24` | No |
| Secrets | `src/security/secret_store.h:16` `dev.noctalia.Secret`; `secret_store.cpp:540` application "noctalia"; `storage_key_provider.cpp:244-255` label "Noctalia encrypted storage key" | No. **A rename orphans existing keys.** |
| Env vars | `main.cpp:44` `NOCTALIA_DAEMON_PIPE_FD`; `main_loop.cpp:87` `NOCTALIA_IDLE_PROFILE`; hook env `NOCTALIA_*` at `application_services.cpp:785-787,1085` and `application_events.cpp:226-228`; `pam_authenticator.cpp:144` | No (`envPrefix` is used only for XDG overrides) |
| Layer-shell namespaces | `layer_surface.h:40` default "noctalia"; `bar.cpp:2514` `noctalia-bar-<name>`; `backdrop.cpp:243`; `dock_geometry.cpp:292`; `notification_toast.cpp:2358`; `osd_overlay.cpp:617`; `overview_launcher_capture.cpp:131`; `plugin_layer.cpp:141`; `screen_corners.cpp:134`; `wallpaper.cpp:1282`; `window_switcher.cpp:1738`; `idle_grace_overlay.cpp:110`; `panel_manager.cpp:975,1256`; `persistent_panel_host.cpp:232`; `panel_click_shield.cpp:165`; `output_probe.cpp:69`; `annotation_overlay.cpp:810`; `screenshot_region_overlay.cpp:436`; `desktop_widgets_host.cpp:44`; `desktop_widgets_editor_types.cpp:6,16` | No. Compositor layer rules keyed on `noctalia-*` would match nitinol. |
| App ids / desktop | `settings_window.cpp:104,517` `dev.noctalia.Noctalia`; `internal_app_metadata.cpp:13`; `screen_time_service.cpp:106` | No |
| /tmp paths | `weather_service.cpp:693,702`; `location_service.cpp:288,298`; `community_palettes.cpp:171`; `community_templates.cpp:995`; `clipboard_service.cpp:2007`; `mpris_art.cpp:215`; `notification_toast.cpp:546` | No |
| Cache paths spelled with "noctalia" | `calendar_service.cpp:1569`; `location_service.cpp:293,296`; `weather_service.cpp:697,700`; `avatar_path.cpp:30,33` | Partly. **UNCERTAIN** whether these join a derived cacheDir with a literal subdir or hard-code the whole path. |
| PipeWire node names | `pipewire_spectrum.cpp:176-186`; `sound_player.cpp:183,380` | No |
| Theme / templates | `template_apply_service.cpp:54` `noctalia.toml`; `gtk_extensions.h:33-34`; `firefox_theme.cpp:110,112,199`; greeter `greeter_appearance_sync.cpp:68,73,75,313,363,958` | No |
| Network | `http_client.cpp:18` UA `noctalia/`; `google_oauth.cpp:26` client "noctalia-shell"; all `api.noctalia.dev` URLs (D) | No |
| Scripting | `luau_host.cpp:2562` Luau global `noctalia`; `plugin_recommendations.cpp:118`; `plugin_id.h:63` `noctalia.dev/plugins/...` | No. **This is the plugin API.** Keep it unless the plugin ecosystem is dropped. |
| CLI text | `main.cpp:138` "noctalia {}"; `:142` help; `:233` "noctalia is already running"; `:334,362`; `cli/schema_root.h:46` | No |
| Config search | `/etc/xdg/noctalia` (config merge) | **UNCERTAIN.** Probably derived from the identity name via the XDG helper; verify in `config_merge.cpp` / `file_utils.h`. |

Recommendation: rename `shell_identity.h` first, since it moves all user data. Then route the lock, sockets, D-Bus names, secrets label/attribute, layer-namespace prefix, app id, `/tmp` prefixes and env prefix through `ApplicationIdentity`. Leave the Luau `noctalia` global and the `NOCTALIA_PAM_*` build macros for later.

---

## F. Plugins / Luau, IPC commands, peer credentials

### F.1 Where plugins initialize

1. **Registry configuration**: `application.cpp:171-181` (`initPlugins`). This runs `m_pluginManager.refresh()` (:175), which calls `applyPluginSourcesToRegistry` (`plugin_manager.cpp:320-338,485`) and `ensureEnabledMaterialized`. That spawns `git clone` (`plugin_manager.cpp:365-379,442-479`; `plugin_git.cpp:166-205`). The same phase registers a reload callback (:176), runs `runPluginAutoUpdate()` (:179) and starts a 6 h timer (:180).
2. **Service plugins**: `application.cpp:189` `m_pluginServiceHost.start(...)`. This creates a `ScriptRuntime` per Service entry (`plugin_service_host.cpp:108,134-144`). A reload callback follows at :193-200.
3. **UI plugins**: `application_ui.cpp:734-737` (reload launcher providers, panels and layers; `application_plugins.cpp:17,69,86,142,170-174`). Bar widgets create runtimes too (`plugin_widget.cpp:308`, `widget_factory.cpp:107`), as do the desktop widgets (`plugin_desktop_widget.cpp:80`), control-center shortcuts (`plugin_shortcut.cpp:57`), panels (`plugin_panel.cpp:226`), layers (`plugin_layer.cpp:392`) and the launcher (`plugin_launcher_provider.cpp:56`). The Luau VM is created in `LuauHost::LuauHost` (`luau_host.cpp:2630-2641`, via `script_runtime.cpp:954`).
4. **Implicit fallback (important).** `PluginRegistry::scan()` treats an empty source list as `dataDir/plugins` (`plugin_registry.cpp:44-55`). With no enabled filter (`m_enabledFilter` is nullopt), **every plugin found there loads** (:83-85). Simply deleting `m_pluginManager.refresh()` would therefore *enable* any plugin in `~/.local/share/noctalia/plugins`.

### F.2 Minimal change to never initialize plugins

- **Config only** (works today): `[plugins] source = []`, `enabled = []`, `auto_update = "none"`. With those set:
  - `refresh()` installs an empty enabled filter.
  - No git source is materialized.
  - No entries reach the registry, so no `ScriptRuntime` or `LuauHost` is ever constructed.

  **UNCERTAIN**: whether `refresh()` with `source = []` still spawns anything for the implicit local dir. From `plugin_manager.cpp:365-379` it appears to iterate only over git sources.
- **Code (robust, about 15 lines)**:
  1. Replace the `initPlugins` body at `application.cpp:175-180` with `PluginRegistry::instance().setEnabledFilter(std::unordered_set<std::string>{}); PluginRegistry::instance().scan();`. Do **not** just delete the call (see F.1 item 4).
  2. Skip `m_pluginServiceHost.start` and its reload callback (`application.cpp:183-200`).
  3. Skip `reloadPluginLauncherProviders`, `reloadPluginPanels` and `reloadPluginLayers` (`application_ui.cpp:734-737`).
  4. Do not bind the `plugin` / `plugins` IPC verbs (`application_ipc.cpp:599-698`). Otherwise `plugins enable` / `source add` re-enables plugins at runtime.
  5. Hide the settings plugin store, which drives `plugin_recommendations`.
  6. Optionally add a meson option to drop `src/scripting/luau_host.cpp` and Luau from the link.

### F.3 IPC commands

These are the 118 `noctalia msg` subcommands, from `kMsgSubcommands` at `src/cli/schema_msg.h:935-1055`. Handlers are bound in `application_ipc.cpp:58-727` and in each component's `registerIpc`.

```
annotate bar-auto-hide-set bar-hide bar-layer-set bar-reserve-toggle bar-show bar-toggle
bluetooth-disable bluetooth-enable bluetooth-status bluetooth-toggle
brightness-down brightness-list-backlight-devices brightness-osd brightness-set brightness-up
caffeine-disable caffeine-enable caffeine-toggle clipboard-clear clipboard-copy clipboard-text
color-scheme-get color-scheme-set config-get config-set config-reload
desktop-widgets-edit desktop-widgets-exit desktop-widgets-hide desktop-widgets-show
desktop-widgets-toggle desktop-widgets-toggle-edit dock-hide dock-reload dock-show dock-toggle
dpms-off dpms-on effects-profile-set greeter-sync
keyboard-backlight-down keyboard-backlight-osd keyboard-backlight-set keyboard-backlight-toggle
keyboard-backlight-up keyboard-layout-cycle
lockscreen-widgets-edit lockscreen-widgets-exit lockscreen-widgets-toggle-edit
log-level-set log-level-status media mic-mute mic-volume-down mic-volume-osd mic-volume-set
mic-volume-up network-toggle nightlight-disable nightlight-enable nightlight-force-toggle
nightlight-toggle notification-clear-active notification-clear-history notification-dnd-set
notification-dnd-status notification-dnd-toggle notification-invoke-latest notification-show
osd-disable osd-enable osd-show osd-toggle panel-close panel-open panel-toggle plugin plugins
power-cycle power-set screenshot-annotate screenshot-fullscreen screenshot-region
screenshot-window session settings-close settings-open settings-open-plugin
settings-open-widget settings-toggle status taskbar-cycle templates-apply theme-mode-get
theme-mode-set theme-mode-toggle volume-down volume-mute volume-osd volume-set volume-up
wallpaper-get wallpaper-next wallpaper-previous wallpaper-random wallpaper-set wifi-disable
wifi-enable wifi-status wifi-toggle window-switcher workspace-alert-add
workspace-alert-add-window workspace-alert-clear workspace-alert-clear-all
workspace-alert-status workspace-switch
```

Some of these are subcommand groups: `plugins` (list/enable/disable/update/source list/add/remove, `application_ipc.cpp:602-698`), `session` (lock/suspend/lock-and-suspend/logout/reboot/reboot-uefi/shutdown, `session_ipc.cpp:30-62`) and `color-scheme-set` (builtin/wallpaper/community/custom).

Sensitive verbs:
- `config-set` writes any key into the overrides with no key restriction (`config_service.cpp:2090-2112`). That includes `[hooks]` shell commands, which is **UNCERTAIN** only as to whether hooks merge from overrides.
- `screenshot-* --pipe-command` runs `/bin/sh -lc` (`screenshot_service.cpp:755,360-361`).
- `session reboot|shutdown`.
- `clipboard-text` returns clipboard contents.
- `plugins source add` + `plugins enable` fetches and runs code.

### F.4 Peer credentials

**Neither socket checks peer credentials.**
- `IpcService` calls `accept4(m_listenFd, nullptr, nullptr, SOCK_CLOEXEC)` (`ipc_service.cpp:165`), with no `SO_PEERCRED`.
- `DmenuIpc` calls `accept4(..., nullptr, nullptr, ...)` (`dmenu_ipc.cpp:146`).
- Neither calls `chmod`/`umask` after `bind` (`ipc_service.cpp:79-100`; `dmenu_ipc.cpp:54-73`).

Protection therefore rests entirely on `$XDG_RUNTIME_DIR` being mode 0700. If `XDG_RUNTIME_DIR` is unset, the socket falls back to **`/tmp/noctalia-<display>.sock`** (`ipc_service.cpp:318-320`), where any local user can connect and use the verbs above. The same holds for the lock file (`single_instance_lock.cpp:59`).

The codebase already has the right pattern: `pixel_stream_client.cpp:110-112` checks `SO_PEERCRED` with `peer.uid == geteuid()`. Copy it into both accept paths, and refuse to start rather than fall back to `/tmp`.
