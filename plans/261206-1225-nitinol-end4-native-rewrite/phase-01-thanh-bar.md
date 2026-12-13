---
phase: 1
title: "Thanh bar"
status: in-progress
priority: P1
effort: "tính lại ở 1.0 (reports/phase-01-scout.md): đường găng 38-58 ngày làm việc, tuần tự cả nhánh B và 1.4 thì 66-90; ước lượng thô ban đầu 5-7 tuần"
dependencies: [0]
---

# Phase 1: Thanh bar

<!-- Updated: Red Team Session 1 - bỏ thư viện hình khối khỏi giai đoạn này; thêm mặt nạ/font/easing, ghi cấu hình, cầu nối trạng thái, đa ngôn ngữ, tên lớp quickshell:* -->

## Goal

Thanh bar ngang của end-4 chạy bằng `nitinol` trên phiên thật, đạt so sánh với ảnh chuẩn, thay bar của `qs` mà không làm hỏng panel nào còn ở shell cũ. Giai đoạn này chứng minh trọn kiến trúc và tạo ra "công thức port một panel" cho mọi giai đoạn sau.

## Context

- Nguồn: `II/modules/ii/bar/` (3.110 dòng, 29 file) và các widget `II/modules/common/widgets` mà chúng dùng.
- Đầu vào từ giai đoạn 0: `ShellUi`, lớp mặt nạ, trục font, bezier, cầu nối Rust, `tokens.h`, mặc định cấu hình, ảnh chuẩn, `legacy-sync`, `just deploy`.
- `verticalBar` thuộc giai đoạn 2.

## Key insights

- Bar không dùng thư viện hình khối Material: không file nào trong `II/modules/ii/bar` tham chiếu `MaterialShape`, `Shape` hay `Canvas`. Góc lõm làm bằng shader chữ nhật sẵn có (`invertFill` trong `lib/render/core/render_styles.h`).
- Thứ bar cần ở engine là mặt nạ alpha và mặt nạ đảo (`ClippedProgressBar.qml`, `ClippedFilledCircularProgress.qml`, `RippleButton.qml`), blur trên lớp ngoài màn hình (`Workspaces.qml:87`), font biến thiên (`MaterialSymbol.qml:15-19`) và đường cong bezier (`Appearance.qml:252-263`).
- Bar điều khiển panel khác qua singleton `GlobalStates` trong cùng tiến trình (`BarContent.qml:67,146,164,207,252`, `Media.qml:40`, `UtilButtons.qml:76`, `Workspaces.qml:68`). Khi bar sang `nitinol`, cần cầu nối sang `qs`.
- Hiệu ứng mờ và trượt của mọi lớp đến từ quy tắc Hyprland khớp tên `quickshell:*` (`~/.config/hypr/hyprland/rules.lua:136-166`).
- Bar ghi cấu hình (ghim tray tại `II/services/TrayService.qml:34`), nên phần ghi `config.json` phải có từ giai đoạn này.
- `qs` ghi lại toàn bộ `config.json` mỗi khi cấu hình đổi (`II/modules/common/Config.qml:55-70`); trong thời gian song hành có hai bên ghi.

## Quyết định thiết kế

| Chủ đề | Quyết định |
|---|---|
| Engine | Làm lại cho sạch ba thứ đã thử ở 0.5: lớp ngoài màn hình có mặt nạ và blur, trục font biến thiên, bezier. Đây là thay đổi trong `lib/`, có test riêng |
| Icon | Bảng mã Material Symbols trong `src/ii/kit/material_symbol.*`; không dùng bảng Tabler của engine |
| Kit | `src/ii/kit/`: widget riêng của end-4. Màu lấy từ `ii::Appearance`, không lấy vai trò màu mặc định của engine |
| Bar | `src/ii/bar/`, cài đặt qua `ShellUi`; nhận dịch vụ qua hàm truy cập `BarServices` của `Application` |
| Tên lớp | Mỗi bề mặt dùng đúng chuỗi namespace của end-4 (`quickshell:bar`, `quickshell:popup`, ...). Kiểm bằng `hyprctl layers` |
| Phím tắt | Đăng ký `hyprland-global-shortcuts-v1` với app id `quickshell` và tên y hệt bản gốc cho các phím thuộc panel đã chuyển. Không sửa cấu hình Hyprland ở giai đoạn này. Bước 1.0 kiểm chứng Hyprland có chấp nhận khi panel tương ứng đã gỡ khỏi `ii-legacy`; nếu không, phương án dự phòng là `hl.unbind` rồi gán lại trong `custom/keybinds.lua` (kiểm API có tồn tại trong Hyprland 0.57) |
| IPC cũ | Mẩu chuyển tiếp trong `ii-legacy` giữ `IpcHandler` của panel đã chuyển, nên các lệnh `qs -c $qsConfig ipc call bar ...` trong `keybinds.lua` vẫn chạy |
| Cầu nối trạng thái | `src/ii/legacy_panel_proxy.*`: nút trên bar gọi `qs -c ii-legacy ipc call <target> toggle` cho panel chưa chuyển (`sidebarLeft`, `sidebarRight`, `mediaControls`, `osk`, `search`). Chiều ngược lại: bản vá `GlobalStates.qml` trong `ii-legacy` đẩy `screenLocked`, trạng thái sidebar, overview, `superDown` sang `nitinol msg` |
| Khi khóa | `nitinol` ẩn mọi bề mặt của mình khi nhận `screenLocked` từ `qs` |
| Cấu hình | Module `config` trong `nitinol-services`: đọc, theo dõi (chịu được file bị thay thế), và ghi nguyên tử giữ nguyên khóa lạ. Mặc định từ `reference/end4/defaults/config.json` |
| Trạng thái | Module `persistent`: tương đương `II/modules/common/Persistent.qml` (states.json), giữ định dạng |
| Màu | Module `theme` đọc file màu do `matugen` sinh; `ii::Appearance` tính các màu dẫn xuất (port `ColorUtils.mix`, `transparentize`, `solveOverlayColor`) |
| Thời tiết | Module `weather` gọi `wttr.in` như `II/services/Weather.qml:84`; thêm tên miền này vào danh sách cho phép. Không dùng `WeatherService` của Noctalia |
| Ánh sáng đêm | Module `hyprsunset` (tương đương `II/services/Hyprsunset.qml`); không dùng `GammaService` của Noctalia để tránh hai bên cùng giữ gamma |
| Đa ngôn ngữ | Nạp 15 file trong `II/translations/` qua `lib/i18n`; mọi chuỗi giao diện đi qua hàm dịch ngay từ widget đầu tiên |
| Dịch vụ C++ dùng tạm | Pin, âm thanh, tray, MPRIS, tài nguyên hệ thống, Hyprland: dùng dịch vụ Noctalia nguyên trạng; việc thay bằng Rust thuộc giai đoạn 9 |

