---
phase: 0
title: "Khởi tạo repo, thử nghiệm kỹ thuật và nền móng"
status: completed
priority: P1
effort: "ước lượng thô 2-3 tuần (gồm 1 tuần thử nghiệm kỹ thuật)"
dependencies: []
---

# Phase 0: Khởi tạo repo, thử nghiệm kỹ thuật và nền móng

<!-- Updated: Red Team Session 1 - viết lại toàn bộ: thêm tuần thử nghiệm, ShellUi, tắt tường minh dịch vụ Noctalia, riêng tư, triển khai -->

## Goal

Có repo `nitinol` fork từ Noctalia v5.6.0, một câu trả lời đi tiếp/dừng dựa trên thử nghiệm kỹ thuật, và nền móng để các giai đoạn sau làm việc an toàn: lớp giao diện chung cho UI, cầu nối Rust có vòng đời rõ ràng, bộ đo, môi trường chạy cô lập, và cách triển khai tách khỏi bản đang phát triển.

## Context

- Bằng chứng: `reports/scout-report.md` (cục bộ, không đưa lên git).
- Thư mục dự án: `~/Codes/My-projects/nitinol` (đã có, chỉ chứa `plans/`).
- Không có CI. Cổng chất lượng là `just check` chạy tay.
- Ký hiệu: `NOC/` = cây nguồn Noctalia trong repo; `II/` = `reference/end4/` (bản end-4 đóng băng).

## Quyết định thiết kế

