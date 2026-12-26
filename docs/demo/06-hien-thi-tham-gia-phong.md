# 06. Hiển thị phòng và tham gia phòng

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 1,0 | Ma Ngọc Thắng | `server/src/room.c`, `client/src/ui/LobbyPanel.java`, `WaitingRoomPanel.java` |

**Một câu tóm tắt:** sảnh hiển thị danh sách phòng lấy từ server; vào phòng xong, cả hai người cùng nhận trạng thái mới nhất và bấm Ready để bắt đầu.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Mở 2 client (client thứ 3 nếu muốn thử phòng đầy), mỗi client một tài khoản.

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Client 1 tạo phòng | Vào phòng chờ, ô P2 ghi "Dang cho nguoi choi..." |
| 2 | Client 2 bấm **Lam moi** | Bảng có ID, tên, `1/2`, bản đồ, chế độ, trạng thái |
| 3 | Client 2 chọn dòng, bấm **Vao phong** | **Cả hai** màn hình cùng hiện P1 và P2 |
| 4 | Client 3 vào cùng phòng | "Phong da day hoac server du 20 phong" |
| 5 | Client 1 (chủ phòng) bấm **Roi phong** | Client 2 tự chuyển sang ô HOST (P1) |
| 6 | Client 1 bấm "Lam moi", vào lại; cả hai bấm **San sang** | Ô đổi thành `[SAN SANG]`; đủ hai người thì trận bắt đầu |

![Danh sách phòng](images/03-lobby.png)
![Phòng chờ](images/04-room.png)

## 3. Chứng minh phần không thấy trên giao diện

Điều cần chứng minh: server **chủ động đẩy** `ROOM_UPDATE` cho cả hai người, và quyền chủ phòng do server quyết định. Kết quả thật của `python3 tests/demo_packets.py 6`:

```text
--- 1. B xin danh sach phong: 2 byte so luong + 40 byte moi phong
  B   C->S 0x10 ROOM_LIST_REQ    len=0
        aa 10 00 02 00 00 00 00 |
  B   S->C 0x11 ROOM_LIST_RESP   st=0(OK) len=42
        aa 11 00 02 00 00 00 2a | 00 01 00 00 00 15 50 68 6f 6e 67 20 39 64 35 31 00 00 00 00 00 00 00 00 ...
      => #21 'Phong 9d51' 1/2 trang thai=0 map=1 mode=0x01
```

```text
--- 3. B vao phong: B nhan JOIN_RESP, ca A va B cung nhan ROOM_UPDATE
  B   C->S 0x14 ROOM_JOIN_REQ    len=4
        aa 14 00 04 00 00 00 04 | 00 00 00 15
  B   S->C 0x15 ROOM_JOIN_RESP   st=0(OK) len=0
        aa 15 00 04 00 00 00 00 |
  [DAT] vao duoc phong
  B   S->C 0x17 ROOM_UPDATE      st=0(OK) len=120
        aa 17 00 05 00 00 00 78 | 00 00 00 15 50 68 6f 6e 67 20 39 64 35 31 00 00 00 00 00 00 00 00 00 00 ...
      => phong #21 'Phong 9d51' map=1 mode=0x01 | P1=a_9d51(id 25, elo 1000, ready 0) | P2=b_9d51(id 26, elo 1000, ready 0)
  A   S->C 0x17 ROOM_UPDATE      st=0(OK) len=120
        aa 17 00 04 00 00 00 78 | 00 00 00 15 50 68 6f 6e 67 20 39 64 35 31 00 00 00 00 00 00 00 00 00 00 ...
      => phong #21 'Phong 9d51' map=1 mode=0x01 | P1=a_9d51(id 25, elo 1000, ready 0) | P2=b_9d51(id 26, elo 1000, ready 0)

--- 4. C vao phong da du 2 nguoi
  C   C->S 0x14 ROOM_JOIN_REQ    len=4
        aa 14 00 02 00 00 00 04 | 00 00 00 15
  C   S->C 0x15 ROOM_JOIN_RESP   st=6(ERR_ROOM_FULL) len=0
        aa 15 06 02 00 00 00 00 |
  [DAT] tra ve ERR_ROOM_FULL

--- 5. Chu phong A roi di: B duoc len lam chu phong (P1)
  A   C->S 0x16 ROOM_LEAVE_REQ   len=0
        aa 16 00 03 00 00 00 00 |
  B   S->C 0x17 ROOM_UPDATE      st=0(OK) len=120
        aa 17 00 06 00 00 00 78 | 00 00 00 15 50 68 6f 6e 67 20 39 64 35 31 00 00 00 00 00 00 00 00 00 00 ...
      => phong #21 'Phong 9d51' map=1 mode=0x01 | P1=b_9d51(id 26, elo 1000, ready 0) | P2=-(id 0, elo 0, ready 0)
  [DAT] P1 bay gio la B
```

