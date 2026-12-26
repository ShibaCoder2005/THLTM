# 12. Hệ thống xếp hạng (Leaderboard)

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 1,0 | Nguyễn Thiện Nam | `client/src/ui/LeaderboardDialog.java`, `server/src/elo.c` |

**Một câu tóm tắt:** bấm một nút ở sảnh để xem 10 người có Elo cao nhất, đọc trực tiếp từ CSDL nên luôn là số mới nhất.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Cần vài tài khoản có điểm khác nhau. Tạo nhanh bằng cách chạy `python3 tests/demo_packets.py 11` vài lần trước buổi demo.

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Ở sảnh bấm **Bang xep hang** | Bảng "Bang xep hang Top 10": hạng, tên, bậc, Elo, thắng, thua |
| 2 | Bấm **Dong**, đấu một trận rồi mở lại | Vị trí và điểm đổi ngay sau trận |
| 3 | So với truy vấn CSDL (mục 3) | Hai danh sách giống hệt nhau |

![Bảng xếp hạng](images/07-leaderboard.png)

## 3. Chứng minh phần không thấy trên giao diện

**So bảng với CSDL:**

```bash
sqlite3 -header -column /tmp/demo.db \
  "SELECT username, elo_rating, wins, losses FROM users ORDER BY elo_rating DESC, wins DESC LIMIT 10;"
```

**Chỉ mục được dùng thật**, không phải quét rồi sắp xếp cả bảng:

```bash
sqlite3 /tmp/demo.db \
  "EXPLAIN QUERY PLAN SELECT id, elo_rating, wins, losses, username FROM users ORDER BY elo_rating DESC, wins DESC LIMIT 10;"
```

```text
QUERY PLAN
`--SCAN users USING INDEX idx_users_elo
```

**Gói tin**, `python3 tests/demo_packets.py 12`:

```text
--- 1. Chua dang nhap ma xin bang xep hang
  X   C->S 0x33 LEADERBOARD_REQ  len=0
        aa 33 00 00 00 00 00 00 |
  X   S->C 0x33 LEADERBOARD_REQ  st=5(ERR_UNAUTHORIZED) len=0
        aa 33 05 00 00 00 00 00 |
  [DAT] tra ve ERR_UNAUTHORIZED

--- 2. Mot tran dau de co nguoi hon diem
  B   C->S 0x30 SURRENDER_REQ    len=0
        aa 30 00 04 00 00 00 00 |
  A   S->C 0x32 ELO_UPDATE       st=0(OK) len=12
        aa 32 00 09 00 00 00 0c | 00 00 03 e8 00 00 03 f8 00 00 00 10
      => ELO_UPDATE cua a_3366: 1000 -> 1016 (+16)

--- 3. Xin bang xep hang: 2 byte so dong + 48 byte moi dong
  A   C->S 0x33 LEADERBOARD_REQ  len=0
        aa 33 00 04 00 00 00 00 |
  A   S->C 0x34 LEADERBOARD_RESP st=0(OK) len=482
        aa 34 00 0b 00 00 01 e2 | 00 0a 00 00 00 20 00 00 04 1b 00 00 00 04 00 00 00 00 61 5f 37 36 32 32 ...
      #1  a_7622                 elo=1051  W/L=4/0  (id 32)
      #2  b_fa44                 elo=1016  W/L=1/0  (id 29)
      #3  a_5f46                 elo=1016  W/L=1/0  (id 30)
      #4  a_3366                 elo=1016  W/L=1/0  (id 36)
      #5  a_bc6a                 elo=1012  W/L=2/1  (id 34)
      #6  a_ba4d                 elo=1000  W/L=0/0  (id 1)
      #7  a_3689                 elo=1000  W/L=0/0  (id 2)
      #8  a_3fb8                 elo=1000  W/L=0/0  (id 3)
      #9  b_3fb8                 elo=1000  W/L=0/0  (id 4)
      #10 q0_3fb8                elo=1000  W/L=0/0  (id 5)
  [DAT] 10 dong (toi da 10), giam dan theo Elo roi so tran thang