| Chủ đề | Quyết định | Lý do |
|---|---|---|
| Gốc fork | Tag `v5.6.0`, giữ lịch sử git; xác minh hash sau khi fetch | Tra được nguồn gốc; không theo upstream |
| Giấy phép | GPL-3.0-or-later; giữ MIT của Noctalia tại `licenses/NOCTALIA-MIT.txt`; `CREDITS.md` | Phái sinh từ end-4 |
| Danh tính | Đổi tên ở mọi chỗ người dùng và hệ thống nhìn thấy (bảng "Điểm đổi tên" bên dưới). Giữ namespace `noctalia::` và tên thư viện `noctalia-ui` | Đổi nửa vời làm hỏng xác thực |
| Mạng | Một điểm chặn duy nhất trong `HttpClient`: mặc định từ chối, cho phép theo danh sách tên miền. Xóa code gọi về máy chủ Noctalia. Không thêm cờ biên dịch | `shell.offline_mode` đã là công tắc lúc chạy; cờ thứ hai gây mâu thuẫn |
| Plugin Luau | Tắt cứng ngay ở giai đoạn 0: không khởi tạo `PluginManager`, gỡ lệnh IPC `plugins`/`plugin`, nguồn plugin mặc định rỗng | Đã chốt là không làm; để sống sẽ chạy code ngoài trong tiến trình giữ màn hình khóa |
| IPC | Thêm kiểm tra UID phía kết nối (`SO_PEERCRED`) | Socket hiện không kiểm tra |
| UI mới | Thư mục `src/ii/`; `Application` và `MainLoop` gọi qua giao diện `ShellUi`; UI gốc Noctalia và UI `ii` là hai cài đặt | `Application` gọi thẳng `m_bar` ở khoảng 78 chỗ; không có lớp này thì bar mới không được cập nhật và mọi giai đoạn đụng cùng file |
| Đăng ký panel | Một file kê khai `src/ii/panels.tsv` sinh ra: danh sách đăng ký C++ (tường minh, không dùng khởi tạo tĩnh), danh sách panel đã chuyển cho `legacy-sync`, danh sách ảnh chuẩn | Bốn danh sách rời nhau sẽ lệch |
| Dịch vụ Noctalia | Tệp `assets/nitinol-default.toml` tắt tường minh từng dịch vụ và bề mặt của Noctalia; chỉ đọc lúc khởi động | Mặc định của Noctalia bật khóa màn hình, máy chủ thông báo, hình nền, OSD, trình cài đặt lần đầu |
| Rust | Workspace `core/`; `nitinol-core` là `staticlib` duy nhất; `nitinol-services` chứa các module dịch vụ; chỉ tách crate khi có phụ thuộc nặng (zbus, bluer, pipewire) | `cxx` buộc một thư viện tĩnh; nhiều crate nhỏ chỉ tăng xung đột `Cargo.lock` |
| Vòng đời Rust | Một runtime tokio tạo trong `core_start()`; `core_stop()` dừng và join trước khi đóng fd; Rust sở hữu eventfd và trao bản dup cho C++; mọi hàm cầu nối bọc `catch_unwind` | Thiếu các điều này dẫn tới ghi nhầm fd và sập cả shell khi panic |
| Thông số thiết kế | Tách đôi: hằng số tĩnh sinh thành `tokens.h` (bo góc, cỡ chữ, đường cong, thời lượng); phần động là đối tượng `ii::Appearance` tính lại từ bảng màu và cấu hình | Toàn bộ màu, 7/8 font và kích thước bar của end-4 là giá trị động |
| Chủ bảng màu | `ii::Appearance` là chủ duy nhất và gọi `setPalette` của `lib/ui`; phần sinh màu của `ThemeService` bị tắt | Tránh hai bảng màu cùng tồn tại |
| Chạy thử | Hyprland lồng, bọc trong `dbus-run-session`, với `NITINOL_CONFIG_HOME` trỏ vào repo | Bản lồng dùng chung D-Bus và logind với phiên thật nếu không cô lập |
| Ảnh chuẩn | Chụp `qs` và `nitinol` trong cùng compositor lồng, cùng kích thước, cùng dữ liệu giả; lưu ở `reference/golden/` (không đưa lên git) | Chụp ở phiên thật so với bản lồng là so hai thứ khác nhau; ảnh chứa dữ liệu cá nhân |
| Triển khai | `just deploy` cài bản release vào `~/.local/opt/nitinol/<tag>` kèm liên kết `current`; phiên thật chạy bản đó qua unit systemd người dùng có `Restart=on-failure` | Phiên thật không được chạy thẳng thư mục build |
| Riêng tư | `.gitignore` là commit đầu tiên; hook `gitleaks` + quy tắc dữ liệu cá nhân ở pre-commit và pre-push; `plans/**/reports/` không đưa lên git | Repo công khai; không có CI quét lại |
| Chạy lệnh ngoài | Chỉ spawn bằng mảng tham số; không nội suy tên thiết bị, SSID, tiêu đề cửa sổ vào chuỗi shell; khóa cấu hình chứa lệnh đi qua một trình khởi chạy duy nhất | end-4 dựng chuỗi `bash -c` từ dữ liệu lúc chạy |
| Nhánh | `main` + nhánh `p<N>/<slug>`; merge kiểu squash sau `just check`; tag `p<N>-done` | Đường lùi theo giai đoạn |

### Điểm đổi tên (phải làm đủ, cùng một commit)

| Vị trí | Nội dung |
|---|---|
| `src/app/shell_identity.h:6` | `{.name = "nitinol", .envPrefix = "NITINOL"}` |
| `meson.build:310` | define đường dẫn helper PAM |
| `meson.build:1099`, `:1109-1118`, `:1132-1141` | tên binary, file dịch vụ, thư mục dữ liệu, helper và thư mục `libexec` |
| `src/auth/pam_authenticator.cpp:33`, `:186`, `:198-214` | tên helper, biến môi trường ghi đè; bỏ quy tắc "helper nằm cạnh binary được ưu tiên" cho bản cài đặt |
| `src/app/single_instance_lock.cpp`, `src/ipc/ipc_service.cpp` | tiền tố file khóa và socket |
| `src/dbus/polkit/polkit_agent.cpp:32`, `src/dbus/network/network_secret_agent.cpp:34`, `src/security/secret_store.h:16`, `src/dbus/mpris/mpris_service.cpp:61` | định danh trên D-Bus và kho bí mật |