Danh sách phòng: `00 01` là số phòng (2 byte big-endian), sau đó mỗi phòng đúng 40 byte.

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Vẽ bảng phòng | [`LobbyPanel.java:177`](../../client/src/ui/LobbyPanel.java#L177) `setRooms()` |
| Giải mã danh sách | [`PacketCodec.java:138`](../../client/src/net/PacketCodec.java#L138) `decodeRoomList()` |
| Đóng gói danh sách | [`room.c:125`](../../server/src/room.c#L125) `room_serialize_list()` |
| Vào phòng | [`room.c:163`](../../server/src/room.c#L163) `room_join()` |
| Rời phòng, chuyển chủ | [`room.c:195`](../../server/src/room.c#L195) `room_leave()` |
| Ready và tạo token | [`room.c:248`](../../server/src/room.c#L248) `room_set_ready()` |
| Gửi cho cả phòng | [`main.c:118`](../../server/src/main.c#L118) `send_to_room()`, [`main.c:126`](../../server/src/main.c#L126) `send_room_update()` |
| Vẽ phòng chờ | [`WaitingRoomPanel.java:122`](../../client/src/ui/WaitingRoomPanel.java#L122) `updateRoom()` |

[`room.c:163`](../../server/src/room.c#L163-L187)

```c
uint8_t room_join(room_manager_t *mgr,
                  uint32_t room_id,
                  const room_player_t *guest) {
    room_t *r;

    if (room_find_by_user(mgr, guest->user_id) != NULL) {
        return STATUS_ERR_BAD_STATE;
    }

    r = room_find_by_id(mgr, room_id);
    if (r == NULL) {
        return STATUS_ERR_NOT_FOUND;
    }
    if (r->status == ROOM_IN_BATTLE) {
        return STATUS_ERR_BAD_STATE;
    }
    if (r->has_p2) {
        return STATUS_ERR_ROOM_FULL;
    }

    r->p2 = *guest;
    r->has_p2 = 1;
    reset_ready(r);
    return STATUS_OK;
}
```

[`room.c:195`](../../server/src/room.c#L195-L225)

```c
uint8_t room_leave(room_manager_t *mgr,
                   uint32_t user_id,
                   uint32_t *out_room_id,
                   int *out_destroyed,
                   uint32_t *out_remaining_user_id) {
    room_t *r = room_find_by_user(mgr, user_id);

    *out_room_id = 0;
    *out_destroyed = 0;
    *out_remaining_user_id = 0;
    if (r == NULL) {
        return STATUS_ERR_NOT_FOUND;
    }
    *out_room_id = r->room_id;

    if (!r->has_p2) {
        /* Phòng rỗng: giải phóng ngay lập tức */
        memset(r, 0, sizeof(*r));
        *out_destroyed = 1;
        return STATUS_OK;
    }
    if (r->p1.user_id == user_id) {
        /* Chuyển quyền chủ phòng cho P2 */
        r->p1 = r->p2;
    }
    memset(&r->p2, 0, sizeof(r->p2));
    r->has_p2 = 0;
    reset_ready(r);
    *out_remaining_user_id = r->p1.user_id;
    return STATUS_OK;
}
```

## 5. Luồng xử lý và logic

```text
 B ── ROOM_LIST_REQ (0x10) ──▶ server ── ROOM_LIST_RESP (0x11: 2 + 40n byte) ──▶ B
 B ── ROOM_JOIN_REQ (0x14) ──▶ server
        phòng không có?      ─▶ ERR_NOT_FOUND
        đang đấu?            ─▶ ERR_BAD_STATE
        đủ 2 người?          ─▶ ERR_ROOM_FULL
        hợp lệ: B thành P2, phòng FULL, xoá cờ Ready cũ
 server ── ROOM_JOIN_RESP (0x15, 0 byte) ──▶ B
        ── ROOM_UPDATE (0x17) ─────────────▶ A và B
 A, B ── ROOM_READY_REQ (0x18) ──▶ đủ 2 Ready ─▶ GAME_START (0x19), mỗi người một token
```

| Ai rời phòng | Kết quả |
|---|---|
| Người duy nhất | Xoá phòng |
| Chủ phòng (P1), còn P2 | P2 lên làm P1 |
| Khách (P2) | P1 ở lại, phòng về WAITING |

## 6. Triển khai và phối hợp giữa các thành phần

- `ROOM_UPDATE` luôn chứa **toàn bộ** trạng thái phòng (120 byte) thay vì chỉ phần thay đổi. Client vẽ lại từ gói mới nhất, không phải cộng dồn.
- `OnlineClientManager` gọi `onRoomEntered` ở lần nhận đầu tiên, các lần sau gọi `onRoomUpdate`.
- Từ Ready đến trận: `room.c` sinh token, `game_session.c` tạo trận, `main.c` gửi `GAME_START`.

## 7. Lý do chọn giải pháp

- **Danh sách tải theo yêu cầu** (nút "Lam moi", và tự tải khi vào sảnh): đơn giản, không phải gửi cho cả sảnh mỗi khi một phòng thay đổi. Đánh đổi: danh sách có thể cũ vài giây, nhưng server kiểm tra lại lúc vào nên không gây sai.
- **Trong phòng thì server đẩy ngay**, vì cờ Ready của đối thủ phải hiện tức thì.
- **Chuyển chủ phòng thay vì giải tán:** người ở lại không bị đuổi về sảnh.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Bấm "Vao phong" khi chưa chọn dòng | Client nhắc "Hay chon 1 phong trong danh sach." |
| Phòng vừa bị xoá | `ERR_NOT_FOUND` |
| Hai người cùng bấm vào một chỗ trống | Server xử lý tuần tự: người đến trước vào, người sau nhận `ERR_ROOM_FULL` |
| Phòng đang đấu | `ERR_BAD_STATE` |
| Một người Ready rồi đối thủ rời, người mới vào | Cờ Ready bị xoá, phải bấm lại |
| Người trong phòng mất kết nối | Xử lý như rời phòng, người còn lại nhận `ROOM_UPDATE` |
