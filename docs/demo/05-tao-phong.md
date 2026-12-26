# 05. Tạo phòng chơi

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 1,0 | Ma Ngọc Thắng | `server/src/room.c`, `client/src/ui/LobbyPanel.java` |

**Một câu tóm tắt:** người chơi đặt tên phòng, chọn bản đồ và chế độ; server kiểm tra, cấp mã phòng và đưa người tạo vào làm chủ phòng (P1).

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Mở 2 client, đăng nhập 2 tài khoản khác nhau.

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Client 1 bấm **Tao phong** | Hộp thoại: tên, bản đồ, Sudden Death, Double Damage |
| 2 | Tên `Phong 1v1`, Volcano Lava, tích cả hai chế độ, bấm OK | Vào phòng chờ, tiêu đề `Phong #1 - Phong 1v1`, dòng `Che do: Sudden Death 99s + x2 Damage` |
| 3 | Client 2 bấm **Lam moi** | Thấy phòng vừa tạo, `1/2`, trạng thái `Cho` |
| 4 | Client 2 tạo phòng trùng tên `Phong 1v1` | "Ten da ton tai" |
| 5 | Client 2 tạo phòng tên `ab` | "Du lieu khong hop le" |
| 6 | Chạy `python3 tests/demo_packets.py 5` | Phòng thứ 21 bị từ chối |

![Hộp thoại tạo phòng](images/02-create-room.png)

## 3. Chứng minh phần không thấy trên giao diện

Hộp thoại chỉ cho chọn bản đồ hợp lệ, nên việc server tự kiểm tra phải chứng minh bằng gói tin. Kết quả thật của `python3 tests/demo_packets.py 5`:

```text
--- 3. Ma ban do khong ton tai (map=9)
  A   C->S 0x12 ROOM_CREATE_REQ  len=36
        aa 12 00 04 00 00 00 24 | 50 68 6f 6e 67 20 33 66 62 38 00 00 00 00 00 00 00 00 00 00 00 00 00 00 ...
  A   S->C 0x13 ROOM_CREATE_RESP st=1(ERR_INVALID) len=0
        aa 13 01 04 00 00 00 00 |
  [DAT] tra ve ERR_INVALID

--- 4. Tao phong hop le: map Volcano, mode 0x03 (Sudden Death + x2)
  A   C->S 0x12 ROOM_CREATE_REQ  len=36
        aa 12 00 05 00 00 00 24 | 50 68 6f 6e 67 20 33 66 62 38 00 00 00 00 00 00 00 00 00 00 00 00 00 00 ...
  A   S->C 0x13 ROOM_CREATE_RESP st=0(OK) len=4
        aa 13 00 05 00 00 00 04 | 00 00 00 01
  [DAT] tra ve OK
      => room_id = 1
  A   S->C 0x17 ROOM_UPDATE      st=0(OK) len=120
        aa 17 00 06 00 00 00 78 | 00 00 00 01 50 68 6f 6e 67 20 33 66 62 38 00 00 00 00 00 00 00 00 00 00 ...
      => phong #1 'Phong 3fb8' map=1 mode=0x03 | P1=a_3fb8(id 3, elo 1000, ready 0) | P2=-(id 0, elo 0, ready 0)

--- 5. Dang o phong ma tao them phong
  A   C->S 0x12 ROOM_CREATE_REQ  len=36
        aa 12 00 06 00 00 00 24 | 50 68 6f 6e 67 20 33 66 62 38 62 00 00 00 00 00 00 00 00 00 00 00 00 00 ...
  A   S->C 0x13 ROOM_CREATE_RESP st=8(ERR_BAD_STATE) len=0
        aa 13 08 07 00 00 00 00 |
  [DAT] tra ve ERR_BAD_STATE
```

```text
--- 7. Tao den khi du 20 phong
      => tao them duoc 19 phong, phong ke tiep bi tu choi: ERR_ROOM_FULL
  [DAT] server dung o gioi han 20 phong
```

Đọc gói tạo phòng: `50 68 6f 6e 67` là chữ `Phong`; payload dài `0x24` = 36 byte gồm tên 32 + bản đồ 1 + chế độ 1 + dự phòng 2.