```

Độ dài payload = 2 + 48 × số dòng.

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Truy vấn Top 10 | [`elo.c:115`](../../server/src/elo.c#L115) `elo_db_get_leaderboard()` |
| Nhận `0x33`, trả `0x34` | [`main.c:341`](../../server/src/main.c#L341) `dispatch_tcp_frame()`, nhánh `OP_TCP_LEADERBOARD_REQ` |
| Giải mã | [`PacketCodec.java:201`](../../client/src/net/PacketCodec.java#L201) `decodeLeaderboard()` |
| Hộp thoại | [`LeaderboardDialog.java`](../../client/src/ui/LeaderboardDialog.java) |
| Bậc hạng | [`Protocol.java:166`](../../client/src/net/Protocol.java#L166) `rankTier()` |

[`elo.c:115`](../../server/src/elo.c#L115-L139)

```c
int elo_db_get_leaderboard(sqlite3 *db, tcp_leaderboard_entry_t *out_net,
                           size_t max_items, size_t *out_count) {
    sqlite3_stmt *stmt = NULL;

    *out_count = 0;
    if (sqlite3_prepare_v2(db, "SELECT id, elo_rating, wins, losses, username "
                               "FROM users ORDER BY elo_rating DESC, wins DESC LIMIT ?;",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_int(stmt, 1, (int)max_items);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        tcp_leaderboard_entry_t *e = &out_net[(*out_count)++];

        memset(e, 0, sizeof(*e));
        e->user_id = htonl((uint32_t)sqlite3_column_int64(stmt, 0));
        e->elo     = (int32_t)htonl((uint32_t)sqlite3_column_int(stmt, 1));
        e->wins    = htonl((uint32_t)sqlite3_column_int(stmt, 2));
        e->losses  = htonl((uint32_t)sqlite3_column_int(stmt, 3));
        util_copy_str(e->username, sizeof(e->username), (const char *)sqlite3_column_text(stmt, 4));
    }
    sqlite3_finalize(stmt);
    return 0;
}
```

[`Protocol.java:166`](../../client/src/net/Protocol.java#L166-L183)

```java
public static String rankTier(int elo) {
    if (elo < 900) {
        return "Bronze";
    }
    if (elo < 1100) {
        return "Silver";
    }
    if (elo < 1300) {
        return "Gold";
    }
    if (elo < 1500) {
        return "Platinum";
    }
    if (elo < 1700) {
        return "Diamond";
    }
    return "Master";
}
```

## 5. Luồng xử lý và logic

```text
 nút "Bang xep hang" ─▶ LEADERBOARD_REQ (0x33, 0 byte)
                              │ chưa đăng nhập? ─▶ ERR_UNAUTHORIZED
                              ▼
              SELECT ... ORDER BY elo_rating DESC, wins DESC LIMIT 10
                              ▼
      LEADERBOARD_RESP (0x34) = [số dòng 2B][id 4│elo 4│thắng 4│thua 4│tên 32] x n
                              ▼
      client đánh số #1..#n theo thứ tự nhận được, tự suy ra bậc hạng rồi hiện hộp thoại
```

## 6. Triển khai và phối hợp giữa các thành phần

- Dữ liệu do mục 11 ghi vào; mục này chỉ đọc. Hai phần độc lập, nối nhau qua bảng `users`.
- Server sắp xếp, client giữ nguyên thứ tự: không có chuyện hai client xếp hạng khác nhau.
- Hộp thoại mở trên luồng giao diện, luồng đọc TCP không bị chặn khi bảng đang mở.

## 7. Lý do chọn giải pháp

- **Truy vấn mỗi lần xem, không giữ bản sao trong RAM:** luôn đúng, không phải lo đồng bộ. Với chỉ mục `idx_users_elo`, chi phí rất nhỏ.
- **Giới hạn 10 dòng:** gói tối đa 482 byte, vừa một màn hình.
- **Bằng Elo thì xét số trận thắng:** thưởng cho người chơi nhiều hơn.
- **Tải khi bấm nút** thay vì tự đẩy: ít người xem liên tục.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Chưa có tài khoản nào khác | Trả đúng số dòng đang có |
| Chưa đăng nhập | `ERR_UNAUTHORIZED` |
| Lỗi CSDL | `ERR_INTERNAL`, client không mở bảng, kết nối vẫn giữ |
| Bằng cả Elo lẫn số trận thắng | Thứ tự do SQLite quyết định (không quy định thêm) |
| Số dòng trong gói lớn hơn dữ liệu thật | Client chỉ đọc số dòng đủ byte |
