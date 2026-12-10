---
title: "nitinol: viết lại end-4 (illogical-impulse) thành shell native C++ + lõi Rust"
description: "Fork Noctalia v5.6.0 làm engine, dựng lại giao diện end-4 họ ii từng panel, gỡ Quickshell, rồi thay dịch vụ C++ bằng Rust."
status: in-progress
priority: P1
effort: "chưa chốt; tính lại sau tuần thử nghiệm ở giai đoạn 0 (ước lượng thô ban đầu 4-6 tháng là quá thấp)"
branch: main
tags: [refactor, frontend, infra, experimental]
blockedBy: []
blocks: []
created: 2026-12-06
---

# nitinol: end-4 native (C++ UI + lõi Rust)

## Overview

Fork Noctalia v5.6.0 làm engine, dựng lại giao diện end-4 họ `ii` từng panel, gỡ Quickshell, rồi thay các dịch vụ C++ còn lại bằng Rust. Chế độ plan: **deep** (giai đoạn 0 và 1 chi tiết; 2-9 là phác thảo, mỗi giai đoạn có bước khảo sát riêng trước khi làm).

Bằng chứng nền nằm ở `reports/scout-report.md` (cục bộ, không đưa lên git vì chứa thông tin máy).

## Hợp đồng

- **Kết quả:** shell `nitinol` nhìn giống end-4 commit 21733c3c, không còn Quickshell/Qt.
- **Ràng buộc:** fork một lần từ tag `v5.6.0`, không kéo upstream; `qs` luôn chạy lại được cho đến hết giai đoạn 8; chỉ Hyprland; đọc và ghi `~/.config/illogical-impulse/config.json` đúng định dạng; giữ nguyên tổ hợp phím, tên phím `quickshell:*` và tên lớp; giữ đa ngôn ngữ; repo công khai GPL-3.0, giữ ghi nhận MIT của Noctalia.
- **Không làm:** chat AI sidebar trái (kèm `gemini-categorize-wallpaper`), họ `waffle`, plugin Luau, compositor khác, CI trên GitHub (hoãn theo yêu cầu).
- **Mốc chính (`v0.1.0`, cuối giai đoạn 8):** mỗi panel đạt so sánh với ảnh chuẩn; `qs` không còn chạy; PSS của `nitinol` dưới mục tiêu chốt sau thử nghiệm 0.5 (gốc: 471 MB).
- **Mốc sau (`v0.2.0`, giai đoạn 9):** dịch vụ dữ liệu là Rust. Lớp bảo mật (khóa phiên, PAM, polkit) ở lại C++ vĩnh viễn.
- **Ngoại lệ có chủ đích so với "nhìn không đổi":** bề mặt khóa đặc thay cho trong suốt; keyring mở qua PAM thay cho biến môi trường.

## Phases

| Phase | Name | Status | Phụ thuộc |
|-------|------|--------|-----------|
| 0 | [Khởi tạo, thử nghiệm kỹ thuật, nền móng](./phase-00-khoi-tao.md) | Completed | - |
| 1 | [Thanh bar](./phase-01-thanh-bar.md) | In progress | 0 |
| 2 | [Panel nhỏ: OSD, popup thông báo, bo góc, nền, bar dọc](./phase-02-panel-nho.md) | Pending | 1 |
| 3 | [Sidebar phải](./phase-03-sidebar-phai.md) | Pending | 1 |
| 4 | [Overview, tìm kiếm, dock](./phase-04-overview-tim-kiem-dock.md) | Pending | 1 |
| 5 | [Phiên, khóa màn hình, polkit](./phase-05-phien-khoa-polkit.md) | Pending | 1, 2 |
| 6 | [Chụp vùng, quay, hình nền, media](./phase-06-chup-quay-hinh-nen-media.md) | Pending | 1 |
| 7 | [Sidebar trái, bàn phím ảo, cheatsheet, overlay](./phase-07-sidebar-trai-osk-overlay.md) | Pending | 1, 3, 6 |
| 8 | [App cài đặt, gỡ Quickshell, dọn Noctalia](./phase-08-cai-dat-go-quickshell.md) | Pending | 2-7 |
| 9 | [Thay dịch vụ C++ còn lại bằng Rust](./phase-09-loi-rust.md) | Pending | 8 |

Hai cổng dừng nằm ở giai đoạn 0: build nguyên trạng (0.3) và thử nghiệm kỹ thuật một tuần (0.5). Trượt một trong hai thì dừng và lập lại plan.

## Song song hóa

