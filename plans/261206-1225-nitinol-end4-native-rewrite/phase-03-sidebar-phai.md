---
phase: 3
title: "Sidebar phải"
status: pending
priority: P2
effort: "tính lại sau giai đoạn 1; ước lượng thô 4-5 tuần"
dependencies: [1]
---

# Phase 3: Sidebar phải

<!-- Updated: Red Team Session 1 - bỏ cơ chế cờ rust/cpp, thêm dịch vụ bị sót, chủ quyền ô nhập -->

Phác thảo (chế độ deep): chi tiết hóa ở bước khảo sát 3.0.

## Goal

Sidebar phải của end-4 (nút bật tắt nhanh, wifi, bluetooth, âm lượng, lịch, todo, pomodoro, danh sách thông báo) chạy trên `nitinol`.

## Phạm vi

Nguồn: `reference/end4/modules/ii/sidebarRight/` (4.142 dòng, 56 file), `modules/common/models/quickToggles/`.

| Khối | Nguồn chính | Đích |
|---|---|---|
| Khung sidebar + tab | `SidebarRight.qml`, `SidebarRightContent.qml` | `src/ii/sidebar_right/`, `src/ii/kit/sidebar_frame.*` |
| Nút bật tắt nhanh (wifi, bluetooth, DND, chế độ tối, game mode, WARP, EasyEffects, chống ngủ, đêm) | `quickToggles/` | `src/ii/sidebar_right/toggles/` |
| Hộp thoại wifi | `wifiNetworks/` | `src/ii/sidebar_right/wifi/` |
| Hộp thoại bluetooth | `bluetoothDevices/` | `src/ii/sidebar_right/bluetooth/` |
| Trộn âm lượng | `volumeMixer/` | `src/ii/sidebar_right/volume/` |
| Lịch, todo, pomodoro | `calendar/`, `todo/`, `pomodoro/` | `src/ii/sidebar_right/{calendar,todo,pomodoro}/` |
| Danh sách thông báo | `notifications/` | dùng `kit/notification_item` của giai đoạn 2 |

## Rust mới (dịch vụ không có trong Noctalia)

Tất cả là module trong crate `nitinol-services`.

| Module | Thay cho | Ghi chú |
|---|---|---|
| `todo` | `services/Todo.qml` | file JSON, giữ định dạng cũ |
| `timer` | `services/TimerService.qml` | pomodoro, bấm giờ; trạng thái qua module `persistent` |
| `toggles` | logic trong `models/quickToggles/*`, WARP, EasyEffects | lệnh gọi bằng mảng tham số |
| `hyprland_config` | `services/HyprlandConfig.qml`, `scripts/hyprland/hyprconfigurator.py` | game mode sửa cấu hình Hyprland |
| `anti_flashbang` | `services/HyprlandAntiFlashbangShader.qml` và hai file glsl | nút bật tắt và hộp thoại ánh sáng đêm |
| `songrec` | `services/SongRec.qml`, `scripts/musicRecognition/recognize-music.sh` | nút nhận diện nhạc; giai đoạn 4 dùng lại |

## Dịch vụ C++ dùng tạm

Mạng, bluetooth, PipeWire, thông báo: giai đoạn này dùng dịch vụ C++ của Noctalia. Panel `ii` không giữ con trỏ tới lớp dịch vụ cụ thể mà đọc qua các `*_store` trong `src/core_bridge/` (snapshot + lệnh). Nhờ đó việc thay dịch vụ bằng Rust ở giai đoạn 9 không phải sửa panel. Không có cờ chạy song song hai bản.

## Tasks & Steps

- [ ] 3.0 Khảo sát: đọc 56 file QML, `src/shell/control_center/` (34 file), các dịch vụ mạng/bluetooth/PipeWire của Noctalia; ghi `reports/phase-03-scout.md`; bổ sung File inventory và Test matrix.
- [ ] 3.1 `kit/sidebar_frame`: layer surface bên phải, trượt vào/ra, focus grab (`focus_grab_service` có sẵn), đóng khi click ngoài.
- [ ] 3.2 Nút bật tắt nhanh + module `toggles`.
- [ ] 3.3 Trộn âm lượng trên `PipeWireService` có sẵn.
- [ ] 3.4 Hộp thoại wifi và bluetooth trên dịch vụ C++ có sẵn.
- [ ] 3.5 Lịch, todo (module `todo`), pomodoro (module `timer`).
- [ ] 3.6 Danh sách thông báo.
- [ ] 3.7 Chuyển giao: `legacy-sync` gỡ SidebarRight, để lại mẩu chuyển tiếp IPC `sidebarRight`; phím `quickshell:sidebarRightToggle` giữ nguyên tên; kiểm `SUPER + N` gây đúng một hành động; đo RAM.
- [ ] 3.8 Chế độ mật khẩu cho `lib/ui/controls/input` (giai đoạn này là chủ của mọi thay đổi ô nhập trong đợt A; giai đoạn 4, 5, 7 chỉ dùng hoặc gửi yêu cầu về đây).
- [ ] Tag `p3-done`.

## Song song

- Chạy song song với giai đoạn 2 và 6.
- Trong giai đoạn: sau 3.1, các mục 3.2-3.6 độc lập theo thư mục; các module Rust mới độc lập với UI sau khi chốt file cầu nối.
- `kit/sidebar_frame` do giai đoạn này sở hữu; giai đoạn 7 dùng lại.
- Thanh trượt độ sáng dùng module `brightness` của giai đoạn 2; ánh sáng đêm dùng module `hyprsunset` của giai đoạn 1.

## Verification

```
just check
cargo test --manifest-path core/Cargo.toml
tools/golden-diff.sh sidebar-right sidebar-right-wifi sidebar-right-bluetooth sidebar-right-volume sidebar-right-calendar
```

Kịch bản thủ công: kết nối wifi có mật khẩu, ghép và ngắt một thiết bị bluetooth, đổi âm lượng theo từng ứng dụng, thêm/xóa todo rồi khởi động lại, chạy một phiên pomodoro.

## Risk Assessment

| Rủi ro | Tín hiệu | Phản ứng |
|---|---|---|
| Nhập mật khẩu wifi cần ô nhập có che ký tự | thiếu chế độ password trong `input` | làm ở 3.8; giai đoạn 5 dùng lại |
| Dịch vụ mạng C++ thiếu trường hợp end-4 có (ví dụ cổng đăng nhập mạng) | hộp thoại wifi thiếu chức năng so với bản gốc | bổ sung tối thiểu vào dịch vụ C++; ghi vào danh sách giai đoạn 9 |
| Tên wifi hoặc tên thiết bị chứa ký tự đặc biệt | lệnh hỏng hoặc bị chèn | không bao giờ đưa các chuỗi này vào chuỗi shell (quy tắc giai đoạn 0) |