Unit test: `cd server && make test`, hàm `test_room` (tối đa 20 phòng, trùng tên, tên sai, chuyển chủ phòng).

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Hộp thoại tạo phòng | [`LobbyPanel.java:137`](../../client/src/ui/LobbyPanel.java#L137) `showCreateDialog()` |
| Đóng gói 36 byte | [`PacketCodec.java:116`](../../client/src/net/PacketCodec.java#L116) `encodeRoomCreateReq()` |
| Nhận lệnh, đổi trạng thái phiên | [`main.c:341`](../../server/src/main.c#L341) `dispatch_tcp_frame()`, nhánh `OP_TCP_ROOM_CREATE_REQ` |
| Kiểm tra tên | [`room.c:40`](../../server/src/room.c#L40) `room_validate_name()` |
| Tạo phòng | [`room.c:72`](../../server/src/room.c#L72) `room_create()` |
| Gửi trạng thái phòng 120 byte | [`room.c:310`](../../server/src/room.c#L310) `room_build_update()` |

[`room.c:72`](../../server/src/room.c#L72-L118)

```c
uint8_t room_create(room_manager_t *mgr,
                    const room_player_t *host,
                    const tcp_room_create_req_t *req,
                    uint32_t *out_room_id) {
    size_t i;
    int free_idx = -1;
    uint8_t rc;
    room_t *r;

    if (room_find_by_user(mgr, host->user_id) != NULL) {
        return STATUS_ERR_BAD_STATE;
    }

    rc = room_validate_name(req->room_name, sizeof(req->room_name));
    if (rc != STATUS_OK) {
        return rc;
    }
    if (!is_valid_map(req->map_id) || !is_valid_mode(req->mode_flags)) {
        return STATUS_ERR_INVALID;
    }

    for (i = 0; i < MAX_ROOMS; i++) {
        if (mgr->rooms[i].active) {
            if (strncmp(mgr->rooms[i].room_name, req->room_name, MAX_ROOM_NAME_LEN) == 0) {
                return STATUS_ERR_EXISTS;
            }
        } else if (free_idx < 0) {
            free_idx = (int)i;
        }
    }

    if (free_idx < 0) {
        return STATUS_ERR_ROOM_FULL;
    }

    r = &mgr->rooms[free_idx];
    memset(r, 0, sizeof(*r));
    r->active = 1;
    r->room_id = mgr->next_room_id++;
    util_copy_str(r->room_name, sizeof(r->room_name), req->room_name);
    r->map_id = req->map_id;
    r->mode_flags = req->mode_flags;
    r->status = ROOM_WAITING;
    r->p1 = *host;
    *out_room_id = r->room_id;
    return STATUS_OK;
}
```

## 5. Luồng xử lý và logic

```text
 LobbyPanel ── ROOM_CREATE_REQ (0x12, 36 byte) ──▶ server
                                                    │ đang ở phòng khác?   ─▶ ERR_BAD_STATE
                                                    │ tên sai?             ─▶ ERR_INVALID
                                                    │ map / chế độ lạ?     ─▶ ERR_INVALID
                                                    │ trùng tên?           ─▶ ERR_EXISTS
                                                    │ hết 20 ô?            ─▶ ERR_ROOM_FULL
                                                    ▼
 client ◀── ROOM_CREATE_RESP (0x13, mã phòng) ── phòng WAITING, người tạo là P1
        ◀── ROOM_UPDATE (0x17, 120 byte) ─────── client dựa vào gói này để chuyển màn hình
```

Mã phòng tăng dần và không dùng lại, nên lệnh vào một phòng đã xoá không thể rơi nhầm vào phòng mới.

## 6. Triển khai và phối hợp giữa các thành phần

- `room.c` chỉ quản lý dữ liệu phòng, không gọi socket: `main.c` lấy kết quả rồi gửi gói. Nhờ vậy `room.c` kiểm thử được bằng unit test không cần mạng.
- Bản đồ và chế độ lưu tại phòng, đến lúc cả hai Ready thì chép sang trận (`battle_start`).
- Client không tự chuyển màn hình khi bấm OK mà chờ `ROOM_UPDATE`: màn hình luôn khớp với trạng thái thật của server.

## 7. Lý do chọn giải pháp

- **Chế độ chơi là bitmask** (`0x01` Sudden Death, `0x02` Double Damage): kết hợp tự do trong 1 byte, thêm chế độ mới chỉ cần thêm 1 bit.
- **Mảng 20 phòng cố định:** có giới hạn tài nguyên rõ ràng, không cấp phát động.
- **Dùng TCP:** tạo phòng cần chắc chắn đến nơi và đúng thứ tự, không cần nhanh từng mili giây.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Tên ngắn hơn 3 byte, toàn dấu cách, có ký tự điều khiển, không kết thúc bằng 0 | `ERR_INVALID` |
| Bản đồ hoặc bit chế độ không tồn tại | `ERR_INVALID` |
| Trùng tên phòng đang mở | `ERR_EXISTS` |
| Đã ở trong một phòng | `ERR_BAD_STATE` |
| Đủ 20 phòng | `ERR_ROOM_FULL` |
| Chủ phòng rời hoặc mất mạng khi chưa có P2 | Phòng bị xoá ngay, trả lại ô trống |

Lưu ý: tên phòng giới hạn theo **byte**, không theo ký tự. Chữ có dấu chiếm 2 đến 3 byte; client cắt tên ở 31 byte.