### Chốt sau khảo sát 1.0 (2026-12-10)

Chọn theo khuyến nghị của `reports/phase-01-scout.md` mục 7; bạn có thể đổi lại.

1. Bỏ module `persistent` khỏi giai đoạn này vì bar không đọc hay ghi `Persistent`.
2. Không xây module `hyprsunset`: `qs` vẫn giữ gamma, `nitinol` gọi IPC `brightness` của `qs` và nhận `gamma` qua cầu nối trạng thái.
3. `Battery` và `HyprlandXkb` tiếp tục chạy trong stub của `ii-legacy`.
4. Đầu 1.4 kiểm focus grab giữa hai tiến trình trước khi viết `legacy_panel_proxy`.
5. Ước lượng ở mục 5 của báo cáo khảo sát là mốc để so "vượt gấp đôi".
6. Bỏ chấm báo của nút sidebar trái (sự kiện `Ai`/`Booru`), vì chat AI ở sidebar trái nằm ngoài phạm vi.

Focus grab (thử trong VM ngày 2026-12-10, 3 lần): khi một panel của `qs` đang giữ grab, cú bấm đầu tiên lên client khác chỉ làm `qs` đóng panel, client kia không nhận được nút nhấn; cú thứ hai mới tới. `nitinol` không thể tự thêm bề mặt của mình vào grab của `qs` vì đối tượng Wayland thuộc từng kết nối. Quyết định: `legacy_panel_proxy` gọi `open`/`close` tường minh theo trạng thái panel do bản vá `GlobalStates` đẩy sang, không gọi `toggle`. Chấp nhận khác biệt nhỏ: khi một panel `qs` đang mở, bấm một nút khác trên bar cần hai lần; hết khi các panel đó chuyển sang `nitinol`.

Cảnh báo "main loop spin": không phải vòng quay liên tục. Lượt chạy 951 giây chỉ có 9 cảnh báo; đo lúc rảnh 10 giây được 2,32 % CPU; chạy 22 giây trong phiên Wayland ảo không có cảnh báo nào. Đọc mã: `LockKeysService` bỏ phiếu 0 khi đến hạn làm mới rồi lùi hạn 200 ms, `SystemBus` xóa cờ chờ trước khi xử lý. Cảnh báo lấy mẫu lại từng nguồn sau khi phát hiện, nên tên nguồn có thể chỉ là nguồn vừa đến hạn. Không sửa; xem lại nếu đo được CPU cao lúc rảnh ở 1.5.

## File inventory

