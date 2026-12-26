# 07. Gameplay online thời gian thực

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 5,0 đến 8,0 | Nguyễn Anh Phong và Nguyễn Thiện Nam; Ma Ngọc Thắng (seq, sticky input) | `server/src/game_session.c`, `main.c`, `client/src/net/UdpClient.java`, `main/GamePanel.java` |

**Một câu tóm tắt:** client chỉ gửi phím bấm qua UDP; server tính toàn bộ trận đấu 60 lần mỗi giây rồi gửi ảnh chụp trạng thái cho cả hai người vẽ lại.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Mở 2 client đặt cạnh nhau trên màn hình để thấy hai bên khớp nhau.
- UDP phải thông: nếu vào trận khoảng 3 giây rồi thua vì "mất kết nối", xem lại IP server.

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Hai người vào phòng, cùng **San sang** | Hai cửa sổ cùng vào sân, đếm ngược 3-2-1 |
| 2 | Giữ `D` trong lúc đếm ngược | Nhân vật chưa di chuyển |
| 3 | Hết đếm ngược: P1 di chuyển (`W A S D`) | Cửa sổ P2 thấy P1 di chuyển cùng lúc |
| 4 | P1 bấm `F` (Fireball), `I` (Plasma) | Đạn xuất hiện ở cả hai màn hình, thanh máu giảm như nhau |
| 5 | Hai người cùng di chuyển và tấn công | Không giật, không lệch vị trí giữa hai cửa sổ |
| 6 | Chạy `python3 tests/demo_packets.py 7` | Đi qua từng cơ chế bên dưới |

![Hai người đang đấu](images/05-arena.png)

## 3. Chứng minh phần không thấy trên giao diện

**Kết quả thật của `python3 tests/demo_packets.py 7`** (bỏ phần vào phòng):

```text
--- 2. UDP handshake va 1 snapshot tho
  A   C->S 0x40 HANDSHAKE        len=4
        55 40 00 01 27 20 d5 24 | 00 00 00 00
  A   S->C 0x41 HANDSHAKE_ACK    len=0
        55 41 00 01 27 20 d5 24 |
  A   S->C 0x43 SNAPSHOT         len=64
        55 43 00 00 27 20 d5 24 | 00 00 00 01 00 00 00 00 00 80 01 80 50 03 01 01 00 00 00 00 04 40 01 80 ...

--- 3. Trong dem nguoc: giu phim PHAI nhung nhan vat khong di
  [DAT] P1 van o x = 128

--- 4. Sau dem nguoc: di chuyen 5 px moi tick
  [DAT] tick 220->240: x 143->243, 100 px / 20 tick

--- 5. Do tan so snapshot trong 2 giay
  [DAT] 59.51 tick/giay

--- 6. Goi den tre: gui INPUT(TRAI) voi seq cu hon seq moi nhat
  A   C->S 0x42 INPUT            len=8
        55 42 01 5b 27 20 d5 24 | 00 00 01 6f 04 00 00 00
  [DAT] bi bo qua, x van = 248

--- 7. Sticky input: bam CHEM trong dung 1 goi, bo doi 1 goi 'khong bam' di kem ngay sau
  A   C->S 0x42 INPUT            len=8
        55 42 01 74 27 20 d5 24 | 00 00 01 74 10 00 00 00
  A   C->S 0x42 INPUT            len=8
        55 42 01 75 27 20 d5 24 | 00 00 01 75 00 00 00 00
  [DAT] server van ghi nhan nhat chem (co ATTACKING bat)

--- 8. Gui INPUT voi token bia dat
  B   C->S 0x42 INPUT            len=8
        55 42 ea 60 12 34 56 78 | 00 00 00 00 04 00 00 00
  [DAT] server bo qua, P2 khong di chuyen
```

**Bắt gói khi hai client thật đang đấu**, đếm để thấy nhịp 60 Hz:

```bash
sudo tcpdump -i any -nn -w /tmp/tran.pcap 'udp port 5501'
```

Mở file bằng Wireshark, gõ bộ lọc:

