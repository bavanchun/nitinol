# Spike: visual effects used by the end-4 bar, and engine coverage

Status: research only, nothing built or run. Every engine claim below was checked
by reading the cited code; anything not verified that way is marked
**UNDETERMINED**.

## 0. Scope and method

**QML in scope** (`reference/end4/`):

- All 29 files under `modules/ii/bar/` (26 top-level files + `weather/WeatherBar.qml`, `WeatherCard.qml`, `WeatherPopup.qml`).
- Every component those files instantiate, followed transitively. In `modules/common/widgets/`: `StyledText`, `MaterialSymbol`,
  `RippleButton`, `Revealer`, `FadeLoader`, `StyledRectangularShadow`, `StyledRectangle`, `Pill`, `Circle`,
  `MaskMultiEffect`, `Colorizer`, `StateOverlay`, `StateLayer`, `ButtonMouseArea`, `Box`, `AppIcon`, `CustomIcon`,
  `ClippedProgressBar`, `ClippedFilledCircularProgress`, `PopupToolTip`, `StyledToolTipContent`,
  `FocusedScrollMouseArea`, `RoundCorner`, `StyledRadioButton`, `PointingHandInteraction`. In `modules/common/models/`:
  `WorkspaceModel`, `AnimatedTabIndexPair`. Also `modules/common/Appearance.qml` (tokens and animation curves).
- Inline components: `VerticalBarSeparator` (BarContent.qml:20), `WorkspaceLayout`, `WorkspaceItem`,
  `NumberWorkspaceItem`, `TrailingIndicator` (Workspaces.qml:348-440), `SubMenu`, `NoAnim` (SysTrayMenu.qml:117-256).
- Not in scope: service singletons (`services/*`). They are noted only where the bar triggers a config write through them.

**Engine paths read:** `lib/render/core/render_styles.h`, `lib/render/render_context.cpp`, `lib/render/scene/{node,text_node,image_node,input_area,custom_draw_node,ring_node,tooltip_content}.h`,
`lib/render/programs/{rect,ring,image,glyph,blur}_program.*`, `lib/render/animation/*`,
`lib/render/text/{cairo_text_renderer,cairo_glyph_renderer,glyph_registry,font_registry}.*`, `lib/render/backend/{render_backend.h,gles_render_backend.cpp,gles_framebuffer.*,gles_texture_manager.cpp}`,
`lib/render/core/renderer.h`, `lib/ui/controls/{button,collapsible,flex,ring,progress_bar,image}.*`, `lib/ui/surface_shadow.*`,
`lib/wayland/{popup_surface.h,surface.*}`, `src/shell/wayland/layer_surface.*`, `src/shell/tooltip/tooltip_manager.*`,
`src/shell/render/{cached_layer.h,blur_cache.cpp}`.

**Engine facts that drive most verdicts:**

1. **No offscreen layers in the scene graph.** `RenderContext::renderNode` (render_context.cpp:334-561) draws every node
   straight into the bound target. `NodeType` has no layer kind (node.h:13-22). Framebuffers and a separable Gaussian
   blur do exist in the backend (render_backend.h:131-134, 153-156; gles_render_backend.cpp:641-642). Only
   shell-side code uses them, for the wallpaper (src/shell/render/blur_cache.cpp:27-56, src/shell/render/cached_layer.h).
2. **Clipping is an axis-aligned scissor** on the transformed bounds (render_context.cpp:364-368, 534-540). There are
   no rounded or alpha-mask clips. Qt's `clip: true` is also bounding-rect only, so plain `clip` matches.
3. **Opacity is multiplied into each draw** (render_context.cpp:344, 374-378). This matches Qt's default (non-layered)
   opacity, but nothing in the engine gives group opacity.
4. **Animation is a float tween** with a fixed `Easing` enum: Linear, In/Out/InOutQuad, OutCubic, InOutCubic, OutBack
   (animation.h:7-15, animation.cpp:5-47). There are no cubic-bezier curves.
5. **Text** is Pango/Cairo, rasterised per string into a cached texture (cairo_text_renderer.h:100-235).
   `TextFont` has only `weight`, `family` and `features` (renderer.h:39-45), and the renderer never calls
   `pango_font_description_set_variations` (cairo_text_renderer.cpp:403-405, 442-446). The icon path (`GlyphNode`)
   is a single FreeType face, Tabler, with codepoint or name lookup (cairo_glyph_renderer.cpp:87-99, glyph_registry.h:8-11).
6. **Extension hook:** `CustomDrawNode` (custom_draw_node.h:8-30) and `RenderBackend::extension<T>()`
   (render_backend.h:162-171) let a custom shader node be added without touching the core traversal.
   `RingNode`/`RingProgram` is an example.
7. **No partial-redraw/damage tracking found** in render_context.cpp or render_target.cpp. Each frame is a full
   repaint, which keeps an offscreen-layer implementation simple: there is no damage region to propagate.

---

## 1. Effect inventory

Legend: **S** = SUPPORTED, **P** = PARTIAL, **M** = MISSING, **N/A** = not used by the bar.
"Composable" means no engine primitive is missing; the behaviour is built from existing nodes plus animation callbacks in widget code.