| File | Hành động | Test |
|---|---|---|
| `lib/render/scene/layer_node.*`, `lib/render/programs/layer_composite_program.*`, `lib/render/programs/ring_program.cpp` | lớp ngoài màn hình, mặt nạ, blur đã có trên `main`; còn: quạt tiến độ 0, bóng tham số hóa, gợn sóng tỏa tròn, độ trộn/độ sáng (xem báo cáo 1.0, mục 1.1) | test render |
| `lib/render/text/cairo_text_renderer.*` | sửa: trục biến thiên + khóa cache | test đo chữ |
| `lib/render/animation/*` hoặc `src/ii/kit/anim.*` | tạo: bezier nhiều đoạn | test nội suy |
| `src/ii/kit/{appearance,styled_text,material_symbol,ripple_button,bar_group,popup,tooltip,clipped_progress,circular_progress,round_corner}.{h,cpp}` | tạo | test layout |
| `src/ii/bar/bar_panel.*`, `workspaces.*`, `systray.*`, `systray_menu.*` | tạo | ảnh chuẩn + test trạng thái |
| `src/ii/bar/{clock,battery,resources,active_window,media,xkb,notif_count,util_buttons,weather,left_sidebar_button}.*` | tạo | test dữ liệu + ảnh |
| `src/ii/bar/popups/{battery,clock,resources,weather}.*` | tạo | ảnh chuẩn |
| `src/ii/legacy_panel_proxy.*` | tạo | test tích hợp với `qs` trong compositor lồng |
| `protocols/hyprland-global-shortcuts-v1.xml`, `src/shell/wayland/hyprland/global_shortcuts.*` | thêm/tạo | test trong compositor lồng |
| `core/nitinol-services/src/{config,theme,weather}/` (`persistent`, `hyprsunset`: chờ quyết định, báo cáo 1.0 mục 2.2 và 2.4) | tạo | `cargo test` |
| `core/nitinol-core/src/bridge/{config,theme,weather}.rs` (cùng ghi chú) | tạo | test tích hợp |
| `src/core_bridge/*_store.{h,cpp}` | tạo | test tích hợp |
| `tools/legacy-patches/globalstates-push.patch` | sửa: đã có 4 khóa; thêm `superReleaseMightTrigger`, số thông báo chưa đọc/im lặng, gamma. `bar-stub.qml` không cần: `legacy-sync.sh` sinh `NitinolStubBar.qml` (giữ IPC, không có phím) | chạy `legacy-sync` |
| `src/ii/panels.tsv` | sửa: thêm `Bar` | - |
| `docs/PORTING.md` | sửa: bảng QML → C++, công thức port | - |

Kích thước từng mục được ước lượng lại ở bước 1.0, sau khi có số liệu từ 0.5.

## Tasks & Steps

### 1.0 Khảo sát riêng của giai đoạn

- [x] Đọc toàn bộ 29 file bar và các widget dùng chung chúng import; hoàn tất bảng "hiệu ứng QML → khả năng engine" bắt đầu ở 0.5.
- [x] Liệt kê mọi chỗ bar đọc/ghi `GlobalStates`, `Config`, `Persistent`.
- [x] Kiểm chứng đăng ký phím với app id `quickshell` khi `qs` đang chạy; ghi kết quả.
- [x] Liệt kê trường dữ liệu bar cần ở mỗi dịch vụ C++ và trường nào còn thiếu.
- [x] Ước lượng lại giai đoạn; ghi `reports/phase-01-scout.md`.

Kết quả 1.0 (chi tiết ở `reports/phase-01-scout.md`; các mục dưới cần người quyết trước khi vào 1.1/1.2/1.4):

- Phím: Hyprland 0.57.2 không báo lỗi khi trùng `quickshell:barToggle` và gửi sự kiện cho mọi client đăng ký. `ii-legacy` phải thôi đăng ký (stub sinh sẵn đã không có `GlobalShortcut`). `hl.unbind` có, chưa cần. `workspaceNumber` thuộc `GlobalStates.qml` và chỉ `qs` đăng ký; cầu nối `GlobalStates` phải đẩy trạng thái giữ SUPER sang `nitinol`. Không đăng ký trùng tên giữa hai tiến trình: lỗi `already_taken` là lỗi Wayland gây ngắt kết nối.
- Engine: `LayerNode` (mặt nạ, mặt nạ đảo, blur), trục font biến thiên, `bezierSpline` đã ở `main`; 1.1 chỉ còn các khoảng cách nêu ở báo cáo (mục 1.1).
- Bar không đọc/ghi `Persistent`; module `persistent` chưa cần cho giai đoạn này.
- Bar ghi `config.json` ở `tray.pinnedItems` và (qua `HyprlandXkb`) `osk.layout`. Gỡ Bar khỏi `ii-legacy` làm `Battery` (thông báo pin, tự ngủ) và `HyprlandXkb` ngừng chạy khi không khóa màn hình.
- Cầu nối cần thêm: `superReleaseMightTrigger`, số thông báo chưa đọc/im lặng, `Hyprsunset.gamma`; lệnh `nitinol msg state set` chưa tồn tại phía `nitinol`. Rủi ro mới: focus grab xuyên tiến trình giữa bar `nitinol` và panel `qs`.
- Ước lượng lại: 1.1 3-5 ngày, 1.2 12-18 (song song), 1.3 25-40, 1.4 7-10 (song song), 1.5 3-5 + 3 ngày dùng thật, 1.6 2-3.

### 1.1 Nhánh A: engine (C++)

