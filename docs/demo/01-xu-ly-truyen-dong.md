# 01. Xử lý truyền dòng (stream)

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| Bắt buộc (0đ) | Ma Ngọc Thắng | `server/src/net_tcp.c`, `client/src/net/TcpClient.java` |

**Một câu tóm tắt:** TCP chỉ là dòng byte, không có ranh giới tin nhắn. Nhóm tự thêm header 8 byte có trường độ dài để bên nhận cắt dòng byte về đúng từng tin.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Tính năng này không có trên giao diện, nên demo chủ yếu bằng công cụ gói tin và `strace`.

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Mở client, đăng nhập, bấm "Lam moi" | Client và server vẫn trao đổi bình thường: đây là lúc hàng loạt frame đi qua cơ chế này |
| 2 | Ở cửa sổ WSL thứ hai chạy `python3 tests/demo_packets.py 1` | Phần 1: gửi **từng byte một**, server chỉ trả lời sau byte thứ 8 |
| 3 | Chỉ phần 2 của kết quả | Gửi **3 frame trong 1 lần `send()`**, server trả đúng 3 PONG |
| 4 | Chỉ phần 3 | Gửi 1 frame rưỡi: trả lời frame đầu, giữ nửa sau và chờ |
| 5 | Chỉ phần 4 và 5 | Header hỏng: chỉ kết nối đó bị đóng, kết nối A vẫn sống |

## 3. Chứng minh phần không thấy trên giao diện

**Cách 1: gói tin thô.** Kết quả thật của `python3 tests/demo_packets.py 1`:

```text
--- 1. Goi bi CAT: gui 1 frame PING 8 byte, moi lan 1 byte, cach nhau 100 ms
  A   gui byte 1/8: aa
  A   gui byte 2/8: 0e
  A   gui byte 3/8: 00
  A   gui byte 4/8: 07
  A   gui byte 5/8: 00
  A   gui byte 6/8: 00
  A   gui byte 7/8: 00
  A   gui byte 8/8: 00
  A   S->C 0x0f PONG             st=0(OK) len=0
        aa 0f 00 00 00 00 00 00 |
  [DAT] server cho du 8 byte roi moi tra dung 1 PONG

--- 2. Goi bi DINH: 3 frame PING trong 1 lan send() 24 byte
  A   S->C 0x0f PONG             st=0(OK) len=0
        aa 0f 00 01 00 00 00 00 |
  A   S->C 0x0f PONG             st=0(OK) len=0
        aa 0f 00 02 00 00 00 00 |
  A   S->C 0x0f PONG             st=0(OK) len=0
        aa 0f 00 03 00 00 00 00 |
  [DAT] server tach ra dung 3 frame, tra 3 PONG

--- 3. Vua dinh vua cat: 1 frame ruoi, 200 ms sau moi gui nua con lai
  A   S->C 0x0f PONG             st=0(OK) len=0
        aa 0f 00 04 00 00 00 00 |
      => nua frame sau nam cho trong rbuf, server chua tra loi
  A   S->C 0x0f PONG             st=0(OK) len=0
        aa 0f 00 05 00 00 00 00 |
  [DAT] ghep du frame thu hai, tra PONG
```

**Cách 2: nhìn từ phía server bằng `strace`.** Chạy lệnh này trước, rồi chạy lại công cụ:

```bash
sudo strace -p $(pgrep -x server) -e trace=recvfrom,sendto
```

Khi một PING bị cắt thành 3 + 5 byte, `strace` cho thấy (kết quả thật, đã bỏ các dòng `epoll_wait`):

```text
recvfrom(7, "\252\16\0", 69640, 0, NULL, NULL) = 3      <- mới có 3 byte: chưa trả lời
recvfrom(7, "\7\0\0\0\0", 69637, 0, NULL, NULL) = 5     <- chỗ trống giảm 3: 3 byte cũ vẫn nằm trong rbuf
sendto(7, "\252\17\0\0\0\0\0\0", 8, MSG_NOSIGNAL, NULL, 0) = 8   <- đủ 8 byte, gửi 1 PONG
```

`\252` (hệ 8) là `0xAA`, `\16` là `0x0E` (PING), `\17` là `0x0F` (PONG).

