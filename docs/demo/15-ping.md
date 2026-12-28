# 15. Hiển thị độ trễ mạng (Ping ms)

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 1,0 | Ma Ngọc Thắng | `client/src/net/UdpClient.java`, `main/UI.java`, `server/src/main.c` |

**Một câu tóm tắt:** mỗi giây client gửi một gói UDP mang giờ của chính nó, server trả lại nguyên vẹn, client lấy giờ hiện tại trừ đi là ra thời gian khứ hồi (RTT).

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Mở 2 client và vào trận: ping chỉ hiện trong sân đấu, góc dưới bên phải.

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Vào trận online | Góc dưới phải: `Ping: ... ms`, cập nhật mỗi giây |
| 2 | Giải thích con số | Cùng máy thường 0 đến vài ms: gói không ra khỏi máy |
| 3 | Chạy công cụ đo (mục 3) khi đang đấu | Con số cùng cỡ với trên màn hình |
| 4 | Nếu có 2 máy: chạy client qua Wi-Fi | Ping tăng và dao động, chứng tỏ là số đo thật |

## 3. Chứng minh phần không thấy trên giao diện

**Gói tin thô**, `python3 tests/demo_packets.py 15`. Payload PONG giống hệt PING vì server trả nguyên timestamp:

```text
  A   C->S 0x46 UDP_PING         len=8
        55 46 00 00 00 00 00 00 | 00 00 00 00 00 12 fd 91
  A   S->C 0x47 UDP_PONG         len=8
        55 47 00 00 00 00 00 00 | 00 00 00 00 00 12 fd 91
  [DAT] PONG tra nguyen seq, token, timestamp; RTT = 0.174 ms
```

**Thống kê 100 mẫu** bằng công cụ độc lập với client:

```bash
python3 tests/test_ping_jitter.py --host 127.0.0.1 --port 5501 --count 100
```

```text
=== UDP RTT REPORT (127.0.0.1:5501) ===
Sent: 100 | Received: 100 | Lost: 0 (0.00%)
Min:    0.101 ms
Avg:    0.190 ms
P50:    0.182 ms
P95:    0.287 ms
P99:    0.413 ms
Max:    0.433 ms
Jitter: 0.060 ms
```

**Chứng minh công cụ đo đúng:** tự dựng server giả có độ trễ biết trước 20 ms, kết quả phải xấp xỉ 20 ms:

```bash
python3 tests/test_ping_jitter.py --self-test --sim-delay-ms 20 --sim-jitter-ms 0 --count 50
```

```text
[SELF-TEST] Mock UDP PONG on 127.0.0.1:57556 (delay=20.0ms, jitter=+/-0.0ms, loss=0.0%)
=== UDP RTT REPORT (127.0.0.1:57556) ===
Sent: 50 | Received: 50 | Lost: 0 (0.00%)
Min:    20.395 ms
Avg:    20.549 ms
P50:    20.519 ms
P95:    20.766 ms
P99:    21.140 ms
Max:    21.293 ms
Jitter: 0.117 ms
```

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Client gửi PING mỗi 1000 ms | [`UdpClient.java:122`](../../client/src/net/UdpClient.java#L122) `tickSend()` |
| Đóng gói | [`PacketCodec.java:327`](../../client/src/net/PacketCodec.java#L327) `encodeUdpPing()` |
| Server trả PONG | [`main.c:615`](../../server/src/main.c#L615) `drain_udp()` |
| Client tính RTT | [`UdpClient.java:168`](../../client/src/net/UdpClient.java#L168) `recvLoop()` |
| Hiện lên màn hình | [`UI.java:106`](../../client/src/main/UI.java#L106) `drawOnlineHud()` |

Phía server:

[`main.c:639`](../../server/src/main.c#L639-L644)

```c
if (hdr.opcode == OP_UDP_PING && (size_t)n == UDP_HEADER_LEN + sizeof(udp_ping_pkt_t)) {
    /* Giữ nguyên seq, token và client_send_ms để client đo RTT */
    net_udp_send_packet(ctx->udp_fd, &src, OP_UDP_PONG, hdr.seq, hdr.session_token,
                        buf + UDP_HEADER_LEN, sizeof(udp_ping_pkt_t));
    continue;
}
```

Phía client:

[`UdpClient.java:188`](../../client/src/net/UdpClient.java#L188-L192)

```java
} else if (opcode == Protocol.OP_UDP_PONG && pkt.getLength() == Protocol.UDP_HEADER_LEN + 8) {
    long sentMs = 0L;
    for (int i = 0; i < 8; i++) {
        sentMs = (sentMs << 8) | (buf[Protocol.UDP_HEADER_LEN + i] & 0xFFL);
    }
```

## 5. Luồng xử lý và logic

```text
 client                                        server
 T1 = đồng hồ đơn điệu của client
 PING (0x46) [T1 8 byte] ───────UDP──────────▶ kiểm tra độ dài, chép lại
 T2 = bây giờ  ◀────────────────UDP─────────── PONG (0x47) [T1 nguyên vẹn]
 RTT = T2 - T1    (0 <= RTT < 10000 ms thì nhận)
```

Chỉ dùng đồng hồ của **một** máy, nên không cần đồng bộ giờ giữa client và server.

## 6. Triển khai và phối hợp giữa các thành phần

- PING đi trên chính socket UDP của trận, nên đo đúng đường mà INPUT và SNAPSHOT đang đi.
- Server trả lời ngay trong `drain_udp`, không chờ tick 60 Hz: con số không bị cộng thêm tối đa 17 ms của nhịp game.
- Luồng nhận UDP ghi `AtomicInteger`, luồng vẽ đọc ra: không cần khoá.

## 7. Lý do chọn giải pháp

- **Đo ở tầng ứng dụng bằng UDP thay vì lệnh `ping` (ICMP):** ICMP cần quyền đặc biệt trong Java, hay bị tường lửa chặn và không đi qua chương trình server.
- **Timestamp nằm trong gói:** client không phải lưu bảng "gói nào gửi lúc nào"; gói mất thì đơn giản là không có mẫu.
- **`System.nanoTime` thay vì giờ hệ thống:** không nhảy khi máy chỉnh giờ.
- **Mỗi giây một lần:** đủ để theo dõi, chỉ tốn 32 byte/giây (chưa tính header IP/UDP).
- **PING không cần token:** đo được cả khi chưa vào trận, tiện cho công cụ kiểm thử.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Mất PING hoặc PONG | Giữ số cũ, giây sau đo lại |
| PONG đến rất muộn hoặc giá trị lạ | Bỏ nếu RTT âm hoặc từ 10 giây trở lên |
| Gói PING sai độ dài | Không được trả lời |
| Vừa vào trận, chưa có mẫu nào | Hiện `0 ms` |

**Giới hạn:** hiển thị mẫu gần nhất, không lấy trung bình, nên số có thể nhảy. Khi mất hẳn mạng, số cũ đứng yên đến khi trận kết thúc vì timeout. Độ chính xác hiển thị là 1 ms.
