# Đặc tả Giao thức Byte-Level (`protocol_spec.md`)

Tài liệu này là bản tham chiếu đối chiếu 1–1 với [protocol.h](file:///C:/Users/GIGABYTE/Downloads/L%E1%BA%ADp%20tr%C3%ACnh%20M%E1%BA%A1ng/THLTM/protocol/protocol.h) để lập trình **Server C** và **Client Java (`PacketCodec.java`)** khớp từng byte.

---

## 1. Quy ước chung
- **Byte order (Endianness):** toàn bộ số nguyên 16/32/64-bit đều dùng **Big-Endian (Network Byte Order)**.
  - **C:** `htons`/`htonl` khi gửi, `ntohs`/`ntohl` khi nhận (với `uint64_t` dùng dịch bit big-endian thủ công).
  - **Java:** `ByteBuffer.allocate(...).order(ByteOrder.BIG_ENDIAN)`.
- **Chuỗi ký tự:** trường `char[N]` trên dây truyền **đệm `0x00` (NUL-padded)** cho đủ `N` byte; không dùng UTF-16 của Java.

---

## 2. Khung truyền TCP (Cổng `5500`)

| Offset | Bytes | Trường | Kiểu | Giá trị / Ghi chú |
|---:|---:|---|---|---|
| 0 | 1 | `magic` | `uint8` | Cố định `0xAA` |
| 1 | 1 | `opcode` | `uint8` | `OP_TCP_*` (`0x01`–`0x35`) |
| 2 | 1 | `status` | `uint8` | `STATUS_*` (`0` = OK, `1..9` = lỗi) |
| 3 | 1 | `seq` | `uint8` | Bộ đếm gói tin TCP |
| 4 | 4 | `length` | `uint32` BE | Số byte payload ngay sau header (`0..65536`) |

**Ràng buộc xử lý truyền dòng (STT 1):**
- Mọi thao tác gửi/nhận đều đi qua `send_all()` / `recv_all()` (hoặc buffer non-blocking ở server).
- Nếu `magic != 0xAA` hoặc `length > 65536` → coi là lỗi giao thức và đóng kết nối.
- Payload của `OP_TCP_ROOM_LIST_RESP`: `uint16 count` (BE) + `count × tcp_room_info_t (40B)`.
- Payload của `OP_TCP_ROOM_CREATE_RESP (0x13)`: `tcp_room_id_t (4B)`.
- Payload của `OP_TCP_ROOM_JOIN_RESP (0x15)`: `0 byte` (ngay sau đó server gửi `OP_TCP_ROOM_UPDATE (120B)` cho cả P1 & P2).
- Payload của `OP_TCP_ROOM_READY_REQ (0x18)`: `1 byte` (`0` = hủy Ready, `1` = Ready).
- Payload `0 byte`: `OP_TCP_LOGOUT_REQ`, `OP_TCP_ROOM_LIST_REQ`, `OP_TCP_ROOM_LEAVE_REQ`, `OP_TCP_SURRENDER_REQ`, `OP_TCP_LEADERBOARD_REQ`.
- Payload của `OP_TCP_LEADERBOARD_RESP (0x34)`: `uint16 count` (BE) + `count × tcp_leaderboard_entry_t (48B)`.
- Payload của `OP_TCP_CHAT_MSG (0x35)`: cố định **`290B`** (`sizeof(tcp_chat_msg_t)`: `sender[32]` + `uint16 msg_len` BE + `text[256]`).
  - Đang ở **Lobby** (`SESS_IN_LOBBY`): chỉ gửi/nhận chat Lobby (kèm **Ring Buffer 30 tin gần nhất trong RAM**, tự phát lại khi đăng nhập hoặc rời phòng về Lobby).
  - Đang ở **Phòng** (`SESS_IN_ROOM`): chỉ gửi/nhận chat giữa 2 người trong phòng đó.

---

## 3. Khung truyền UDP (Cổng `5501`)

| Offset | Bytes | Trường | Kiểu | Giá trị / Ghi chú |
|---:|---:|---|---|---|
| 0 | 1 | `magic` | `uint8` | Cố định `0x55` |
| 1 | 1 | `opcode` | `uint8` | `OP_UDP_*` (`0x40`–`0x47`) |
| 2 | 2 | `seq` | `uint16` BE | Số thứ tự tăng dần; lọc gói trễ bằng `(int16_t)(seq - last_seq) <= 0` |
| 4 | 4 | `session_token` | `uint32` BE | Token **riêng của từng người chơi** do server cấp qua `OP_TCP_GAME_START`; xác định cả trận lẫn slot P1/P2 |

### 3.1. `OP_UDP_INPUT` (Client → Server, `8B` payload, `16B` tổng)
| Offset | Bytes | Trường | Kiểu | Ý nghĩa |
|---:|---:|---|---|---|
| 0 | 4 | `client_frame` | `uint32` BE | Số khung hình client |
| 4 | 1 | `buttons` | `uint8` | Bitmask: `0:UP, 1:DOWN, 2:LEFT, 3:RIGHT, 4:ATTACK, 5:SKILL_F, 6:SKILL_I, 7:BLOCK` |
| 5 | 1 | `emote_id` | `uint8` | `0` = không gửi emoji |
| 6 | 2 | `reserved` | `uint16` | Gửi `0` |

> **Cơ chế chống mất thao tác bấm nhanh (Sticky Input Latch):** khi người chơi bấm 1 lần phím đánh/chiêu (`J`, `F`, `I`), Client giữ bit tương ứng bật trong **3 gói `OP_UDP_INPUT` liên tiếp**. Phía Server tự idempotent nhờ cờ `attacking` và `skill_cooldown` (40 tick) nên không bao giờ tung chiêu lặp 2 lần.

### 3.2. `OP_UDP_SNAPSHOT` (Server → Client, `64B` payload, `72B` tổng)
| Offset | Bytes | Trường | Kiểu | Ý nghĩa |
|---:|---:|---|---|---|
| 0 | 4 | `server_tick` | `uint32` BE | Nhịp tick của server (60Hz) |
| 4 | 2 | `remaining_sec` | `uint16` BE | Giây còn lại cho Sudden Death (`99..0`) |
| 6 | 1 | `map_id` | `uint8` | `0`: Classic Arena, `1`: Volcano Lava |
| 7 | 1 | `mode_flags` | `uint8` | Bit `0x01`: Sudden Death, Bit `0x02`: Double Damage |
| 8 | 12 | `p1` | `fighter_state_t` | Trạng thái đấu sĩ 1 |
| 20 | 12 | `p2` | `fighter_state_t` | Trạng thái đấu sĩ 2 |
| 32 | 32 | `projs[4]` | `4 × projectile_state_t (8B)` | 2 slot cho P1, 2 slot cho P2 (Fireball & Plasma) |

**Cấu trúc `fighter_state_t` (`12B`):**
`pos_x (int16)`, `pos_y (int16)`, `hp (uint8: 0..80)`, `direction (uint8: 0..3)`, `state_flags (uint8: ALIVE/ATTACKING/BLOCKING/DYING/BURNING)`, `sprite_num (uint8: 1..3)`, `attack_counter (uint8: 0..25)`, `skill_cooldown (uint8: 0..40)`, `emote_id (uint8)`, `reserved (uint8)`.

**Cấu trúc `projectile_state_t` (`8B`):**
`active (uint8)`, `owner (uint8: 0/1)`, `proj_type (uint8: 0=NONE, 1=FIREBALL, 2=PLASMA)`, `direction (uint8: 0..3)`, `pos_x (int16)`, `pos_y (int16)`.

### 3.3. Các gói UDP phụ trợ
- **`OP_UDP_HANDSHAKE` (`0B` payload):** Client gửi ngay sau `OP_TCP_GAME_START` để server học `sockaddr_in` dựa trên `session_token` trong header. Server trả `OP_UDP_HANDSHAKE_ACK` (`0B`). Slot do token quyết định; mọi payload tự khai slot đều bị bỏ qua. Người chơi không handshake trong `3000ms` kể từ đầu trận bị tính là mất kết nối.
- **`OP_UDP_HEARTBEAT` (`0B` payload):** Client gửi mỗi `500ms` nếu không gửi `OP_UDP_INPUT` để tránh server tính timeout `3000ms`.
- **`OP_UDP_EMOTE` (`1B` payload):** `emote_id (uint8)`:
  - `1` → `"(YAY!)"` · `2` → `"(AW...)"` · `3` → `"(THANKS~)"` · `4` → `"(HAHAHA)"` (vẽ chữ lớn trong khung chữ nhật trên đầu nhân vật).
- **`OP_UDP_PING` / `OP_UDP_PONG` (`8B` payload):** `client_send_ms (uint64 BE)` để tính RTT = `now_ms - client_send_ms` phục vụ hiển thị Ping và đo P95/P99 (STT 15).

## 4. Quy ước bổ sung đã chốt trong nhóm
- **Auth SHA-256:** Client Java băm `SHA-256(password)` thành chuỗi 64 ký tự hex lowercase; Server C kiểm tra định dạng 64 ký tự hex lowercase và lưu/so sánh trực tiếp.
- **Countdown & Sudden Death:** trong `countdown_sec = 3` giây đầu trận, server khóa di chuyển/tấn công; sau khi hết countdown mới chạy đồng hồ `99s` Sudden Death.
- **Rematch sau trận:** sau `OP_TCP_GAME_OVER`, phòng giữ nguyên trạng thái (`ROOM_FULL`, reset `ready = 0`); màn kết quả có 2 nút **`Ready`** (đấu lại) và **`Back`** (gửi `OP_TCP_ROOM_LEAVE_REQ` về Lobby).
- **Mốc Rank Tier (theo Elo):** `<900` Bronze · `900–1099` Silver · `1100–1299` Gold · `1300–1499` Platinum · `1500–1699` Diamond · `>=1700` Master.
