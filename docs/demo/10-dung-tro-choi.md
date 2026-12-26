# 10. Dừng trò chơi (thoát, đầu hàng, mất kết nối)

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 0,5 | Nguyễn Anh Phong | `server/src/main.c`, `game_session.c` |

**Một câu tóm tắt:** dù người chơi chủ động thoát hay bị rớt mạng, trận đấu luôn kết thúc rõ ràng, người còn lại được xử thắng và hệ thống không bị treo.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Mở 2 client, vào trận. Chuẩn bị sẵn Task Manager (Windows) hoặc một cửa sổ WSL để tắt đột ngột.

## 2. Kịch bản demo

| Bước | Thao tác ở client 2 | Kết quả ở client 1 |
|---|---|---|
| 1 | Bấm `ESC` | Thắng ngay, lý do "Dau hang", Elo tăng |
| 2 | Cả hai chọn **Ready** ở màn kết quả | Đấu lại trong cùng phòng, không phải tạo phòng mới |
| 3 | Đang đấu thì **đóng cửa sổ** | Thắng ngay, lý do "Doi thu mat ket noi" |
| 4 | Vào trận mới, **treo** client 2 (xem lệnh dưới) | Đúng 3 giây sau thì thắng, lý do "Doi thu mat ket noi" |

Bước 4 mô phỏng rớt mạng: tiến trình bị đóng băng nên không gửi UDP, nhưng TCP không báo đứt.

Client chạy trong WSL:

```bash
kill -STOP $(pgrep -nf main.Main)
```

Xem xong thì cho chạy tiếp:

```bash
kill -CONT $(pgrep -nf main.Main)
```

`-n` chọn client mở **sau cùng**. Client chạy trên Windows: mở *Resource Monitor → CPU*, chuột phải vào `java.exe` rồi chọn *Suspend Process*.

![Kết quả đầu hàng](images/06-result.png)

## 3. Chứng minh phần không thấy trên giao diện

Công cụ thử đủ 5 kiểu dừng và đo thời gian. Kết quả thật của `python3 tests/demo_packets.py 10`:

```text
--- 1. B bam ESC (SURRENDER_REQ)
  B   C->S 0x30 SURRENDER_REQ    len=0
        aa 30 00 04 00 00 00 00 |
  A   S->C 0x31 GAME_OVER        st=0(OK) len=8
        aa 31 00 08 00 00 00 08 | 00 00 00 20 02 50 50 00
      => GAME_OVER: thang = a_7622, ly do = SURRENDER (dau hang), hp 80-80
  [DAT] dung ket qua, sau 0.00 giay

--- 2. B roi phong giua tran (ROOM_LEAVE_REQ)
  B   C->S 0x16 ROOM_LEAVE_REQ   len=0
        aa 16 00 04 00 00 00 00 |
  A   S->C 0x31 GAME_OVER        st=0(OK) len=8
        aa 31 00 08 00 00 00 08 | 00 00 00 20 02 50 50 00
      => GAME_OVER: thang = a_7622, ly do = SURRENDER (dau hang), hp 80-80
  [DAT] dung ket qua, sau 0.00 giay

--- 3. B tat cua so: socket TCP dong
  A   S->C 0x31 GAME_OVER        st=0(OK) len=8
        aa 31 00 08 00 00 00 08 | 00 00 00 20 03 50 50 00
      => GAME_OVER: thang = a_7622, ly do = DISCONNECT (mat ket noi), hp 80-80
  [DAT] dung ket qua, sau 0.00 giay

--- 4. B rut day mang: TCP con mo nhung UDP im lang
  A   S->C 0x31 GAME_OVER        st=0(OK) len=8
        aa 31 00 08 00 00 00 08 | 00 00 00 20 03 50 50 00
      => GAME_OVER: thang = a_7622, ly do = DISCONNECT (mat ket noi), hp 80-80
  [DAT] dung ket qua, sau 3.12 giay

--- 5. Ca hai cung im lang
  A   S->C 0x31 GAME_OVER        st=0(OK) len=8
        aa 31 00 08 00 00 00 08 | 00 00 00 00 03 50 50 00
      => GAME_OVER: thang = HOA, ly do = DISCONNECT (mat ket noi), hp 80-80
  [DAT] dung ket qua, sau 3.12 giay
```

Đọc `GAME_OVER`: 4 byte đầu là id người thắng (0 = hoà), byte thứ 5 là lý do (`02` đầu hàng, `03` mất kết nối).

CSDL cũng ghi lại lý do:

