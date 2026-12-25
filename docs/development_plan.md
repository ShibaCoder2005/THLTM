# KẾ HOẠCH PHÁT TRIỂN & PHÂN CÔNG (NHÓM 2 — THLTM)

**Đề tài 7:** BKPvP Arena Online — Game đối kháng 2D Top-Down 1v1 thời gian thực  
**Nguồn đối chiếu:** [Thông tin bài tập lớn.xlsx](../../Thông%20tin%20bài%20tập%20lớn.xlsx) · [protocol/protocol.h](../protocol/protocol.h)

---

## 1. Cấu trúc Repository thực tế

```text
THLTM/
├── .gitignore
├── README.md
├── protocol/
│   ├── protocol.h              # Single Source of Truth (C99 packed, big-endian)
│   └── protocol_spec.md        # Tham chiếu byte-level cho Java PacketCodec
├── server/
│   ├── Makefile                # all, asan, check-proto, clean
│   ├── include/                # net_tcp.h, net_udp.h, auth.h, db.h, room.h, game_session.h, utils.h
│   ├── src/                    # main.c và các module cài đặt
│   └── data/
│                               # bkpvp.db; bảng users, matches do db.c tạo
├── client/                     # BKPvP Arena (Java Swing) đã di chuyển nguyên bản
│   ├── src/                    # Code gốc + gói mới src/net/
│   ├── res/                    # Sprite, map (thêm volcano.txt), sound, font
│   ├── config.txt
│   └── build.sh / run.sh / build.bat / run.bat
├── docs/
│   ├── system_spec.md
│   ├── network_design_spec.md
│   └── development_plan.md
└── tests/
    └── README.md               # Kế hoạch unit, stress 20 rooms, RTT P95/P99, ASAN
```

---

## 2. Lộ trình 6 giai đoạn (Milestone Plan)

```mermaid
flowchart LR
    M1["GĐ1: Protocol & Dual Socket\n(TCP PING/PONG + UDP echo)"]
    M2["GĐ2: Auth, SQLite & Lobby UI\n(SHA-256, chong login dup)"]
    M3["GĐ3: Room (Max 20) & Handshake\n(Ready -> Token -> UDP)"]
    M4["GĐ4: 60Hz Authoritative Combat\n(Input 1B + Snapshot 64B)"]
    M5["GĐ5: Disconnect, Map 2 & Elo\n(Timeout 3s, Lava, Sudden Death)"]
    M6["GĐ6: ASAN, RTT P95/P99 & Demo\n(Chat, Emoji, Bao cao)"]

    M1 --> M2 --> M3 --> M4 --> M5 --> M6
```

| Giai đoạn | Mục tiêu chính | Nguyễn Anh Phong | Ma Ngọc Thắng | Nguyễn Thiện Nam | Mốc nghiệm thu |
|---|---|---|---|---|---|
| **GĐ 1** | Khung server, framing & codec Java | Khung `main.c` (`epoll` TCP 5500 + UDP 5501 non-blocking) | Chốt `protocol.h`, cài `net_tcp.c` (`send_all`/`recv_all`, header `0xAA`) | Viết `PacketCodec.java` (`BIG_ENDIAN`), tách điều khiển `player2` khỏi bàn phím | Java gửi `OP_TCP_PING` ↔ `PONG` và gửi 1 gói UDP tới port 5501 |
| **GĐ 2** | Tài khoản, SQLite & Lobby | `db.c` (tạo bảng SQLite), `auth.c` (SHA-256, chống login đúp) | Buffer đọc frame non-blocking trong `epoll`, sinh `session_token` | UI Login/Register & Lobby (tên, Elo, nút vào phòng/logout) | Đăng ký/đăng nhập 2 tài khoản, chặn đăng nhập đúp |
| **GĐ 3** | Phòng chơi & UDP Handshake | `net_udp.c` (`recvfrom` non-blocking, ánh xạ `token ↔ sockaddr_in`) | `room.c`: tối đa 20 phòng, chống trùng tên, Create/List/Join/Leave/Ready | UI Room List & Waiting Room, mở `DatagramSocket` gửi `OP_UDP_HANDSHAKE` | 2 client vào phòng, bấm Ready → bắt tay UDP thành công |
| **GĐ 4** | Gameplay 60Hz Authoritative *(trọng tâm)* | Game loop 60Hz (`CLOCK_MONOTONIC`), mô phỏng di chuyển/hitbox/4 projectile | Lọc `seq` trễ (`int16_t` diff), hỗ trợ sticky input latch & kiểm chứng rớt gói | Gửi 1B `BTN_*`, nhận `OP_UDP_SNAPSHOT (64B)`, nội suy LERP + vẽ 4 đạn | Đấu 1v1 mượt qua UDP, chém phá đạn, đỡ đòn, trừ HP chính xác |
| **GĐ 5** | Disconnect, Map 2, Mode & Elo | Heartbeat timeout `3s`, xử lý TCP drop & `SURRENDER` | Logic `MAP_VOLCANO_LAVA` (tile `4`), `MODE_SUDDEN_DEATH` (99s), `MODE_DOUBLE_DAMAGE`, Elo SQLite | Vẽ tile `volcano.txt`, đồng hồ 99s, UI Leaderboard Top 10 + Rank | Hết trận cập nhật Elo/Leaderboard; rút mạng 3s xử thắng đúng |
| **GĐ 6** | ASAN, RTT P95/P99, Chat/Emoji & Bảo vệ | Rà soát pointer, stress test 20 phòng | `make asan` (0 leak), `test_ping_jitter.py` (avg/P95/P99) | Chat TCP trong sảnh, Emoji UDP trong trận, hoàn thiện âm thanh | Báo cáo PDF, demo mượt, sạch ASAN |

