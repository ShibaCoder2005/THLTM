# ĐẶC TẢ THIẾT KẾ LUỒNG MẠNG (HYBRID TCP + UDP)

**Dự án:** BKPvP Arena Online (THLTM - Nhóm 2)  
**Nguồn giao thức duy nhất:** [protocol/protocol.h](../protocol/protocol.h) · [protocol/protocol_spec.md](../protocol/protocol_spec.md)

---

## 1. Kiến trúc Phân kênh & Trọng tài Tối cao (100% Authoritative Server)

Hệ thống tách bạch rõ 2 kênh truyền tải:
- **Kênh TCP (Cổng `5500` — Reliable Stream):** Đăng ký, Đăng nhập, Đăng xuất, Quản lý 20 phòng chơi, Ready, `GAME_START` (cấp `session_token`), Đầu hàng, `GAME_OVER`, Cập nhật Elo, Leaderboard, Chat sảnh.
- **Kênh UDP (Cổng `5501` — Low-Latency Datagram):** Handshake xác thực token, Input 60Hz (`1B` bitmask), Snapshot 60Hz (2 đấu sĩ + **4 viên đạn**), Heartbeat, Emoji nhanh, Ping/Pong đo RTT.

> **Quyết định thiết kế nhất quán:** Không tồn tại `OP_UDP_HIT_REPORT` từ client. Vì bản đồ `BKPvP Arena` chỉ có `20 × 12` ô và logic va chạm rất gọn (`CollisionChecker.java`), **Server C tự mô phỏng 100%** mọi di chuyển, chém kiếm, sinh đạn, phá đạn, sát thương dung nham và kết thúc trận — loại bỏ hoàn toàn gian lận và xung đột trạng thái giữa 2 client.

```mermaid
flowchart TD
    subgraph C1["Client 1 (Java Swing)"]
        C1_Key["KeyHandler (8 boolean -> 1 byte BTN_*)"]
        C1_Render["GamePanel (LERP + Render Fighter & 4 Projectiles)"]
        C1_TCP["TCPClient (Port 5500)"]
        C1_UDP["UDPClient (Port 5501)"]
        C1_Key --> C1_UDP
        C1_UDP --> C1_Render
        C1_TCP --> C1_Render
    end

    subgraph S["Central Authoritative Server (C Linux)"]
        S_EPOLL["epoll / poll + non-blocking TCP (5500)"]
        S_AUTH["Auth & Session Manager"]
        S_ROOM["Room Manager (Max 20 Rooms)"]
        S_DB[("SQLite3 DB")]
        S_UDP["Non-blocking UDP Socket (5501)"]
        S_SIM["60Hz Game Simulation (Map 20x12, Hitbox, Lava, 4 Projectiles)"]

        S_EPOLL <--> S_AUTH
        S_EPOLL <--> S_ROOM
        S_AUTH <--> S_DB
        S_ROOM -. "Sinh session_token" .-> S_SIM
        S_UDP <--> S_SIM
        S_SIM -. "Ket thuc -> Cap nhat Elo" .-> S_DB
    end

    subgraph C2["Client 2 (Java Swing)"]
        C2_TCP["TCPClient (Port 5500)"]
        C2_UDP["UDPClient (Port 5501)"]
        C2_Render["GamePanel (LERP + Render)"]
        C2_Key["KeyHandler (1 byte BTN_*)"]
        C2_Key --> C2_UDP
        C2_UDP --> C2_Render
        C2_TCP --> C2_Render
    end

    C1_TCP <== "TCP 5500: Auth, Room, Elo, Chat" ==> S_EPOLL
    C2_TCP <== "TCP 5500: Auth, Room, Elo, Chat" ==> S_EPOLL
    C1_UDP <.. "UDP 5501: Input / Snapshot 60Hz" ..> S_UDP
    C2_UDP <.. "UDP 5501: Input / Snapshot 60Hz" ..> S_UDP
```

---

## 2. Cơ chế chống lỗi trên kênh UDP

