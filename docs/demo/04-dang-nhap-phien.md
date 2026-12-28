# 04. Đăng nhập và quản lý phiên

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 2,0 | Nguyễn Anh Phong | `server/src/auth.c`, `db.c`, `main.c`, `client/src/net/OnlineClientManager.java` |

**Một câu tóm tắt:** mỗi kết nối TCP là một phiên có trạng thái; server dựa vào trạng thái đó để cho phép hoặc từ chối từng lệnh.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Mở **2 client**, đã đăng ký sẵn `an_nguyen` và `binh_tran`.

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Client 1 nhập sai mật khẩu, bấm **Dang nhap** | "Sai ten dang nhap hoac mat khau" |
| 2 | Client 1 nhập đúng | Vào sảnh, góc trái hiện tên, Elo, hạng, W/L |
| 3 | Client 2 đăng nhập **cùng tài khoản** `an_nguyen` | "Tai khoan dang dang nhap o noi khac" |
| 4 | Client 1 bấm **Dang xuat** | Về màn đăng nhập: "Da dang xuat." |
| 5 | Client 2 bấm đăng nhập lại | Lần này thành công |
| 6 | Đóng hẳn cửa sổ client 2, client 1 đăng nhập ngay | Thành công: phiên cũ đã được giải phóng |
| 7 | Tắt server (Ctrl+C) khi client đang ở sảnh | Client tự về màn đăng nhập: "Server da dong ket noi." |

## 3. Chứng minh phần không thấy trên giao diện

Giao diện không cho bấm lệnh khi chưa đăng nhập, nên phải dùng công cụ để chứng minh **server cũng tự chặn**, không tin client. Kết quả thật của `python3 tests/demo_packets.py 4`:

```text
--- 1. Chua dang nhap ma xin danh sach phong
  A   C->S 0x10 ROOM_LIST_REQ    len=0
        aa 10 00 01 00 00 00 00 |
  A   S->C 0x10 ROOM_LIST_REQ    st=5(ERR_UNAUTHORIZED) len=0
        aa 10 05 01 00 00 00 00 |
  [DAT] tra ve ERR_UNAUTHORIZED
```

```text
--- 5. May B dang nhap cung tai khoan
  B   C->S 0x03 LOGIN_REQ        len=96
        aa 03 00 00 00 00 00 60 | 61 5f 33 36 38 39 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 ...
  B   S->C 0x04 LOGIN_RESP       st=4(ERR_ALREADY_ON) len=0
        aa 04 04 00 00 00 00 00 |
  [DAT] tra ve ERR_ALREADY_ON

--- 6. May A dang nhap lan nua tren phien dang mo
  A   C->S 0x03 LOGIN_REQ        len=96
        aa 03 00 05 00 00 00 60 | 61 5f 33 36 38 39 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 ...
  A   S->C 0x04 LOGIN_RESP       st=8(ERR_BAD_STATE) len=0
        aa 04 08 05 00 00 00 00 |
  [DAT] tra ve ERR_BAD_STATE

--- 7. May A dang xuat
  A   C->S 0x05 LOGOUT_REQ       len=0
        aa 05 00 06 00 00 00 00 |
  A   S->C 0x06 LOGOUT_RESP      st=0(OK) len=0
        aa 06 00 06 00 00 00 00 |
  [DAT] tra ve OK

--- 8. Bay gio may B dang nhap duoc
  B   C->S 0x03 LOGIN_REQ        len=96
        aa 03 00 01 00 00 00 60 | 61 5f 33 36 38 39 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 ...
  B   S->C 0x04 LOGIN_RESP       st=0(OK) len=48
        aa 04 00 01 00 00 00 30 | 00 00 00 02 00 00 03 e8 00 00 00 00 00 00 00 00 61 5f 33 36 38 39 00 00 ...
  [DAT] tra ve OK
```