- [x] Lớp ngoài màn hình + mặt nạ + blur, bản sạch (đã ở `main` từ giai đoạn 0; thêm `LayerNode::setBrightness`).
- [x] Trục font biến thiên, bản sạch (đã ở `main`; `ii::kit::MaterialSymbol` dùng nó).
- [x] Bezier (đã ở `main`).
- [x] Quạt tiến độ 0: vẽ vạch bán kính như Qt (`ring_program.cpp`, `tests/ring_node_test.cpp`).
- [x] Bóng tham số hóa: `BoxShadowNode` (blur, lệch, spread, bo góc), `tests/box_shadow_node_test.cpp`.
- [x] Gợn sóng tỏa tròn: `RippleNode` + `RippleProgram` ở `lib/`, mô hình thời gian `ii::kit::RippleModel` (`tests/ripple_*_test.cpp`, `tests/ii_ripple_model_test.cpp`).
- [x] Độ trộn và độ sáng: `colorizeAppIcon(..., mix)` (và `ImageDecodeRequest::appIconMix`), `LayerNode::setBrightness`.
- [x] Độ nặng biểu tượng: Qt dùng `wght` 500 khi `variableAxes` không có `wght` (đo; giả thuyết 400 sai); `MaterialSymbol::kWeight`, `tests/ii_material_symbol_test.cpp`.

### 1.2 Nhánh B: lõi Rust (song song với A sau khi chốt file cầu nối)

- [x] Chốt các file `bridge/*.rs` trước (kiểu dữ liệu, hàm snapshot, mã sự kiện): đã chốt cho `config` (`bridge/config.rs`, kiểu chung trong `bridge/mod.rs`; cxxbridge chỉ đọc `mod.rs` nên kiểu `ConfigStatus/ConfigSnapshot` nằm ở đó). `theme` (`bridge/theme.rs`, `ThemeStatus/ThemeRole/ThemeSnapshot`) và `weather` (`bridge/weather.rs`, `WeatherStatus/WeatherData/WeatherSnapshot`) theo cùng mẫu.
- [x] `config`: đọc, theo dõi, ghi nguyên tử; test khứ hồi trên tệp mặc định sinh ra và trên tệp có khóa lạ; test hai bên cùng ghi.
- [x] `theme`, `weather` (không làm `persistent`, `hyprsunset`: xem "Chốt sau khảo sát 1.0"). `theme` đọc `~/.local/state/quickshell/user/generated/colors.json`, giữ bảng màu tốt cuối cùng khi file hỏng. `weather` tắt mặc định như end-4 (`bar.weather.enable`), chỉ gọi `wttr.in` và chỉ khi `shell.allowed_https_hosts` có tên miền này và không ở chế độ offline; GPS chưa hỗ trợ (dùng `city`, như nhánh dự phòng của `Weather.qml`).

### 1.3 Nhánh C: kit, đa ngôn ngữ, bar

- [x] `ii::Appearance` và nạp bản dịch (`src/ii/kit/appearance.*`, `translation.*`, `lib/i18n/source_catalog.*`; 14 file dịch, không phải 15).
- [ ] Kit theo danh sách chốt ở 1.0.
- [x] `bar_panel`: bề mặt, vùng dành riêng, nền, bóng, góc theo `bar.cornerStyle`, `bar.bottom`, `bar.borderless`, `bar.showBackground`, tự ẩn.
- [ ] Widget: clock → workspaces → active_window → battery → resources → media → xkb → notif_count → util_buttons → weather → left_sidebar_button.
  - Tiến độ: đã có battery, resources, media, xkb, notif_count dưới dạng node tự chứa (`src/ii/bar/{battery,resources,media,xkb,notif_count}.*`, nhận `Appearance&`, tùy chọn và nguồn dữ liệu; test `ii_bar_*`). Chưa nối vào các ô của `BarScene` (đợi nhánh clock/workspaces/active_window gộp), chưa so ảnh chuẩn, popup battery/resources là bước riêng (mỗi widget có sẵn `setOnHoverChanged`).
  - Progress: clock, workspaces and active_window are implemented and unit/GL tested (`p1/bar-widgets-a`); the other implemented widgets are listed above; util_buttons, weather and left_sidebar_button remain open. The super-held key and the overview toggle are wired to the legacy bridge (`p1/shortcuts`, see 1.4).
  - Khi nối media và resources, chủ sở hữu gọi `setPollingEnabled(false)` khi bar ẩn và bật lại khi hiện; mỗi widget có timer riêng. Bộ theo dõi MPRIS vẫn cần `MprisMedia::state()` khi dịch vụ báo đổi, kể cả lúc widget ẩn.
  - Tiến độ (`p1/bar-widgets-c`): đủ 11 widget đã nằm trong bar qua `BarWidgets`, đúng chỗ `BarContent.qml` đặt (trái: nút sidebar trái + active_window; giữa trái: resources, media; giữa: workspaces; giữa phải: clock, util_buttons, battery; phải: nhóm weather + nút sidebar phải chứa xkb và notif_count), theo các dạng rút gọn và tùy chọn trong `config.json`. Nguồn thật: UPower, SystemMonitorService, MprisService (`addChangeListener`), bố cục bàn phím của compositor, `LegacyState` (thông báo, sidebar mở), dịch vụ thời tiết Rust (thêm `WeatherStore::requestRefresh` cho chuột phải). Bar ẩn thì resources/media tắt polling (`BarPanel::setSceneVisibilityObserver`), bộ theo dõi MPRIS vẫn cập nhật mỗi lần dịch vụ báo đổi. Mới: `util_buttons`, `weather` (chỉ ô trên bar), `left_sidebar_button`, `right_sidebar_button`; test `ii_bar_{util_buttons,weather,left_sidebar_button,right_sidebar_button,widgets}`. Sửa lỗi cũ: con của ô trái/phải trong `BarScene` chưa từng được layout.
  - Còn mở: nút sidebar phải chưa có chỉ báo tắt tiếng, mạng, Bluetooth và hiệu ứng Revealer/màu; vùng chuột trái/phải (cuộn đổi độ sáng/âm lượng, bấm mở sidebar) và nhấn vào nhóm giữa phải chưa chuyển; nhiệt độ hiện `--°` khi chưa có dữ liệu (QML hiện 0); chưa so ảnh chuẩn, chưa kiểm trong phiên thật.
  - Cập nhật (`p1/bar-widgets-c`): nút sidebar phải nay luôn hiện biểu tượng mạng theo `Network.materialSymbol`, kể cả khi ẩn bố cục bàn phím và số thông báo. Khi bấm chuột phải vào ô thời tiết, thông báo làm mới chỉ hiện nếu thời tiết đang bật, ứng dụng không ở chế độ ngoại tuyến và dịch vụ nhận yêu cầu.
  - Giới hạn trước 1.5: khi các bản vá đẩy trạng thái còn tắt, hai nút sidebar và nút bàn phím ảo chỉ gửi `open`. Bấm lần nữa không đóng được, nút không đổi màu và số thông báo chưa đọc không hiện.