1. **Lọc gói tin trễ / lặp (Outdated Packet Filtering):**
   - Header UDP chứa `seq (uint16_t)`.
   - Cả Server (với `OP_UDP_INPUT`) và Client (với `OP_UDP_SNAPSHOT`) đều kiểm tra hiệu số có dấu 16-bit (an toàn khi `seq` tràn từ `65535 → 0`):
     ```c
     int16_t diff = (int16_t)(hdr->seq - last_seq);
     if (diff <= 0) {
         return; /* Goi cu hoac lap -> bo qua */
     }
     last_seq = hdr->seq;
     ```
2. **Giữ nút một chạm (Sticky Input Latch — thay thế Redundancy x3 gói riêng):**
   - Với các phím hành động rời rạc (`BTN_ATTACK`, `BTN_SKILL_F`, `BTN_SKILL_I`), Client giữ bit đó bật trong **3 lần gửi `OP_UDP_INPUT` liên tiếp** dù người chơi nhả phím nhanh.
   - Server kiểm tra trạng thái `attacking` và `skill_cooldown (40 tick)` nên hành động là **idempotent** (chỉ kích hoạt đúng 1 lần, không lo mất chiêu khi rớt 1–2 gói).
3. **Nội suy tuyến tính (LERP) ở Client:**
   - Client vẽ đối thủ và đạn mượt mà ở 60 FPS bằng `renderX += 0.25f * (targetX - renderX)` (nếu lệch quá xa khi spawn/reset thì nhảy thẳng về `targetX`).
4. **Xả cạn bộ đệm UDP mỗi tick:**
   - Socket UDP đặt `O_NONBLOCK` / `MSG_DONTWAIT`, vòng lặp `recvfrom()` chạy tới `EAGAIN`/`EWOULDBLOCK` để xử lý hết gói dồn trong 1 tick thay vì bị trễ tích lũy.
5. **Chống giả mạo IP (Anti-IP Spoofing):**
   - Mọi datagram đều phải mang `session_token (uint32_t)` đúng với token server bí mật cấp qua kênh TCP. Token không khớp bị loại ngay lập tức. Server không kiểm tra địa chỉ nguồn của gói; chỉ token quyết định gói thuộc người chơi nào.
6. **Phát hiện mất kết nối (UDP Heartbeat `3s` + TCP Drop):**
   - Nếu client đứng yên không gửi `OP_UDP_INPUT`, tự động gửi `OP_UDP_HEARTBEAT` mỗi `500ms`.
   - Server kiểm tra nếu `now_ms - last_udp_seen_ms > 3000` (hoặc TCP báo `recv == 0` / `ECONNRESET`) → kết thúc trận (`END_REASON_DISCONNECT`), xử thua bên mất mạng.
7. **Đo độ trễ RTT / Ping ms (STT 15):**
   - Client gửi `OP_UDP_PING` kèm `client_send_ms (uint64_t BE)` mỗi giây; server phản hồi ngay `OP_UDP_PONG` mang nguyên giá trị timestamp. Client tính `RTT = now_ms - client_send_ms`, hiển thị góc màn hình và cho phép script kiểm thử tính `avg / P95 / P99`.

---

## 3. Sơ đồ tuần tự (Sequence Diagrams)

### 3.1. Chuyển kênh từ Phòng chờ TCP sang Trận đấu UDP
```mermaid
sequenceDiagram
    autonumber
    actor P1 as Client 1 (Host)
    actor P2 as Client 2 (Guest)
    participant ST as Server TCP (5500)
    participant SU as Server UDP (5501)

    P1->>ST: OP_TCP_ROOM_READY_REQ
    P2->>ST: OP_TCP_ROOM_READY_REQ
    ST->>ST: Sinh session_token (uint32), khoi tao battle_session
    ST-->>P1: OP_TCP_GAME_START (token, udp_port=5501, slot=0, map, mode, countdown=3)
    ST-->>P2: OP_TCP_GAME_START (token, udp_port=5501, slot=1, map, mode, countdown=3)
    P1->>SU: OP_UDP_HANDSHAKE (token)
    SU-->>P1: OP_UDP_HANDSHAKE_ACK
    P2->>SU: OP_UDP_HANDSHAKE (token)
    SU-->>P2: OP_UDP_HANDSHAKE_ACK
    Note over SU: Du 2 dia chi UDP -> Bat dau vong lap mo phong 60Hz
```