Byte thứ 3 của header trả về là mã trạng thái: `05` = chưa đăng nhập, `04` = đang đăng nhập nơi khác, `08` = sai trạng thái.

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Xử lý đăng nhập | [`auth.c:126`](../../server/src/auth.c#L126) `auth_handle_login()` |
| Kiểm tra tài khoản trong CSDL | [`db.c:105`](../../server/src/db.c#L105) `db_login_user()` |
| Đăng xuất | [`auth.c:164`](../../server/src/auth.c#L164) `auth_handle_logout()` |
| Thêm, xoá, tìm phiên | [`auth.c:62`](../../server/src/auth.c#L62) `sess_add()`, [`auth.c:79`](../../server/src/auth.c#L79) `sess_remove()`, [`auth.c:96`](../../server/src/auth.c#L96) `sess_find_by_user()` |
| Chặn lệnh khi chưa đăng nhập | [`main.c:373`](../../server/src/main.c#L373) `dispatch_tcp_frame()` |
| Dọn phiên khi đứt kết nối | [`main.c:281`](../../server/src/main.c#L281) `disconnect_client()` |
| Client nhận kết quả | [`OnlineClientManager.java:273`](../../client/src/net/OnlineClientManager.java#L273) `handleTcpFrame()` |

[`auth.c:126`](../../server/src/auth.c#L126-L162)

```c
uint8_t auth_handle_login(session_manager_t *sm, sqlite3 *db, client_session_t *s,
                          const tcp_auth_req_t *req, tcp_login_resp_t *out_net) {
    char username[MAX_USERNAME_LEN];
    char pass_hash[PASSWORD_HASH_BUF];
    db_user_t user;
    uint8_t rc;

    if (s->state != SESS_UNAUTH) {
        return STATUS_ERR_BAD_STATE;
    }
    unpack_auth_req(req, username, pass_hash);
    rc = db_login_user(db, username, pass_hash, &user);
    if (rc != STATUS_OK) {
        return rc;
    }

    /* Chống đăng nhập đúp trên 2 kết nối */
    if (sess_find_by_user(sm, user.id) != NULL) {
        return STATUS_ERR_ALREADY_ON;
    }

    s->state = SESS_IN_LOBBY;
    s->user_id = user.id;
    s->elo = user.elo;
    s->wins = user.wins;
    s->losses = user.losses;
    s->room_id = 0;
    util_copy_str(s->username, sizeof(s->username), user.username);

    memset(out_net, 0, sizeof(*out_net));
    out_net->user_id = htonl(user.id);
    out_net->elo     = (int32_t)htonl((uint32_t)user.elo);
    out_net->wins    = htonl(user.wins);
    out_net->losses  = htonl(user.losses);
    util_copy_str(out_net->username, sizeof(out_net->username), user.username);
    return STATUS_OK;
}
```

Cửa kiểm soát chung cho mọi lệnh còn lại:

[`main.c:413`](../../server/src/main.c#L413-L417)

```c
/* Các lệnh bên dưới yêu cầu đã đăng nhập */
if (s->state == SESS_UNAUTH) {
    queue_to_session(ctx, s, hdr->opcode, STATUS_ERR_UNAUTHORIZED, NULL, 0);
    return;
}
```

## 5. Luồng xử lý và logic

```text
                 LOGIN đúng                CREATE / JOIN              cả hai Ready
  ┌────────┐ ───────────────▶ ┌──────────┐ ─────────▶ ┌─────────┐ ─────────▶ ┌───────────┐
  │ UNAUTH │                  │ IN_LOBBY │            │ IN_ROOM │            │ IN_BATTLE │
  └────────┘ ◀─────────────── └──────────┘ ◀───────── └─────────┘ ◀───────── └───────────┘
                  LOGOUT                     LEAVE                  hết trận
        đứt kết nối ở bất kỳ trạng thái nào ─▶ xoá phiên
```

Thứ tự kiểm tra khi đăng nhập: đúng độ dài gói → phiên chưa đăng nhập → tên và hash khớp CSDL → tài khoản chưa có phiên khác → tạo phiên, trả 48 byte thông tin và phát lại tối đa 30 tin chat sảnh.

## 6. Triển khai và phối hợp giữa các thành phần

- `auth.c` giữ bảng 64 phiên trong RAM; `db.c` chỉ trả lời "đúng mật khẩu không, Elo bao nhiêu".
- `room.c` và `game_session.c` lưu `user_id`, không giữ con trỏ phiên. Muốn gửi tin thì tìm phiên theo `user_id`; người đã offline thì tự bỏ qua.
- Client: luồng đọc TCP nhận `LOGIN_RESP`, chuyển sang luồng giao diện bằng `SwingUtilities.invokeLater`, `Main` đổi màn hình.

## 7. Lý do chọn giải pháp

- **Phiên gắn với kết nối TCP, không cần token đăng nhập:** TCP đã giữ danh tính suốt kết nối và báo khi đứt, nên không phải lo token hết hạn.
- **Từ chối người đến sau** thay vì đá người đang chơi: tránh mất trận đang đấu chỉ vì ai đó đăng nhập nơi khác.
- **Cùng một mã lỗi cho sai tên và sai mật khẩu:** không để lộ tên tài khoản nào có thật.
- **Mảng cố định 64 ô, tìm tuần tự:** số lượng nhỏ, không cấp phát động, không rò rỉ bộ nhớ.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Sai tên hoặc mật khẩu | `ERR_AUTH`, phiên giữ nguyên `UNAUTH`, được thử lại |
| Tài khoản đang trực tuyến | `ERR_ALREADY_ON` |
| Đăng nhập khi đã đăng nhập | `ERR_BAD_STATE` |
| Gửi lệnh khi chưa đăng nhập | `ERR_UNAUTHORIZED`, trả về đúng opcode đã gửi |
| Đăng xuất khi đang ở phòng hoặc đang đấu | Rời phòng trước; đang đấu thì tính đầu hàng |
| Client đóng hoặc tiến trình bị tắt | Server nhận EOF, `disconnect_client` xoá phiên ngay |

**Giới hạn:** nếu máy client mất điện hoặc rút dây mạng **khi đang ở sảnh**, không có gói đóng kết nối nào được gửi. Server không có cơ chế dò TCP keepalive, nên phiên còn treo đến khi hệ điều hành báo lỗi gửi. Khi đang đấu thì không sao: UDP im lặng quá 3 giây là bị xử thua (xem [mục 10](10-dung-tro-choi.md)).
