---
phase: 9
title: "Thay dịch vụ C++ còn lại bằng Rust"
status: pending
priority: P3
effort: "chưa ước lượng; tính ở bước 9.0"
dependencies: [8]
---

# Phase 9: Thay dịch vụ C++ còn lại bằng Rust

<!-- Added: Red Team Session 1 - tách khỏi giai đoạn 3 và 8 theo quyết định "gỡ Quickshell là mốc chính" -->

Phác thảo (chế độ deep): chi tiết hóa ở bước khảo sát 9.0. Giai đoạn này chạy sau bản `v0.1.0` và không chặn mốc đó.

## Goal

Mọi dịch vụ dữ liệu của `nitinol` là Rust. Lớp bảo mật ở lại C++ vĩnh viễn (đã chốt): giao thức khóa phiên, helper PAM, agent polkit.

## Quy tắc thay

1. Panel đọc dịch vụ qua `*_store` trong `src/core_bridge/` (đã áp dụng từ giai đoạn 1), nên thay dịch vụ không sửa panel.
2. Mỗi dịch vụ một nhánh và một lần chuyển: nhánh thay hẳn bản C++ bằng bản Rust. Đường lùi là `git revert` commit merge đó. Không có cờ chạy song song hai bản.
3. Trước khi merge: test đối chiếu trên cùng kịch bản với bản C++, và một tuần dùng thật trên nhánh.
4. Dịch vụ giữ tên D-Bus (thông báo, tray) được thay nguyên khối trong một commit.

## Thứ tự đề xuất

| Thứ tự | Dịch vụ | Crate | Ghi chú |
|---|---|---|---|
| 1 | Tài nguyên hệ thống | module trong `nitinol-services` | đọc `/proc` |
| 2 | Pin (UPower) | `zbus` | |
| 3 | MPRIS | `zbus` | |
| 4 | Mạng (NetworkManager) | `zbus` | gồm agent bí mật; test WPA-Enterprise, VPN |
| 5 | Bluetooth | `bluer` | |
| 6 | Thông báo | `zbus` | giữ tên D-Bus |
| 7 | Tray | `system-tray` | menu DBusMenu |
| 8 | IPC Hyprland | tự viết trên socket | crate `hyprland` trên crates.io đã cũ |
| 9 | Âm thanh (PipeWire) | `pipewire` | làm cuối; được phép ở lại C++ nếu sau hai lần thử vẫn không ổn, ghi rõ là ngoại lệ |

## Tasks & Steps

- [ ] 9.0 Khảo sát: liệt kê dịch vụ C++ còn sống, số dòng, panel dùng; kiểm phiên bản crate hiện hành; ước lượng; ghi `reports/phase-09-scout.md`.
- [ ] 9.1-9.9 Thay từng dịch vụ theo bảng và quy tắc trên.
- [ ] 9.10 Đo lại RAM và thời gian khởi động; cập nhật tài liệu; tag `v0.2.0`.

## Tiêu chí hoàn thành

- [ ] `grep -rln "sdbus" src/` chỉ còn file thuộc lớp bảo mật (logind/khóa, polkit) và ngoại lệ đã ghi.
- [ ] Bộ ảnh chuẩn và các bảng kiểm thử của giai đoạn 1-8 vẫn đạt.

## Song song

Các dịch vụ độc lập với nhau theo module; điểm chạm chung là `Cargo.lock` và danh sách module trong `nitinol-core`, nên merge lần lượt.

## Risk Assessment

| Rủi ro | Tín hiệu | Phản ứng |
|---|---|---|
| Bản Rust thiếu trường hợp bản C++ xử lý được | test đối chiếu lệch | không merge; bổ sung hoặc giữ C++ và ghi ngoại lệ |
| Phụ thuộc Rust làm tăng RAM hoặc thời gian build | số đo 9.10 xấu hơn `v0.1.0` | xem lại từng crate; dịch vụ nào không có lợi thì giữ C++ |
