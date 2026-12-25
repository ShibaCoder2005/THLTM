# ĐẶC TẢ HỆ THỐNG (SYSTEM SPECIFICATION)

**Dự án:** BKPvP Arena Online — Game đối kháng 2D Top-Down 1v1 thời gian thực  
**Môn học:** Lập trình mạng (IT4062) — Nhóm 2  
**Kiến trúc:** Hybrid Dual-Channel Authoritative Server (TCP Port `5500` + UDP Port `5501`)  
**Nguồn tham chiếu chuẩn:** Mã nguồn gốc [BKPvP Arena](../client/src) · [protocol.h](../protocol/protocol.h) · Bảng phân công Excel (`Thông tin bài tập lớn.xlsx`).

---

## 1. Tổng quan & Bám sát game gốc

`BKPvP Arena` là game đối kháng **top-down 2D góc nhìn từ trên xuống** (không phải side-scroller có trọng lực), chạy cố định trên **1 màn hình `20 × 12` ô** (`tileSize = 64px` → `1280 × 768 px`, không cuộn camera):

- **Nhân vật (`Fighter.java`):** `MAX_LIFE = 80`, tốc độ `MOVE_SPEED = 5 px/tick` (60Hz), `solidArea = (24, 24, 16, 16)`, di chuyển 4 hướng (`UP`, `DOWN`, `LEFT`, `RIGHT`).
- **Hành động (`FighterControls.java` — đúng 8 cờ boolean):**
  - Di chuyển: `W/A/S/D` (hai phím ngược chiều cùng lúc thì đứng yên).
  - Chém cận chiến (`J`): `OBJ_Sword_Normal` (`damage = 4`, `attackArea = 30×30`, windup `5` tick, vùng gây sát thương tới tick `25`; **có thể chém phá đạn đối thủ**).
  - Skill `F`: `OBJ_Fireball` (`damage = 6`, `speed = 5`, `life = 50` tick).
  - Skill `I`: `OBJ_Plasma` (`damage = 12`, `speed = 7`, `life = 75` tick).
  - Dùng chung `SKILL_COOLDOWN = 40` tick.
  - Đỡ đòn (`K`): bật trạng thái `blocking` (chặn sát thương đòn đánh, tạm dừng di chuyển và không chém).
- **Mục tiêu chuyển đổi online:** tách hoàn toàn logic mô phỏng trận đấu lên **Server C tập trung (Authoritative Server)** để chống gian lận, còn **Client Java Swing** chỉ gửi 1 byte phím bấm và vẽ lại trạng thái do server phát tán.

```mermaid
flowchart TD
    subgraph Clients["TẦNG CLIENT (Java Swing - BKPvP Arena)"]
        UI["UI (Login, Lobby, Room, Arena, Leaderboard, Chat)"]
        TCP_C["TCP Client (Port 5500)"]
        UDP_C["UDP Client (Port 5501)"]
        UI <--> TCP_C
        UI <--> UDP_C
    end

    subgraph Net["MẠNG LAN / INTERNET"]
        T_CH["TCP Stream (Auth, Room, Game Over, Elo, Chat)"]
        U_CH["UDP Datagrams (Input, Snapshot 60Hz, Emote, RTT)"]
    end

    subgraph Server["TẦNG SERVER TRỌNG TÀI (C Linux)"]
        MUX["I/O Multiplexing (epoll / poll + non-blocking)"]
        AUTH["Auth & Session Manager"]
        ROOM["Room Manager (Max 20 Rooms)"]
        LOOP["Authoritative 60Hz Game Loop (Map + Hitbox + Projectile)"]
        DB[("SQLite3: users & matches")]

        MUX <--> AUTH
        MUX <--> ROOM
        MUX <--> LOOP
        AUTH <--> DB
        LOOP <--> DB
    end

    TCP_C <== T_CH ==> MUX
    UDP_C <== U_CH ==> LOOP
```

---

## 2. Công nghệ & Môi trường

- **Server (`server/`):** Linux (Ubuntu / WSL2), C99 (`-Wall -Wextra -Werror -std=c99 -D_DEFAULT_SOURCE -D_GNU_SOURCE`), `epoll()`/`poll()` + socket non-blocking, **SQLite3** (`libsqlite3-dev`), **OpenSSL EVP** (`libssl-dev`), kiểm thử rò rỉ bộ nhớ bằng **AddressSanitizer** (`-fsanitize=address,undefined`).
- **Client (`client/`):** Java JDK 17+, kế thừa toàn bộ `src/` và `res/` của `BKPvP Arena`; dùng `ByteBuffer` (`BIG_ENDIAN`) cho `PacketCodec`, mở song song `Socket` (TCP) và `DatagramSocket` (UDP).
- **Protocol (`protocol/`):** [protocol.h](../protocol/protocol.h) là *Single Source of Truth* duy nhất cho cả hai bên.

