# Porting notes

How end-4's QML maps onto nitinol. Grows with each ported panel.

## Kit runtime behavior

A theme change rebuilds kit widgets with the new `Appearance`; existing widgets do not rebind.
Translation lookup searches `NITINOL_II_TRANSLATIONS_DIR` first when set, then the installed
`ii/translations` assets and the frozen `reference/end4/translations` catalogs in a development tree.
Popup placement uses output dimensions supplied by its caller; tooltip hosts must pass the returned
constraint adjustment to the xdg positioner.

## Bar surface

`src/ii/bar/bar_panel.*` is `Bar.qml`: one layer surface per output, namespace `quickshell:bar`, enabled by
`[ii.bar] enabled = true` in nitinol's config (off by default, Noctalia's own bar is untouched). The `bar.*` options
come from end-4's `config.json` and apply live. `bar_layout.*` holds the arithmetic, `bar_scene.*` the frame.

- The surface is the bar height plus one screen-rounding strip (63 px; 73 px for `cornerStyle` 1). The strip holds the corner decorators of a hugging bar and is not part of the input region, which is the bar widened by `autoHide.hoverRegionWidth`; a hidden bar keeps only that strip.
- `Bar.qml` sets `exclusionMode: Ignore` and then `exclusiveZone`; Quickshell turns the second assignment into `Normal`, so the zone sent is the QML value: 40 (45 floating), 0 while auto-hidden unless `pushWindows` and revealed.
- `BarContent.qml` puts its `VerticalBarSeparator`s in a `Row`, where a `Rectangle` without a height has none. They take 5 px each in a borderless bar and draw nothing; the port does the same.
- The bar closes (surfaces destroyed) while `GlobalStates.barOpen` is false or the screen is locked, as `LazyLoader.active` does.
- Widgets are placed by `bar_widgets.*` through the panel's scene populator, as `BarContent.qml` places them: the left sidebar button and the active window in the left section; resources and media in the left centre group; the workspaces in the middle group; the clock, the utility buttons and the battery in the right centre group; the weather group and the right sidebar button (speaker and microphone mute, keyboard layout, notification count, network status and Bluetooth) in the right section. The two sections are the scene's side areas (`side_area.*`, `BarSlots::left`/`right`), so every widget of a section is inside its area, and the right centre group sits in its own input area (`BarSlots::rightCenterArea`). Each scene owns its widgets and pushes only what changed: the compositor snapshot (`compositor_feed.*`, republished only when it differs and only while a widget listens) and the clock text (`clock.*`, checking wall time each second and publishing only when the text changes). `compositor_model.*` and `clock_format.*` hold the pure mapping and the Qt date format.
- The side areas follow BarContent.qml's MouseAreas: a wheel notch on the left calls the legacy shell's `brightness increment|decrement` IPC (end-4 keeps the monitors' state, the gamma steps and the OSD there; each call is a `qs` process, so the notches are paced, one every 50 ms in order with at most 20 waiting, where end-4 steps in-process), on the right it sets the default output's volume with Audio.qml's 1 %/2 % steps (the legacy OSD and volume protection react to the PipeWire change; within 800 ms of a step the next one starts from the volume it asked for, because WirePlumber's read-back of an earlier write can arrive between notches, while Quickshell's setter is synchronous), and moving away after a volume step calls `osdVolume hide`. `PipeWireService::setVolume` also asks for noctalia's own volume OSD and sound; `nitinol-default.toml` turns both off (`osd.enabled`, `audio.enable_sounds`), so ii mode shows only the legacy OSD unless the user turns them on. A left press that no widget takes, on either area or on the right centre group, toggles the left or right sidebar. Qt keeps a MouseArea hovered over its children, while `InputDispatcher` hovers one area at a time; `SideHoverTracker`, fed from the bar dispatcher's hover changes and the pointer's motion, gives the areas that presence for their ScrollHint and the sidebar buttons' idle background. The ScrollHint's tooltip ("Scroll to change brightness/volume", PopupToolTip anchored at its top edge, flipped below a top bar because the port keeps popups on the output) shows after 500 ms through the tray host's tooltip popup, which shows one bar tooltip at a time.
- The other services reach the live scenes through `BarWidgets`: UPower, PipeWire, power profiles, network status, Bluetooth and keyboard layout through the application's shell topics, MPRIS through `MprisService::addChangeListener`, the notification count, the sidebars' open state and the hyprsunset gamma (the brightness hint's icon) through `LegacyState`, the weather through the Rust core's wake. Resources and media poll on their own timers, which stop while the scene's bar is auto-hidden (`BarPanel::setSceneVisibilityObserver`); the MPRIS player tracker is updated on every player change even then.
- The hover popups (`StyledPopup.qml` and its battery, clock, resources and weather contents) are `bar_popups.*` with one file per content (`battery_popup.*`, `clock_popup.*`, `resources_popup.*`, `weather_popup.*`) and the shared rows in `src/ii/kit/popup_rows.*`. A popup is an overlay layer surface (`quickshell:popup`, `kit::Popup`) that exists only while its widget's MouseArea `containsMouse` (`popup_trigger.*`); the scene going away closes it. With hover (the default) that is while the pointer is over the widget. With `bar.tooltips.clickToShow` the MouseArea has no hover, and as in Qt the popup shows while a left press on the widget is held, hides while the held pointer is outside the widget, shows again when it comes back, and closes on the release; the weather's right press (refresh, handed on with `mouse.accepted = false`) does not open it. With either setting a held press that leaves the widget hides the popup, as `QQuickMouseArea::mouseMoveEvent` does. It reads the same services as the bar: UPower (read as `Battery.qml` reads it: the charge, charge state, rate and times come from the display device, which combines every pack, for the popup and the bar's battery widget alike, and the health from the first laptop battery's `Capacity`), `SystemMonitorService` (megabytes, so the GB values can differ from end-4's kilobyte arithmetic in the last digit), `/proc/uptime`, end-4's to-do file (`$XDG_STATE_HOME/quickshell/user/todo.json`, only a regular file of at most 1 MiB, parsed again when it changes; each item shows its first line, cut to 200 code points) and the Rust weather snapshot. The battery and weather popups follow their services' changes; the clock and resources popups read again every `resources.updateInterval`. Unlike end-4, a popup never outgrows its output (less the bar): the card clips what does not fit. Content is measured at the output's configured (fractional) scale, the scale its surface renders at.
- Buttons that open panels still in `qs` go through `LegacyPanelProxy` (sidebars, on-screen keyboard; `region screenshot` for the snip button). The record and dark-mode buttons run end-4's scripts from the legacy shell's directory (`$XDG_CONFIG_HOME/quickshell/ii-legacy/scripts`). The weather's right click asks the Rust service for a request now (`WeatherStore::requestRefresh`) and sends end-4's `notify-send` only for an accepted refresh while weather is enabled and online. The left sidebar button's icon comes from end-4's `assets/icons`, installed as `assets/ii/icons`.
- The system tray (`sys_tray*.*`) sits 5 px left of the right sidebar button at full width, inside the right side area as in `BarContent.qml`: its items and overflow button take no wheel, so a wheel over them changes the volume. It reads Noctalia's `TrayService` (the application's `ShellTopic::Tray`). `SysTrayHost` owns what `SysTray.qml` keeps outside the bar: the overflow popup (a `quickshell:popup` layer surface placed like `StyledPopup.qml`), the item menus and tooltips (xdg popups on the surface the item was pressed or hovered on), and the Hyprland focus grab that closes the popups on a click elsewhere (elsewhere the menu takes an xdg popup grab). Pinning writes `tray.pinnedItems` through `ConfigStore::set`. Unlike the QML, a menu is at most half the output wide and the output's height less the bar: its labels are cut with an ellipsis and a longer page scrolls, as Noctalia's tray menu does. A tooltip (the tray's and the ScrollHint's) wraps within that width and stops after a few lines. An open menu that the app updates keeps the row (and its hover and press) of every entry whose id stays. The item id is the StatusNotifierItem `Id` as `TrayService` reports it, so Chrome's numbered ids carry the tooltip title Noctalia appends.
- Workspace switching on Hyprland uses the backend's workspace activation for a click and `hl.dsp.focus({workspace = "r+1"})` (legacy `workspace r+1`) for the wheel; the dispatch strings are not verified against a live Hyprland.
- Super-held numbers are driven by `BarWidgets::setSuperDown` after `bar.autoHide.showWhenPressingSuper.delay`; `IiShellUi::setSuperDown` forwards to it. `setSuperReleaseMightTrigger` is a hook with no caller yet. The workspaces' right click calls `IiShellUi::toggleOverview`, which toggles qs's `search` panel through the legacy panel proxy.

The bar clock reads timezone changes on each check. Its locale names are captured at startup; changing locale requires a restart, and missing AM/PM names fall back to English. Auto-hidden bars retain their scenes and continue updating. On compositors that do not report window sizes, the focused window is shown but an unfocused output cannot select its largest window.

## Design tokens

Literal values (rounding, font sizes, curves, durations, fixed sizes) are generated into `src/ii/kit/tokens.h` by `tools/tokens-extract.py`. Never edit that header by hand; rerun the tool.

Everything below depends on configuration or on the generated palette and must be computed at run time by `ii::Appearance`. The table is generated with `tools/tokens-extract.py --dynamic`; expressions that span several lines in the source are cut at the first line, so read the original in `reference/end4/modules/common/Appearance.qml`.

| Property | QML expression |
|---|---|
| `font.family.main` | `Config.options.appearance.fonts.main` |
| `font.family.numbers` | `Config.options.appearance.fonts.numbers` |
| `font.family.title` | `Config.options.appearance.fonts.title` |
| `font.family.iconMaterial` | `"Material Symbols Rounded"` |
| `font.family.iconNerd` | `Config.options.appearance.fonts.iconNerd` |
| `font.family.monospace` | `Config.options.appearance.fonts.monospace` |
| `font.family.reading` | `Config.options.appearance.fonts.reading` |
| `font.family.expressive` | `Config.options.appearance.fonts.expressive` |
| `sizes.barHeight` | `Config.options.bar.cornerStyle === 1 ?` |
| `sizes.barCenterSideModuleWidth` | `Config.options?.bar.verbose ? 360 : 140` |
| `sizes.verticalBarWidth` | `Config.options.bar.cornerStyle === 1 ?` |
| `colors.m3background` | `"#141313"` |
| `colors.m3onBackground` | `"#e6e1e1"` |
| `colors.m3surface` | `"#141313"` |
| `colors.m3surfaceDim` | `"#141313"` |
| `colors.m3surfaceBright` | `"#3a3939"` |
| `colors.m3surfaceContainerLowest` | `"#0f0e0e"` |
| `colors.m3surfaceContainerLow` | `"#1c1b1c"` |
| `colors.m3surfaceContainer` | `"#201f20"` |
| `colors.m3surfaceContainerHigh` | `"#2b2a2a"` |
| `colors.m3surfaceContainerHighest` | `"#363435"` |
| `colors.m3onSurface` | `"#e6e1e1"` |
| `colors.m3surfaceVariant` | `"#49464a"` |
| `colors.m3onSurfaceVariant` | `"#cbc5ca"` |
| `colors.m3inverseSurface` | `"#e6e1e1"` |
| `colors.m3inverseOnSurface` | `"#313030"` |
| `colors.m3outline` | `"#948f94"` |
| `colors.m3outlineVariant` | `"#49464a"` |
| `colors.m3shadow` | `"#000000"` |
| `colors.m3scrim` | `"#000000"` |
| `colors.m3surfaceTint` | `"#cbc4cb"` |
| `colors.m3primary` | `"#cbc4cb"` |
| `colors.m3onPrimary` | `"#322f34"` |
| `colors.m3primaryContainer` | `"#2d2a2f"` |
| `colors.m3onPrimaryContainer` | `"#bcb6bc"` |
| `colors.m3inversePrimary` | `"#615d63"` |
| `colors.m3secondary` | `"#cac5c8"` |
| `colors.m3onSecondary` | `"#323032"` |
| `colors.m3secondaryContainer` | `"#4d4b4d"` |
| `colors.m3onSecondaryContainer` | `"#ece6e9"` |
| `colors.m3tertiary` | `"#d1c3c6"` |
| `colors.m3onTertiary` | `"#372e30"` |
| `colors.m3tertiaryContainer` | `"#31292b"` |
| `colors.m3onTertiaryContainer` | `"#c1b4b7"` |
| `colors.m3error` | `"#ffb4ab"` |
| `colors.m3onError` | `"#690005"` |
| `colors.m3errorContainer` | `"#93000a"` |
| `colors.m3onErrorContainer` | `"#ffdad6"` |
| `colors.m3primaryFixed` | `"#e7e0e7"` |
| `colors.m3primaryFixedDim` | `"#cbc4cb"` |
| `colors.m3onPrimaryFixed` | `"#1d1b1f"` |
| `colors.m3onPrimaryFixedVariant` | `"#49454b"` |
| `colors.m3secondaryFixed` | `"#e6e1e4"` |
| `colors.m3secondaryFixedDim` | `"#cac5c8"` |
| `colors.m3onSecondaryFixed` | `"#1d1b1d"` |
| `colors.m3onSecondaryFixedVariant` | `"#484648"` |
| `colors.m3tertiaryFixed` | `"#eddfe1"` |
| `colors.m3tertiaryFixedDim` | `"#d1c3c6"` |
| `colors.m3onTertiaryFixed` | `"#211a1c"` |
| `colors.m3onTertiaryFixedVariant` | `"#4e4447"` |
| `colors.m3success` | `"#B5CCBA"` |
| `colors.m3onSuccess` | `"#213528"` |
| `colors.m3successContainer` | `"#374B3E"` |
| `colors.m3onSuccessContainer` | `"#D1E9D6"` |
| `colors.term0` | `"#EDE4E4"` |
| `colors.term1` | `"#B52755"` |
| `colors.term2` | `"#A97363"` |
| `colors.term3` | `"#AF535D"` |
| `colors.term4` | `"#A67F7C"` |
| `colors.term5` | `"#B2416B"` |
| `colors.term6` | `"#8D76AD"` |
| `colors.term7` | `"#272022"` |
| `colors.term8` | `"#0E0D0D"` |
| `colors.term9` | `"#B52755"` |
| `colors.term10` | `"#A97363"` |
| `colors.term11` | `"#AF535D"` |
| `colors.term12` | `"#A67F7C"` |
| `colors.term13` | `"#B2416B"` |
| `colors.term14` | `"#8D76AD"` |
| `colors.term15` | `"#221A1A"` |
| `colors.colSubtext` | `m3colors.m3outline` |
| `colors.colLayer0Base` | `ColorUtils.mix(m3colors.m3background, m3colors.m3primary, Config.options.appearance.extraBackgroundTint ? 0.99 : 1)` |
| `colors.colLayer0` | `ColorUtils.transparentize(colLayer0Base, root.backgroundTransparency)` |
| `colors.colOnLayer0` | `m3colors.m3onBackground` |
| `colors.colLayer0Hover` | `ColorUtils.transparentize(ColorUtils.mix(colLayer0, colOnLayer0, 0.9, root.contentTransparency))` |
| `colors.colLayer0Active` | `ColorUtils.transparentize(ColorUtils.mix(colLayer0, colOnLayer0, 0.8, root.contentTransparency))` |
| `colors.colLayer0Border` | `ColorUtils.mix(root.m3colors.m3outlineVariant, colLayer0, 0.4)` |
| `colors.colLayer1Base` | `m3colors.m3surfaceContainerLow` |
| `colors.colLayer1` | `ColorUtils.solveOverlayColor(colLayer0Base, colLayer1Base, 1 - root.contentTransparency);` |
| `colors.colOnLayer1` | `m3colors.m3onSurfaceVariant;` |
| `colors.colOnLayer1Inactive` | `ColorUtils.mix(colOnLayer1, colLayer1, 0.45);` |
| `colors.colLayer1Hover` | `ColorUtils.transparentize(ColorUtils.mix(colLayer1, colOnLayer1, 0.92), root.contentTransparency)` |
| `colors.colLayer1Active` | `ColorUtils.transparentize(ColorUtils.mix(colLayer1, colOnLayer1, 0.85), root.contentTransparency);` |
| `colors.colLayer2Base` | `m3colors.m3surfaceContainer` |
| `colors.colLayer2` | `ColorUtils.solveOverlayColor(colLayer1Base, colLayer2Base, 1 - root.contentTransparency)` |
| `colors.colLayer2Hover` | `ColorUtils.solveOverlayColor(colLayer1Base, ColorUtils.mix(colLayer2Base, colOnLayer2, 0.90), 1 - root.contentTransparency)` |
| `colors.colLayer2Active` | `ColorUtils.solveOverlayColor(colLayer1Base, ColorUtils.mix(colLayer2Base, colOnLayer2, 0.80), 1 - root.contentTransparency);` |
| `colors.colLayer2Disabled` | `ColorUtils.solveOverlayColor(colLayer1Base, ColorUtils.mix(colLayer2Base, m3colors.m3background, 0.8), 1 - root.contentTransparency);` |
| `colors.colOnLayer2` | `m3colors.m3onSurface;` |
| `colors.colOnLayer2Disabled` | `ColorUtils.mix(colOnLayer2, m3colors.m3background, 0.4);` |
| `colors.colLayer3Base` | `m3colors.m3surfaceContainerHigh` |
| `colors.colLayer3` | `ColorUtils.solveOverlayColor(colLayer2Base, colLayer3Base, 1 - root.contentTransparency)` |
| `colors.colLayer3Hover` | `ColorUtils.solveOverlayColor(colLayer2Base, ColorUtils.mix(colLayer3Base, colOnLayer3, 0.90), 1 - root.contentTransparency)` |
| `colors.colLayer3Active` | `ColorUtils.solveOverlayColor(colLayer2Base, ColorUtils.mix(colLayer3Base, colOnLayer3, 0.80), 1 - root.contentTransparency);` |
| `colors.colOnLayer3` | `m3colors.m3onSurface;` |
| `colors.colLayer4Base` | `m3colors.m3surfaceContainerHighest` |
| `colors.colLayer4` | `ColorUtils.solveOverlayColor(colLayer3Base, colLayer4Base, 1 - root.contentTransparency)` |
| `colors.colLayer4Hover` | `ColorUtils.solveOverlayColor(colLayer3Base, ColorUtils.mix(colLayer4Base, colOnLayer4, 0.90), 1 - root.contentTransparency)` |
| `colors.colLayer4Active` | `ColorUtils.solveOverlayColor(colLayer3Base, ColorUtils.mix(colLayer4Base, colOnLayer4, 0.80), 1 - root.contentTransparency);` |
| `colors.colOnLayer4` | `m3colors.m3onSurface;` |
| `colors.colPrimary` | `m3colors.m3primary` |
| `colors.colOnPrimary` | `m3colors.m3onPrimary` |
| `colors.colPrimaryHover` | `ColorUtils.mix(colors.colPrimary, colLayer1Hover, 0.87)` |
| `colors.colPrimaryActive` | `ColorUtils.mix(colors.colPrimary, colLayer1Active, 0.7)` |
| `colors.colPrimaryContainer` | `m3colors.m3primaryContainer` |
| `colors.colPrimaryContainerHover` | `ColorUtils.mix(colors.colPrimaryContainer, colors.colOnPrimaryContainer, 0.9)` |
| `colors.colPrimaryContainerActive` | `ColorUtils.mix(colors.colPrimaryContainer, colors.colOnPrimaryContainer, 0.8)` |
| `colors.colOnPrimaryContainer` | `m3colors.m3onPrimaryContainer` |
| `colors.colSecondary` | `m3colors.m3secondary` |
| `colors.colSecondaryHover` | `ColorUtils.mix(m3colors.m3secondary, colLayer1Hover, 0.85)` |
| `colors.colSecondaryActive` | `ColorUtils.mix(m3colors.m3secondary, colLayer1Active, 0.4)` |
| `colors.colOnSecondary` | `m3colors.m3onSecondary` |
| `colors.colSecondaryContainer` | `m3colors.m3secondaryContainer` |
| `colors.colSecondaryContainerHover` | `ColorUtils.mix(m3colors.m3secondaryContainer, m3colors.m3onSecondaryContainer, 0.90)` |
| `colors.colSecondaryContainerActive` | `ColorUtils.mix(m3colors.m3secondaryContainer, m3colors.m3onSecondaryContainer, 0.54)` |
| `colors.colOnSecondaryContainer` | `m3colors.m3onSecondaryContainer` |
| `colors.colTertiary` | `m3colors.m3tertiary` |
| `colors.colTertiaryHover` | `ColorUtils.mix(m3colors.m3tertiary, colLayer1Hover, 0.85)` |
| `colors.colTertiaryActive` | `ColorUtils.mix(m3colors.m3tertiary, colLayer1Active, 0.4)` |
| `colors.colTertiaryContainer` | `m3colors.m3tertiaryContainer` |
| `colors.colTertiaryContainerHover` | `ColorUtils.mix(m3colors.m3tertiaryContainer, m3colors.m3onTertiaryContainer, 0.90)` |
| `colors.colTertiaryContainerActive` | `ColorUtils.mix(m3colors.m3tertiaryContainer, colLayer1Active, 0.54)` |
| `colors.colOnTertiary` | `m3colors.m3onTertiary` |
| `colors.colOnTertiaryContainer` | `m3colors.m3onTertiaryContainer` |
| `colors.colBackgroundSurfaceContainer` | `ColorUtils.transparentize(m3colors.m3surfaceContainer, root.backgroundTransparency)` |
| `colors.colSurfaceContainerLow` | `ColorUtils.solveOverlayColor(m3colors.m3background, m3colors.m3surfaceContainerLow, 1 - root.contentTransparency)` |
| `colors.colSurfaceContainer` | `ColorUtils.solveOverlayColor(m3colors.m3surfaceContainerLow, m3colors.m3surfaceContainer, 1 - root.contentTransparency)` |
| `colors.colSurfaceContainerHigh` | `ColorUtils.solveOverlayColor(m3colors.m3surfaceContainer, m3colors.m3surfaceContainerHigh, 1 - root.contentTransparency)` |
| `colors.colSurfaceContainerHighest` | `ColorUtils.solveOverlayColor(m3colors.m3surfaceContainerHigh, m3colors.m3surfaceContainerHighest, 1 - root.contentTransparency)` |
| `colors.colSurfaceContainerHighestHover` | `ColorUtils.mix(m3colors.m3surfaceContainerHighest, m3colors.m3onSurface, 0.95)` |
| `colors.colSurfaceContainerHighestActive` | `ColorUtils.mix(m3colors.m3surfaceContainerHighest, m3colors.m3onSurface, 0.85)` |
| `colors.colOnSurface` | `m3colors.m3onSurface` |
| `colors.colOnSurfaceVariant` | `m3colors.m3onSurfaceVariant` |
| `colors.colTooltip` | `m3colors.m3inverseSurface` |
| `colors.colOnTooltip` | `m3colors.m3inverseOnSurface` |
| `colors.colScrim` | `ColorUtils.transparentize(m3colors.m3scrim, 0.5)` |
| `colors.colShadow` | `ColorUtils.transparentize(m3colors.m3shadow, 0.7)` |
| `colors.colOutline` | `m3colors.m3outline` |
| `colors.colOutlineVariant` | `m3colors.m3outlineVariant` |
| `colors.colError` | `m3colors.m3error` |
| `colors.colErrorHover` | `ColorUtils.mix(m3colors.m3error, colLayer1Hover, 0.85)` |
| `colors.colErrorActive` | `ColorUtils.mix(m3colors.m3error, colLayer1Active, 0.7)` |
| `colors.colOnError` | `m3colors.m3onError` |
| `colors.colErrorContainer` | `m3colors.m3errorContainer` |
| `colors.colErrorContainerHover` | `ColorUtils.mix(m3colors.m3errorContainer, m3colors.m3onErrorContainer, 0.90)` |
| `colors.colErrorContainerActive` | `ColorUtils.mix(m3colors.m3errorContainer, m3colors.m3onErrorContainer, 0.70)` |
| `colors.colOnErrorContainer` | `m3colors.m3onErrorContainer` |