| # | QML construct / technique | Uses (file:line) | What it does visually | Engine status |
|---|---|---|---|---|
| E1 | `Rectangle` with `radius` (uniform and per-corner `topLeftRadius`…), `Pill`, `Circle`, `StyledRectangle` | 40+ uses. Representative: BarContent.qml:38-48 (bar bg), BarGroup.qml:13-24 (group bg), Workspaces.qml:419-439 (active pill), StateOverlay.qml:21-24 (per-corner radii) | Solid rounded rectangles, pills and dots | **S**: `RoundedRectStyle.radius` with per-corner `Radii` (render_styles.h:49-58, 86-110); SDF coverage in rect_program.cpp:64-245 |
| E2 | `border.width` / `border.color` | BarContent.qml:46-47, StyledPopup.qml:77-78, SysTrayMenu.qml:77-78, StyledRadioButton.qml:34-35 | 1px (2px radio) outline on rounded rect | **S**: `borderWidth`/`border` (render_styles.h:88, 98), border branch rect_program.cpp:362-385 |
| E3 | Concave screen corner: `RoundCorner` = `Shape`+`PathAngleArc`+`PathLine`, `layer.enabled` for AA | RoundCorner.qml:29-78, instantiated Bar.qml:172-210 | "Hug" mode: bar background flows into the screen corners with a concave quarter-circle | **S**: `CornerShape::Concave` and `invertFill` (render_styles.h:19-29, 97; rect_program.cpp:84-229, 324). Already used by shell panels (src/shell/panel/attached_panel_context.h:36-59). The QML layer exists only for AA and is not needed |
| E4 | `Shape`/`ShapePath` filled pie: `PathAngleArc` from centre + `PathLine` back, `fillColor` + 1-2px round-cap stroke, over a full-disc track | ClippedFilledCircularProgress.qml:51-90. Instantiated Media.qml:51-58, Resource.qml:26-34 (×3 via Resources.qml:22-46) | Filled pie progress (CPU/RAM/swap, media position) on a 50%-alpha disc | **P**: `RingProgram` draws only an annulus with a round-capped arc (ring_program.cpp:37-84; `RingStyle` render_styles.h:143-149). There is no sector or pie mode. Setting thickness to the radius gives a full disc, but the end caps bulge outside the sector |
| E5 | **Inverted `OpacityMask`**: knockout of text/icon from the progress shape (`invert: true`, `maskSource: textMask`) | ClippedProgressBar.qml:95-100, ClippedFilledCircularProgress.qml:92-97. `textMask` is replaced by caller children at BatteryIndicator.qml:27-56 (bolt + %), Media.qml:60-72 (play/pause glyph), Resource.qml:36-49 (resource glyph) | Glyphs are cut out of the progress pill/pie and show whatever is behind the widget (OneUI-style) | **M**: no offscreen layer and no mask compositing (fact 1). A `DestinationOut` blend exists (render_backend.h:42-47, gles_render_backend.cpp:505), but on the main framebuffer it would also punch through the bar background. It must run inside a layer |
| E6 | `OpacityMask` (non-inverted) used as a **rounded clip**, via `layer.enabled` + `layer.effect` | RippleButton.qml:144-151 (clips ripple to button shape), ClippedProgressBar.qml:83-93 (clips square-ended fill to pill track) | Ripple never leaks past rounded corners. A partial battery fill shows the left slice of a pill, not a smaller pill | **M**: scissor-only clipping (fact 2) |
| E7 | `RadialGradient` (Qt5Compat) | RippleButton.qml:167-174 | Soft-edged ripple circle (solid to 0.3, transparent at 0.5) | **M**: `FillMode` is None/Solid/LinearGradient (H/V) only (render_styles.h:8-17; rect_program.cpp:251-269) |
| E8 | Chained animations: `SequentialAnimation`/`ParallelAnimation`/`PropertyAction`, plus `StyledText.animateChange` (slide+fade out, swap text, slide+fade in) | RippleButton.qml:94-132; StyledText.qml:36-90, used by HyprlandXkbIndicator.qml:31 | Ripple grow + fade. Keyboard-layout code animates when it changes | **S** (composable): `AnimationManager::animate(..., onComplete)` chains (animation_manager.h:21-24); the cancel-and-retarget pattern is in button.cpp:698-718 |
| E9 | `layer.effect: MultiEffect { blurEnabled, blur, blurMax: 32, brightness }` + `scale` on the layer | Workspaces.qml:84-92 | When a special workspace is open, the workspace strip blurs, darkens and shrinks to 0.92 behind a "special" pill | **M** in the scene graph. Building blocks exist: `BlurProgram` (blur_program.h:10-20), `drawFramebufferBlur` (render_backend.h:153-156), and the FBO ping-pong in src/shell/render/blur_cache.cpp:47-55, which is wallpaper-only |
| E10 | `MaskMultiEffect` (`MultiEffect` `maskEnabled`, `maskThresholdMin: 0.5`, `maskSpreadAtMin: 1`) on a hidden `layer.enabled` grid of stretched pills | MaskMultiEffect.qml:5-9; Workspaces.qml:95-157 (bg at 95-101, mask source 103-147, effect 149-157) | Occupied workspaces are drawn as one merged blob in secondaryContainer@40% alpha. The pills over-stretch into occupied neighbours and animate. The mask is a union, so overlaps never double-blend | **M**: needs an offscreen alpha layer, or group opacity, plus a masked composite |
| E11 | `Colorizer` (MultiEffect colorization + brightness) with `maskEnabled`, `source: activeIndicator`, `maskSource: numbersGrid` | Workspaces.qml:186-208; Colorizer.qml:5-14 | Workspace numbers/dots switch to onPrimary exactly where the (animating, stretching) active pill covers them. A glyph half-covered by the pill is half-recoloured | **M**: needs an alpha mask from a text layer intersected with the pill shape |
| E12 | `Colorizer` on app icons (`colorization 0.5/0.8`, `brightness 0`, `colorizationColor`) with circle mask (`maskSource: Circle` with `layer.enabled`) | Workspaces.qml:210-283 (Circle mask 246-251, Colorizer 253-280) | Window app icon shown in the workspace cell, tinted toward the theme colour, cropped to a circle, scaled and faded when Super is held | **P**: circle crop via `ImageNode::setRadius` (image_node.h:75; image_program `u_radius`). Tint is multiply or monochrome, and saturation exists (image_program.cpp:121-129). MultiEffect's partial colorization (luminance-preserving mix toward a colour by an amount) has no equivalent. A CPU colorize bake exists for app icons (lib/ui/app_icon_colorization.h:8-19) but is a different formula |
| E13 | `layer.enabled` / `layer.smooth` (generic offscreen rendering) | 7 uses: Workspaces.qml:85-86, 107, 189, 249; RippleButton.qml:144; ClippedFilledCircularProgress.qml:57-58; RoundCorner.qml:37-38 | Prerequisite for E5, E6, E9-E12 | **M** (fact 1). The RoundCorner use is AA-only and needs nothing |
| E14 | `RectangularShadow` (`StyledRectangularShadow`: blur = 0.9 × 10 px, spread 1, offset (0,1), colShadow = black@30%, cached) | StyledRectangularShadow.qml:5-14. Instantiated BarContent.qml:29-36 (floating-bar shadow), StyledPopup.qml:57-59 (4 popups + tray overflow), SysTrayMenu.qml:58-61 | Soft drop shadow under rounded popups and the floating bar | **S** (approximation): `RoundedRectStyle.outerShadow` + `softness` + cutout offset (render_styles.h:95, 99-101; shader rect_program.cpp:326-340; used by lib/ui/surface_shadow.cpp:27-39). Falloff is a smoothstep, not a Gaussian; parity is UNDETERMINED without a screenshot diff |
| E15 | `Desaturate { desaturation: 0.8 }` + `ColorOverlay { color: colOnLayer0@10% }` (Qt5Compat) | SysTrayItem.qml:80-97 (when `tray.monochromeIcons`) | Tray icons washed toward grey, with a faint theme tint laid over opaque pixels | **P**: saturation exists (image_program.cpp:125-127, `RenderImageDraw.saturation` render_backend.h:62). ColorOverlay's source-atop colour mix by alpha does not: `u_tint` multiplies (image_program.cpp:129) |
| E16 | `ColorOverlay` full recolour of a symbolic SVG/PNG (`CustomIcon colorize: true`) | CustomIcon.qml:29-36, used LeftSidebarButton.qml:55-63 | Distro logo drawn in onLayer0 | **S**: `monochromeTint` + `alphaMaskTint` (image_program.cpp:121-123; image_node.h:59-73) |
| E17 | Images: `IconImage` (theme name or tray pixmap), `Kirigami.Icon` (`animated` crossfade), `asynchronous`, `mipmap`, `implicitSize`/`sourceSize`, SVG assets | SysTrayItem.qml:71-78; SysTrayMenuEntry.qml:101-106 (`asynchronous`, `mipmap`); CustomIcon.qml:16-27; AppIcon.qml:6-15 via Workspaces.qml:222-244 | App, tray, menu and distro icons | **S**: async decode (lib/ui/controls/image.h:74-82, async_texture_cache), mipmaps (gles_texture_manager.cpp:263-279), SVG (svg_rasterizer.h:16), theme lookup (src/system/icon_resolver.h; src/shell/tray/tray_theme_path_index.h). The crossfade is composable (two image nodes + opacity) |
| E18 | Text: `Text` with `elide: ElideRight`, `wrapMode: Wrap`, `\n` multi-line, `horizontalAlignment`, `font.pixelSize`/`weight`, family switch to the numbers font for pure digits, `TextMetrics` sizing | 26 `StyledText` in bar files + popups. Representative: ActiveWindow.qml:29-48 (elide), ClockWidgetPopup.qml:62-67 (wrap), Resource.qml:57-61 (TextMetrics), StyledText.qml:12-13 (digit-font switch) | All labels | **S**: `TextNode` maxWidth/maxLines/ellipsize/align/markup (text_node.h:47-115; renderer.h:15-19); measuring via `Renderer::measure` (renderer.h:90-94) |
| E19 | Static **variable font axes**: `StyledText` `variableAxes {wght: 450, wdth: 100}`; `MaterialSymbol` `variableAxes {FILL: 0/1, opsz: iconSize}`; `font.weight` DemiBold/Medium | StyledText.qml:19 (+Appearance.qml:225-236); MaterialSymbol.qml:10-21. `fill: 1` at BatteryIndicator.qml:45, Media.qml:67, Resource.qml:44, UtilButtons.qml:31, 47, 63 | Filled vs outlined Material icons. Main font at weight 450 | **P**: `wght` reachable through `FontWeight`, an int passed straight to Pango (renderer.h:21-34; cairo_text_renderer.cpp:404). 450 needs a cast; it is not an enum member. **FILL, opsz and wdth have no API**: `TextFont` lacks variations and Pango variations are never set. Whether Pango auto-applies `opsz` from size is UNDETERMINED |
| E20 | **Animated** font axis (`Behavior on fill` in MaterialSymbol) | MaterialSymbol.qml:23-29 | Icon morphs outline to filled | **M**, but not exercised by the bar: every `fill:` in the closure is a constant. Animating it would re-rasterise per frame through the 512-entry text cache (cairo_text_renderer.h:234-235) |
| E21 | **Material Symbols Rounded** ligature icon font (`text: "volume_off"` etc.) | 25 `MaterialSymbol` instances in bar files + popups. Representative: BarContent.qml:268-316, StyledPopupValueRow.qml:13-17, SysTray.qml:92-102 | All non-app icons | **P**: the engine icon path is Tabler-only (`GlyphNode`/`CairoGlyphRenderer` single face, cairo_glyph_renderer.cpp:87-99). Material Symbols must go through `TextNode` (Pango; HarfBuzz `liga` is on by default). Fonts can be registered at runtime (font_registry.h:9-13). The font is not in the repo (`find` found no Material Symbols file outside `reference/`). Ligature shaping through this path is UNDETERMINED until run |
| E22 | `Behavior` + `NumberAnimation`/`ColorAnimation` with `Easing.BezierSpline` and Appearance curves, including overshoot (`expressiveFastSpatial` y1 = 1.67, `expressiveDefaultSpatial` y1 = 1.21) and the 12-value multi-segment `emphasized` curve | 39 `Appearance.animation.*` uses + RippleButton.qml:54-58. Representative: Workspaces.qml:135-143 (elementMoveSmall, overshoot), Revealer.qml:17-24 (elementMoveEnter / emphasizedDecel), SysTrayMenu.qml:89-94 (elementResize / 12-point emphasized) | M3 Expressive motion: springy pill stretch, revealer slides, menu resize | **P**: tweens exist (animation_manager.h:21-31) and retargeting is done in widgets (button.cpp:698-718). **No cubic-bezier easing**: the enum is fixed (animation.h:7-15). Only `EaseOutBack` overshoots, with a different shape. Durations 200/350/400/500/300 ms are trivially reproducible |
| E23 | Named easings `Easing.InSine`, `OutSine`, `OutCubic` | AnimatedTabIndexPair.qml:14-25 (idx1 100 ms / idx2 300 ms OutSine, the trailing active-workspace pill); StyledText.qml:48-86 (In/OutSine); ClippedFilledCircularProgress.qml:20 (OutCubic; disabled in bar via `enableAnimation: false`) | Stretch-then-catch-up active workspace indicator | **P**: `EaseOutCubic` exists (animation.cpp:24-27). InSine/OutSine are missing |
| E24 | `ColorAnimation` (`Behavior on color`) | BarContent.qml:247-249; RippleButton.qml:140-142; Colorizer.qml:11-13; (RippleButton.qml:163-165 uses it on opacity) | Smooth hover/toggle colour transitions | **S**: `lerpColor` (color.h:123) driven by a 0→1 tween; same pattern as button.cpp:706-717 |
| E25 | `opacity` animations, `FadeLoader` (`opacity` + `visible`/`active` when > 0) | FadeLoader.qml:5-17 (used Workspaces.qml:286-320, 383-404; StateOverlay.qml:14-65); LeftSidebarButton.qml:65-80; SysTrayMenu.qml:81-88, 128-132; StyledToolTipContent.qml:27, 38-40; Workspaces.qml:264-270 | Fades | **S**: per-node opacity (node.h:123; render_context.cpp:344) |
| E26 | `rotation` (animated) | SysTray.qml:98-101 | Overflow chevron flips 180° | **S**: node.cpp:225, `nodeLocalTransform` render_context.cpp:87-95 |
| E27 | `scale` (animated, centre origin) | Workspaces.qml:84, 266 + 271-273, 289 | Strip shrink on special ws; app icon shrink on Super-hold; special pill grow | **S**: node.h:117-119 (origin defaults to centre, node.h:104-105) |
| E28 | Translate (`transform: Translate`, animated `x`, `anchors.*Margin` slide) | RippleButton.qml:176-179; Resource.qml:21 + 72-74; Bar.qml:113 + 117-122 (auto-hide slide) | Ripple centring; resource slides out to the left; bar slides off-screen | **S**: `setTranslate` (node.h:120-122) |
| E29 | `clip: true` (rectangular) | Resource.qml:12, Revealer.qml:11, SysTrayMenu.qml:79, StyledToolTipContent.qml:30 | Hide overflow while sliding or resizing | **S**: `setClipChildren` (node.cpp:296; render_context.cpp:534-540). Qt `clip` is also bounding-rect, so this is exact |
| E30 | `Revealer` and animated layout sizes (`Behavior on implicitWidth/implicitHeight/Layout.rightMargin`) | Revealer.qml:7-25 (used BarContent.qml:261-304, ScrollHint.qml:5); Resource.qml:85-91; BarContent.qml:265-267, 278-280, 298-300; SysTrayMenu.qml:89-94; StyledToolTipContent.qml:28-37; Workspaces.qml:125-143 | GTK-style reveal of mute/notification icons; resizing popups/tooltips; stretching pills | **S** (composable): animated size + clip; existing vertical analogue `Collapsible` (collapsible.cpp:43 clip, :95 animate) |
| E31 | `z` stacking | Workspaces.qml:151, 163, 170, 188, 197, 212; NotificationUnreadCount.qml:24 | Layer order of pills, hover, numbers, icons | **S**: `setZIndex` (node.h:133), stable sort render_context.cpp:510-526 |
| E32 | Hover/press **state layers** (`StateOverlay`/`StateLayer`, opacity 0.08/0.10/0.16 over content colour); RippleButton hover/toggled colours | StateOverlay.qml:5-65, StateLayer.qml:3-19, used Workspaces.qml:174-182; RippleButton.qml:26-39 | M3 hover/press tint | **S**: translucent rect + fade |
| E33 | Pointer: hover enter/exit, `containsMouse`/`containsPress`, `acceptedButtons` Left/Right/Middle/Back/Forward, `cursorShape: PointingHand` | Workspaces.qml:49-71; Media.qml:29-43; SysTrayItem.qml:20-41; RippleButton.qml:60-92; ButtonMouseArea.qml:5-9; BarContent.qml:139-165 | Clicks, right-click overview, back-button special ws, media controls | **S**: `InputArea` callbacks (input_area.h:91-98), `setAcceptedButtons`/`buttonMask` (input_area.h:83-84, 127-129), `setCursorShape` (input_area.h:124) |
| E34 | Wheel (`onWheel`, `angleDelta.y`) + move-away detection | Workspaces.qml:72-77; FocusedScrollMouseArea.qml:28-55 (used BarContent.qml:50-68, 190-209) | Scroll workspaces / brightness / volume; hide OSD when the pointer leaves | **S**: `setOnAxis`/`setOnAxisHandler`, discrete steps (input_area.h:35-61, 97-98) |
| E35 | Drag | none (`StateOverlay drag: true` at Workspaces.qml:180 only selects the 0.16 state-layer opacity) | n/a | **N/A** |
| E36 | Tooltips: `PopupToolTip` = `PopupWindow` anchored to the item with edges/gravity, empty input mask, `StyledToolTipContent` grows from 0 size + fades (colTooltip, radius 8); `ScrollHint` 500 ms delay | PopupToolTip.qml:9-60, StyledToolTipContent.qml:7-52; used ScrollHint.qml:24-35, SysTrayItem.qml:99-104 | Hover hints | **P**: infrastructure exists (`TooltipManager` src/shell/tooltip/tooltip_manager.h:24-36, 500 ms delay tooltip_manager.cpp:28, fade animation tooltip_manager.cpp:477, 807; `InputArea::setTooltip*` input_area.h:161-170). Whether its look (colours, radius, grow-from-zero clip animation) can be restyled to match was UNDETERMINED |
| E37 | Hover popups: `StyledPopup` = `LazyLoader` + `PanelWindow` (layer-shell **Overlay**, `exclusiveZone: 0`, margins from `QsWindow.mapFromItem`, `mask: Region { item: popupBackground }`) | StyledPopup.qml:9-81. Instances: BatteryPopup.qml:7, ClockWidgetPopup.qml:7, ResourcesPopup.qml:7, WeatherPopup.qml:9, SysTray.qml:104-129 (overflow) | Info cards below the bar on hover | **S**: `LayerSurfaceConfig` layer/margins/exclusive zone (src/shell/wayland/layer_surface.h:39-50, 71-73; layer_surface.cpp:122-123, 342, 355), input region (lib/wayland/surface.h:92; surface.cpp:645-655), `Node::mapToScene` (node.h:168) |
| E38 | Menus: `PopupWindow` (xdg_popup) with `anchor.edges/gravity`, `HyprlandFocusGrab`, `StackView` submenu push/pop, `QsMenuOpener` (DBusMenu) | SysTrayItem.qml:43-69; SysTrayMenu.qml:11-262; SysTray.qml:55-66 | Tray context menus with submenus, back button, pin/unpin | **S**: `PopupSurfaceConfig` anchor/gravity/grab (lib/wayland/popup_surface.h:15-27, 63), Hyprland focus grab (src/shell/wayland/hyprland/focus_grab_service.h, wired at src/compositors/compositor_platform.cpp:32), existing `context_menu_popup.cpp`, DBus tray (src/dbus/tray/tray_service.h). Submenu stack is composable |
| E39 | Bar surface: `PanelWindow` per screen (`Variants` + `screenList` filter), anchors top/bottom, dynamic `exclusiveZone` (auto-hide), `ExclusionMode.Ignore`, negative margins (dead-pixel workaround), namespace `quickshell:bar`, `mask: Region` hover strip | Bar.qml:17-76, 86-102 | Bar placement, auto-hide hover strip | **S**: layer_surface.cpp:122, 342, 355; input region surface.cpp:645-655; per-output bars already exist (src/shell/bar/bar.cpp:2508) |
| E40 | `GlobalShortcut` (Hyprland global-shortcuts protocol) + `IpcHandler` | Bar.qml:218-259 | Toggle/open/close bar from keybinds and IPC | **M** for `GlobalShortcut` (no `global_shortcuts` hit in lib/ or src/). IPC exists (src/ipc). Not a visual effect |
| E41 | Layouts: `RowLayout`/`ColumnLayout`/`GridLayout`/`Row`/`Column`/`Grid`(`Box`), `Layout.fill*`, margins, **negative spacing** (-4, -5, -10), `layoutDirection: RightToLeft`, `uniformCellWidths`, `columns: ceil(sqrt(n))` | BarGroup.qml:26-40; Box.qml:7-16; ActiveWindow.qml:27; ScrollHint.qml:42; WeatherCard.qml:22; BarContent.qml:225; WeatherPopup.qml:55-60; SysTray.qml:109-113 | Arrangement | **S** (composable): `Flex` with `setGap` (flex.h:46; no clamp in flex.cpp:162-167), alignment/stretch (flex.h:14-23). RTL means inserting children in reverse. **Negative gap behaviour in measure/arrange is UNDETERMINED** |
| E42 | Hinting control: `renderType: NativeRendering`, `hintingPreference: PreferDefaultHinting` (text) / `PreferNoHinting` (icons, tooltip) | StyledText.qml:10, 16; MaterialSymbol.qml:9-11; StyledToolTipContent.qml:47 | Crisp text vs. non-shaky icons | **P**: text uses Fontconfig defaults (cairo_text_renderer.cpp:282-289) and there is no per-node hint option. Icons drawn through TextNode would inherit text hinting |

