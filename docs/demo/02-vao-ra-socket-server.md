# 02. Cơ chế vào/ra socket trên server

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| Bắt buộc (0đ) | Nguyễn Anh Phong | `server/src/main.c`, `net_tcp.c`, `net_udp.c` |

**Một câu tóm tắt:** một tiến trình, một luồng phục vụ mọi client bằng `epoll` và socket non-blocking, đồng thời chạy nhịp game 60 Hz trong cùng vòng lặp.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Trước khi chạy công cụ, **đóng các client khác** nếu muốn thấy đúng con số 64 phiên.

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Mở 2 client, đăng nhập 2 tài khoản, chat qua lại ở sảnh | Cả hai được phục vụ đồng thời |
| 2 | `ps -o pid,nlwp,cmd -p $(pgrep -x server)` | Cột `NLWP` (số luồng) = **1** |
| 3 | Đóng 2 client, chạy `python3 tests/demo_packets.py 2` | Một client gửi dở 4 byte rồi treo, client khác vẫn PING/PONG 200 lần không bị chặn |
| 4 | Chỉ phần 2 và 3 của kết quả | 64 kết nối cùng nhận PONG, kết nối thứ 65 bị đóng ngay |

## 3. Chứng minh phần không thấy trên giao diện

**Kết quả thật của `python3 tests/demo_packets.py 2`:**

```text
--- 1. Mot client treo giua chung (gui 4 byte roi im lang) khong chan client khac
  [DAT] 200 lan PING/PONG xong trong 9 ms trong khi SLOW van treo

--- 2. Mo them ket noi den khi server het cho (toi da 64 phien)
      => 64 ket noi duoc phuc vu, ket noi tiep theo bi dong ngay
  [DAT] khong vuot 64 phien (it hon 64 neu dang co client khac ket noi)

--- 3. Tat ca ket noi cung gui PING mot luc
  [DAT] ca 63 ket noi deu nhan PONG tu mot tien trinh, mot luong
```

**`strace` cho thấy đúng cơ chế đã chọn:**

```bash
sudo strace -p $(pgrep -x server) -e trace=epoll_wait,accept4,recvfrom,sendto
```

```text
epoll_wait(6, [{events=EPOLLIN, data={u32=4, ...}}], 64, 16) = 1       <- socket nghe (fd 4) có khách
accept4(4, NULL, NULL, SOCK_NONBLOCK) = 7                              <- nhận client, non-blocking ngay
accept4(4, NULL, NULL, SOCK_NONBLOCK) = -1 EAGAIN                      <- hết khách, không bị treo
epoll_wait(6, [{events=EPOLLIN, data={u32=7, ...}}], 64, 9) = 1        <- client (fd 7) gửi dữ liệu
recvfrom(7, "\252\16\0", 69640, 0, NULL, NULL) = 3
epoll_wait(6, [{events=EPOLLOUT, data={u32=7, ...}}], 64, 8) = 1       <- có dữ liệu chờ gửi mới xin EPOLLOUT
sendto(7, "\252\17\0\0\0\0\0\0", 8, MSG_NOSIGNAL, NULL, 0) = 8
epoll_wait(6, [], 64, 16) = 0                                          <- rảnh: ngủ tới nhịp tick kế tiếp
```

