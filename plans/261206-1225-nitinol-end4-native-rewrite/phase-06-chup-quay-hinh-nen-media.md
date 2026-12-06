---
phase: 6
title: "Chụp vùng, quay màn hình, chọn hình nền, điều khiển media"
status: pending
priority: P2
effort: "tính lại sau giai đoạn 1; ước lượng thô 3-4 tuần"
dependencies: [1]
---

# Phase 6: Chụp vùng, quay màn hình, chọn hình nền, điều khiển media

<!-- Updated: Red Team Session 1 - thêm script và phím bị sót, ảnh mẫu tự tạo, ranh giới với giai đoạn 2 -->

Phác thảo (chế độ deep): chi tiết hóa ở bước khảo sát 6.0.

## Goal

Bộ công cụ chụp vùng (chụp, OCR, tìm bằng ảnh, quay), bộ chọn hình nền kèm đổi màu Material, và panel điều khiển media của end-4 chạy trên `nitinol`; toàn bộ script Python/bash liên quan được thay bằng Rust.

## Phạm vi

| end-4 | Dòng | Đích |
|---|---|---|
| `modules/ii/regionSelector`, `common/utils/ScreenshotAction.qml` | 1.200 | `src/ii/region_selector/`, module `capture` |
| `scripts/videos/record.sh`, `overlay/recorder/Recorder.qml` (phần logic) | ~200 | module `capture` (điều khiển `wf-recorder`) |
| `modules/ii/wallpaperSelector`, `services/Wallpapers.qml` | 859 | `src/ii/wallpaper_selector/`, module `wallpaper` |
| `scripts/colors/*` (switchwall.sh, applycolor.sh, generate_colors_material.py, scheme_for_image.py), `services/MaterialThemeLoader.qml` | ~900 | mở rộng module `theme` |
| `scripts/thumbnails/*` | ~200 | module `wallpaper` |
| `scripts/images/find_regions.py` (bộ chọn vùng dùng) | ~100 | module `capture` |
| `scripts/colors/random/random_konachan_wall.sh`, `random_osu_wall.sh`; phím `wallpaperSelectorRandom` (`keybinds.lua:51`) | ~100 | module `wallpaper` |
| `scripts/colors/code/material-code-set-color.sh`, `scripts/colors/terminal/*` | ~100 | module `theme` |
| `scripts/ai/gemini-categorize-wallpaper.sh` | - | KHÔNG port (thuộc phần AI đã loại); `switchwall` mới bỏ bước này |
| `modules/ii/mediaControls`, `services/MprisController.qml` | 727 | `src/ii/media_controls/` trên `MprisService` có sẵn |

## Rust mới

Module trong `nitinol-services`:

| Module | Nội dung | Thay cho |
|---|---|---|
| `capture` | chụp vùng ra file/clipboard, gọi OCR và tìm ảnh như script cũ, điều khiển quay | bash + `grim`/`slurp`/`wf-recorder` gọi rời |
| `wallpaper` | quét thư mục, thumbnail có cache, áp hình nền | `Wallpapers.qml`, `thumbgen.py` |
| `theme` (mở rộng) | sinh bảng màu Material từ ảnh bằng `material-colors`; ghi file màu cho Hyprland, terminal, GTK, KDE như `applycolor.sh` | Python + bash |

Đầu ra của module `theme` phải trùng định dạng file mà các ứng dụng khác đang đọc (`~/.config/hypr/hyprland/colors.lua`, `hyprlock/colors.conf`, kitty, fuzzel...). Kiểm bằng cách chạy script cũ và module mới trên cùng một ảnh rồi so file.

## Tasks & Steps

- [ ] 6.0 Khảo sát: đọc `switchwall.sh`, `applycolor.sh`, hai file Python màu, `RegionSelection.qml`, `src/capture/` (32 file), `src/shell/wallpaper/`; liệt kê mọi file mà script màu ghi ra; ghi `reports/phase-06-scout.md`; bổ sung File inventory và Test matrix.
- [ ] 6.1 Module `theme` sinh màu + ghi file; test so với đầu ra script cũ trên 5 ảnh mẫu.
- [ ] 6.2 Module `wallpaper` + bộ chọn hình nền (lưới ảo hóa, tìm kiếm, ngẫu nhiên).
- [ ] 6.3 Bộ chọn vùng: lớp phủ toàn màn hình trên ảnh tĩnh, bắt cạnh cửa sổ, các chế độ chụp/OCR/tìm ảnh/quay.
- [ ] 6.4 Module `capture`: quay, dừng; chỉ báo đang quay trên bar là widget mới trong file mới. Giữ đúng tên IPC `region` và các phím `quickshell:region*` kể cả `regionRecordWithSound`; các dòng gọi thẳng `record.sh` ở `keybinds.lua:88-92` tiếp tục chạy script cũ cho đến giai đoạn 8.
- [ ] 6.5 Panel media: ảnh bìa, màu theo ảnh, thanh tiến độ, nhiều trình phát, hiệu ứng sóng (`cava`).
- [ ] 6.6 Chuyển giao: `legacy-sync` gỡ ba panel và vá `shell.qml` bỏ `MaterialThemeLoader.reapplyTheme()`, `Wallpapers.load()` (để `qs` không giành lại màu và hình nền); giữ IPC `theme`, `wallpapers`, `mpris`, `mediaControls`, `wallpaperSelector`, `region`; kiểm mỗi phím gây đúng một hành động và `hyprshot` không bật kèm; đo RAM; tag `p6-done`.

## Song song

- Chạy song song với giai đoạn 2 và 3.
- Trong giai đoạn có ba nhánh gần như độc lập: (6.1 → 6.2), (6.3 → 6.4), (6.5).
- Điểm chạm chung: module `theme` (do giai đoạn 1 tạo). Giai đoạn này thêm file `generate` và `apply`; không sửa file đọc màu.
- `scripts/images/least_busy_region.py` thuộc giai đoạn 2; `text_color.py` thuộc giai đoạn 7.
- Ràng buộc với giai đoạn 2: nền (`src/ii/background/`) hiển thị hình nền mà giai đoạn này đổi. Giao kèo: hình nền hiện hành là khóa `background.wallpaperPath` do module `config` đọc và ghi (phần ghi đã có từ giai đoạn 1); hai giai đoạn chỉ gặp nhau ở đó.

## Verification

```
just check
cargo test -p nitinol-services --manifest-path core/Cargo.toml
tools/golden-diff.sh region-selector wallpaper-selector media-controls
tools/theme-parity.sh tools/fixture/walls/*
```

Ảnh mẫu cho `theme-parity` là 5 ảnh tự tạo hoặc có giấy phép tự do đặt trong `tools/fixture/walls/` (end-4 không kèm bộ ảnh mẫu; không dùng hình nền cá nhân).

Kịch bản thủ công: đổi hình nền và kiểm tra màu ở bar, terminal, Hyprland; chụp vùng vào clipboard; quay 10 giây có âm thanh; đổi sáng/tối.

## Risk Assessment

| Rủi ro | Tín hiệu | Phản ứng |
|---|---|---|
| Màu sinh bằng `material-colors` lệch so với thư viện Python end-4 dùng | `theme-parity` lệch quá ngưỡng ΔE | giữ gọi script Python cho bước sinh màu; chỉ thay phần áp màu |
| Script áp màu đụng nhiều ứng dụng ngoài (KDE, GTK, VS Code) | một ứng dụng không đổi màu | port từng đích một, mỗi đích một test so file |
| Quay màn hình trên GPU lai | file hỏng hoặc đen | giữ nguyên tham số `wf-recorder` của script cũ |