**Totals (42 rows):** **SUPPORTED 23** (E1-E3, E8, E14, E16-E18, E24-E34, E37-E39, E41) ·
**PARTIAL 9** (E4, E12, E15, E19, E21, E22, E23, E36, E42) · **MISSING 9** (E5, E6, E7, E9, E10, E11, E13, E20, E40) · **N/A 1** (E35).
Of the 9 MISSING items, E20 is not exercised by the bar and E40 is not visual, so **7 MISSING items are real visual gaps**.

---

## 2. Closing the gaps: smallest engine changes, grouped by primitive

Sizes: S ≈ < 200 LOC and one subsystem, M ≈ 200-600 LOC or touches the traversal, L ≈ > 600 LOC or new
cross-cutting machinery (FBO lifetimes, nesting, graphics-reset handling).

### G1. Offscreen layer node with mask composite. Closes E5, E6, E10, E11, E13; prerequisite for G2. Size: **M** for a non-nested spike, **L** for the full version

- **Change:** add a layer flag or `LayerEffect` to `Node`. In `renderNode`, a layered node:
  1. gets a framebuffer sized to its transformed bounds × buffer scale;
  2. renders its subtree into it with the world transform pre-translated by the bounds origin (scissor re-based to the FBO);
  3. restores the previous target;
  4. composites the colour texture with a new program that takes `opacity`, an optional **mask texture** from another
     layer node (alpha × `threshold`/`spread`, `invert`), and a flip.

  Group opacity (the E10 union with uniform alpha) is the same composite with `opacity < 1`.