Phần còn lại của khoảng 318 chuỗi `noctalia` trong `src/` được liệt kê vào `docs/BASELINE.md` và xử lý ở giai đoạn 8.

## Tasks & Steps

### 0.1 Chuẩn bị máy (bạn chạy, cần sudo)

- [x] `sudo pacman -S --needed just mold ccache libical nlohmann-json hyprland-protocols`
- [x] Ghi phiên bản `rustc`, `gcc`, `meson` và các thư viện chính vào `docs/BASELINE.md`.

### 0.2 Riêng tư trước, rồi mới fork

Ghi chú thực thi: `--ff-only` cần nhánh rỗng, nên thứ tự thật là nhập tag `v5.6.0` trước, rồi commit lớp chặn riêng tư, rồi mới commit `plans/`. Mục đích (không nội dung nào của dự án được commit trước lớp chặn) vẫn giữ. Hook dùng `core.hooksPath = tools/hooks` thay cho lefthook vì lefthook chưa cài. Hash thật của tag: `a5444b9a2c2bc7c1aed5c59298a268e45de14055`.

- [x] `git init -b main`; commit đầu tiên chỉ gồm `.gitignore` (`reference/golden/`, `build-*/`, `core/target/`, `plans/**/reports/`, `*.local.*`).
- [x] Cài hook: pre-commit và pre-push chạy `gitleaks` cùng tệp quy tắc `tools/pii-rules.toml` (đường dẫn home, tên người dùng, SSID trong cấu hình cá nhân).
- [x] Rà `plans/`: không còn đường dẫn home tuyệt đối hay tên người dùng. Commit `plans/` (trừ `reports/`).
- [x] `git remote add noctalia <url>`, `git fetch noctalia tag v5.6.0`, `git merge --ff-only v5.6.0`; ghi hash thật của tag vào `docs/BASELINE.md`; `git remote remove noctalia`.

### 0.3 Build nguyên trạng (cổng dừng 1)

- [x] `just configure debug && just build debug`; `just test debug --print-errorlogs`. Ghi thời gian, số test qua/trượt.
- [x] (Không cần: build qua. Một test trượt sẵn từ upstream do định dạng số thực của tomlplusplus 3.5.1, đã sửa golden; số liệu ở `docs/BASELINE.md`.) Nếu build thất bại vì thư viện hệ thống mới hơn: thử commit upstream mới hơn (không phải tag cũ hơn). Nếu vẫn thất bại: dừng và báo.

### 0.4 Môi trường chạy cô lập

Ghi chú thực thi: môi trường cô lập hiện là VM QEMU/KVM chạy end-4 (`tools/vm.sh`, `docs/VM.md`), không phải Hyprland lồng. VM có D-Bus và logind riêng nên kiểm tra cô lập D-Bus không còn cần.


- [x] (Thay bằng VM, không viết `tools/nested-run.sh`.) `tools/nested-run.sh`: Hyprland lồng + `dbus-run-session` + `NITINOL_CONFIG_HOME=<repo>/tools/nested/config`. Cấu hình lồng tắt máy chủ thông báo, khóa, idle. Đã kiểm: các lần chạy trong VM dùng `NITINOL_CONFIG_HOME` tạm và cấu hình mặc định (khóa, thông báo, idle đều tắt).
- [x] (Thay bằng VM.) Chạy Noctalia nguyên trạng trong đó; xác nhận renderer hoạt động trên máy GPU lai. Đã kiểm: renderer GLES chạy trên virgl trong VM (`docs/BASELINE.md`, cổng 0.5). Chưa kiểm: GPU lai của máy thật, chỉ biết được ở lần `just deploy` đầu tiên.
- [x] (Thay bằng VM.) Kiểm tra cô lập: `busctl --user status org.freedesktop.Notifications` ở phiên thật vẫn thuộc `qs` trong lúc bản lồng chạy. Không còn cần trong VM: VM có D-Bus và logind riêng nên không có phiên thật để đụng. Chưa kiểm: nitinol cạnh `qs` trong phiên thật trên máy chủ (tên D-Bus thông báo, bề mặt layer); chờ lần deploy đầu tiên.