- [x] Bắt buộc trước 1.5: chuyển các chỉ báo còn lại bên phải (tắt tiếng loa, tắt mic, Bluetooth) và thao tác chuột ở hai vùng bên. Cuộn bên trái để chỉnh độ sáng, bên phải để chỉnh âm lượng. Bấm để mở sidebar tương ứng.
  - Đã làm (`p1/bar-indicators`): nút sidebar phải có đủ hàng chỉ báo theo `BarContent.qml`: tắt tiếng loa (`volume_off`), tắt mic (`mic_off`), bố cục bàn phím, số thông báo, mạng, Bluetooth (`bluetooth_connected`/`bluetooth`/`bluetooth_disabled`, chỉ hiện khi có adapter). Loa, mic và số thông báo là Revealer: chiều rộng mở từ 0 (elementMoveEnter), khoảng 15 px phía sau chạy theo (elementMoveFast); màu chữ đổi theo trạng thái mở sidebar qua elementMoveFast. Nguồn: `PipeWireService` (loa/mic mặc định), `BluetoothService` (adapter, nguồn điện, thiết bị đang nối) qua `ShellTopic::Audio`/`Bluetooth`.
  - Hai ô trái/phải của `BarScene` nay là `SideArea` (`src/ii/bar/side_area.*`), nên mọi widget của ô nằm trong vùng. Cuộn trái gọi IPC `brightness increment|decrement` của shell cũ (end-4 giữ trạng thái màn hình, bước gamma và OSD ở đó); cuộn phải đặt âm lượng loa mặc định theo bước của `Audio.qml` (1 % dưới 10 %, 2 % từ 10 %, lên tối đa 100 %); OSD và bảo vệ âm lượng của shell cũ phản ứng với thay đổi PipeWire. Sau khi cuộn mà rời chuột quá 20 px hoặc ra khỏi vùng phải thì gọi `osdVolume hide`; vùng trái không làm gì vì `osdBrightnessOpen` không được ai đọc trong end-4. Bấm trái vào vùng mà không trúng widget nào nhận nút, hoặc vào nhóm giữa phải (`BarSlots::rightCenterArea`), sẽ mở/đóng sidebar tương ứng qua `LegacyPanelProxy`. `ScrollHint` hiện khi chuột ở trong vùng (kể cả trên widget con, nhờ `SideHoverTracker` theo dõi hover của dispatcher); biểu tượng bên trái là `light_mode` khi gamma đẩy sang là 100, `wb_twilight` khi thấp hơn. Nền nghỉ của hai nút sidebar có màu hover lớp 1 khi chuột ở trong vùng. Test: `ii_bar_side_area` (bước cuộn, toán âm lượng, movedAway, định tuyến bấm/cuộn, hover qua widget con, hint đo và vẽ thật), mở rộng `ii_bar_right_sidebar_button`, `ii_bar_widgets`, `ii_bar_scene`.
  - Khác QML: mỗi nấc cuộn trái chạy một tiến trình `qs ipc call`, nên các nấc được giãn nhịp (`ScrollStepPacer`: một lệnh mỗi 50 ms, đúng thứ tự, chờ tối đa 20 nấc, nấc thừa bỏ) thay vì gọi ngay trong tiến trình như end-4. Cuộn phải trong 800 ms bước tiếp từ mức âm lượng vừa đặt (`VolumeScrollTarget`) vì WirePlumber có thể trả về giá trị cũ giữa hai nấc. `osdVolume hide` chỉ gọi khi đã có bước âm lượng. `setVolume` còn gọi OSD và âm báo của noctalia, nhưng `nitinol-default.toml` tắt cả hai (`osd.enabled`, `audio.enable_sounds`). Chưa kiểm trong phiên thật (thuộc 1.5). Kiểm chứng: `meson test` 258/258 với GL bắt buộc.
  - Sau khi gộp `main` (popup và systray): tooltip "Scroll to change …" của hint nay hiện sau 500 ms qua popup tooltip của `SysTrayHost` (`showTooltip`/`hideTooltip` theo node neo, một tooltip cho cả bar), neo cạnh trên như PopupToolTip mặc định và được lật xuống dưới bar trên cùng vì bản port giữ popup trong màn hình; hint bị hủy thì tooltip đóng theo. Systray nằm trong vùng phải như `BarContent.qml`: mục tray và nút tràn không nhận cuộn, nên cuộn trên chúng đổi âm lượng như end-4. Popup hover và popup/menu/tooltip của tray neo theo toạ độ scene (`Node::absolutePosition`), đúng cả khi nhóm giữa phải nằm trong `rightCenterArea`. Test: `ii_bar_popups` (vị trí popup clock và weather theo toạ độ scene), `ii_bar_sys_tray` (cuộn qua tray tới vùng phải, neo popup tràn), `ii_bar_widgets` (tooltip của hint qua host, đóng khi scene bị hủy).