- **Files:** `lib/render/scene/node.h`/`node.cpp` (flag, mask-source pointer, effect struct); `lib/render/core/render_styles.h`
  (`LayerEffect`); `lib/render/render_context.{h,cpp}` (layer path in `renderNode`, a target stack, because the backend only has
  `bindFramebuffer`/`bindDefaultFramebuffer`, render_backend.h:133-134); `lib/render/backend/render_backend.h` +
  `gles_render_backend.{h,cpp}` (`drawLayerComposite`); new `lib/render/programs/layer_composite_program.{h,cpp}`. Move or reuse
  `src/shell/render/cached_layer.{h,cpp}` into `lib/render/` for FBO pooling.
- **Why M/L:** the traversal currently assumes one target. A layer needs FBO pooling per node and size, viewport and scissor
  re-basing, y-flip handling (blur_cache.cpp:44 shows the flip transform), invalidation on graphics reset (render_backend.h:126-128),
  and `RenderProxyNode` interplay (render_context.cpp:466-485). **The spike needs no nesting** (Resources, Battery and Media
  have one layer each), so it can stay M. **Workspaces needs nesting**: the blurred `regularWorkspaces` layer contains the
  `occupiedIndicators` and `numbersGrid` layers. Full redraw per frame (fact 7) avoids damage bookkeeping.