---

## 3. Ma trận phân công theo đúng điểm thật trên Excel

> **Lưu ý quan trọng:** Trên file `Thông tin bài tập lớn.xlsx`, **STT 1 và STT 2 hiện ghi `0` điểm** (*"Đang thiết kế"* — yêu cầu nền tảng bắt buộc), vì vậy **tổng điểm các mục có điểm là `20.5 – 24.5` điểm** (không phải `27.5`).

| STT | Tên tính năng (theo Excel) | Điểm trên Excel | Phụ trách | Ghi chú / Xử lý nhận xét GV |
|---:|---|---:|---|---|
| 1 | Xử lý truyền dòng | `0` *(bắt buộc)* | Ma Ngọc Thắng | Đã chốt header `8B` (`0xAA` + `length`) trong `protocol.h` |
| 2 | Cài đặt cơ chế vào/ra socket server | `0` *(bắt buộc)* | Nguyễn Anh Phong | `epoll()`/`poll()` non-blocking (TCP 5500 + UDP 5501) |
| 3 | Đăng ký và quản lý tài khoản | `1.0` | Nguyễn Anh Phong | SQLite3 `users`, băm SHA-256 (không lưu plaintext) |
| 4 | Đăng nhập và quản lý phiên | `2.0` | Nguyễn Anh Phong | Chống đăng nhập đúp, quản lý trạng thái phiên |
| 5 | Tạo phòng chơi | `1.0` | Ma Ngọc Thắng | Tối đa `20` phòng, tên `3..31` byte không trùng, chọn map/mode, tự dọn khi host thoát |
| 6 | Hiển thị phòng & tham gia | `1.0` | Ma Ngọc Thắng | Danh sách phòng, Join `1v1`, Ready → `GAME_START` |
| 7 | Gameplay online thời gian thực | `5.0 ~ 8.0` | Phong & Nam | Đã chốt **mô hình tập trung (Authoritative Server)**; Thắng phối hợp lọc `seq` & sticky input |
| 8 | Xử lý cơ chế game | *(gồm trong 7)* | Cả nhóm | Di chuyển 4 hướng, kiếm `4`, Fireball `6`, Plasma `12`, block, cooldown `40` tick |
| 9 | Màn chơi / chế độ chơi | `2.0 ~ 3.0` | Thắng & Nam | Map 0 (`arena.txt`), Map 1 (`volcano.txt` tile dung nham), Sudden Death `99s`, x2 sát thương |
| 10 | Dừng trò chơi (Disconnect / Thoát) | `0.5` | Nguyễn Anh Phong | Đầu hàng TCP, `SIGPIPE`, TCP drop, UDP timeout `3s` |
| 11 | Lưu điểm số và thứ hạng | `1.0` | Ma Ngọc Thắng | Bảng `matches` + công thức Elo (`K=32`, mặc định `1000`) |
| 12 | Hệ thống xếp hạng (Leaderboard) | `1.0` | Nguyễn Thiện Nam | Top 10 cao thủ, hiển thị Rank, cập nhật tức thì |
| 13 | Giao diện đồ họa (UI/UX) | `3.0` | Nguyễn Thiện Nam | Login/Register, Lobby, Room, Arena, Game Over |
| 14 | Chat TCP & Emoji UDP | `1.0` | Nguyễn Thiện Nam | `OP_TCP_CHAT_MSG` và `OP_UDP_EMOTE` |
| 15 | Hiển thị độ trễ mạng (Ping ms) | `1.0` | Ma Ngọc Thắng | `OP_UDP_PING`/`PONG` + đo phân vị `P95/P99` |
| 16 | Sạch rò rỉ bộ nhớ (AddressSanitizer) | `1.0` | Ma Ngọc Thắng | `make -C server asan`, 0 memory leak / 0 UB |
| **Tổng** | **Điểm các mục có điểm trên Excel** | **`20.5 – 24.5`** | | Phong: `6.0–7.5` · Thắng: `6.0–6.5` · Nam: `8.5–10.5` *(nếu chia đôi STT 7 & 9)* |

> **Gợi ý điều phối nhóm:** Nên thống nhất sớm việc ghi nhận công sức giữa 3 thành viên cho **STT 1 & STT 2** (nền tảng bắt buộc) và phần lọc gói/sticky input ở **STT 7** của Thắng để điểm chia sát với khối lượng thực tế.