### 0.5 Thử nghiệm kỹ thuật, một tuần (cổng dừng 2)

Mục đích: trả lời "engine này dựng được giao diện end-4 không" trước khi đầu tư tiếp. Code thử nghiệm nằm ở nhánh `p0/spike`; phần đạt sẽ được làm lại cho sạch ở giai đoạn 1.

- [x] Lập bảng "hiệu ứng QML → khả năng engine" cho mọi widget của bar (`OpacityMask`, mặt nạ đảo, `MultiEffect` blur, `layer.effect`, gradient, cắt bo tròn).
- [x] Lớp vẽ ngoài màn hình có mặt nạ alpha, mặt nạ đảo và blur trong `lib/render` (thêm kiểu nút, phương thức `RenderBackend`, cài đặt GLES).
- [x] Trục biến thiên của font trong `CairoTextRenderer` (thuộc tính Pango + khóa cache): `FILL`, `opsz`, `wght`, `wdth`.
- [x] Bộ nội suy đường cong bezier nhiều đoạn, chạy trên `Easing::Linear`.
- [x] Một widget thật: widget Resources của end-4 (đĩa RAM, swap, CPU với icon Material Symbols khoét trên pie, trượt vào có overshoot, popup khi rê chuột).
- [x] Một đường cập nhật dữ liệu thật qua `ShellUi` (số liệu `SystemMonitorService` đổi → widget vẽ lại qua `onSecondTick`).
- [x] Đo PSS của bản thử nghiệm (build release) trong VM chạy phiên Hyprland thật (không phải compositor lồng).

Ghi chú thực thi (2026-12-10, nhánh `p0/spike`): mục tiêu thử nghiệm đổi từ chỉ báo pin sang widget Resources. Lý do: Resources có đủ ba thứ cần chứng minh (mặt nạ đảo với chữ khoét, trượt vào bị cắt có overshoot, icon Material Symbols) và có popup; VM không có pin, và widget pin kéo theo máy trạng thái của cả bar. Số đo trong `docs/BASELINE.md`, mục "Spike gate (step 0.5)": G1, G3, G4, G5, G6, G7 đạt; G2 (chữ bằng mắt) chờ bạn ký. PSS 80,8 MiB so với giới hạn 117,75 MiB. Kết luận: đi tiếp có điều kiện, chờ G2. Mã thử nghiệm và các biến môi trường `NITINOL_FIXTURE_RESOURCES`, `NITINOL_II_SPIKE_*` ở lại `p0/spike`, không vào `main`.

**Tiêu chí đi tiếp:** widget thử nghiệm đạt so sánh cấu trúc với bản `qs` (xem 0.10); khung hình ổn định khi animation; PSS dưới 25% của 471 MB. **Nếu không đạt:** dừng, báo lại, cân nhắc phương án engine khác trước khi làm giai đoạn 1.

### 0.6 `ShellUi` và tắt UI gốc

Ghi chú thực thi: `ShellUi` phủ phần bar (khoảng 70 chỗ `m_bar`); dock, panel và OSD vẫn gọi thẳng vì mặc định đã tắt và sẽ được xử lý theo từng giai đoạn panel. `Application` giữ một `ShellUiGroup` gồm UI Noctalia và UI `ii`; dịch vụ báo `ShellTopic` thay cho `refresh()`. Phần nối riêng của Noctalia (gắn panel vào bar, popup, widget màn hình khóa) đi qua `NoctaliaShellUi::bar()` và bị xóa cùng lớp đó ở giai đoạn 8. Kiểm trong VM: cấu hình mặc định không tạo layer, không giữ tên D-Bus thông báo, không khóa khi `loginctl lock-session`; bật bar Noctalia thì bar hiện và đổi workspace đúng.

