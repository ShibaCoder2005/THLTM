# 13. Giao diện đồ hoạ (UI/UX)

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 3,0 | Nguyễn Thiện Nam | `client/src/ui/*.java`, `client/src/main/{Main,GamePanel,UI}.java`, `client/src/entity/Fighter.java` |

**Một câu tóm tắt:** một cửa sổ Java Swing gồm 4 màn hình (đăng nhập, sảnh, phòng chờ, sân đấu) chuyển qua lại bằng `CardLayout`; sân đấu tự vẽ 60 khung/giây bằng `Graphics2D`.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Nên chạy client trên Windows để có âm thanh. Trong WSL cần WSLg và thường không có tiếng.
- Màn hình tối thiểu 1366x768. Hai cửa sổ 1280x768 không nằm cạnh nhau được trên một màn hình Full HD: dùng `Alt+Tab` hoặc hai máy.

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Mở client | Màn đăng nhập rõ, không bị hình nền game vẽ đè |
| 2 | Bấm **Choi Offline 1v1** → `BAT DAU` | Chơi 2 người trên một bàn phím, không cần server |
| 3 | Bấm `P` | Tạm dừng rồi chơi tiếp |
| 4 | Mở lại client, đăng nhập | Sảnh: danh sách phòng bên trái, chat bên phải |
| 5 | Tạo phòng, người thứ hai vào | Hai thẻ người chơi xanh và đỏ, trạng thái sẵn sàng đổi tức thì |
| 6 | Vào trận | Thanh máu, tên, đồng hồ, nhãn x2, ping, gợi ý phím ở cạnh dưới |
| 7 | Đánh, đỡ, bắn, gửi emote | Hoạt ảnh đi, chém, đạn bay, bong bóng cảm xúc |
| 8 | Kết thúc trận | Màn mờ, tên người thắng, lý do, Elo, `Ready` / `Back` |

| Đăng nhập | Sảnh |
|---|---|
| ![](images/01-login.png) | ![](images/03-lobby.png) |
| **Phòng chờ** | **Sân đấu** |
| ![](images/04-room.png) | ![](images/05-arena.png) |
| **Kết quả** | **Bảng xếp hạng** |
| ![](images/06-result.png) | ![](images/07-leaderboard.png) |

| Phím offline | P1 | P2 |
|---|---|---|
| Di chuyển | `W A S D` | mũi tên |
| Chém / đỡ | `J` / `K` | `L` / `/` (hoặc Num1 / Num0) |
| Fireball / Plasma | `F` / `I` | `.` / `,` (hoặc Num2 / Num3) |

## 3. Chứng minh phần không thấy trên giao diện

Giao diện thấy được bằng mắt; phần cần chứng minh thêm là nó **phản ánh server** và **không tốn tài nguyên**.

