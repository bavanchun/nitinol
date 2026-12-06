---
phase: 2
title: "Panel nhỏ: OSD, popup thông báo, bo góc màn hình, nền, bar dọc"
status: pending
priority: P2
effort: "tính lại sau giai đoạn 1; ước lượng thô 2-3 tuần"
dependencies: [1]
---

# Phase 2: Panel nhỏ

<!-- Updated: Red Team Session 1 - nhận thư viện hình khối, chủ quyền widget bar, chuyển giao máy chủ thông báo, phím độ sáng -->

Phác thảo (chế độ deep): chi tiết hóa ở bước khảo sát 2.0 ngay trước khi làm.

## Goal

Bốn panel nhỏ và bar dọc của end-4 chạy trên `nitinol`, khớp ảnh chuẩn, panel tương ứng trong `ii-legacy` bị tắt.

## Phạm vi

| end-4 | Dòng | Đích | Tái dùng từ Noctalia |
|---|---|---|---|
| `modules/ii/onScreenDisplay` | 384 | `src/ii/osd/` | dịch vụ âm lượng, độ sáng; tham khảo `src/shell/osd/` |
| `modules/ii/notificationPopup` + `common/widgets/Notification*.qml` | 49 + widget | `src/ii/notification_popup/`, `src/ii/kit/notification_item.*` | `NotificationManager` (`src/notification/`) |
| `modules/ii/screenCorners` | 174 | `src/ii/screen_corners/` | tham khảo `src/shell/screen_corners/` |
| `modules/ii/background` | 1.608 | `src/ii/background/` | giải mã ảnh trong `lib/render/core/`, `src/shell/wallpaper/` |
| `modules/ii/verticalBar` | 853 | `src/ii/vertical_bar/` | widget của `src/ii/bar/` |

## Việc engine nhận từ giai đoạn 1

Thư viện hình khối Material (`II/modules/common/widgets/shapes/*.js`, khoảng 3k dòng) và primitive đường cong được làm ở giai đoạn này, vì widget đầu tiên dùng chúng là đồng hồ nền (`II/modules/ii/background/widgets/clock/`). Đường cong dựng bằng Cairo thành texture, đi theo đúng đường mà chữ đang đi trong engine. Test đối chiếu: chạy JS gốc bằng `node` sinh danh sách điểm cho 10 hình và so với C++.

## Rust mới

- Module `config`: thêm nhánh `osd`, `notifications`, `background`, `appearance.fakeScreenRounding` (file mới trong module, không sửa file cũ).
- Module `brightness` (tương đương `II/services/Brightness.qml`): `brightnessctl`, `ddcutil`, kèm lệnh IPC `brightness increment/decrement` mà `keybinds.lua:40,42` đang gọi và các phím `brightnessIncrease/Decrease`.
- Việc thay dịch vụ C++ bằng Rust thuộc giai đoạn 9.

## Tasks & Steps

- [ ] 2.0 Khảo sát: đọc QML nguồn và code Noctalia tương ứng; lập bảng file; ghi `reports/phase-02-scout.md`; bổ sung File inventory và Test matrix vào file này.
- [ ] 2.1 OSD âm lượng và độ sáng; module `brightness`; phím `quickshell:osdVolume*` và IPC `osd`, `osdVolume`, `brightness` giữ đúng tên gốc.
- [ ] 2.2 `notification_item` trong kit (dùng lại ở giai đoạn 3) rồi popup thông báo: nhóm theo app, hành động, hết giờ, vuốt bỏ. Popup ẩn nội dung khi phiên đang khóa.
- [ ] 2.2b Chuyển giao máy chủ thông báo (một bước): `legacy-sync` vá gỡ khối `NotificationServer` khỏi `II/services/Notifications.qml` (giữ API), đồng thời bật máy chủ thông báo của `nitinol`. Kiểm bằng `busctl --user status org.freedesktop.Notifications`. Danh sách thông báo trong sidebar phải cũ sẽ trống cho đến giai đoạn 3; nếu muốn tránh, làm 2.2b ngay trước khi giai đoạn 3 chuyển giao.
- [ ] 2.3 Thư viện hình khối + primitive đường cong (xem trên).
- [ ] 2.3b Bo góc màn hình: lớp không nhận input, dùng góc lõm của shader chữ nhật.
- [ ] 2.4 Nền: hình nền, hiệu ứng parallax theo workspace, widget đồng hồ nền, phần "vùng ít chi tiết" (`scripts/images/least_busy_region.py` gọi nguyên trạng).
- [ ] 2.5 Bar dọc: `II/modules/ii/verticalBar/VerticalBarContent.qml` dùng thẳng widget của bar ngang, nên giai đoạn này sở hữu mọi thay đổi trong `src/ii/bar/` cần cho bố cục dọc.
- [ ] 2.6 Chuyển giao từng panel: thêm vào `src/ii/panels.tsv`, `legacy-sync` (để lại mẩu chuyển tiếp IPC, giữ tên phím gốc); đo RAM; tag `p2-done`.

## Song song

- Chạy song song với giai đoạn 3 và 6. File riêng: `src/ii/{osd,notification_popup,screen_corners,background,vertical_bar}/`, `src/ii/kit/shapes/`.
- Giai đoạn này là chủ duy nhất của `src/ii/bar/` trong đợt A. Giai đoạn 6 thêm chỉ báo đang quay bằng file mới và một dòng trong kê khai widget, không sửa widget có sẵn.
- `II/scripts/images/least_busy_region.py` tiếp tục được gọi nguyên trạng và thuộc giai đoạn này; giai đoạn 6 không đụng tới.
- Điểm chạm chung: `src/ii/kit/notification_item.*` do giai đoạn này sở hữu; giai đoạn 3 chỉ dùng, không sửa. Nếu 3 bắt đầu trước khi 2.2 xong, 3 làm các mục khác trước.
- Trong giai đoạn: 2.1, 2.3, 2.4 độc lập với nhau.

## Verification

```
just check
tools/golden-diff.sh osd-volume osd-brightness notification-popup screen-corners background vertical-bar
```

Kịch bản thủ công: gửi `notify-send` với hành động và ảnh; đổi âm lượng bằng phím; đổi hình nền; bật `bar.vertical`.

## Risk Assessment

| Rủi ro | Tín hiệu | Phản ứng |
|---|---|---|
| Tên D-Bus thông báo là ai đến trước thì giữ, và cả hai shell đều tự giành lại khi tên được nhả | `busctl` cho thấy chủ sai sau khi khởi động lại một trong hai shell | chuyển giao theo 2.2b: gỡ hẳn máy chủ ở phía `qs` bằng bản vá, không chỉ gỡ panel |
| Parallax nền cần vị trí workspace mượt | giật khi chuyển workspace | lấy sự kiện từ socket Hyprland có sẵn, nội suy phía UI |
| Nền chiếm nhiều RAM do giữ ảnh gốc | PSS tăng mạnh | giữ texture đã thu nhỏ theo độ phân giải màn hình |