### 3.2. Vòng lặp chiến đấu UDP & lọc gói trễ
```mermaid
sequenceDiagram
    autonumber
    actor P1 as Client 1
    participant SU as Server UDP (60Hz)
    actor P2 as Client 2

    P1->>SU: OP_UDP_INPUT (seq=101, BTN_RIGHT | BTN_SKILL_F)
    P2->>SU: OP_UDP_INPUT (seq=84, BTN_LEFT | BTN_ATTACK)
    SU->>SU: Cap nhat toa do, spawn Fireball, kiem tra hitbox, chem pha dan
    SU-->>P1: OP_UDP_SNAPSHOT (seq=501, p1, p2, projs[4])
    SU-->>P2: OP_UDP_SNAPSHOT (seq=501, p1, p2, projs[4])
    P1->>SU: OP_UDP_INPUT (seq=103, BTN_UP)
    Note over SU: Cap nhat last_seq_p1 = 103
    P1->>SU: OP_UDP_INPUT (seq=102, BTN_DOWN)
    Note over SU: diff = (int16)(102 - 103) <= 0 -> Huy goi tre
```

### 3.3. Ngắt kết nối đột ngột (UDP Timeout `3s`)
```mermaid
sequenceDiagram
    autonumber
    actor P1 as Client 1 (Mat mang)
    participant S as Server (TCP + UDP)
    actor P2 as Client 2 (Con online)

    Note over P1,S: Khong nhan goi UDP nao tu P1 qua 3000ms
    S->>S: Ket thuc tran (END_REASON_DISCONNECT), tinh Elo, luu SQLite
    S-->>P2: OP_TCP_GAME_OVER (winner=P2, reason=DISCONNECT)
    S-->>P2: OP_TCP_ELO_UPDATE (old_elo, new_elo, delta)
    P2->>S: OP_TCP_ROOM_LEAVE_REQ
```

---

## 4. Sơ đồ hoạt động tổng thể

```mermaid
flowchart TD
    Start(["Khoi dong Client Java"]) --> Conn["Ket noi TCP 5500"]
    Conn --> Auth["Dang ky / Dang nhap (SHA-256)"]
    Auth --> Lobby["Sanh cho (Lobby, Chat TCP, Leaderboard)"]
    Lobby --> RoomAct{"Chon thao tac?"}
    RoomAct -- "Tao phong" --> Create["OP_TCP_ROOM_CREATE_REQ (map, mode)"] --> Wait["Phong cho (Host / Guest)"]
    RoomAct -- "Vao phong" --> Join["OP_TCP_ROOM_JOIN_REQ"] --> Wait
    Wait --> Leave["Roi phong -> Ve sanh"] --> Lobby
    Wait --> Ready["Ca 2 bam Ready"]
    Ready --> StartMatch["Nhan OP_TCP_GAME_START (session_token)"]
    StartMatch --> Handshake["Mo UDP 5501 -> OP_UDP_HANDSHAKE"]
    Handshake --> Battle["Vong lap 60Hz: Input 1B <-> Snapshot 64B (2 Fighter + 4 Projectiles)"]
    Battle --> EndCond{"Dieu kien ket thuc?"}
    EndCond -- "HP = 0 (KO)" --> Finish["Server cap nhat Elo + SQLite"]
    EndCond -- "Het 99s (Sudden Death)" --> Finish
    EndCond -- "Dau hang / UDP > 3s / TCP drop" --> Finish
    Finish --> Notify["Gui OP_TCP_GAME_OVER & OP_TCP_ELO_UPDATE qua TCP"]
    Notify --> CloseUDP["Dong UDP socket tran dau, hien thi ket qua"]
    CloseUDP --> Lobby
```

---

## 5. Ràng buộc an toàn socket bắt buộc
- **`signal(SIGPIPE, SIG_IGN)`** ở đầu `main()` và dùng cờ `MSG_NOSIGNAL` khi `send()` trên TCP.
- Bật **`TCP_NODELAY`** trên kênh TCP để phản hồi nhanh các bản tin điều khiển.
- Xử lý **`EINTR`**, **`EAGAIN` / `EWOULDBLOCK`** trên mọi syscall `accept`, `recv`, `send`, `recvfrom`, `epoll_wait`/`poll`.
- Kiểm thử định kỳ bằng **`make -C server asan`** (`-fsanitize=address,undefined`).
