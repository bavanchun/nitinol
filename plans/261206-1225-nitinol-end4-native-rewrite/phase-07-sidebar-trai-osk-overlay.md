---
phase: 7
title: "Sidebar trái (trừ AI), bàn phím ảo, cheatsheet, overlay, dịch màn hình"
status: pending
priority: P3
effort: "tính lại sau giai đoạn 1; ước lượng thô 4-5 tuần"
dependencies: [1, 3, 6]
---

# Phase 7: Sidebar trái, bàn phím ảo, cheatsheet, overlay, dịch màn hình

<!-- Updated: Red Team Session 1 - phụ thuộc giai đoạn 6, đủ 7 widget overlay, dịch màn hình dùng Google Cloud, danh sách CDN Booru -->

Phác thảo (chế độ deep): chi tiết hóa ở bước khảo sát 7.0. Noctalia gần như không có phần tương ứng nào, nên đây là giai đoạn viết mới nhiều nhất.

## Goal

Các panel còn lại của họ `ii` chạy trên `nitinol`: sidebar trái với tab Dịch và Anime (không có chat AI), bàn phím ảo, bảng phím tắt, lớp overlay và dịch màn hình.

## Phạm vi

| end-4 | Dòng | Đích |
|---|---|---|
| `sidebarLeft/SidebarLeft*.qml`, `Translator.qml`, `translator/` | ~750 | `src/ii/sidebar_left/` |
| `sidebarLeft/Anime.qml`, `anime/`, `services/Booru.qml` | ~1.500 | `src/ii/sidebar_left/anime/`, module `booru` |
| `services/Translation.qml`, `scripts/ai/gemini-translate.sh` | ~200 | module `translate` (bọc `trans`) |
| `modules/ii/onScreenKeyboard`, `services/Ydotool.qml` | 694 | `src/ii/osk/` (giao thức virtual-keyboard có sẵn trong `protocols/`) |
| `modules/ii/cheatsheet`, `services/HyprlandKeybinds.qml` | 879 | `src/ii/cheatsheet/`, module `keybinds` |
| `modules/ii/overlay`: đủ 7 widget `crosshair`, `floatingImage`, `fpsLimiter`, `notes`, `recorder`, `resources`, `volumeMixer` | 1.789 | `src/ii/overlay/` |
| `modules/ii/screenTranslator`, `services/GoogleCloud.qml`, `services/gCloud/*`, `services/KeyringStorage.qml`, `scripts/images/text_color.py` | ~900 | `src/ii/screen_translator/`, module `gcloud`, `keyring` |

**Ngoài phạm vi (đã chốt):** `sidebarLeft/AiChat.qml`, `aiChat/`, `services/Ai.qml`, `services/ai/`. Tab AI không xuất hiện trong sidebar trái mới; không để lại nút hay chỗ trống.

## Rust mới

Module trong `nitinol-services`:

| Module | Nội dung |
|---|---|
| `booru` | truy vấn các API Booru như `Booru.qml`, tải ảnh có cache, lọc nội dung theo `config.json`; trạng thái qua `persistent` |
| `translate` | bọc `trans`, danh sách ngôn ngữ, lịch sử |
| `keybinds` | đọc `hyprctl binds -j`, nhóm theo mô tả cho cheatsheet |
| `gcloud` | Vision (OCR) và Translate của Google Cloud như bản gốc; thêm tên miền vào danh sách cho phép |
| `keyring` | đọc khóa API qua Secret Service (`secret-tool` như `KeyringStorage.qml`); không ghi khóa ra file hay log |

## Tasks & Steps

