---
phase: 5
title: "Phiên, khóa màn hình, polkit"
status: pending
priority: P1
effort: "tính lại sau giai đoạn 1; ước lượng thô 4-5 tuần"
dependencies: [1, 2]
---

# Phase 5: Phiên, khóa màn hình, polkit

<!-- Updated: Red Team Session 1 - viết lại: sửa tiền đề hypridle, khóa đặc, phục hồi khi crash, keyring qua PAM, chuyển giao nguyên tử -->

Phác thảo (chế độ deep): chi tiết hóa ở bước khảo sát 5.0. Giai đoạn nhạy cảm bảo mật: lỗi ở đây có thể khóa bạn ngoài máy hoặc để lộ phiên.

## Goal

Màn hình phiên, màn hình khóa và hộp thoại polkit của end-4 chạy trên `nitinol`, an toàn hơn bản gốc ở ba điểm: bề mặt khóa đặc, phục hồi được khi shell chết, và mật khẩu không rời tiến trình xác thực.

## Hiện trạng đã xác minh

- Khóa hiện tại là panel Lock của Quickshell, không phải `hyprlock`. `~/.config/hypr/hypridle.conf:1` gọi `quickshell:lock`, và chỉ chạy `hyprlock` khi không tìm thấy tiến trình `qs`, `quickshell` hay `hyprlock` nào. Dòng `:7` khóa trước khi ngủ; dòng `:8` gọi `quickshell:lockFocus` sau khi thức.
- Bề mặt khóa của end-4 trong suốt (`II/modules/common/panels/lock/LockScreen.qml:17-19`); Hyprland bật `session_lock_xray` và `allow_session_lock_restore` (`~/.config/hypr/hyprland/general.lua:284-285`). end-4 giấu cửa sổ bằng cách chuyển mọi màn hình sang workspace trống (`II/modules/ii/lock/Lock.qml:27-31,47-59`) và đưa lớp nền mờ lên trên khi khóa (`II/modules/ii/background/Background.qml:77,203-220`).
- end-4 mở gnome-keyring bằng cách đưa mật khẩu vào biến môi trường của script (`LockScreen.qml:37-43`); tính năng đang bật (`Config.qml:385`).
- Agent polkit hiện tại là singleton của `qs` (`II/services/PolkitService.qml:43`), không phải `polkit-kde-agent`. Agent của Noctalia mặc định tắt.
- Noctalia không có đường "khởi động khi phiên đang khóa thì khóa lại": nó chỉ ghi `LockedHint`, không đọc.

## Phạm vi

| end-4 | Dòng | Đích | Tái dùng |
|---|---|---|---|
| `modules/ii/sessionScreen`, `modules/common/functions/Session.qml` | 450 | `src/ii/session/`, module Rust `session` | tham khảo `src/shell/session/` |
| `modules/ii/lock`, `modules/common/panels/lock/` | 871 | `src/ii/lock/` | `src/shell/lockscreen/lock_surface.*`, helper PAM |
| `modules/ii/polkit`, `services/PolkitService.qml` | 168 | `src/ii/polkit/` | agent polkit của Noctalia |
| `services/Idle.qml`, `SessionWarnings.qml`, `KeyringStorage.qml`, `scripts/keyring/*` | ~330 | `src/idle/` có sẵn; keyring qua PAM | - |

## Nguyên tắc an toàn (bắt buộc)

1. Lớp bảo mật (giao thức ext-session-lock, helper PAM, agent polkit) giữ code C++ của Noctalia và ở lại C++ vĩnh viễn (đã chốt). Giai đoạn này chỉ viết lớp hiển thị và các phần còn thiếu nêu dưới.
2. Bề mặt khóa đặc, tự vẽ hình nền mờ và đồng hồ; không phụ thuộc `session_lock_xray` hay việc chuyển workspace. Ảnh chuẩn của khóa được so về bố cục; chỗ nào bản gốc trông khác vì trong suốt thì an toàn thắng.
3. Mật khẩu không đi qua cầu nối Rust, không vào biến môi trường hay tham số của tiến trình con, không ghi log; bộ đệm bị xóa ngay sau khi gửi cho helper.
4. Keyring mở qua PAM: dịch vụ PAM riêng `nitinol` có `pam_gnome_keyring`; tệp `/etc/pam.d/nitinol` do bạn cài bằng sudo. Tùy chọn meson `pam_service` trỏ sang dịch vụ này.
5. Khởi động khi `LockedHint` đang bật: `nitinol` chiếm lại khóa trước khi tạo bất kỳ bề mặt nào khác.
6. Lệnh khóa là một chuỗi có kiểm tra: gọi `nitinol` khóa, xác nhận khóa đã thật sự được giữ, nếu không thì chạy `hyprlock`.
7. Mọi thử nghiệm chạy trong compositor lồng trước. Trên phiên thật luôn mở sẵn một TTY đã đăng nhập; quy trình thoát hiểm thật (chạy `hyprlock` vào phiên Hyprland từ TTY) được viết vào `docs/WORKFLOW.md` và thử trước 5.4.
8. Gỡ panel Lock khỏi `ii-legacy` và trỏ lại `hypridle.conf` là một bước nguyên tử; không có trạng thái trung gian nào mà máy ngủ không khóa.

## Tasks & Steps

