---
phase: 4
title: "Overview, tìm kiếm, dock"
status: pending
priority: P2
effort: "tính lại sau giai đoạn 1; ước lượng thô 4-5 tuần"
dependencies: [1]
---

# Phase 4: Overview, tìm kiếm, dock

<!-- Updated: Red Team Session 1 - thêm phím Super chạm, cử chỉ 4 ngón, dịch vụ bị sót; sửa chỗ chỉnh cliphist -->

Phác thảo (chế độ deep): chi tiết hóa ở bước khảo sát 4.0.

## Goal

Overview workspace có xem trước cửa sổ sống, thanh tìm kiếm (ứng dụng, tính toán, emoji, clipboard, lệnh) và dock của end-4 chạy trên `nitinol`.

## Phạm vi

| end-4 | Dòng | Đích | Tái dùng |
|---|---|---|---|
| `modules/ii/overview` | 1.399 | `src/ii/overview/` | `src/capture/` (screencopy), `hyprland-toplevel-mapping-v1`, `src/shell/switcher/` làm tham khảo |
| `services/LauncherSearch.qml`, `AppSearch.qml`, `LauncherApps.qml`, `Emojis.qml`, `Cliphist.qml`, `fuzzysort.js`, `levendist.js` | ~1.500 | module `search`, `clipboard` | `third_party/fzy` chỉ để đối chiếu |
| `modules/ii/dock` | 540 | `src/ii/dock/` | wlr-foreign-toplevel có sẵn; `src/shell/dock/` làm tham khảo |

## Rust mới

Module trong `nitinol-services`:

| Module | Nội dung |
|---|---|
| `search` | chỉ mục file `.desktop`, tìm mờ, tính toán qua `qalc`, emoji, tiền tố lệnh như end-4; lệnh do người dùng gõ chạy qua trình khởi chạy duy nhất |
| `clipboard` | bọc `cliphist` (list, decode, delete) |
| `taskbar_apps` | `services/TaskbarApps.qml`, `LauncherApps.qml`: ghim dock và launcher, lưu qua module `config` |

Giao diện điều khiển giữ đúng tên gốc: IPC `search toggle` (phím chạm Super ở `keybinds.lua:12-15`), `cliphistService update` (`execs.lua:20-21`, không cần sửa file nhờ mẩu chuyển tiếp), các phím `quickshell:overview*`, và cử chỉ 4 ngón ở `general.lua:28,35`. Thanh tìm kiếm có nút nhận diện nhạc dùng module `songrec` của giai đoạn 3. Các lệnh trong tìm kiếm mở panel của giai đoạn khác (ví dụ chọn hình nền) được gửi qua tên phím/IPC, không gọi trực tiếp mã của giai đoạn đó.

Xếp hạng tìm mờ phải cho cùng thứ tự kết quả với `fuzzysort.js` trên bộ truy vấn mẫu; nếu không đạt, port thuật toán `fuzzysort` thay vì dùng crate có sẵn.

## Tasks & Steps

- [ ] 4.0 Khảo sát: `ScreencopyView` dùng thế nào trong `overview/` và `dock/`; khả năng của `src/capture/screencopy_*`; cách end-4 kéo thả cửa sổ giữa workspace (`DropArea`); ghi `reports/phase-04-scout.md`; bổ sung File inventory và Test matrix.
- [ ] 4.1 `kit/window_preview`: control hiển thị texture cửa sổ sống từ screencopy, có giới hạn tần số khung hình.
- [ ] 4.2 Lưới workspace: vị trí và kích thước cửa sổ theo `hyprctl clients`, kéo thả đổi workspace, click để focus.
- [ ] 4.3 Module `search` + thanh tìm kiếm + danh sách kết quả ảo hóa (`virtual_list_view`).
- [ ] 4.4 Module `clipboard` + chế độ clipboard và emoji của overview (`SUPER + V`, `SUPER + .`).
- [ ] 4.5 Dock: ghim, cửa sổ đang mở, xem trước khi hover, tự ẩn.
- [ ] 4.6 Chuyển giao: `legacy-sync` gỡ Overview và Dock, để lại mẩu chuyển tiếp IPC `search` và `cliphistService`; kiểm mỗi phím (`SUPER + Tab`, `SUPER + V`, `SUPER + Period`, chạm Super, cử chỉ 4 ngón) gây đúng một hành động và `fuzzel` không bật kèm; đo RAM; tag `p4-done`.

## Song song

- Chạy song song với giai đoạn 5 và 7.
- Trong giai đoạn: module `search` và `clipboard` (Rust) song song với 4.1-4.2 (C++); dock (4.5) chỉ cần 4.1.
- `kit/window_preview` do giai đoạn này sở hữu; giai đoạn 6 (chọn vùng) không dùng nó mà dùng ảnh tĩnh.

## Verification

```
just check
cargo test -p nitinol-services --manifest-path core/Cargo.toml
tools/golden-diff.sh overview overview-search overview-clipboard overview-emoji dock
```

Kịch bản thủ công: 6 cửa sổ trên 3 workspace, kéo một cửa sổ sang workspace khác; tìm app bằng tên gõ sai một ký tự; dán một mục clipboard dạng ảnh; hover dock xem trước.

## Risk Assessment

| Rủi ro | Tín hiệu | Phản ứng |
|---|---|---|
| Xem trước sống tốn GPU/RAM | PSS tăng mạnh khi mở overview, quạt quay | giới hạn khung hình, giải phóng texture khi đóng; phương án lùi: ảnh tĩnh làm mới theo chu kỳ |
| Screencopy theo từng cửa sổ không được Hyprland 0.57 hỗ trợ qua giao thức Noctalia đang dùng | không lấy được ảnh cửa sổ ở workspace khác | khảo sát 4.0 phải trả lời; phương án: `hyprland-toplevel-export` hoặc `ext-image-copy-capture` |
| Thứ tự kết quả tìm kiếm khác end-4 | bộ truy vấn mẫu lệch | port `fuzzysort` nguyên thuật toán |
| GPU lai: screencopy qua dmabuf lỗi | texture đen | lùi về đường shm |