- [ ] Systray và menu ngữ cảnh.
  - Tiến độ (`p1/systray`): port `SysTray.qml`, `SysTrayItem.qml`, `SysTrayMenu.qml`, `SysTrayMenuEntry.qml` vào `src/ii/bar/sys_tray*.*`, đặt bên trái nút sidebar phải 5 px, chỉ ở dạng đầy đủ. Đọc `TrayService` của Noctalia (`ShellTopic::Tray`); theo `tray.monochromeIcons`, `showItemId`, `invertPinnedItems`, `pinnedItems`, `filterPassive`; ghim/bỏ ghim ghi `tray.pinnedItems` qua `ConfigStore::set`. Popup tràn (layer `quickshell:popup`), menu dbusmenu nhiều cấp (nút Back, Pin/Unpin, check box, radio, biểu tượng, chuột phải để lùi), tooltip; focus grab của Hyprland đóng popup khi bấm ra ngoài. Test `ii_bar_sys_tray`, `ii_bar_sys_tray_menu`. Chưa so ảnh chuẩn, chưa kiểm trong phiên thật; bar dọc chưa làm.
  - Gia cố sau review (`p1/popup-hardening`): menu tối đa nửa chiều rộng output và chiều cao output trừ bar; nhãn dài bị cắt bằng dấu ba chấm, trang dài cuộn được như menu tray của Noctalia; tooltip xuống dòng trong chiều rộng đó và dừng sau 8 dòng. Khi ứng dụng cập nhật menu đang mở, các hàng có id còn lại được giữ nguyên (giữ trạng thái rê chuột và nhấn, cú bấm dở vẫn hoàn tất). `closePopups` đóng menu trước popup tràn.
- [ ] Popup: battery, clock, resources, weather.
  - Tiến độ (`p1/popups`): đã chuyển đủ 4 popup và các phần dùng chung. `StyledPopupHeaderRow`/`StyledPopupValueRow` nằm ở `src/ii/kit/popup_rows.*`; cửa sổ `StyledPopup` dùng `kit::Popup` qua `src/ii/bar/popup_host.*`; nội dung ở `src/ii/bar/{battery,clock,resources,weather}_popup.*`, gồm cả `WeatherCard`; `bar_popups.*` mở popup khi rê chuột vào widget và đóng khi rời. Dữ liệu thật: UPower, `SystemMonitorService`, `/proc/uptime`, file to-do của end-4 và snapshot thời tiết Rust. Popup battery và weather cập nhật khi dịch vụ báo đổi; popup clock và resources đọc lại theo `resources.updateInterval`. Popup đóng khi scene bị hủy, kể cả lúc khóa màn hình. Clock nay là `InputArea` có hook hover. Test `ii_bar_{styled_popup,battery_popup,clock_popup,resources_popup,weather_popup,popups}`.
  - Còn mở: giá trị GB tính từ MB nên chữ số cuối có thể lệch end-4; nhiệt độ hiện `--°` khi chưa có dữ liệu (QML hiện 0); chưa so ảnh chuẩn `bar-popup-*`, chưa kiểm trong phiên thật.
  - Gia cố sau review (`p1/popup-hardening`): nội dung popup đo ở scale phân số của output (`configuredScale()`), như tooltip và thông báo, nên cột giá trị không lệch trên màn 1.25/1.5. Health của pin lấy từ `Capacity` của UPower và ánh xạ như `Battery.qml` (pin laptop đầu tiên có `Capacity` khác 0; giá trị dưới 1 nhân 100; trên 100 giữ nguyên); trạng thái, công suất và thời gian lấy từ display device (gộp mọi pin) như end-4. File to-do chỉ đọc khi là file thường tối đa 1 MiB (FIFO, thiết bị không bao giờ được mở), không còn xóa trắng bộ đệm 1 MiB mỗi lần, chỉ phân tích lại khi file đổi; mỗi mục chỉ hiện dòng đầu, tối đa 200 ký tự. `uptimeText` không còn tràn số với giá trị cực lớn. Popup không bao giờ lớn hơn output (trừ bar), card cắt phần thừa. `PopupHost` xóa vị trí cũ khi ẩn và mở lại bề mặt khi đổi output.
  - Nhấn để hiện (`p1/click-to-show`): khi bật `bar.tooltips.clickToShow`, bốn widget không còn mở popup khi rê chuột mà mở trong lúc giữ chuột trái trên widget, đúng `containsMouse` của MouseArea khi `hoverEnabled` tắt: nhấn thì hiện, kéo ra ngoài khi đang giữ thì ẩn, kéo vào lại thì hiện, nhả (ở đâu cũng vậy) thì đóng; nhấn chuột phải vào thời tiết chỉ làm mới (QML `mouse.accepted = false`) và không mở popup. Logic nằm ở `src/ii/bar/popup_trigger.*` dùng chung cho cả bốn widget; `BarPopups` không còn tự chặn theo tùy chọn, chỉ đóng popup đang mở khi tùy chọn đổi. Như Qt, khi đang giữ chuột thì popup theo vị trí con trỏ ở cả chế độ rê chuột (kéo ra ngoài thì ẩn), trước đây popup giữ nguyên đến khi nhả. Widget pin trên bar nay đọc cùng display device với popup (`batteryDisplayState`: display device gộp mọi pin, hoặc pin hệ thống khi UPower không có display device; không hiện khi chỉ có pin thiết bị ngoại vi), nên phần trăm và trạng thái sạc khớp popup như `Battery.qml`. Test: `ii_bar_popup_trigger` (mới, gồm cả đường đi qua `InputDispatcher` thật), `ii_bar_popups`, `ii_bar_battery`, `ii_bar_weather`.
