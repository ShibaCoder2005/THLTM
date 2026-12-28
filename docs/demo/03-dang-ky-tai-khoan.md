# 03. Đăng ký và quản lý tài khoản

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 1,0 | Nguyễn Anh Phong | `server/src/db.c`, `auth.c`, `client/src/ui/LoginPanel.java`, `PacketCodec.java` |

**Một câu tóm tắt:** client băm mật khẩu bằng SHA-256 rồi mới gửi; server kiểm tra hợp lệ và lưu vào bảng `users` của SQLite3.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Cần thêm `sqlite3` để xem CSDL: `sudo apt install -y sqlite3`.

## 2. Kịch bản demo

| Bước | Thao tác trên client | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Nhập IP, tài khoản `an_nguyen`, mật khẩu `123456`, bấm **Dang ky** | "Dang ky thanh cong! Hay dang nhap." (chữ xanh) |
| 2 | Bấm **Dang ky** lần nữa | "Ten da ton tai" (chữ đỏ) |
| 3 | Đổi tên thành `ab` rồi đăng ký | "Du lieu khong hop le" (tên phải 3 đến 20 ký tự) |
| 4 | Đổi tên thành `an nguyen!` | "Du lieu khong hop le" (chỉ nhận chữ không dấu, số, `_`) |
| 5 | Truy vấn CSDL (mục 3) | Có dòng `an_nguyen`, cột mật khẩu là 64 ký tự hex, Elo mặc định 1000 |
| 6 | Tắt server bằng Ctrl+C, chạy lại cùng `--db`, đăng nhập | Tài khoản vẫn còn: dữ liệu nằm trên đĩa |

![Đăng ký thành công](images/01-login.png)

## 3. Chứng minh phần không thấy trên giao diện

**Mật khẩu được băm trước khi rời máy client.** Bắt gói trong lúc bấm "Dang ky":

```bash
sudo tcpdump -i any -nn -X 'tcp dst port 5500 and tcp[tcpflags] & tcp-push != 0'
```

Kết quả thật (bỏ phần header IP/TCP), `aa 01` là `REGISTER_REQ`, `0x60` = 96 byte:

```text
0x0030:  91be 8751 aa01 0000 0000 0060 615f 6231  ...Q.......`a_b1     <- tên tài khoản
0x0050:  0000 0000 0000 0000 0000 0000 3864 3936  ............8d96
0x0060:  3965 6566 3665 6361 6433 6332 3961 3361  9eef6ecad3c29a3a     <- SHA-256, không phải "123456"
0x0070:  3632 3932 3830 6536 3836 6366 3063 3366  629280e686cf0c3f
```

Đối chiếu: `printf '%s' 123456 | sha256sum` cho `8d969eef6ecad3c29a3a...`.

**CSDL:**

```bash
sqlite3 -header -column /tmp/demo.db \
  "SELECT id, username, substr(password_hash,1,16) AS hash16, elo_rating, wins, losses FROM users;"
```

**Các ca sai**, `python3 tests/demo_packets.py 3` (thử cả SQL injection và gửi mật khẩu thô):

```text
--- 4. Ten co ky tu la, thu SQL injection: x'; DROP TABLE users;--
  A   C->S 0x01 REGISTER_REQ     len=96
        aa 01 00 03 00 00 00 60 | 78 27 3b 20 44 52 4f 50 20 54 41 42 4c 45 20 75 73 65 72 73 3b 2d 2d 00 ...
  A   S->C 0x02 REGISTER_RESP    st=1(ERR_INVALID) len=0
        aa 02 01 03 00 00 00 00 |
  [DAT] tra ve ERR_INVALID

--- 5. Gui mat khau tho, khong bam
  A   C->S 0x01 REGISTER_REQ     len=96
        aa 01 00 04 00 00 00 60 | 61 5f 62 61 34 64 32 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 ...
  A   S->C 0x02 REGISTER_RESP    st=1(ERR_INVALID) len=0
        aa 02 01 04 00 00 00 00 |
  [DAT] tra ve ERR_INVALID