```bash
sqlite3 -header -column /tmp/demo.db \
  "SELECT id, winner_id, end_reason, p1_elo_delta, p2_elo_delta FROM matches ORDER BY id DESC LIMIT 5;"
```

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Phím ESC gửi đầu hàng | [`GamePanel.java:204`](../../client/src/main/GamePanel.java#L204) `onlineSurrender()` |
| Xử thua một người | [`game_session.c:568`](../../server/src/game_session.c#L568) `battle_forfeit_user()` |
| Phát hiện im lặng 3 giây | [`game_session.c:506`](../../server/src/game_session.c#L506) `battle_tick()` |
| TCP đứt | [`main.c:249`](../../server/src/main.c#L249) `disconnect_client()` |
| Tự rời phòng khi đang đấu | [`main.c:223`](../../server/src/main.c#L223) `handle_user_leave_room()` |
| Đường kết thúc chung | [`main.c:147`](../../server/src/main.c#L147) `finish_battle()` |

[`main.c:249`](../../server/src/main.c#L249-L266)

```c
static void disconnect_client(server_ctx_t *ctx, client_session_t *s) {
    if (s->user_id != 0) {
        battle_session_t *b = battle_find_by_user(&ctx->bm, s->user_id);
        uint32_t left_room_id = 0;
        uint32_t rem_uid = 0;
        int destroyed = 0;

        if (b != NULL) {
            battle_forfeit_user(&ctx->bm, s->user_id, END_REASON_DISCONNECT);
            finish_battle(ctx, b, s->user_id);
        }
        if (room_leave(&ctx->rm, s->user_id, &left_room_id, &destroyed, &rem_uid) == STATUS_OK && !destroyed) {
            send_room_update(ctx, left_room_id);
        }
    }
    epoll_ctl(ctx->epoll_fd, EPOLL_CTL_DEL, s->fd, NULL);
    sess_remove(s);
}
```

[`game_session.c:516`](../../server/src/game_session.c#L516-L523)

```c
/* [1] mất mạng: kể cả người chưa từng handshake. Cả hai mất thì hoà. */
p0_dead = (now_ms > b->players[0].last_udp_seen_ms + UDP_TIMEOUT_MS);
p1_dead = (now_ms > b->players[1].last_udp_seen_ms + UDP_TIMEOUT_MS);
if (p0_dead || p1_dead) {
    b->finished = 1u;
    b->end_reason = END_REASON_DISCONNECT;
    b->winner_user_id = (p0_dead && p1_dead) ? 0u : (p0_dead ? b->players[1].user_id : b->players[0].user_id);
    return;
```

## 5. Luồng xử lý và logic

```text
 ESC ──────────── SURRENDER_REQ ───────┐
 Roi phong ────── ROOM_LEAVE_REQ ──────┼─▶ battle_forfeit_user (SURRENDER) ──┐
 Dang xuat ────── LOGOUT_REQ ──────────┘                                     │
 Đóng cửa sổ ──── TCP EOF ─────────────▶ battle_forfeit_user (DISCONNECT) ───┼─▶ finish_battle
 Rớt mạng ─────── UDP im > 3000 ms ────▶ battle_tick tự phát hiện ───────────┤    ├ ghi SQLite, tính Elo
 Hết máu, hết giờ ─────────────────────▶ battle_tick ────────────────────────┘    ├ GAME_OVER, ELO_UPDATE
                                                                                  └ phòng về FULL, bỏ Ready
```

Mọi con đường đều đổ về **một hàm** `finish_battle`, nên không có kiểu thoát nào bị quên ghi điểm hay quên dọn.

## 6. Triển khai và phối hợp giữa các thành phần

- `main.c` phát hiện đứt TCP; `game_session.c` phát hiện im lặng UDP. Hai lớp bổ sung nhau.
- `finish_battle` lần lượt gọi `elo.c` (ghi điểm), gửi gói cho người còn kết nối, `room.c` (trả phòng về chờ), rồi xoá trận.
- Client nhận `GAME_OVER` thì đóng socket UDP và hiện màn kết quả với hai lựa chọn `Ready` (đấu lại) và `Back` (về sảnh).

## 7. Lý do chọn giải pháp

- **Cần cả hai cách phát hiện:** đóng cửa sổ thì TCP báo ngay lập tức; rút dây mạng thì TCP có thể im lặng nhiều phút, chỉ UDP 60 gói/giây mới lộ ra nhanh.
- **Ngưỡng 3 giây:** đủ dài để qua một cơn nghẽn mạng (180 gói liên tiếp bị mất), đủ ngắn để đối thủ không phải chờ lâu.
- **Không cần gói heartbeat riêng:** INPUT gửi mỗi tick kể cả khi không bấm phím, bản thân nó đã là nhịp tim. Server vẫn chấp nhận opcode `HEARTBEAT` nhưng client không dùng.
- **Thoát giữa trận tính là thua:** tránh việc sắp thua thì tắt máy để giữ Elo.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Cả hai cùng mất mạng | Hoà nếu cùng hết hạn trong một tick; nếu lệch nhau thì người im lặng sau được xử thắng. Trận luôn được dọn |
| Vào trận nhưng UDP bị chặn hoàn toàn | Đồng hồ 3 giây tính từ đầu trận, nên trận không treo mãi |
| Người thua đã đứt kết nối | Vẫn bị trừ Elo trong CSDL, nhưng không gửi gói cho họ |
| Bấm ESC khi trận vừa kết thúc | Không tìm thấy trận, bỏ qua |
| Server bị tắt giữa trận | Client về màn đăng nhập; trận đang dở không được ghi |

**Giới hạn:** không có chức năng kết nối lại vào trận đang đấu.