- [x] Định nghĩa `ShellUi` trong `src/app/shell_ui.h`: làm mới, đổi workspace, đổi output, sự kiện con trỏ, đóng tất cả, tải lại cấu hình.
- [x] Chuyển khoảng 78 chỗ dùng `m_bar` trong `src/app/application*.{h,cpp}` và `main_loop.*` sang gọi `ShellUi`. UI gốc Noctalia thành một cài đặt; `src/ii/ii_shell_ui.{h,cpp}` là cài đặt thứ hai.
- [x] `BarServices` trở thành hàm truy cập của `Application`, không dựng tại chỗ.
- [x] Rà mọi thành viên của `Application` có tạo bề mặt hoặc tác dụng phụ (`application.h:377-410`): lập bảng tên, mặc định, trạng thái mong muốn trong `docs/BASELINE.md`.
- [x] `assets/nitinol-default.toml` tắt: UI gốc, `lockscreen.enabled`, `lock_before_suspend`, máy chủ thông báo, hình nền, widget nền, OSD, trình cài đặt lần đầu, agent polkit, plugin.
- [x] Kiểm: với danh sách panel rỗng, `hyprctl layers` không có lớp nào của `nitinol`; `loginctl lock-session` không làm `nitinol` khóa.

### 0.7 Đổi danh tính, mạng, plugin

- [x] Sửa đủ bảng "Điểm đổi tên" trong một commit.
- [x] Test trong compositor lồng: khóa bằng lockscreen gốc và mở khóa qua helper đã đổi tên (bật tạm cho test này). Chạy trong VM bằng `tools/unlock-test.sh` (thay compositor lồng): khóa qua `nitinol msg session lock`, mật khẩu sai bị từ chối, mật khẩu đúng mở khóa; nhật ký và vết `execve` xác nhận đi qua `nitinol-pam-helper` cạnh binary. 11/11 đạt, 2026-12-10 (`docs/BASELINE.md`).
- [x] `HttpClient`: danh sách cho phép, mặc định rỗng. Xóa: telemetry, số liệu plugin, tra IP ngoài, định vị/tra thành phố qua `api.noctalia.dev`, OAuth lịch, palette/template cộng đồng.
- [x] Test build: `grep -rn "noctalia.dev\|noctalia-dev" src lib` không còn kết quả nào trong code được biên dịch.
- [x] Tắt cứng plugin; thêm kiểm tra UID cho IPC.
- [x] Kiểm mạng bằng nhật ký nftables hoặc namespace mạng trong một phiên chạy dài (không chỉ `strace` lúc khởi động). `tools/net-audit.sh` (nftables khớp cgroup v2 của scope `nitinol-netcheck`, cấu hình mặc định, 951 s, 21 vòng gọi IPC): 0 kết nối mới ra ngoài, 0 gói ra giao diện không phải loopback; có hai mẫu đối chứng. Phạm vi và giới hạn ở `docs/BASELINE.md`.

### 0.8 Cầu nối Rust

- [x] `core/` workspace; `nitinol-core` (`staticlib`), `nitinol-services`; ghim chính xác phiên bản `cxx`; `just setup` cài `cxxbridge-cmd` cùng phiên bản.
- [x] Giao kèo: `core_start() -> fd`, `core_stop()`, `core_version()`. Runtime tokio duy nhất; chặn tín hiệu trong luồng Rust; `catch_unwind` ở mọi điểm vào.
- [x] Meson: target cargo + target `cxxbridge`. Liên kết bằng `mold` bật trong `meson.build` (dò bằng `has_link_argument('-fuse-ld=mold')`, tự rơi về ld nếu thiếu) thay vì cờ trong justfile; áp cho mọi kiểu build.
- [x] `src/core_bridge/rust_poll_source.{h,cpp}`: thành viên cố định của `Application`, hủy sau khi `core_stop()` trả về; `dispatch()` đọc cạn bộ đếm eventfd.
- [x] Test: khởi động, đánh thức, tắt theo đúng thứ tự, panic trong Rust không làm sập tiến trình.