- **Cheaper non-general alternatives (if G1 is deferred):**
  - E5 knockout: draw the glyphs in the colour of what is behind them. This works only when the backdrop is a known opaque
    colour. In the default config `colLayer1` is translucent over an opaque `colLayer0` (Appearance.qml:114-122; Config.qml:119-124,
    `automatic: true` gives contentTransparency 0.9 even with transparency disabled), so the hack is exact for the default
    "hug" bar. It is **wrong** with `bar.showBackground: false` or transparency enabled. **S.**
  - E5 exact without a general layer: a `CustomDrawNode` that draws the rounded-rect or pie SDF × (1 − text-texture alpha). This
    requires exposing the per-string texture that `CairoTextRenderer` already caches (cairo_text_renderer.h:166-200 are private).
    **M.**
  - E10: draw each pill in the pre-composited opaque colour (secondaryContainer@0.4 over the group background). This is exact
    when the backdrop is opaque, and overlaps become invisible. **S.**

### G2. Layer effects: Gaussian blur, brightness, colorization. Closes E9 and the colour part of E11 and E12. Size: **M** on top of G1

- **Change:** composite options in `LayerEffect`: `blurRadius` (two-pass via the existing `drawFramebufferBlur`,
  gles_render_backend.cpp:641-642, needs a scratch FBO as in blur_cache.cpp:47-55), `brightness`, `colorization`,
  `colorizationColor` as uniforms in the G1 composite program.
- **Files:** G1 composite program, `render_context.cpp`, `render_styles.h`.
- **Why M:** the blur infrastructure exists. The cost is an extra FBO, padding the layer bounds by `blurMax` (32 px) so edges
  do not clip, and replicating MultiEffect's blur scaling (`blur` 0..1 × `blurMax`).

### G3. Shape clip (rounded-rect SDF clip). Alternative route for E6 and the ripple; cheaper than G1 for clipping only. Size: **M**

- **Change:** each node may carry a world-space rounded-rect clip (axis-aligned rect + radius), propagated like the scissor.
  The rect, image and glyph fragment shaders multiply coverage by the clip SDF coverage.
- **Files:** `node.h` (`setClipShape`), `render_context.cpp` (propagate alongside `clipLeft…`), `rect_program.cpp`,
  `image_program.cpp`, `glyph_program.cpp` (+ text path through `GlyphProgram`), `render_backend.h` draw structs.
- **Why M:** three shaders and one traversal change, but no new targets. It also enables the "draw numbers twice, the second
  pass clipped to the active pill" trick for E11 without a mask layer.

### G4. Ripple: radial-gradient fill or a dedicated ripple node. Closes E7, and E6 for RippleButton when combined. Size: **S** (radial) / **S-M** (ripple node)

- **Option A (S):** `FillMode::RadialGradient` (centre + radius + the existing 4 stops) in `render_styles.h` and the
  `gradient_fill` branch of rect_program.cpp:251-269. The clip still needs G1 or G3.
- **Option B (S-M, recommended):** a `RippleNode : CustomDrawNode` with its own `RenderExtension` program. One shader draws the
  button's rounded-rect background **and** a soft-edged circle clipped by the same SDF. This removes the clip dependency for
  every RippleButton in the bar (LeftSidebarButton, right indicators button, 6 UtilButtons, tray overflow, tray menu entries).
  Files: new `lib/render/programs/ripple_program.{h,cpp}`, `lib/render/scene/ripple_node.h`, and a `lib/ui/controls` button variant.

