---
phase: 8
title: "App cài đặt, gỡ Quickshell, dọn Noctalia"
status: pending
priority: P2
effort: "tính lại sau giai đoạn 1; ước lượng thô 4-5 tuần"
dependencies: [2, 3, 4, 5, 6, 7]
---

# Phase 8: App cài đặt, gỡ Quickshell, dọn Noctalia

<!-- Updated: Red Team Session 1 - tách việc thay dịch vụ sang giai đoạn 9; ghi cấu hình đã dời về giai đoạn 1; sửa chỗ chỉnh phím; thêm dịch vụ và tham chiếu bị sót -->

Phác thảo (chế độ deep): chi tiết hóa ở bước khảo sát 8.0.

## Goal

App cài đặt và màn hình chào của end-4 chạy trên `nitinol`; Quickshell không còn chạy và không còn là phụ thuộc; code Noctalia không dùng đã bị xóa. Đây là mốc hoàn thành chính của dự án (bản `v0.1.0`). Việc thay các dịch vụ C++ còn lại bằng Rust thuộc giai đoạn 9.

## Phạm vi

| Việc | Nguồn | Đích |
|---|---|---|
| App cài đặt | `modules/settings` (3.140 dòng), `settings.qml` | `src/ii/settings/` là cửa sổ thường (`ToplevelSurface` trong `lib/wayland`) |
| Màn hình chào, hộp thoại kill | `welcome.qml`, `killDialog.qml`, `services/ConflictKiller.qml`, `FirstRunExperience.qml` | `src/ii/welcome/` |
| Dịch vụ còn lại của end-4 | `services/Updates.qml`, `SystemInfo.qml`, `Privacy.qml`, `LatexRenderer.qml`, `scripts/kvantum/*` | module Rust tương ứng hoặc ghi rõ lý do không port |
| Gỡ Quickshell | `ii-legacy`, `qsConfig`, mọi tham chiếu `qs` trong cấu hình Hyprland | cấu hình chỉ còn `nitinol` |
| Dọn Noctalia | `src/shell/*` gốc, `src/scripting`, `third_party/luau`, `src/calendar` (CalDAV), `src/compositors/{dwl,kde,labwc,mango,niri,sway,umbriel}`, cài đặt/plugin, phần còn lại của chuỗi `noctalia` | xóa hoặc đổi tên |

Phần ghi `config.json` đã có từ giai đoạn 1; giai đoạn này chỉ dùng.

## Tham chiếu `qs` phải xử lý khi gỡ (đã xác minh)

| File | Nội dung |
|---|---|
| `~/.config/hypr/hyprland/keybinds.lua` | mọi dòng `qs -c $qsConfig ipc call ...`, các chuỗi dự phòng `qsIsAlive \|\|` (dòng 12, 37, 55, 63, 66, 70, 72, 88, 90), `killall ... qs` (dòng 56), các dòng gọi thẳng script trong `~/.config/quickshell/ii/scripts/` |
| `~/.config/hypr/hyprland/execs.lua` | dòng khởi động `qs` (6), `cliphistService` (20-21) |
| `~/.config/hypr/hyprland/general.lua` | cử chỉ `quickshell:overviewWorkspacesToggle` (28, 35) |
| `~/.config/hypr/hyprland/rules.lua` | quy tắc lớp `quickshell:*` (136-166) |
| `~/.config/hypr/hyprland/variables.lua` | `qsConfig` (5), `settingsApp` |
| `~/.config/hypr/hypridle.conf` | đã xử lý ở giai đoạn 5 |
| `~/.config/hypr/hyprlock/colors.conf` | đường dẫn tới thư mục Quickshell (12) |

Các file trên do trình cài đặt dots đồng bộ. Cách xử lý được chọn ở 8.0 giữa: (a) giữ tên `quickshell:*` và lệnh `qs` qua một trình thay thế `qs` nhỏ do `nitinol` cài (chuyển tiếp `ipc call` sang `nitinol msg`, trả lời `TEST_ALIVE`), nên không phải sửa file nào; hoặc (b) sửa trực tiếp các file gốc và chấp nhận phải áp lại sau mỗi lần cập nhật dots. Mặc định là (a).

## Tasks & Steps