### 0.9 Thông số thiết kế và mặc định cấu hình

- [x] Chép end-4 tại commit 21733c3c vào `reference/end4/` từ bản clone repo gốc (không từ thư mục cấu hình đang dùng).
- [x] `tools/tokens-extract.py` sinh `src/ii/kit/tokens.h` cho phần tĩnh; liệt kê phần động kèm biểu thức gốc vào `docs/PORTING.md`.
- [x] `tools/config-defaults-extract.py`: đọc khai báo `JsonAdapter` trong `II/modules/common/Config.qml` và sinh `reference/end4/defaults/config.json`. Cấm dùng tệp cấu hình thật làm dữ liệu test.

### 0.10 Ảnh chuẩn và số đo

- [x] `tools/fixture/`: cửa sổ giả cố định, pin/media/thời tiết giả, hình nền từ `II/assets/images/default_wallpaper.png`. `tools/fixture/apply.sh up|down|status` chạy từ máy chủ qua `tools/vm.sh`; ảnh chụp trong VM cho thấy bar `qs` có pin 73, media "Fixture Song • Fixture Artist", thời tiết 24°C và hình nền mặc định; `down` khôi phục máy khách. Thời tiết giả chỉ có cho `qs` (bản vá `golden-weather-fixture`, trạng thái `off`); nitinol tắt thời tiết theo mặc định. Chi tiết ở `docs/VM.md`.
- [x] `tools/golden-capture.sh`: chạy `qs -c ii` (bản tham chiếu) trong compositor lồng với dữ liệu giả, mở từng panel, chụp. Popup chỉ mở khi rê chuột được mở bằng di chuyển con trỏ có kịch bản.
- [x] `tools/golden-diff.sh`: so sánh cấu trúc (hình học và màu theo vùng trên ảnh đã che chữ) và một bước kiểm chữ riêng bằng mắt có ảnh đặt cạnh nhau.
- [x] Hiệu chỉnh ngưỡng bằng hai mốc: ảnh trùng (sàn) và một bản cố tình sai (trần).
- [x] `tools/mem-measure.sh`: RSS, PSS. Số gốc đã đo ở phiên thật: RSS 573 MB, PSS 471 MB.

Ghi chú thực thi (2026-12-10): `golden-capture.sh` và `golden-diff.sh` mới chạy cho widget Resources, trong VM chứ không phải compositor lồng (VM là môi trường duy nhất có `qs` end-4 chạy thật). Dữ liệu giả là biến `NITINOL_FIXTURE_RESOURCES` với ba tệp `tools/fixture/resources/*.fixture` (không dùng đuôi `.env` vì hook riêng tư chặn); hai bản vá `golden-resources-*.patch` đưa cùng dữ liệu vào `qs`. Hiệu chỉnh: sàn 0,00 (chụp lặp, cả hai shell), trần là `mid` so với `wrong` (điểm 3,3 trên ngưỡng 1) và tự kiểm tra tổng hợp. Việc mở từng panel còn lại cho các giai đoạn panel; mục `tools/fixture/` đã xong sau đó (xem dòng trên).

### 0.11 Song hành với shell cũ