Giai đoạn 0 và 1 chạy tuần tự vì chúng tạo ra khuôn mẫu cho mọi thứ sau.

| Đợt | Chạy song song | Điều kiện |
|---|---|---|
| A | 2 ∥ 3 ∥ 6 | 2 là chủ duy nhất của `src/ii/bar/`; 3 là chủ của `lib/ui/controls/input`; 6 chỉ thêm file mới |
| B | 4 ∥ 5 ∥ 7 | 5 cần 2; 7 cần 3 và 6 |
| C | 8 | cần mọi panel xong |
| D | 9 | sau `v0.1.0`; từng dịch vụ merge lần lượt |

Song song ở đây là phân tích phụ thuộc, không phải cam kết không xung đột. Giới hạn đã biết:

- Kiểm tra bằng ảnh dùng chung một compositor lồng nên chạy lần lượt.
- Điểm chạm chung: `src/ii/kit/`, `src/ii/panels.tsv`, danh sách module của `nitinol-core`, `Cargo.lock`, `src/app/application_poll_sources.cpp`, và bảng song hành trong `docs/WORKFLOW.md`. Quy tắc: mỗi giai đoạn chỉ thêm dòng; khi hai nhánh cùng đổi `Cargo.lock` thì nhánh merge sau tạo lại.
- Một người làm thì lợi ích của đợt A/B là được chọn việc không bị chặn, không phải rút ngắn tổng thời gian theo số nhánh.

Trong mỗi giai đoạn panel, phần Rust và phần C++ chạy song song sau khi chốt file cầu nối.

## Kiến trúc đích

```
nitinol/
├── lib/                 engine noctalia-ui (C++); thêm lớp mặt nạ, trục font, bezier
├── src/app/shell_ui.h   giao diện chung giữa Application và UI
├── src/ii/              UI end-4: kit/, panels.tsv, mỗi panel một thư mục
├── src/core_bridge/     các *_store: panel đọc dữ liệu qua đây
├── src/shell/, src/*    code Noctalia gốc; xóa ở giai đoạn 8
├── core/                workspace Cargo: nitinol-core (staticlib + cxx), nitinol-services
├── reference/end4/      bản QML đóng băng (chỉ đọc); reference/golden/ không đưa lên git
├── tools/               chạy lồng, dữ liệu giả, ảnh chuẩn, đo RAM, legacy-sync
├── assets/              nitinol-default.toml, nitinol.service
└── tests/, docs/, plans/
```

Rust chạy một runtime tokio trên luồng riêng, sở hữu eventfd và báo cho vòng lặp C++ qua `PollSource`; C++ kéo snapshot qua cầu nối `cxx`. Trong thời gian song hành, panel đã chuyển để lại trong `ii-legacy` một mẩu chuyển tiếp IPC, và `nitinol` đăng ký phím dưới đúng tên `quickshell:*`.

## Giả định chịu lực

| Giả định | Tín hiệu gãy | Phản ứng đã định |
|---|---|---|
| Noctalia v5.6.0 build và chạy trên máy này | 0.3 thất bại | thử commit upstream mới hơn; nếu vẫn hỏng thì dừng |
| Engine dựng được hiệu ứng của end-4 (mặt nạ, blur trên lớp, font biến thiên, bezier) | tiêu chí 0.5 trượt | dừng trước giai đoạn 1; cân nhắc engine khác |
| Hyprland cho `nitinol` đăng ký phím dưới app id `quickshell` | kiểm chứng ở 1.0 thất bại | `hl.unbind` + gán lại; nếu không có API thì sửa file gốc |
| Ranh giới Rust ↔ C++ giữ được mỏng | một dịch vụ cần callback hai chiều | chuyển sang snapshot + lệnh một chiều |
| RAM giảm rõ rệt | PSS của bản thử nghiệm 0.5 trên 25% mức gốc | dừng, phân tích bằng heaptrack |

## Dependencies

- Gói Arch còn thiếu: `just mold ccache libical nlohmann-json hyprland-protocols` (cần `sudo`, bạn tự chạy).
- `cxxbridge-cmd` cùng phiên bản với crate `cxx`.
- Giai đoạn 5: tệp `/etc/pam.d/nitinol` (cần `sudo`).

## Red Team Review

Phiên 1, 2026-12-06. Bốn góc nhìn: bảo mật, phạm vi và độ phức tạp, giả định, lỗi vận hành. 38 phát hiện thô gộp thành 15 nhóm; cả 15 được chấp nhận và áp dụng.