---

## 3. Yêu cầu Chức năng (ánh xạ 1–1 với Excel STT 1–16)

### FR-01: Xử lý truyền dòng & I/O Socket nền tảng *(STT 1 & STT 2 — nền tảng bắt buộc)*
- TCP dùng Header cố định 8 byte (`magic = 0xAA`, `opcode`, `status`, `seq`, `length`), đọc/ghi qua `send_all`/`recv_all` (hoặc buffer non-blocking từng kết nối). Từ chối `magic` sai hoặc `length > 65536`.
- Server đơn tiến trình dùng **`epoll()`** (hoặc `poll()`) + non-blocking I/O, không để 1 client chậm chặn toàn bộ hệ thống.

### FR-02: Đăng ký, Đăng nhập & Quản lý phiên *(STT 3: 1đ · STT 4: 2đ)*
- Đăng ký: `username` dài `3..20` ký tự `[A-Za-z0-9_]`, không trùng; mật khẩu băm **SHA-256** (lưu 64 ký tự hex chữ thường trong SQLite, không lưu plaintext).
- Đăng nhập: xác thực mật khẩu, trả `user_id`, `elo`, `wins`, `losses`. **Chống đăng nhập đúp** cùng 1 tài khoản ở 2 kết nối (`STATUS_ERR_ALREADY_ON`).
- Vòng đời phiên: `UNAUTH → IN_LOBBY → IN_ROOM → IN_BATTLE → DISCONNECTED`.

### FR-03: Tạo phòng, Danh sách phòng & Tham gia *(STT 5: 1đ · STT 6: 1đ)*
- **Ràng buộc phòng (giải quyết ghi chú GV ở STT 5):**
  - Tối đa **`MAX_ROOMS = 20`** phòng đồng thời; tối đa **`2` người/phòng** (P1 = Host, P2 = Guest).
  - Tên phòng dài `3..31` byte, không rỗng, không trùng tên các phòng đang mở.
  - Chọn `map_id` (`0`: Classic Arena, `1`: Volcano Lava) và `mode_flags` (Standard / Sudden Death / Double Damage).
  - Host rời phòng khi đang chờ: tự động chuyển quyền hoặc giải phóng phòng ngay để không rò rỉ slot.
- Danh sách phòng cập nhật qua TCP (`OP_TCP_ROOM_LIST_REQ/RESP`). `OP_TCP_ROOM_CREATE_RESP` trả `tcp_room_id_t (4B)`, `OP_TCP_ROOM_JOIN_RESP` trả `0B` kèm `OP_TCP_ROOM_UPDATE`, `OP_TCP_ROOM_READY_REQ` gửi `1B (0/1)`. Khi cả 2 bấm `Ready`, server sinh ngẫu nhiên `session_token (uint32_t)` riêng cho từng người chơi và phát `OP_TCP_GAME_START` đếm ngược 3 giây (khóa di chuyển/tấn công trong 3 giây countdown).
- Sau `OP_TCP_GAME_OVER`, phòng giữ nguyên trạng thái để hỗ trợ **rematch**: màn kết quả có 2 nút **`Ready`** (đấu lại) và **`Back`** (rời phòng về Lobby).

### FR-04: Gameplay đối kháng 1v1 thời gian thực qua UDP *(STT 7: 5–8đ · STT 8)*
- **Mô hình tập trung (Authoritative Server):** trả lời dứt điểm ghi chú GV (*"tập trung hoặc p2p"*) — Server C mô phỏng toàn bộ trận đấu ở **60Hz** dựa trên cùng file bản đồ `20 × 12` ô.
- Client gửi `OP_UDP_INPUT` (chứa 1 byte `BTN_*`), Server tự cập nhật di chuyển, va chạm tile/fighter, chém cận chiến (gồm cả chém phá đạn), sinh/di chuyển/va chạm 4 slot `Projectile` (`Fireball`/`Plasma`), đỡ đòn, trừ máu, KO.
- Server broadcast `OP_UDP_SNAPSHOT` (`64B` payload) chứa trạng thái **cả 2 đấu sĩ và cả 4 viên đạn**. **Không dùng `OP_UDP_HIT_REPORT` từ client** để chống gian lận.