- [x] Bảng song hành trong `docs/WORKFLOW.md`: với mỗi tài nguyên dùng chung (tên D-Bus thông báo, StatusNotifierWatcher, agent polkit, gamma, idle, clipboard, lớp hình nền, khóa phiên), ghi ai sở hữu ở từng giai đoạn và núm tắt tương ứng ở mỗi bên. Ghi chú: bảng chỉ ghi chủ sở hữu hiện tại (tất cả qs, trừ thanh), không chia theo giai đoạn; phía qs mới có patch cho thông báo.
- [x] `tools/legacy-sync.sh` có hai cơ chế: (a) thay panel đã chuyển bằng một mẩu QML chỉ giữ `IpcHandler` và chuyển tiếp sang `nitinol msg`; (b) vá các singleton dịch vụ theo danh sách (ví dụ gỡ khối `NotificationServer`, `PolkitAgent`) nhưng giữ nguyên API của chúng. Khớp tên panel chính xác để `Bar` không trùng `VerticalBar`.

### 0.12 Triển khai và đưa lên GitHub

- [x] `just deploy`; unit systemd người dùng `nitinol.service` với `Restart=on-failure`; trình bọc khởi động rơi về `qs -c ii` nếu `nitinol` không chạy được. Ghi chú: `tools/deploy.sh` (+ `just deploy-rollback`, `deploy-status`), cài vào `~/.local/opt/nitinol/<git describe>` với `current`/`previous`; trình bọc là `tools/nitinol-launch.sh` (thử `systemctl --user start` 3 lần rồi `exec qs -c ii`); deploy chỉ ghi unit, không enable/start. Đã thử trên thư mục tạm, chưa chạy thật trên phiên.
- [x] `docs/WORKFLOW.md`: danh sách việc sau mỗi lần `pacman -Syu` (build lại, chạy kiểm tra khói, build lại gói Quickshell nếu cần).
- [x] `gitleaks` + quy tắc dữ liệu cá nhân trên toàn repo.
- [x] `gh repo create nitinol --public --source . --remote origin` rồi đẩy `main` (2026-12-06, bạn đồng ý, giữ email hiện tại trong lịch sử commit; chỉ đẩy `main`, các nhánh `p0/*` đẩy sau khi nghiệm thu). Bước này công khai nội dung: chỉ chạy sau khi bạn đồng ý tại thời điểm đó.
- [x] Tag `p0-done` (2026-12-10, sau khi bạn duyệt G2).

## File inventory

| File | Hành động | Ảnh hưởng test |
|---|---|---|
| cây Noctalia v5.6.0 | nhập | giữ bộ test gốc |
| `.github/`, `MAINTAINERS.md`, `PACKAGING.md`, `noctalia.scm`, `nix/`, `flake.*`, `default.nix` | xóa | - |
| `LICENSE`, `licenses/NOCTALIA-MIT.txt`, `CREDITS.md`, `README.md` | tạo/thay | - |
| các file trong bảng "Điểm đổi tên" | sửa | test mở khóa qua helper |
| `src/app/shell_ui.h`, `src/app/application*.{h,cpp}`, `src/app/main_loop.*` | tạo/sửa | bộ test gốc + test `ShellUi` |
| `src/ii/ii_shell_ui.{h,cpp}`, `src/ii/panels.tsv`, `src/ii/meson.build` | tạo | test đăng ký |
| `lib/render/` (lớp ngoài màn hình + mặt nạ), `lib/render/text/` (trục font) | sửa, nhánh thử nghiệm | test render |
| `src/net/http_client.*` | sửa: danh sách cho phép | test từ chối tên miền lạ |
| `src/system/telemetry_service.*`, `src/scripting/plugin_recommendations.*`, `src/dbus/network/external_ip_service.*`, `src/theme/community_*`, phần gọi API trong `src/system/location_service.*` | xóa/cắt | build |
| `src/ipc/ipc_service.cpp` | sửa: `SO_PEERCRED` | test từ chối UID khác |
| `core/**`, `src/core_bridge/rust_poll_source.*` | tạo | `cargo test` + test vòng đời |
| `assets/nitinol-default.toml`, `assets/nitinol.service` | tạo | kiểm `hyprctl layers` |
| `tools/**` (nested-run, fixture, golden-*, mem-measure, tokens-extract, config-defaults-extract, legacy-sync, pii-rules) | tạo | tự kiểm |
| `reference/end4/`, `reference/end4/defaults/config.json` | chép/sinh | chỉ đọc |
| `justfile`, `lefthook.yml`, `.gitignore` | sửa | - |
| `docs/{ARCHITECTURE-NITINOL,PORTING,WORKFLOW,BASELINE}.md` | tạo | - |