- [ ] Sau mỗi widget: so với ảnh chuẩn trong compositor lồng.

### 1.4 Phím tắt, IPC, cầu nối trạng thái

- [ ] Extension `global_shortcuts`; `quickshell:barToggle`, `barOpen`, `barClose` do `nitinol` đăng ký; trạng thái giữ SUPER từ `workspaceNumber` qua cầu nối `GlobalStates`. Kiểm tra nhấn/nhả và mỗi phím gây đúng một hành động khi `qs` chạy cùng.
  - [x] Phía `nitinol` (`p1/shortcuts`): `IiShellUi` đăng ký đúng ba tên dưới app id `quickshell`; nhấn tác động một lần, nhả không làm gì. `workspaceNumber` vẫn do `GlobalStates.qml` của `qs` đăng ký (Hyprland gửi phím tới mọi client trùng tên, nên đăng ký cả hai bên sẽ nhân đôi); `nitinol` nhận `superDown` và `superReleaseMightTrigger` qua `LegacyState` rồi gọi `setSuperDown`/`setSuperReleaseMightTrigger` của `BarPanel` và `BarWidgets`. Test `tests/ii_shell_ui_test.cpp` đẩy sự kiện qua `GlobalShortcuts::handlePressed/handleReleased` (không cần compositor).
  - [ ] Kiểm trong VM hoặc phiên thật với `SUPER_L` thật và `qs` chạy cùng (cần bật `globalstates-push` ở 1.5 để có `superDown`).
- [ ] `legacy_panel_proxy` cho các nút mở panel chưa chuyển. Đã xong phía C++ (`src/ii/legacy_panel_proxy.*`, chỉ gọi `open`/`close`, `toggle` quy ra từ trạng thái; `tests/legacy_panel_proxy_test.cpp`); đã nối vào nút sidebar trái/phải, nút bàn phím ảo và nút chụp vùng của bar (`p1/bar-widgets-c`, thêm `call()` cho `region screenshot`); còn kiểm trong VM. Chuột phải vào workspaces nay gọi `search open|close` qua proxy theo `overviewOpen` được đẩy sang (`IiShellUi::toggleOverview`, `p1/shortcuts`).
- [ ] Bản vá `GlobalStates.qml` đẩy trạng thái sang `nitinol`; `nitinol` ẩn bề mặt khi khóa. Đã xong: `nitinol msg state set` + `ii::LegacyState` (`app.legacyState()`, `subscribe` cho `screenLocked`) và các bản vá `globalstates-push`, `notifications-push`, `hyprsunset-gamma-push`, `mediacontrols-ipc-state` (đều `off` trong `series.tsv`, bật ở 1.5); bar đã đăng ký `screenLocked` (`p1/shortcuts`): bề mặt ẩn khi `qs` hoặc màn hình khóa riêng của `nitinol` đang khóa, đọc giá trị ngay khi khởi tạo; còn kiểm trong VM.
- [ ] Mẩu chuyển tiếp IPC `bar` trong `ii-legacy`. Mẩu sinh sẵn đã chuyển `bar toggle|open|close` sang `nitinol msg bar <fn>`; phía `nitinol` có lệnh `bar` gọi `LegacyState::setBarActionHandler`, bar đã nối hàm này (`p1/shortcuts`): `toggle|open|close` cùng tác dụng với phím tắt, và chỉ nhận khi `[ii.bar] enabled`, nên lúc bar tắt lệnh báo lỗi "not running" thay vì `ok`; còn kiểm trong VM.

### 1.5 Chuyển giao trên phiên thật