- [ ] 7.0 Khảo sát: đọc QML nguồn của cả năm khối; đọc đủ 7 widget con của overlay (17 file); kiểm tra `lib/ui/controls/input` đủ cho ô nhập nhiều dòng của tab Dịch chưa; ghi `reports/phase-07-scout.md`; bổ sung File inventory và Test matrix.
- [ ] 7.1 Sidebar trái: khung dùng lại `kit/sidebar_frame` (giai đoạn 3), ghim/tách cửa sổ (`SUPER + ALT + A`).
- [ ] 7.2 Tab Dịch + module `translate`.
- [ ] 7.3 Tab Anime + module `booru`: lưới ảnh ảo hóa, tải dần, mở/lưu ảnh.
- [ ] 7.4 Bàn phím ảo: bố cục từ `layouts.js`, gửi phím qua virtual-keyboard, ghim trên cùng.
- [ ] 7.5 Cheatsheet: tab phím tắt (module `keybinds`) và bảng tuần hoàn (`periodic_table.js` chuyển thành dữ liệu tĩnh).
- [ ] 7.6 Overlay: khung kéo thả widget và đủ 7 widget con; vị trí lưu qua module `persistent`. Widget `recorder` dùng module `capture` của giai đoạn 6; `volumeMixer` dùng lại phần trộn âm lượng của giai đoạn 3.
- [ ] 7.7 Dịch màn hình: chụp (module `capture`), OCR và dịch qua `gcloud`, chọn màu chữ như `text_color.py`, phủ chữ dịch lên vị trí gốc.
- [ ] 7.8 Chuyển giao: `legacy-sync` gỡ các panel, để lại mẩu chuyển tiếp IPC và giữ tên phím gốc; kiểm `SUPER + A/B/O`, `SUPER + K`, `SUPER + /`, `SUPER + G`, `SUPER + SHIFT + T` mỗi phím gây đúng một hành động; đo RAM; tag `p7-done`.

## Song song

- Chạy song song với giai đoạn 4 và 5. Cần `kit/sidebar_frame` của giai đoạn 3 và module `capture` của giai đoạn 6 (phụ thuộc cứng: 7.6 và 7.7).
- Trong giai đoạn có năm nhánh độc lập theo thư mục: sidebar trái (7.1-7.3), OSK (7.4), cheatsheet (7.5), overlay (7.6), dịch màn hình (7.7). Các module Rust độc lập với nhau.
- Nếu cần ô nhập nhiều dòng có bộ gõ mà `lib/ui/controls/input` chưa đủ, thay đổi được gửi về chủ của ô nhập (giai đoạn 3) hoặc làm sau khi đợt A đã merge.

## Verification

```
just check
cargo test -p nitinol-services --manifest-path core/Cargo.toml
tools/golden-diff.sh sidebar-left-translator sidebar-left-anime osk cheatsheet-keybinds cheatsheet-periodic overlay screen-translator
```

Kịch bản thủ công: dịch một đoạn tiếng Việt có dấu gõ bằng bộ gõ; cuộn 200 ảnh ở tab Anime không giật; gõ vào terminal bằng bàn phím ảo; kéo một widget overlay rồi khởi động lại vẫn đúng vị trí.

## Risk Assessment

| Rủi ro | Tín hiệu | Phản ứng |
|---|---|---|
| Ô nhập nhiều dòng với bộ gõ tiếng Việt lỗi | mất dấu hoặc lặp ký tự | sửa trong `lib/ui/controls/input`; thêm test preedit; đây là điều kiện chặn của 7.2 |
| Tab Anime giữ quá nhiều texture | PSS tăng theo số ảnh đã cuộn | giải phóng texture ngoài vùng nhìn; giới hạn cache |
| Overlay quá rộng | 7.6 kéo dài hơn mọi mục khác | không tự cắt widget nào; nếu cần cắt thì dừng và hỏi bạn |
| API Booru đổi hoặc chặn | lỗi HTTP | giữ đúng danh sách nhà cung cấp và tham số của `Booru.qml`; lỗi hiển thị như bản gốc |

## Security

- `booru`: URL ảnh đến từ phản hồi API và nằm ở máy chủ khác với API, nên mỗi nhà cung cấp có danh sách CDN https cố định; giới hạn kích thước ảnh giải mã; ảnh lưu vào thư mục cache người dùng.
- Khóa Google Cloud chỉ nằm trong keyring.
- Bàn phím ảo không ghi log phím.