### FR-05: Màn chơi & Chế độ chơi *(STT 9: 2–3đ)*
- **Map 0 (`arena.txt` — Võ đài Cổ điển):** bản đồ gốc `20 × 12` ô.
- **Map 1 (`volcano.txt` — Núi lửa Dung nham):** bản đồ top-down `20 × 12` có các ô **dung nham (`tile id = 4`, đi qua được)**; nhân vật đứng trên ô dung nham bật cờ `FSTATE_BURNING` và mất **`2 HP` mỗi `30` tick (`4 HP/giây`)**.
- **Chế độ chơi (`mode_flags`):**
  - `MODE_STANDARD (0x00)`: đấu đến khi 1 bên `HP = 0`.
  - `MODE_SUDDEN_DEATH (0x01)`: đếm ngược **`99` giây**; hết giờ bên nhiều máu hơn thắng (bằng máu thì hòa).
  - `MODE_DOUBLE_DAMAGE (0x02)`: nhân đôi sát thương kiếm (`8`), Fireball (`12`), Plasma (`24`).

### FR-06: Dừng trận đấu & Ngắt kết nối *(STT 10: 0.5đ)*
- Chủ động: bấm "Đầu hàng" (`OP_TCP_SURRENDER_REQ`) → xử thua ngay.
- Đột ngột: TCP mất kết nối (`recv == 0` / `ECONNRESET`) hoặc UDP im lặng quá **`3000ms`** (`UDP_TIMEOUT_MS`) → xử thua người mất mạng, xử thắng đối thủ, gửi `OP_TCP_GAME_OVER` qua TCP, cập nhật Elo và dọn phòng.

### FR-07: Điểm Elo, Lịch sử trận & Leaderboard *(STT 11: 1đ · STT 12: 1đ)*
- Lưu lịch sử trận đấu (`matches`) và cập nhật điểm **Elo** (`K = 32`, khởi điểm `1000`, tối thiểu `0`) vào SQLite sau mỗi trận.
- API `OP_TCP_LEADERBOARD_REQ/RESP` trả `uint16 count (BE)` kèm Top 10 người chơi cao điểm nhất; Client hiển thị bảng xếp hạng kèm cấp bậc Rank: `<900` Bronze, `900–1099` Silver, `1100–1299` Gold, `1300–1499` Platinum, `1500–1699` Diamond, `>=1700` Master.

### FR-08: Giao diện đồ họa (UI/UX) *(STT 13: 3đ)*
- Kế thừa đồ họa sprite/font/sound của `BKPvP Arena`, bổ sung màn hình: Login/Register, Lobby, Room List, Waiting Room, Leaderboard, Game Over + nút Đầu hàng/Rời phòng.

### FR-09: Chat TCP, Emoji UDP, Ping RTT & ASAN *(STT 14: 1đ · STT 15: 1đ · STT 16: 1đ)*
- Chat TCP cố định `290B` (`OP_TCP_CHAT_MSG`, không cần trường `channel`): đang ở Lobby chỉ gửi/nhận chat Lobby kèm **Ring Buffer 30 tin gần nhất trong RAM** (phát lại khi đăng nhập hoặc rời phòng về Lobby); đang ở Phòng chỉ gửi/nhận chat giữa 2 người trong phòng.
- Biểu cảm nhanh trong trận qua UDP (`OP_UDP_EMOTE` / `emote_id`): `1 = "(YAY!)"`, `2 = "(AW...)"`, `3 = "(THANKS~)"`, `4 = "(HAHAHA)"` (vẽ chữ lớn trong khung chữ nhật trên đầu nhân vật).
- Hiển thị Ping ms góc màn hình bằng `OP_UDP_PING`/`OP_UDP_PONG` và script đo phân vị **P95/P99** (`tests/test_ping_jitter.py`).
- Đảm bảo **0 memory leak / 0 UB** khi chạy server với `AddressSanitizer` (`make asan`).

---

## 4. Yêu cầu Phi chức năng (NFR)

| Mã | Tiêu chí | Ngưỡng mục tiêu |
|---|---|---|
| **NFR-01** | Tần số Game Loop UDP | 60Hz ổn định (`16.67ms/tick`, đo bằng `CLOCK_MONOTONIC`) |
| **NFR-02** | Kích thước gói chiến đấu | `OP_UDP_INPUT` = `16B` (cả header), `OP_UDP_SNAPSHOT` = `72B` (cả header) |
| **NFR-03** | Độ trễ LAN / Loopback | RTT `< 5ms`, bật `TCP_NODELAY` trên kênh TCP |
| **NFR-04** | An toàn bộ nhớ & signal | `signal(SIGPIPE, SIG_IGN)`, `MSG_NOSIGNAL`, 0 leak với ASan/UBSan |
| **NFR-05** | Giới hạn chịu tải | Hỗ trợ đồng thời tối đa `64` user online và `20` phòng 1v1 |