Tham số cuối của `epoll_wait` (16, 9, 8...) chính là số mili giây còn lại đến tick kế tiếp.

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Tạo socket non-blocking và bind | [`net_tcp.c:27`](../../server/src/net_tcp.c#L27) `net_bind()` |
| Nhận kết nối mới | [`main.c:587`](../../server/src/main.c#L587) `accept_clients()` |
| Bật/tắt `EPOLLOUT` theo nhu cầu | [`main.c:129`](../../server/src/main.c#L129) `sync_epoll_events()` |
| Đọc hết gói UDP đang chờ | [`main.c:615`](../../server/src/main.c#L615) `drain_udp()` |
| Tính mốc của tick thứ n | [`main.c:99`](../../server/src/main.c#L99) `tick_deadline_us()` |
| Vòng lặp chính | [`main.c:699`](../../server/src/main.c#L699) `main()` mục `[9.4]` |

[`main.c:587`](../../server/src/main.c#L587-L607)

```c
static void accept_clients(server_ctx_t *ctx) {
    int cfd;

    while ((cfd = accept4(ctx->listen_fd, NULL, NULL, SOCK_NONBLOCK)) >= 0) {
        client_session_t *s = sess_add(&ctx->sm, cfd);
        struct epoll_event ev;
        int one = 1;

        if (s == NULL) {
            close(cfd);
            continue;
        }
        setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        memset(&ev, 0, sizeof(ev));
        ev.data.fd = cfd;
        ev.events = EPOLLIN;
        if (epoll_ctl(ctx->epoll_fd, EPOLL_CTL_ADD, cfd, &ev) != 0) {
            sess_remove(s);
        }
    }
}
```

[`main.c:129`](../../server/src/main.c#L129-L136)

```c
static void sync_epoll_events(server_ctx_t *ctx, client_session_t *s) {
    struct epoll_event ev;

    memset(&ev, 0, sizeof(ev));
    ev.data.fd = s->fd;
    ev.events = EPOLLIN | (s->conn.wlen > 0 ? EPOLLOUT : 0);
    epoll_ctl(ctx->epoll_fd, EPOLL_CTL_MOD, s->fd, &ev);
}
```

## 5. Luồng xử lý và logic

```text
            ┌──────────────────────────── while (g_running) ───────────────────────────┐
            ▼                                                                          │
  timeout = mốc tick kế tiếp - bây giờ                                                 │
            ▼                                                                          │
      epoll_wait(timeout) ──┬─ fd nghe     ─▶ accept đến khi EAGAIN                    │
                            ├─ fd UDP      ─▶ recvfrom đến khi hết gói                 │
                            ├─ fd client   ─▶ recv, cắt frame, xử lý, gửi wbuf         │
                            └─ hết giờ     ─▶ (không có gì)                            │
            ▼                                                                          │
  đến mốc tick? ─▶ tick mọi trận, gửi snapshot ────────────────────────────────────────┘
```

Mốc tick tính từ thời điểm khởi động (`epoch + n × 1.000.000 / 60`), nên sai số làm tròn 16 ms không cộng dồn: đo được 59,5 đến 60 Hz.

## 6. Triển khai và phối hợp giữa các thành phần

- `main.c` là nơi duy nhất gọi `epoll`. Các mô-đun `room`, `game_session`, `elo`... chỉ là hàm thường.
- `queue_to_session` chỉ xếp frame vào `wbuf`; `epoll` báo sẵn sàng thì mới `send` thật. Không hàm nghiệp vụ nào phải chờ mạng.
- `sess_find_by_fd` nối `fd` do `epoll` trả về với phiên của người chơi.

## 7. Lý do chọn giải pháp

| Phương án | Nhận xét |
|---|---|
| Mỗi client một luồng | Hai người cùng trận dùng chung trạng thái: phải khoá (mutex), dễ race và deadlock |
| `fork` mỗi client | Không chia sẻ được phòng và trận nếu không có bộ nhớ chung |
| `select` | Giới hạn `FD_SETSIZE` 1024, mỗi lần gọi phải chép và quét toàn bộ tập fd |
| `poll` | Đủ dùng với 64 client, nhưng vẫn quét mọi fd mỗi lần gọi, 60 lần/giây |
| **`epoll` (đã chọn)** | Chỉ trả về fd có sự kiện; một luồng nên không cần khoá; timeout dùng luôn làm nhịp game |

Dùng **level-triggered** (mặc định) thay vì edge-triggered: đọc chưa hết thì `epoll` báo lại, ít nguy cơ bỏ sót dữ liệu.

**Đánh đổi:** `epoll` chỉ có trên Linux (vì vậy server chạy trong WSL). Mọi việc chạy tuần tự nên một thao tác chậm sẽ làm trễ tất cả; ghi SQLite chỉ xảy ra khi đăng ký, đăng nhập, xem bảng xếp hạng và hết trận.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Cổng đang bị chiếm | In `Failed to initialize sockets/epoll`, thoát mã 1 |
| Chạy lại server ngay sau khi tắt | `SO_REUSEADDR` |
| Quá 64 phiên | `accept` rồi đóng ngay, 64 người đang chơi không bị ảnh hưởng |
| `EPOLLHUP`, `EPOLLERR` | `disconnect_client` |
| `epoll_wait` bị tín hiệu ngắt (`EINTR`) | Quay lại đầu vòng lặp |
| Ctrl+C hoặc `SIGTERM` | Đặt cờ `g_running = 0`, ra khỏi vòng lặp rồi đóng socket và CSDL |
| Server bị tạm dừng lâu hơn 200 ms | Đặt lại mốc tick, không chạy bù dồn dập |