## Dependency map

- 0.1 → 0.2 → 0.3 → 0.4 → 0.5 (cổng dừng 2) → 0.6 → 0.7 → 0.8.
- 0.9 và 0.10 chạy song song với 0.6-0.8 sau khi 0.4 xong.
- 0.11 cần 0.10 (kê khai panel) và 0.6. 0.12 sau cùng.
- Xuất sang giai đoạn 1: `ShellUi`, kết quả thử nghiệm (mặt nạ, font, easing), cầu nối Rust, `tokens.h`, mặc định cấu hình, ảnh chuẩn, `legacy-sync`, `just deploy`.

## Test scenario matrix

| Mức | Kịch bản | Cách kiểm |
|---|---|---|
| Critical | Tiêu chí đi tiếp của 0.5 | báo cáo thử nghiệm trong `docs/BASELINE.md` |
| Critical | Với panel rỗng, `nitinol` không tạo lớp nào, không khóa, không nhận thông báo | `hyprctl layers`, `loginctl lock-session`, `busctl --user status` |
| Critical | Mở khóa qua helper đã đổi tên | test trong compositor lồng |
| Critical | Không có kết nối tới tên miền ngoài danh sách cho phép trong phiên chạy dài | nhật ký nftables / namespace mạng |
| Critical | Không dữ liệu cá nhân trong lịch sử git trước lần đẩy đầu | `gitleaks` + quy tắc riêng |
| High | Rust: khởi động, đánh thức, tắt đúng thứ tự, panic không làm sập | test vòng đời |
| High | Bộ test gốc không trượt thêm sau khi thêm `ShellUi` | `just test debug` so với mốc 0.3 |
| High | Bản lồng không đụng D-Bus phiên thật | kiểm tra ở 0.4 |
| High | Ảnh chuẩn lặp lại được; bản cố tình sai bị bắt | `tools/golden-diff.sh --self-test` |
| Medium | `just deploy` cài và lùi được về phiên bản trước | chạy thử |
| Medium | IPC từ chối UID khác | test |

## Verification

```
just check
tools/nested-run.sh --smoke
tools/golden-diff.sh --self-test
cargo test --manifest-path core/Cargo.toml
git tag --list p0-done
```

## Risk Assessment

| Rủi ro | Tín hiệu | Phản ứng |
|---|---|---|
| Thử nghiệm kỹ thuật không đạt | tiêu chí 0.5 trượt | dừng; báo lại với số liệu; không sang giai đoạn 1 |
| Thêm `ShellUi` làm hỏng UI gốc | test gốc trượt | sửa trong 0.6; UI gốc còn cần cho đến giai đoạn 8 để đối chiếu |
| Hyprland lồng không ổn | 0.4 thất bại | thử compositor khác cho phần chụp ảnh; phiên thật chỉ dùng bản `just deploy` |
| Cập nhật Arch làm hỏng build giữa chừng | lỗi liên kết hoặc soname | theo danh sách sau `pacman -Syu`; trình bọc rơi về `qs -c ii` |

## Security

- Không commit cấu hình cá nhân, ảnh chụp, đường dẫn home. Hook chạy ở mỗi commit và mỗi lần đẩy.
- Helper PAM: bản cài đặt chỉ dùng đường dẫn cố định; bỏ quy tắc tìm cạnh binary.
- Plugin và các đường gọi mạng thừa hưởng bị gỡ ngay ở giai đoạn này.

## Unresolved

1. Mục tiêu RAM cuối: chốt sau 0.5 và cập nhật `plan.md`.
2. Ước lượng giai đoạn 1 trở đi: tính lại sau 0.5.