| Bộ lọc | Ý nghĩa |
|---|---|
| `udp.payload[1:1] == 42` | INPUT client gửi, 60 gói/giây mỗi người |
| `udp.payload[1:1] == 43` | SNAPSHOT server gửi, 60 gói/giây mỗi người |
| `udp.payload[1:1] == 40` | HANDSHAKE đầu trận |

Vào *Statistics → I/O Graphs* để thấy đường phẳng ở mức ổn định suốt trận.

**Unit test:** `cd server && make test`: `test_utils` (seq quay vòng 65535 về 0, sticky input), `test_game_session` (token quyết định slot, timeout).

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Client gửi INPUT mỗi tick | [`UdpClient.java:107`](../../client/src/net/UdpClient.java#L107) `tickSend()` |
| Client nhận SNAPSHOT | [`UdpClient.java:153`](../../client/src/net/UdpClient.java#L153) `recvLoop()` |
| Áp trạng thái mạng, nội suy | [`Fighter.java:113`](../../client/src/entity/Fighter.java#L113) `applyNetState()`, [`Fighter.java:142`](../../client/src/entity/Fighter.java#L142) `interpolateStep()` |
| Lọc gói UDP | [`main.c:583`](../../server/src/main.c#L583) `drain_udp()` |
| Xử lý HANDSHAKE, INPUT, EMOTE | [`game_session.c:219`](../../server/src/game_session.c#L219) `battle_handle_udp()` |
| So sánh seq quay vòng | [`utils.c:38`](../../server/src/utils.c#L38) `util_seq_is_newer()` |
| Sticky input | [`utils.c:52`](../../server/src/utils.c#L52) `util_sticky_push()`, [`utils.c:65`](../../server/src/utils.c#L65) `util_sticky_sample()` |
| Một tick của trận | [`game_session.c:506`](../../server/src/game_session.c#L506) `battle_tick()` |
| Đóng gói 64 byte | [`game_session.c:600`](../../server/src/game_session.c#L600) `battle_pack_snapshot()` |
| Gửi snapshot cho hai người | [`main.c:627`](../../server/src/main.c#L627) `tick_all_battles()` |

Server nhận phím bấm:

[`game_session.c:255`](../../server/src/game_session.c#L255-L269)

```c
if (hdr_host->opcode == OP_UDP_INPUT && payload_len == sizeof(player_input_pkt_t)) {
    player_input_pkt_t pkt;
    if (slot->has_udp_seq && !util_seq_is_newer(hdr_host->seq, slot->last_udp_seq)) {
        return;
    }
    slot->has_udp_seq = 1u;
    slot->last_udp_seq = hdr_host->seq;

    memcpy(&pkt, payload, sizeof(pkt));
    slot->buttons_held = pkt.buttons;
    util_sticky_push(&slot->sticky, pkt.buttons);
    if (pkt.emote_id != EMOTE_NONE) {
        apply_emote(slot, pkt.emote_id);
    }
}
```

Server phát trạng thái:

[`main.c:627`](../../server/src/main.c#L627-L655)

```c
static void tick_all_battles(server_ctx_t *ctx, uint64_t now_ms) {
    size_t i;

    for (i = 0; i < MAX_ROOMS; i++) {
        battle_session_t *b = &ctx->bm.sessions[i];
        world_snapshot_pkt_t snap;
        size_t p;

        if (!b->active) {
            continue;
        }

        battle_tick(b, now_ms);
        battle_pack_snapshot(b, &snap);

        for (p = 0; p < MAX_PLAYERS_PER_ROOM; p++) {
            if (b->players[p].udp_bound) {
                net_udp_send_packet(ctx->udp_fd, &b->players[p].udp_addr,
                                    OP_UDP_SNAPSHOT, b->snapshot_seq,
                                    b->players[p].session_token, &snap, sizeof(snap));
            }
        }
        b->snapshot_seq++;

        if (b->finished) {
            finish_battle(ctx, b, 0u);
        }
    }
}
```

## 5. Luồng xử lý và logic

```text
 Client A (60 Hz)             Server (60 Hz, giữ sự thật)            Client B (60 Hz)
 phím ─ INPUT 16B ──UDP──▶ [lưu phím mới nhất] ◀──UDP── INPUT 16B ─ phím
                              │ battle_tick
                              │  mất mạng? ─▶ đếm ngược? ─▶ di chuyển, đánh, đạn ─▶ KO? hết giờ?
 vẽ ◀─ SNAPSHOT 72B ──UDP── [đóng gói trạng thái] ──UDP── SNAPSHOT 72B ─▶ vẽ
```

1. `GAME_START` (TCP) đưa token riêng, cổng UDP, bản đồ và số giây đếm ngược.
2. Client gửi `HANDSHAKE` mỗi tick đến khi nhận `HANDSHAKE_ACK`. Nhờ đó server biết địa chỉ UDP để gửi snapshot về.
3. Server chỉ **ghi nhớ** phím khi nhận gói; mọi tính toán diễn ra ở tick. Gói đến lệch vài mili giây không làm đổi luật chơi.
4. Client kéo hình vẽ dần về vị trí mới (mỗi khung 25% khoảng cách), nên mất một vài snapshot vẫn mượt.

**Sticky input:** bấm chém rất nhanh có thể chỉ nằm trong một gói. Client lặp phím hành động trong 3 gói liên tiếp, server giữ hiệu lực 3 tick. Phải mất cả 3 gói thì mới mất cú bấm.

## 6. Triển khai và phối hợp giữa các thành phần

| Kênh | Mang gì | Vì sao |
|---|---|---|
| TCP 5500 | Bắt đầu trận, đầu hàng, kết quả, Elo | Không được mất |
| UDP 5501 | Phím bấm, snapshot, emote, ping | Gói mới thay gói cũ, cần nhanh |

- **Token** nối hai kênh: TCP cấp, UDP dùng để biết gói thuộc trận nào và người nào. Slot do token quyết định, không tin slot client tự khai.
- Ở client, luồng nhận UDP chỉ ghi biến `volatile latestSnapshot`; luồng game đọc và vẽ. Hai bên không phải khoá nhau.

## 7. Lý do chọn giải pháp

| Quyết định | Lý do |
|---|---|
| Server giữ quyền quyết định | Client sửa mã cũng không tự tăng máu hay đi nhanh được: chỉ gửi được phím |
| UDP cho trận đấu | TCP mất một gói thì các gói sau phải chờ gửi lại; với game, trạng thái cũ đã vô dụng |
| Gửi toàn bộ trạng thái mỗi tick (72 byte) | Mất gói thì gói sau tự sửa; không cần xác nhận hay gửi lại. Khoảng 4,3 KB/giây mỗi người |
| 60 Hz | Khớp nhịp vẽ 60 khung/giây, trễ xử lý tối đa khoảng 17 ms |
| Nội suy ở client | Che rung mạng mà không cần dự đoán phức tạp |

**Đánh đổi:** client không dự đoán trước chuyển động của chính mình, nên nhân vật phản hồi trễ một vòng mạng cộng tối đa 1 tick. Trong mạng nội bộ khó nhận ra; ping 150 ms sẽ cảm thấy.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Mất gói INPUT | Server dùng phím giữ gần nhất; sticky giữ cú bấm |
| Mất gói SNAPSHOT | Gói kế tiếp chứa đủ trạng thái |
| Gói đến sai thứ tự hoặc trùng | Seq không mới hơn thì bỏ (cả server và client) |
| Mất gói HANDSHAKE hoặc ACK | Gửi lại mỗi tick |
| Token sai, gói quá ngắn, magic sai | Bỏ im lặng, không trả lời để khỏi giúp kẻ dò |
| Không handshake được (UDP bị chặn) | Sau 3 giây tính từ đầu trận thì xử mất kết nối; cả hai cùng không vào được thì hoà |

**Giới hạn:** token sinh bằng `rand()` và gói không mã hoá. Server không so lại địa chỉ nguồn sau handshake, nên ai nghe lén được token có thể giả mạo người đó.