| # | Nhóm | Mức | Áp dụng tại |
|---|---|---|---|
| 1 | Dịch vụ và bề mặt Noctalia tự bật trên phiên thật | Nghiêm trọng | phase 0 (0.6) |
| 2 | Khóa màn hình: tiền đề sai, không khóa khi chuyển giao, bề mặt trong suốt, không phục hồi | Nghiêm trọng | phase 5 (viết lại) |
| 3 | Phím tắt, IPC và tên lớp | Nghiêm trọng | phase 1, 4, 6, 8 |
| 4 | UI mới không tách được khỏi `Application` | Nghiêm trọng | phase 0 (0.6) |
| 5 | Engine thiếu mặt nạ, font biến thiên, bezier | Nghiêm trọng | phase 0 (0.5), phase 1; hình khối dời sang phase 2 |
| 6 | Cách so ảnh không hợp lệ | Nghiêm trọng | phase 0 (0.10) |
| 7 | Trạng thái dùng chung qua hai tiến trình | Cao | phase 1 (1.4), phase 2 (2.2b) |
| 8 | Đường gọi mạng thừa hưởng | Cao | phase 0 (0.7) |
| 9 | Dữ liệu cá nhân trên repo công khai | Cao | phase 0 (0.2, 0.9) |
| 10 | Thông số thiết kế là động | Cao | phase 0 (0.9), phase 1 |
| 11 | Ghi cấu hình và trạng thái cần sớm | Cao | phase 1 |
| 12 | Tính năng bị bỏ sót | Cao | phase 1-8 (bảng phạm vi) |
| 13 | Cờ đổi Rust/C++ không khả thi; quá nhiều crate | Cao | phase 0, 3, 9 |
| 14 | Triển khai, ước lượng, cổng RAM | Cao | phase 0 (0.12), `plan.md` |
| 15 | Vòng đời Rust, plugin, chạy lệnh, phụ thuộc 7 → 6 | Trung bình | phase 0 (0.7, 0.8), phase 7 |

Bác một ý trong nhóm 13: bỏ quy trình nhánh và tag theo giai đoạn. Giữ vì đây là đường lùi đã được yêu cầu.

## Validation Log

Phiên 1, 2026-12-06.

Quyết định của người dùng:

| Câu hỏi | Quyết định | Lan tới |
|---|---|---|
| Xử lý phát hiện phản biện | áp dụng hết | mọi file |
| Mở keyring khi mở khóa | qua PAM (`pam_gnome_keyring`) | phase 5 |
| Mốc hoàn thành | gỡ Quickshell là mốc chính; Rust hóa là giai đoạn 9; lớp bảo mật giữ C++ | phase 3, 8, 9 |
| Ngôn ngữ giao diện | giữ đa ngôn ngữ | phase 1 |

Đã xác minh bằng đọc mã (reviewer dẫn file và dòng): lệnh khóa trong `hypridle.conf`; bề mặt khóa trong suốt; máy chủ thông báo nằm trong singleton; mặc định của Noctalia cho khóa, thông báo, hình nền, OSD; bốn vị trí tên helper PAM; khoảng 78 chỗ dùng `m_bar`; thứ tự nạp `custom/` sau file gốc; các file mặc định và ảnh mẫu không tồn tại trong end-4.

Chưa xác minh, sẽ trả lời bằng việc trong plan:

| Điểm | Nơi trả lời |
|---|---|
| Hash thật của tag `v5.6.0` | 0.2 |
| `session_lock_xray` có vẽ lớp layer-shell không | 5.0 |
| Hyprland có chấp nhận app id `quickshell` từ tiến trình khác, và có `hl.unbind` | 1.0 |
| Screencopy theo từng cửa sổ trên Hyprland 0.57 | 4.0 |
| Màu từ crate `material-colors` có khớp thư viện Python | 6.1 |

## Câu hỏi còn mở

1. Mục tiêu RAM cuối và ước lượng thời gian: chốt sau 0.5. Số đo từ thử nghiệm 0.5 (2026-12-10, VM, build release, một widget Resources): PSS `nitinol` 80,8 MiB (tối đa của 3 mẫu), giới hạn 25% của 471 MiB là 117,75 MiB; `qs -c ii` trong cùng VM 303 MiB, tỉ lệ 0,27. Mục tiêu cuối do bạn chốt.
2. Cách xử lý tham chiếu `qs` khi gỡ (trình thay thế `qs` hay sửa file gốc): chốt ở 8.0, mặc định là trình thay thế.