### G5. Cubic-bezier and sine easing. Closes E22, E23. Size: **S**

- **Change:** make `Easing` able to carry a curve: add `Easing::Bezier` plus a control-point array of up to 3 cubic segments
  (Appearance's `emphasized` has 12 values = 3 segments; Appearance.qml:256). Add a solver (Newton + bisection on x) and
  piecewise segment selection, plus `InSine`/`OutSine`. Keep an implicit conversion so existing `Easing::EaseOutCubic` call sites
  compile.
- **Files:** `lib/render/animation/animation.h` (type), `animation.cpp` (`applyEasing`), `animation_manager.{h,cpp}` (signature stays
  the same if `Easing` becomes a small value type).
- **Why S:** pure math, about 150 LOC, unit-testable, no GL. Overshoot values (> 1) already pass through: setters take raw floats.

### G6. Font variation axes. Closes E19 and, with a font asset, E21; enables E20 (not needed). Size: **S**

- **Change:** add `std::string variations` (Pango syntax, e.g. `"FILL=1,opsz=20,wght=450"`) to `TextFont`. Call
  `pango_font_description_set_variations` next to cairo_text_renderer.cpp:403-405. Include it in the cache hash
  (cairo_text_renderer.cpp:82) and the metrics key. Add `TextNode::setFontVariations`.
- **Files:** `lib/render/core/renderer.h` (TextFont), `lib/render/scene/text_node.h`, `lib/render/text/cairo_text_renderer.{h,cpp}`,
  `lib/ui/controls/label.*` passthrough.
- **Why S:** about 40 LOC. Pango 1.58.2 is installed (pkg-config), and `set_variations` exists since 1.42. Also ship
  or locate the Material Symbols Rounded variable font and register it via `text::registerFontFile` (font_registry.h:13).

### G7. Pie mode for RingProgram. Closes E4. Size: **S**

- **Change:** `RingStyle.pie` (bool) + `strokeWidth`. In the fragment shader: track = full disc. Fill = sector
  (distance = max(r − R, angular edge distances)), dilated by `strokeWidth/2` to reproduce the round-cap/round-join outline of
  the QML ShapePath.
- **Files:** `render_styles.h:143-149`, `ring_program.cpp:37-84` (+ uniform), `ring_node.h:9-18`, `lib/ui/controls/ring.h`.

### G8. Image colour ops: MultiEffect colorization/brightness and ColorOverlay. Closes E12 (colour part), E15. Size: **S**

- **Change:** `colorization` (0..1), `colorizationColor`, `brightness`, `overlayColor` uniforms in image_program.cpp's
  fragment shader (next to lines 121-129) and in `RenderImageDraw`/`ImageNode`. The circle crop already exists (`radius`).
- **Why S:** shader math only. Note that Qt's exact MultiEffect colorization formula must be read from Qt sources: **UNDETERMINED**.

### G9. Tooltip restyle (E36). Size: **S-?**

Expose colour, radius and the size-grow animation on `TooltipManager`. Effort is UNDETERMINED until its style source is read.

### G10. Hinting option (E42). Size: **S** (optional)

Per-`TextFont` hint style (`cairo_font_options_set_hint_style`) at cairo_text_renderer.cpp:282-289.

### G11. Hyprland global shortcuts (E40). Size: **M**, not visual

A `hyprland_global_shortcuts_manager_v1` client next to `src/shell/wayland/hyprland/focus_grab_service.*`, or a decision to rely on
IPC (src/ipc) bound from Hyprland keybinds.

---

## 3. Widget-by-widget effect needs

Interpretation of "11 bar widgets" (BarContent.qml order): (1) LeftSidebarButton, (2) ActiveWindow, (3) Resources,
(4) Media, (5) Workspaces, (6) ClockWidget, (7) UtilButtons, (8) BatteryIndicator, (9) the right-sidebar indicator
button (BarContent.qml:227-318 with Revealers, NotificationUnreadCount, HyprlandXkbIndicator, network/bluetooth symbols),
(10) WeatherBar, (11) ScrollHint (×2). Bar chrome is listed separately. The 4 popups are the StyledPopup subclasses
Battery, Clock, Resources and Weather.

Gaps column: which of G1-G8 the widget needs (✓ = everything needed is already SUPPORTED).

| Widget | Files (lines) | Effects used | Gaps |
|---|---|---|---|
| Bar chrome (Bar, BarContent bg, BarGroup, RoundCorner, VerticalBarSeparator) | Bar.qml (261), BarContent.qml:12-48, BarGroup.qml (41), RoundCorner.qml (80) | E1, E2, E3, E14 (floating style), E22 (auto-hide slide), E28, E33, E34, E39, E40 | G5; G11 (non-visual) |
| 1. LeftSidebarButton | LeftSidebarButton.qml (83) + RippleButton + CustomIcon | E6, E7, E8, E16, E17 (SVG), E22, E24, E25 (ping dot), E32, E33 | G4 (+G3 or G1 if option A), G5 |
| 2. ActiveWindow | ActiveWindow.qml (52) | E18 (elide, 2 lines, -4 spacing), E19 (wght 450), E41 | G6 (wght 450 only; a FontWeight cast also works) |
| 3. Resources (+Resource ×3) | Resources.qml (53), Resource.qml (92), ClippedFilledCircularProgress.qml (98) | E4, **E5** (icon knockout), E13, E18 (TextMetrics), E19/E21 (FILL=1, DemiBold), E22 (overshoot on x and width), E25, E28, E29, E33 | **G1**, G5, G6, G7 |
| 4. Media | Media.qml (89) | E4, **E5**, E13, E18 (elide), E19/E21 (FILL=1), E33 (5 buttons) | **G1**, G6, G7 |
| 5. Workspaces | Workspaces.qml (441) + WorkspaceModel + AnimatedTabIndexPair + MaskMultiEffect + Colorizer + StateOverlay + FadeLoader + AppIcon + Box | E1, **E9**, **E10**, **E11**, **E12**, **E13 (nested)**, E17, E18, E22 (overshoot ×9), E23 (OutSine trailing pill), E24, E25, E27, E31, E32, E33, E34 | **G1 (nested) + G2**, G5, G8 (or the S-size hacks in G1) |
| 6. ClockWidget | ClockWidget.qml (49) | E18, E33 (hover) | ✓ |
| 7. UtilButtons (×6 CircleUtilButton) | UtilButtons.qml (158), CircleUtilButton.qml (15) | E6, E7, E8, E19/E21 (FILL 0/1), E24, E32, E33 | G4, G5, G6 |
| 8. BatteryIndicator | BatteryIndicator.qml (63), ClippedProgressBar.qml (101) | **E5**, **E6** (rounded fill clip), E13, E18, E19/E21 (bolt FILL=1) | **G1** (or G3 for E6 + the G1 alternative for E5), G6 |
| 9. Right indicators button | BarContent.qml:227-318, NotificationUnreadCount.qml (38), HyprlandXkbIndicator.qml (34) | E6, E7, E8 (xkb `animateChange`), E21 (5+ symbols), E22 (Revealer emphasizedDecel), E23 (In/OutSine in animateChange), E24 (colText), E30, E1 (badge) | G4, G5, G6 |
| 10. WeatherBar | WeatherBar.qml (56) | E18, E21, E33 | G6 (FILL 0 only, so optional) |
| 11. ScrollHint (×2) | ScrollHint.qml (60) + Revealer + PopupToolTip | E21 (3 symbols, -5 spacing), E22 (Revealer), E30, E36 (500 ms delay), E41 | G5, G9 |
| SysTray | SysTray.qml (157), SysTrayItem.qml (106), SysTrayMenu.qml (262), SysTrayMenuEntry.qml (126), StyledRadioButton.qml (88) | E6/E7 (overflow button, menu entries), E26 (chevron rotation), E17 (async, mipmap), E15 (monochrome), E36, E38, E37 (overflow popup), E14, E2, E25, E22 (12-point emphasized resize), E30 | G4, G5, G8, G9 |
| BatteryPopup | BatteryPopup.qml (72) + StyledPopup/HeaderRow/ValueRow | E37, E14, E2, E1, E18, E19/E21 (FILL 0 + DemiBold) | G6 (DemiBold already works via weight) |
| ClockWidgetPopup | ClockWidgetPopup.qml (70) | same as above + E18 wrap | G6 |
| ResourcesPopup | ResourcesPopup.qml (94) | same as above | G6 |
| WeatherPopup | WeatherPopup.qml (115), WeatherCard.qml (44) | same + E41 (2-col uniform grid, -10 spacing) | G6 |

Observation: all 4 popups are SUPPORTED except icon font axes. They are the cheapest end-to-end validation of
layer-shell overlay, shadow and border.

---

## 4. Recommendation

### Spike target: **Resources** (`Resources.qml` + `Resource.qml` ×3 + `ResourcesPopup.qml`)

Why this one:

- **It exercises the hardest primitive (G1, alpha-mask knockout)** plus three of the four S-size gaps (G5 overshoot
  bezier, G6 FILL axis + DemiBold, G7 pie) in about 240 lines of QML.
- **It is always visible on any machine.** Battery needs a laptop, Media needs a player, and Workspaces' hard effects need a special
  workspace. Its data source (CPU/RAM/swap from /proc) is trivial and deterministic for screenshot diffs.
- **It also covers supported-but-unproven paths:** rect clip during a slide (E29/E28), animated implicit width
  (E30), and a hover popup on an Overlay layer surface with shadow and border (E37/E14/E2).
- Its knockout is the **inverted** case and needs **no nested layers**, so G1 can be built at **M**, not L.
- After it lands, Battery needs only a rounded fill clip (G1 mask with a rounded-rect source, or G3) and Media needs nothing new.

Workspaces is the hardest widget overall (nested layers, blur, colorize-with-mask). Use it as **spike #2** to decide between
full G1+G2 (L) and the documented cheap approximations.

### Minimal primitives to build first (in order)

1. **G5: cubic-bezier + sine easing** (S). Pure math and no risk; affects about 40 animations bar-wide.
2. **G6: Pango font variations + Material Symbols font registration** (S). Unblocks every icon in the bar and popups.
3. **G7: pie mode in RingProgram** (S).
4. **G1: offscreen layer + mask composite, non-nested** (M). The go/no-go risk item: validate FBO sizing at fractional
   scale, the y-flip, and composite AA against the QML screenshot.

Deferred until spike #2 or later: G2 blur and colorize (Workspaces), G4 ripple node (all RippleButtons; can start in parallel,
independent of G1), G8 image colour ops, G9 tooltip restyle, G10 hinting, G11 global shortcuts.