- [ ] Trong `tools/legacy-patches/series.tsv`, đặt `globalstates-push`, `notifications-push`, `hyprsunset-gamma-push` và `mediacontrols-ipc-state` thành `on` trước khi chạy `legacy-sync`.
- [ ] `just deploy`; `legacy-sync` với `Bar`; `custom/variables.lua` đặt `qsConfig = "ii-legacy"`; `custom/execs.lua` khởi động `nitinol.service`.
- [ ] Kiểm tra sau đăng nhập: `busctl --user status org.freedesktop.Notifications` thuộc `qs`; `hyprctl layers` có `quickshell:bar` của `nitinol`; mỗi phím của bar gây đúng một hành động.
- [ ] Kiểm tra lần lượt nút sidebar trái, sidebar phải và bàn phím ảo. Bấm lần đầu phải mở và đổi sang màu đang bật, bấm lần hai phải đóng và trở về màu ban đầu.
- [ ] Chạy `notify-send "Kiểm tra thanh bar"` và kiểm tra số thông báo chưa đọc xuất hiện trên nút sidebar phải.
- [ ] Dùng thật ít nhất 3 ngày; ghi lỗi.
- [ ] Thử đường lùi: bỏ hai dòng trong `custom/`, đăng nhập lại.

### 1.6 Đo và chốt

- [ ] Đo PSS của `nitinol` (bản release) và của `qs` (ii-legacy); theo dõi tổng hai số qua các giai đoạn.
- [ ] Chốt ngưỡng ảnh; viết "Công thức port một panel" trong `docs/PORTING.md`.
- [ ] Tag `p1-done`.

## Dependency map

- 1.0 → {1.1 ∥ 1.2}; 1.3 cần 1.1 và dùng dữ liệu giả cho đến khi 1.2 xong; 1.4 song song với 1.3; 1.5 cần 1.3 + 1.4.
- Xuất sang giai đoạn sau: kit, `ii::Appearance`, lớp mặt nạ, đa ngôn ngữ, `config`/`persistent`, `global_shortcuts`, `legacy_panel_proxy`, công thức port.

## Test scenario matrix

| Mức | Kịch bản | Cách kiểm |
|---|---|---|
| Critical | Bar chạy 3 ngày trên phiên thật không crash; nếu crash thì tự khởi động lại | dùng thật + `journalctl --user` |
| Critical | Khi `qs` khóa màn hình, không bề mặt nào của `nitinol` hiển thị | khóa thử với bar và một popup đang mở |
| Critical | Thông báo vẫn tới `qs` trong suốt giai đoạn | `notify-send` + `busctl` |
| Critical | Lùi về bar cũ trong một lần đăng nhập | kịch bản 1.5 |
| Critical | Ghi cấu hình không làm mất khóa nào, kể cả khi `qs` ghi đồng thời | test khứ hồi + test hai bên ghi |
| High | Nút trên bar mở được sidebar trái/phải, media, bàn phím ảo, tìm kiếm ở shell cũ | thủ công theo kịch bản |
| High | Bar và 4 popup đạt so sánh cấu trúc | `tools/golden-diff.sh` |
| High | Bar có blur và hiệu ứng trượt như bản gốc | `hyprctl layers` + quan sát |
| High | Mỗi phím của bar gây đúng một hành động | thủ công |
| High | Đổi `config.json` áp dụng không cần khởi động lại | test tích hợp |
| High | Tray: icon, click trái/phải, menu lồng nhau; ghim được lưu | thủ công với 3 ứng dụng |
| Medium | Đổi ngôn ngữ giao diện đổi chuỗi trên bar | thủ công |
| Medium | Scale 1.25 và 2 | compositor lồng |

## Verification

```
just check
cargo test --manifest-path core/Cargo.toml
tools/golden-diff.sh bar bar-popup-battery bar-popup-clock bar-popup-resources bar-popup-weather
tools/mem-measure.sh "$(pgrep -x nitinol)"
```

## Risk Assessment

| Rủi ro | Tín hiệu | Phản ứng |
|---|---|---|
| Hyprland từ chối đăng ký `quickshell:*` từ `nitinol` | lỗi ở 1.0 | dùng phương án `hl.unbind` + gán lại; nếu API không có, sửa trực tiếp file gốc và ghi vào danh sách việc sau cập nhật dots |
| Chữ khác Qt làm lệch bố cục | so sánh cấu trúc trượt ở vùng chữ | chỉnh thước đo chữ trong kit; kiểm chữ bằng mắt theo quy trình 0.10 |
| Dịch vụ C++ thiếu trường dữ liệu | phát hiện ở 1.0 | bổ sung tối thiểu vào dịch vụ C++; ghi vào danh sách giai đoạn 9 |
| Hai bên cùng ghi `config.json` | mất thay đổi | `nitinol` đọc lại ngay trước khi ghi và chỉ đổi khóa mình sở hữu |
| Vượt gấp đôi ước lượng đã tính lại | theo dõi ở 1.6 | dừng và báo lại |

## Security

- `config` không thực thi nội dung; các khóa chứa lệnh (`apps.*`, `search.prefix.shellCommand`) chỉ được chạy qua trình khởi chạy duy nhất định ở giai đoạn 0.
- `legacy_panel_proxy` gọi `qs` bằng mảng tham số với tên target cố định trong mã.
- `weather` chỉ gọi tên miền trong danh sách cho phép.