**Cách 3: unit test** `cd server && make test`: hàm `test_net_tcp` kiểm tra gói bị cắt, bị dính, sai magic, quá dài và bộ đệm đầy.

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Đọc socket vào bộ đệm `rbuf` | [`net_tcp.c:54`](../../server/src/net_tcp.c#L54) `tcp_conn_read()` |
| Cắt từng frame ra khỏi `rbuf` | [`net_tcp.c:78`](../../server/src/net_tcp.c#L78) `tcp_conn_pop_frame()` |
| Xếp frame gửi vào `wbuf` | [`net_tcp.c:103`](../../server/src/net_tcp.c#L103) `tcp_conn_queue_frame()` |
| Gửi `wbuf` đến khi hết hoặc socket đầy | [`net_tcp.c:126`](../../server/src/net_tcp.c#L126) `tcp_conn_flush()` |
| Phía client: đọc đúng số byte | [`TcpClient.java:62`](../../client/src/net/TcpClient.java#L62) `readLoop()` |

Đoạn quan trọng nhất:

[`net_tcp.c:78`](../../server/src/net_tcp.c#L78-L100)

```c
int tcp_conn_pop_frame(tcp_conn_t *conn, tcp_header_t *hdr_out,
                       uint8_t *payload_out, size_t payload_cap) {
    size_t frame_len;

    if (conn->rlen < TCP_HEADER_LEN) {
        return 0;
    }
    memcpy(hdr_out, conn->rbuf, TCP_HEADER_LEN);
    hdr_out->length = ntohl(hdr_out->length);
    if (hdr_out->magic != (uint8_t)TCP_MAGIC ||
        hdr_out->length > MAX_TCP_PAYLOAD || hdr_out->length > payload_cap) {
        return -1;
    }

    frame_len = (size_t)TCP_HEADER_LEN + hdr_out->length;
    if (conn->rlen < frame_len) {
        return 0;
    }
    memcpy(payload_out, conn->rbuf + TCP_HEADER_LEN, hdr_out->length);
    conn->rlen -= frame_len;
    memmove(conn->rbuf, conn->rbuf + frame_len, conn->rlen);
    return 1;
}
```

## 5. Luồng xử lý và logic

```text
 socket ──recv()──▶ rbuf (cộng dồn) ──pop_frame() lặp──▶ dispatch_tcp_frame()

 rbuf:  [ header 8B │ payload N byte ][ header 8B │ phần đầu payl...
         └────────── frame 1 ────────┘└──── frame 2 chưa đủ ─────┘
          trả 1: lấy ra, dồn phần sau      trả 0: để nguyên, chờ recv tiếp
```

Ba kết quả của `tcp_conn_pop_frame`:

| Trả về | Điều kiện | Server làm gì |
|---|---|---|
| `1` | Có đủ `8 + length` byte | Xử lý frame rồi gọi lại, vì có thể còn frame dính phía sau |
| `0` | Chưa đủ header hoặc payload | Thoát vòng lặp, chờ `epoll` báo lần sau |
| `-1` | Magic khác `0xAA` hoặc `length > 65536` | Ngắt kết nối |

Header: `[0xAA][opcode][status][seq][length 4 byte big-endian]`.

## 6. Triển khai và phối hợp giữa các thành phần

- `protocol/protocol.h` định nghĩa header và giới hạn. Server include trực tiếp, client chép sang `Protocol.java`.
- `main.c` nhận sự kiện `epoll`, gọi `tcp_conn_read` một lần rồi lặp `tcp_conn_pop_frame`. `net_tcp.c` không biết gì về nghiệp vụ.
- Mỗi phiên có `rbuf` và `wbuf` riêng, nên dữ liệu của các client không lẫn vào nhau.
- Client đọc theo kiểu blocking trên một luồng riêng: `readFully()` tự chờ đủ byte, nên không cần bộ đệm ghép tay.

## 7. Lý do chọn giải pháp

| Phương án | Vì sao không chọn |
|---|---|
| Ký tự kết thúc (`\n`) | Payload là nhị phân, có thể chứa đúng byte đó; phải thoát ký tự |
| Mọi gói cùng độ dài | Gói nhỏ nhất 0 byte, chat 290 byte: phí băng thông |
| **Độ dài đặt trong header (đã chọn)** | Biết trước cần bao nhiêu byte, không phải quét nội dung |

`magic` cho phép phát hiện ngay việc lệch dòng: khi đã lệch thì không thể tự đồng bộ lại, nên ngắt là an toàn nhất.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Client đóng kết nối (`recv` trả 0) | `TCP_IO_EOF` → `disconnect_client` |
| `EAGAIN` | Không phải lỗi, chờ lần sau |
| Magic sai, `length` quá lớn | Trả `-1`, đóng riêng kết nối đó |
| Payload sai độ dài so với opcode | Không ngắt; trả `STATUS_ERR_INVALID` |
| Client nhận chậm, `wbuf` đầy | **Bỏ cả frame**, không gửi nửa chừng để khỏi lệch dòng |
| Client đã đóng khi server đang gửi | `MSG_NOSIGNAL`: không bị tín hiệu `SIGPIPE` giết tiến trình |