---

## 5. Cross-process state touched by the bar

`R` = read/bind, `W` = write, `RW` = toggle, `L` = listens to a change signal.

### 5.1 `GlobalStates` (reference/end4/GlobalStates.qml)

| file:line | key | access |
|---|---|---|
| Bar.qml:28 | `barOpen`, `screenLocked` | R (bar loader active) |
| Bar.qml:43-46 | `superDown` (`onSuperDownChanged`) | L + R |
| Bar.qml:222, 226, 230 | `barOpen` | W (IPC toggle/close/open) |
| Bar.qml:239, 248, 257 | `barOpen` | W (GlobalShortcut toggle/open/close) |
| BarContent.qml:64 | `osdBrightnessOpen` | W (= false on moved away) |
| BarContent.qml:67 | `sidebarLeftOpen` | RW |
| BarContent.qml:146 | `overviewOpen` | RW (right-click on workspaces) |
| BarContent.qml:164 | `sidebarRightOpen` | RW (click on clock group) |
| BarContent.qml:204 | `osdVolumeOpen` | W (= false) |
| BarContent.qml:207 | `sidebarRightOpen` | RW |
| BarContent.qml:244 | `sidebarRightOpen` | R (button `toggled`) |
| BarContent.qml:252 | `sidebarRightOpen` | RW |
| LeftSidebarButton.qml:26 | `sidebarLeftOpen` | R (`toggled`) |
| LeftSidebarButton.qml:29 | `sidebarLeftOpen` | RW |
| LeftSidebarButton.qml:35, 43 | `sidebarLeftOpen` | R (suppress ping) |
| LeftSidebarButton.qml:49-51 | `sidebarLeftOpen` (`onSidebarLeftOpenChanged`) | L |
| Media.qml:40 | `mediaControlsOpen` | RW |
| UtilButtons.qml:76 | `oskOpen` | RW |
| Workspaces.qml:68 | `overviewOpen` | RW |
| Workspaces.qml:332-342 | `superDown` (`onSuperDownChanged`, read at 336) | L + R |
| Workspaces.qml:343-345 | `superReleaseMightTrigger` (`onSuperReleaseMightTriggerChanged`) | L |
| Workspaces.qml:376 | `screenLocked` | R |

Related but not `GlobalStates`: `GlobalFocusGrab.addPersistent/removePersistent(barRoot)` at Bar.qml:80, 83. This is a
focus-grab registry method that only happens to contain the word "Persistent".

### 5.2 `Config.options` (all reads unless marked W)