- [ ] 8.0 Khảo sát: liệt kê panel và dịch vụ `qs` còn sống; đo phần `src/` còn được tham chiếu bằng `-Wl,--gc-sections --print-gc-sections`; lập danh sách xóa theo thư mục; chọn (a) hay (b) ở trên; ghi `reports/phase-08-scout.md`; bổ sung File inventory và Test matrix.
- [ ] 8.1 App cài đặt: đủ các trang như bản gốc; mở bằng lệnh `nitinol settings`.
- [ ] 8.2 Màn hình chào và xử lý xung đột (dunst/mako, agent khác).
- [ ] 8.3 Dịch vụ còn lại của end-4 theo bảng phạm vi.
- [ ] 8.4 Trình thay thế `qs` (nếu chọn a); script trong `~/.config/quickshell/ii/scripts/` mà phím còn gọi được chuyển sang lệnh `nitinol` tương đương.
- [ ] 8.5 Tuần chạy thử không có `qs`: bỏ dòng khởi động `qs`, giữ gói cài đặt; kiểm mỗi phím trong `keybinds.lua` gây đúng một hành động; ghi mọi thiếu hụt.
- [ ] 8.6 Gỡ Quickshell: xóa `~/.config/quickshell/ii-legacy`. Gỡ gói `illogical-impulse-quickshell-git` là lệnh `sudo pacman -Rns` do bạn tự chạy sau khi xác nhận; giữ `~/.config/quickshell/ii` thêm một tháng làm đường lùi.
- [ ] 8.7 Dọn Noctalia: xóa theo danh sách 8.0, mỗi thư mục một commit, `just check` sau mỗi commit. Bỏ cài đặt `ShellUi` của UI gốc. Xử lý phần còn lại của danh sách chuỗi `noctalia` lập ở giai đoạn 0.
- [ ] 8.8 Chạy lại toàn bộ bảng kiểm thử khóa của giai đoạn 5.
- [ ] 8.9 Đo cuối: RAM (bản release), thời gian khởi động, số dòng theo ngôn ngữ; cập nhật `README.md`, `docs/ARCHITECTURE-NITINOL.md`; tag `v0.1.0`.

## Tiêu chí hoàn thành (bản 0.1)

- [ ] `pgrep -x qs` không trả kết quả sau khi đăng nhập; mỗi phím tắt trong `keybinds.lua` gây đúng một hành động.
- [ ] Mọi panel trong `src/ii/panels.tsv` đạt so sánh với ảnh chuẩn.
- [ ] PSS của `nitinol` dưới mục tiêu đã chốt sau thử nghiệm 0.5.
- [ ] Không có kết nối tới tên miền ngoài danh sách cho phép trong một phiên chạy dài.
- [ ] `docs/PORTING.md` không còn mục "chưa port" nào ngoài danh sách không làm.

## Song song

- Giai đoạn này chạy sau cùng. 8.1, 8.2, 8.3 độc lập theo thư mục. 8.5 → 8.6 → 8.7 → 8.8 bắt buộc tuần tự.

## Verification

```
just check
cargo test --workspace --manifest-path core/Cargo.toml
tools/golden-diff.sh --all
tools/mem-measure.sh "$(pgrep -x nitinol)"
```

## Risk Assessment

| Rủi ro | Tín hiệu | Phản ứng |
|---|---|---|
| Xóa nhầm code Noctalia đang dùng | build hoặc test trượt sau một commit xóa | mỗi thư mục một commit, lùi đúng commit đó |
| Sau khi gỡ `qs` mới phát hiện thiếu tính năng | ghi nhận trong tuần 8.5 | không sang 8.6 khi còn mục chặn |
| Lệnh dự phòng trong `keybinds.lua` chạy kèm | hai ứng dụng cùng bật trên một phím | trình thay thế `qs` phải trả lời kiểm tra còn sống; kiểm từng phím ở 8.5 |
| Cập nhật dots ghi đè file đã sửa (nếu chọn b) | phím trở về hành vi cũ | danh sách việc sau cập nhật trong `docs/WORKFLOW.md` |

## Security

- Lệnh gỡ gói và xóa cấu hình cũ không hoàn tác được: do bạn chạy tay, sau tuần chạy thử.
- Trình thay thế `qs` chỉ chuyển tiếp các target có trong danh sách cố định.