- **Màn hình không tự bịa dữ liệu:** tắt server khi đang ở sảnh, client lập tức về màn đăng nhập và báo "Server da dong ket noi.".
- **Hai cửa sổ cùng nguồn dữ liệu:** chạy `sudo tcpdump -i any -nn 'udp port 5501'` khi đang đấu, thấy server gửi snapshot cho cả hai cổng client với nhịp như nhau.
- **CPU khi rảnh:** ở màn đăng nhập, Task Manager cho thấy client gần như không dùng CPU. Nhóm đo trên Linux: 101% một nhân trước khi tối ưu vòng lặp vẽ, còn khoảng 1% sau đó.

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Tạo cửa sổ, nối các màn hình | [`Main.java:94`](../../client/src/main/Main.java#L94) `main()` |
| Màn đăng nhập | [`LoginPanel.java`](../../client/src/ui/LoginPanel.java) |
| Sảnh | [`LobbyPanel.java`](../../client/src/ui/LobbyPanel.java) |
| Phòng chờ | [`WaitingRoomPanel.java`](../../client/src/ui/WaitingRoomPanel.java) |
| Vòng lặp game | [`GamePanel.java:331`](../../client/src/main/GamePanel.java#L331) `run()` |
| Vẽ vào ảnh đệm | [`GamePanel.java:405`](../../client/src/main/GamePanel.java#L405) `drawToTempScreen()` |
| Thanh máu, đồng hồ, ping | [`UI.java:106`](../../client/src/main/UI.java#L106) `drawOnlineHud()`, [`UI.java:144`](../../client/src/main/UI.java#L144) `drawFighterBars()` |
| Màn kết quả | [`UI.java:269`](../../client/src/main/UI.java#L269) `drawGameOverScreen()` |
| Hoạt ảnh nhân vật | [`Fighter.java:411`](../../client/src/entity/Fighter.java#L411) `draw()` |
| Bản đồ ô vuông | [`TileManager.java:176`](../../client/src/tile/TileManager.java#L176) `draw()` |

[`GamePanel.java:331`](../../client/src/main/GamePanel.java#L331-L356)

```java
public void run() {
    double drawInterval = 1_000_000_000 / FPS;
    double delta = 0;
    long lastTime = System.nanoTime();

    while (gameThread != null) {
        long currentTime = System.nanoTime();
        delta += (currentTime - lastTime) / drawInterval;
        lastTime = currentTime;

        if (delta >= 1) {
            update();
            if (isShowing()) {
                drawToTempScreen();
                repaint();
            }
            delta--;
        } else {
            try {
                Thread.sleep(1);
            } catch (InterruptedException e) {
                return;
            }
        }
    }
}
```

## 5. Luồng xử lý và logic

```text
 ┌───────┐ đăng nhập ┌───────┐ tạo/vào ┌───────────┐ 2 Ready ┌─────────┐
 │ LOGIN │ ────────▶ │ LOBBY │ ──────▶ │ PHÒNG CHỜ │ ──────▶ │ SÂN ĐẤU │
 └───────┘ ◀──────── └───────┘ ◀────── └───────────┘ ◀────── └─────────┘
     │     đăng xuất    ▲       rời          Ready (đấu lại)      │
     │     mất mạng     └──────────────────── Back ───────────────┘
     └── Choi Offline 1v1 ─▶ SÂN ĐẤU (không cần server)

 Mỗi khung (1/60 giây):  update() ─▶ vẽ vào ảnh đệm ─▶ repaint() ─▶ Swing chép ảnh đệm ra màn hình
```

## 6. Triển khai và phối hợp giữa các thành phần

| Luồng | Việc |
|---|---|
| Luồng giao diện (EDT) | Vẽ và xử lý nút bấm, đổi màn hình |
| Luồng game | 60 lần/giây: gửi phím, áp snapshot, dựng khung hình |
| Luồng đọc TCP | Nhận frame, chuyển cho EDT bằng `SwingUtilities.invokeLater` |
| Luồng đọc UDP | Ghi snapshot mới nhất vào biến `volatile` |

- `OnlineClientManager.Listener` là điểm nối duy nhất: lớp mạng không biết màn hình nào đang mở, màn hình không biết opcode.
- Các panel chỉ hiển thị và phát sự kiện qua interface `Actions`; `Main` quyết định làm gì.

## 7. Lý do chọn giải pháp

- **Java Swing:** có sẵn trong JDK, không phải cài thêm; cùng mã chạy được trên Windows và Linux.
- **`CardLayout` một cửa sổ:** không phải quản lý nhiều cửa sổ, chuyển màn không nhấp nháy.
- **Vẽ qua ảnh đệm rồi `repaint()`:** không thấy hình đang vẽ dở. Cách cũ vẽ thẳng ra màn hình đã gây lỗi hình nền game đè lên màn đăng nhập; nay `paintComponent` chỉ vẽ khi panel đang hiển thị.
- **Ngủ 1 ms giữa các lần kiểm tra:** không để vòng lặp chiếm trọn một nhân CPU.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Server không chạy, sai IP | Chữ đỏ dưới nút đăng nhập |
| Cổng nhập không phải số | Dùng cổng mặc định 5500 |
| Mất kết nối ở bất kỳ màn nào | Về màn đăng nhập kèm lý do |
| Máy không có thiết bị âm thanh | Tắt tiếng, game vẫn chạy |
| Lệnh bị server từ chối | Hộp thoại "Thong bao" với nội dung tiếng Việt |
| Vị trí mạng lệch quá 2 ô so với đang vẽ | Nhảy thẳng tới vị trí đúng, không trượt chậm |

**Lưu ý khi demo:** `run.bat` và `run.sh` không build lại nếu đã có bản cũ trong `client/bin`. Sau khi cập nhật mã, chạy `build.bat` (hoặc `./build.sh`) trước, nếu không sẽ demo nhầm bản cũ (biểu hiện: hình nền game đè lên màn đăng nhập).