| file:line | key(s) |
|---|---|
| Bar.qml:15 | `bar.showBackground` |
| Bar.qml:21 | `bar.screenList` |
| Bar.qml:36, 45 | `bar.autoHide.showWhenPressingSuper.delay`, `.enable` |
| Bar.qml:56-57 | `bar.autoHide.enable`, `bar.autoHide.pushWindows`, `bar.cornerStyle` |
| Bar.qml:67-68, 126, 158, 186, 196-197, 205 | `bar.bottom` |
| Bar.qml:74-75, 91-92, 114-115 | `interactions.deadPixelWorkaround.enable` |
| Bar.qml:99-100 | `bar.autoHide.hoverRegionWidth` |
| Bar.qml:113, 139 | `bar.autoHide.enable` |
| Bar.qml:154 | `bar.cornerStyle` |
| BarContent.qml:30 | `bar.showBackground`, `bar.cornerStyle`, `bar.floatStyleShadow` |
| BarContent.qml:42, 45-46 | `bar.cornerStyle` |
| BarContent.qml:44 | `bar.showBackground` |
| BarContent.qml:128, 154 | `bar.borderless` |
| BarContent.qml:172, 178 | `bar.verbose` |
| BarContent.qml:324 | `bar.bottom` |
| BarContent.qml:335 | `bar.weather.enable` |
| BarGroup.qml:22 | `bar.borderless` |
| BatteryIndicator.qml:9 | `bar.borderless` |
| BatteryIndicator.qml:14 | `battery.low` |
| BatteryIndicator.qml:19 | `bar.tooltips.clickToShow` |
| ClockWidget.qml:9, 10, 43 | `bar.borderless`, `bar.verbose`, `bar.tooltips.clickToShow` |
| LeftSidebarButton.qml:12-14 | `policies.ai`, `sidebar.translator.enable`, `policies.weeb` |
| LeftSidebarButton.qml:60 | `bar.topLeftIcon` |
| Media.qml:14, 24, 76 | `bar.borderless`, `resources.updateInterval`, `bar.verbose` |
| NotificationUnreadCount.qml:8 | `bar.indicators.notifications.showUnreadCount` |
| Resources.qml:8, 12 | `bar.borderless`, `bar.tooltips.clickToShow` |
| Resources.qml:25, 35, 45 | `bar.resources.memoryWarningThreshold`, `.swapWarningThreshold`, `.cpuWarningThreshold` |
| Resources.qml:31, 41 | `bar.resources.alwaysShowSwap`, `bar.resources.alwaysShowCpu` |
| StyledPopup.qml:22-25, 38, 45 | `bar.vertical`, `bar.bottom` |
| SysTrayItem.qml:56-61 | `bar.vertical`, `bar.bottom` |
| SysTrayItem.qml:73, 81 | `tray.monochromeIcons` |
| SysTrayItem.qml:103 | `bar.bottom`, `bar.vertical` |
| SysTrayMenu.qml:69-71 | `bar.vertical`, `bar.bottom` |
| **SysTrayMenu.qml:190 → W** | `tray.pinnedItems` (via `TrayService.togglePin`, which writes at services/TrayService.qml:31 (`push`) and :34 (reassign)) |
| SysTrayMenu.qml:209 | `tray.pinnedItems` (indirect read via `TrayService.isPinned`) |
| UtilButtons.qml:13 | `bar.borderless` |
| UtilButtons.qml:24-25, 40-41, 56-57, 72-73, 88-89, 104-105, 126-127 | `bar.utilButtons.showScreenSnip`, `.showScreenRecord`, `.showColorPicker`, `.showKeyboardToggle`, `.showMicToggle`, `.showDarkModeToggle`, `.showPerformanceProfileToggle` |
| Workspaces.qml:23 | `bar.vertical` |
| Workspaces.qml:224, 264, 266, 378 | `bar.workspaces.showAppIcons` |
| Workspaces.qml:260 | `bar.workspaces.monochromeIcons` |
| Workspaces.qml:325, 334 | `bar.autoHide.showWhenPressingSuper.delay`, `.enable` |
| Workspaces.qml:378 | `bar.workspaces.alwaysShowNumbers` |
| Workspaces.qml:399 | `bar.workspaces.useNerdFont` |
| Workspaces.qml:402 | `bar.workspaces.numberMap` |
| weather/WeatherBar.qml:17 | `bar.tooltips.clickToShow` |
| common/models/WorkspaceModel.qml:16 | `bar.workspaces.shown` |
| common/Appearance.qml:21, 23 | `background.wallpaperPath`, `background.thumbnailPath` (wallpaper colour quantizer → auto transparency) |
| common/Appearance.qml:34-35 | `appearance.transparency.enable`, `.automatic`, `.backgroundTransparency`, `.contentTransparency` |
| common/Appearance.qml:114 | `appearance.extraBackgroundTint` |
| common/Appearance.qml:216-223 | `appearance.fonts.main`, `.numbers`, `.title`, `.iconNerd`, `.monospace`, `.reading`, `.expressive` |
| common/Appearance.qml:389, 409 | `bar.cornerStyle` (barHeight, verticalBarWidth) |
| common/Appearance.qml:391 | `bar.verbose` (barCenterSideModuleWidth) |

Indirect reads through services the bar calls (outside strict scope; listed because they cross the same boundary):
services/TrayService.qml:11-15, 23 (`tray.filterPassive`, `tray.pinnedItems`, `tray.invertPinnedItems`, `tray.showItemId`).
These sources were found by grep but **their keys were not inspected**: Battery, Audio, DateTime, ResourceUsage,
HyprlandXkb, MprisController, Weather and Brightness each read `Config.options`.

### 5.3 `Persistent`

**No read or write of `Persistent` anywhere in the bar's transitive QML closure** (grep over all in-scope files). Indirect
only: LeftSidebarButton.qml:32-46 connects to `Ai.responseFinished` and `Booru.responseFinished`. Those services keep
state in `Persistent.states.ai.*` (services/Ai.qml:53, 299, 499, 530) and `Persistent.states.booru.provider`
(services/Booru.qml:275, 287), but the bar only listens to their signals.

---

## 6. Open questions (UNDETERMINED)

1. Is the Material Symbols Rounded variable font installed or shippable? It is not in the repo. Does Pango/HarfBuzz ligature
   shaping through `CairoTextRenderer` produce the icon glyphs? It needs a runtime check.
2. Does Pango auto-apply `opsz` from the font size, or must it be set via variations (G6)?
3. Exact Qt MultiEffect colorization, brightness and blur formulas (for G2 and G8 parity).
4. Visual parity of the engine's smoothstep shadow (`softness`) vs Qt `RectangularShadow` (blur 9, spread 1).
5. `Flex` with a negative gap (`setGap(-4)`): no clamp in the setter; measure/arrange behaviour not verified.
6. `TooltipManager` styling hooks (colours, radius, grow animation): not read.
7. `src/shell/render/screen_corner_node.*` (likely an existing RoundCorner analogue) was not inspected; E3 relies on the
   rect shader alone.