- [ ] 5.0 Khảo sát: đọc `src/shell/lockscreen/` (14 file), `src/auth/`, `src/security/`, `src/dbus/logind/`, nguồn helper PAM, các file QML khóa; vẽ sơ đồ luồng mật khẩu; xác định hành vi thật của `session_lock_xray` với lớp layer-shell; quyết định giá trị `allow_session_lock_restore`; ghi `reports/phase-05-scout.md`; bổ sung File inventory.
- [ ] 5.1 Màn hình phiên + module `session` (lệnh gọi bằng mảng tham số; cảnh báo như `SessionWarnings`).
- [ ] 5.2 Hộp thoại polkit trên agent có sẵn.
- [ ] 5.3 Giao diện khóa: nền mờ tự vẽ, đồng hồ, ô mật khẩu che ký tự không dùng preedit, hiệu ứng sai mật khẩu, pin/media, bố cục bàn phím, tray rút gọn.
- [ ] 5.4 Phục hồi: đọc `LockedHint` lúc khởi động và khóa lại; xử lý `lockFocus` sau khi thức.
- [ ] 5.5 Dịch vụ PAM `nitinol` + `pam_gnome_keyring`; test keyring mở sau khi mở khóa.
- [ ] 5.6 Bộ kiểm thử khóa trong compositor lồng, rồi trên phiên thật với TTY dự phòng.
- [ ] 5.7 Chuyển giao phiên và polkit: vá gỡ `PolkitAgent` khỏi singleton của `ii-legacy` cùng lúc bật `shell.polkit_agent`; phím phiên giữ nguyên qua tên `quickshell:sessionToggle`.
- [ ] 5.8 Chuyển giao khóa (nguyên tử): `legacy-sync` gỡ Lock + sửa `hypridle.conf` (`lock_cmd` dạng chuỗi có kiểm tra, `after_sleep_cmd`) trong một lần; ghi vào `docs/WORKFLOW.md` rằng `hypridle.conf` phải áp lại sau mỗi lần cập nhật dots.
- [ ] Tag `p5-done`.

## Test scenario matrix

| Mức | Kịch bản | Kỳ vọng |
|---|---|---|
| Critical | Mật khẩu đúng / sai 5 lần | mở khóa / vẫn khóa theo chính sách PAM |
| Critical | Không điểm ảnh nào của cửa sổ hay panel lộ ra ở khung hình khóa đầu tiên, sau khi thức, trên màn hình cắm nóng, và khi `hyprctl` lỗi | chụp và kiểm |
| Critical | `kill -9 nitinol` khi đang khóa | compositor giữ khóa; `nitinol` tự khởi động lại và chiếm lại khóa; nhập mật khẩu mở được |
| Critical | `nitinol` không chạy lúc gập máy | chuỗi `lock_cmd` rơi sang `hyprlock`; máy ngủ ở trạng thái khóa |
| Critical | `qs` còn chạy, panel Lock đã gỡ | vẫn khóa được (kiểm đúng lỗ hổng `pidof qs`) |
| Critical | Chuyển TTY rồi quay lại; ngủ rồi thức | vẫn khóa |
| Critical | Không tiến trình con nào có mật khẩu trong môi trường hay tham số | quét `/proc/*/environ`, `/proc/*/cmdline` trong lúc mở khóa |
| High | Keyring mở sau khi mở khóa | `secret-tool lookup` chạy không hỏi mật khẩu |
| High | Không ký tự mật khẩu nào trong log | grep `journalctl` |
| High | Polkit: hủy, sai, đúng; chỉ một agent chạy | `pkexec true` |
| Medium | Thông báo không hiện nội dung khi khóa | theo cấu hình |

## Song song

- Chạy song song với giai đoạn 4 và 7. Cần popup thông báo của giai đoạn 2 và lớp nền của giai đoạn 2 đã ổn định (nền mờ khi khóa do giai đoạn này tự vẽ, không dùng lại bề mặt nền).
- Thay đổi ô nhập (`lib/ui/controls/input`, chế độ mật khẩu) do giai đoạn 3 sở hữu; giai đoạn này chỉ dùng.
- 5.1, 5.2, 5.3 độc lập theo thư mục. 5.8 luôn là bước cuối.

## Verification

```
just check
tools/golden-diff.sh session lock polkit
tools/nested-run.sh --panel lock --scenario tools/scenarios/lock.tsv
```

## Risk Assessment

| Rủi ro | Tín hiệu | Phản ứng |
|---|---|---|
| Tự khóa mình ngoài máy | không mở được trên phiên thật | TTY dự phòng + quy trình thoát hiểm đã thử |
| Cấu hình PAM riêng sai | xác thực luôn thất bại trong compositor lồng | so với dịch vụ `login`; không chuyển giao cho đến khi test qua |
| Một kịch bản Critical trượt | bất kỳ dòng nào ở bảng trên | không làm 5.8; khóa cũ của `qs` tiếp tục dùng |
| Cập nhật dots ghi đè `hypridle.conf` | lệnh khóa trở về bản cũ | danh sách việc sau cập nhật trong `docs/WORKFLOW.md` |

## Security

- Tệp `/etc/pam.d/nitinol` và helper cài ở đường dẫn thuộc root, không ghi được bởi người dùng.
- Sau khi dọn code ở giai đoạn 8, chạy lại toàn bộ bảng kiểm thử này.