```

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Nút "Dang ky" gọi mạng | [`Main.java:255`](../../client/src/main/Main.java#L255) `onRegister()` |
| Băm SHA-256 | [`PacketCodec.java:78`](../../client/src/net/PacketCodec.java#L78) `sha256Hex()` |
| Đóng gói 96 byte (tên 32 + hash 64) | [`PacketCodec.java:133`](../../client/src/net/PacketCodec.java#L133) `encodeAuthReq()` |
| Nhận opcode `0x01` | [`main.c:373`](../../server/src/main.c#L373) `dispatch_tcp_frame()` |
| Tách tên và hash | [`auth.c:112`](../../server/src/auth.c#L112) `unpack_auth_req()` |
| Kiểm tra định dạng | [`db.c:62`](../../server/src/db.c#L62) `valid_credentials()` |
| Ghi CSDL | [`db.c:82`](../../server/src/db.c#L82) `db_register_user()` |

[`db.c:62`](../../server/src/db.c#L62-L69)

```c
static int valid_credentials(const char *username, const char *password_hash) {
    size_t len = strlen(username);

    return len >= MIN_USERNAME_CHARS && len <= MAX_USERNAME_CHARS &&
           strspn(username, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") == len &&
           strlen(password_hash) == PASSWORD_HASH_LEN &&
           strspn(password_hash, "0123456789abcdef") == PASSWORD_HASH_LEN;
}
```

[`db.c:82`](../../server/src/db.c#L82-L102)

```c
uint8_t db_register_user(sqlite3 *db, const char *username, const char *password_hash) {
    sqlite3_stmt *stmt = NULL;
    int rc;

    if (!valid_credentials(username, password_hash)) {
        return STATUS_ERR_INVALID;
    }
    if (sqlite3_prepare_v2(db, "INSERT INTO users (username, password_hash) VALUES (?, ?);",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return STATUS_ERR_INTERNAL;
    }
    sqlite3_bind_text(stmt, 1, username, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, password_hash, -1, SQLITE_STATIC);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (rc == SQLITE_CONSTRAINT) {
        return STATUS_ERR_EXISTS;
    }
    return (rc == SQLITE_DONE) ? STATUS_OK : STATUS_ERR_INTERNAL;
}
```

## 5. Luồng xử lý và logic

```text
 LoginPanel ─▶ sha256Hex(mật khẩu) ─▶ REGISTER_REQ (0x01, 96 byte) ──TCP──▶ server
                                                                             │
   sai độ dài payload? ── có ─▶ ERR_INVALID                                  ▼
   tên/hash sai định dạng? ── có ─▶ ERR_INVALID
   INSERT ─┬─ vi phạm UNIQUE ─▶ ERR_EXISTS
           ├─ lỗi khác       ─▶ ERR_INTERNAL
           └─ xong           ─▶ OK ──REGISTER_RESP (0x02)──▶ client hiện thông báo
```

Đăng ký xong **không tự đăng nhập**: hai việc tách riêng để mỗi opcode làm đúng một việc.

## 6. Triển khai và phối hợp giữa các thành phần

- `LoginPanel` chỉ gom dữ liệu nhập; `Main` nối nút bấm với `OnlineClientManager`; lớp này gửi gói.
- Server: `main.c` kiểm tra độ dài gói, `auth.c` tách trường, `db.c` là nơi duy nhất chạy SQL cho tài khoản.
- `auth.c` dùng chung hàm tách gói cho đăng ký và đăng nhập vì hai gói cùng cấu trúc.

## 7. Lý do chọn giải pháp

- **Băm tại client:** mật khẩu gốc không xuất hiện trên đường truyền, trong RAM hay CSDL của server.
- **SHA-256 thay vì MD5:** MD5 đã bị tạo va chạm; Java có sẵn `MessageDigest`, server C không cần thêm thư viện.
- **SQLite3 thay vì MySQL:** chỉ một tiến trình ghi, không phải cài dịch vụ riêng, toàn bộ dữ liệu là một file dễ mang đi demo.
- **Để `UNIQUE` của CSDL bắt trùng tên** thay vì `SELECT` rồi `INSERT`: một câu lệnh, không có khe hở giữa hai bước.
- **Prepared statement:** tên người dùng là tham số, không bao giờ trở thành câu lệnh SQL.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Tên trùng | `ERR_EXISTS` → "Ten da ton tai" |
| Tên quá ngắn, quá dài, có ký tự lạ | `ERR_INVALID` |
| Client lạ gửi mật khẩu chưa băm | `ERR_INVALID`: hash phải đúng 64 ký tự hex thường |
| Không mở được CSDL khi khởi động | In `Failed to open DB (...)`, thoát mã 1 |
| Không kết nối được server | Client hiện "Khong ket noi duoc server: ..." (chờ tối đa 4 giây) |

**Giới hạn cần nói thẳng khi được hỏi:** hash không có muối (salt), nên hai người cùng mật khẩu có hash giống nhau. Kết nối không mã hoá (không có TLS), nên người nghe lén lấy được hash có thể gửi lại nó để đăng nhập. Hướng cải tiến: TLS, và server băm thêm một lần với salt riêng.
