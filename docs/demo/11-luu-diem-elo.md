# 11. Lưu điểm số và thứ hạng

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 1,0 | Ma Ngọc Thắng | `server/src/elo.c`, `db.c`, `main.c` |

**Một câu tóm tắt:** hết mỗi trận, server tính Elo (K = 32) và ghi điểm hai người cùng lịch sử trận vào SQLite trong **một** giao dịch: ghi hết hoặc không ghi gì.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Cần `sqlite3`: `sudo apt install -y sqlite3`.
- Dùng hai tài khoản mới (cùng 1000 điểm) để con số +16/-16 dễ giải thích.

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Xem CSDL trước trận (lệnh ở mục 3) | Cả hai 1000 điểm, 0 thắng 0 thua |
| 2 | Đấu một trận, một người bấm `ESC` | Màn kết quả: `Elo: 1000 -> 1016 (+16)  [Silver]` |
| 3 | Xem lại CSDL | 1016 và 984; có thêm 1 dòng trong `matches` |
| 4 | Đấu lại, cùng người thắng | Chỉ `+15`: thắng người yếu hơn được ít điểm hơn |
| 5 | Tắt server, chạy lại cùng `--db`, đăng nhập | Điểm vẫn giữ nguyên |

![Elo sau trận](images/06-result.png)

## 3. Chứng minh phần không thấy trên giao diện

**Xem trực tiếp CSDL:**

```bash
sqlite3 -header -column /tmp/demo.db \
  "SELECT username, elo_rating, wins, losses FROM users ORDER BY id DESC LIMIT 5;
   SELECT id, p1_id, p2_id, winner_id, end_reason, p1_elo_delta, p2_elo_delta,
          datetime(played_at,'unixepoch','localtime') AS luc FROM matches ORDER BY id DESC LIMIT 5;"
```

**Đối chiếu công thức với gói tin.** `python3 tests/demo_packets.py 11` đấu 3 trận và tự tính lại Elo bằng Python (kết quả thật, trận 1):

```text
--- Tran 1: B dau hang
  B   C->S 0x30 SURRENDER_REQ    len=0
        aa 30 00 04 00 00 00 00 |
  A   S->C 0x31 GAME_OVER        st=0(OK) len=8
        aa 31 00 08 00 00 00 08 | 00 00 00 22 02 50 50 00
      => GAME_OVER: thang = a_bc6a, ly do = SURRENDER (dau hang), hp 80-80
  A   S->C 0x32 ELO_UPDATE       st=0(OK) len=12
        aa 32 00 09 00 00 00 0c | 00 00 03 e8 00 00 03 f8 00 00 00 10
      => ELO_UPDATE cua a_bc6a: 1000 -> 1016 (+16)
  B   S->C 0x31 GAME_OVER        st=0(OK) len=8
        aa 31 00 07 00 00 00 08 | 00 00 00 22 02 50 50 00
      => GAME_OVER: thang = a_bc6a, ly do = SURRENDER (dau hang), hp 80-80
  B   S->C 0x32 ELO_UPDATE       st=0(OK) len=12
        aa 32 00 08 00 00 00 0c | 00 00 03 e8 00 00 03 d8 ff ff ff f0
      => ELO_UPDATE cua b_bc6a: 1000 -> 984 (-16)
      => cong thuc: E = 0.5000, 32 x (1 - 0.5000) = +16
  [DAT] khop cong thuc Elo
```

Trong `ELO_UPDATE`: `00 00 03 e8` = 1000, `00 00 03 f8` = 1016, `00 00 00 10` = +16; của người thua `ff ff ff f0` = -16 (bù hai).

**Unit test** `test_elo`: công thức, điểm sàn 0, ghi trận và đọc lại trên SQLite.

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Xác suất thắng kỳ vọng | [`elo.c:29`](../../server/src/elo.c#L29) `elo_expected_score()` |
| Tính điểm mới | [`elo.c:34`](../../server/src/elo.c#L34) `elo_calculate()` |
| Ghi giao dịch | [`elo.c:74`](../../server/src/elo.c#L74) `elo_db_record_match()` |
| Gọi khi hết trận | [`main.c:147`](../../server/src/main.c#L147) `finish_battle()` |
| Cấu trúc bảng | `SCHEMA_SQL` trong [`db.c`](../../server/src/db.c) |
| Tên hạng | [`Protocol.java:166`](../../client/src/net/Protocol.java#L166) `rankTier()` |

[`elo.c:34`](../../server/src/elo.c#L34-L45)

```c
void elo_calculate(int r1, int r2, double score1,
                   int *out_new_r1, int *out_new_r2,
                   int *out_delta1, int *out_delta2) {
    double e1 = elo_expected_score(r1, r2);
    int new1 = (int)lround((double)r1 + (double)ELO_K_FACTOR * (score1 - e1));
    int new2 = (int)lround((double)r2 + (double)ELO_K_FACTOR * (e1 - score1));

    *out_new_r1 = (new1 < 0) ? 0 : new1;
    *out_new_r2 = (new2 < 0) ? 0 : new2;
    *out_delta1 = *out_new_r1 - r1;
    *out_delta2 = *out_new_r2 - r2;
}
```

[`elo.c:74`](../../server/src/elo.c#L74-L112)

```c
int elo_db_record_match(sqlite3 *db, const elo_match_record_t *rec,
                        tcp_elo_update_t *out_p1_host, tcp_elo_update_t *out_p2_host) {
    int r1, r2, new1, new2, d1, d2;
    int p1_win = (rec->winner_id == rec->p1_id);
    int p2_win = (rec->winner_id == rec->p2_id);
    char sql[768];

    if (query_user_elo(db, rec->p1_id, &r1) != 0 || query_user_elo(db, rec->p2_id, &r2) != 0) {
        return -1;
    }
    elo_calculate(r1, r2, p1_win ? 1.0 : (p2_win ? 0.0 : 0.5), &new1, &new2, &d1, &d2);

    /* Toàn bộ tham số là số nguyên nên ghép chuỗi SQL trực tiếp; NULLIF: hoà -> winner_id NULL */
    snprintf(sql, sizeof(sql),
             "BEGIN IMMEDIATE;"
             "UPDATE users SET elo_rating = %d, wins = wins + %d, losses = losses + %d WHERE id = %u;"
             "UPDATE users SET elo_rating = %d, wins = wins + %d, losses = losses + %d WHERE id = %u;"
             "INSERT INTO matches (p1_id, p2_id, winner_id, p1_hp, p2_hp, map_id, mode_flags,"
             " end_reason, p1_elo_delta, p2_elo_delta)"
             " VALUES (%u, %u, NULLIF(%u, 0), %u, %u, %u, %u, %u, %d, %d);"
             "COMMIT;",
             new1, p1_win, p2_win, (unsigned)rec->p1_id,
             new2, p2_win, p1_win, (unsigned)rec->p2_id,
             (unsigned)rec->p1_id, (unsigned)rec->p2_id, (unsigned)rec->winner_id,
             (unsigned)rec->p1_hp, (unsigned)rec->p2_hp, (unsigned)rec->map_id,
             (unsigned)rec->mode_flags, (unsigned)rec->end_reason, d1, d2);
    if (sqlite3_exec(db, sql, NULL, NULL, NULL) != SQLITE_OK) {
        sqlite3_exec(db, "ROLLBACK;", NULL, NULL, NULL);
        return -1;
    }

    out_p1_host->old_elo = r1;
    out_p1_host->new_elo = new1;
    out_p1_host->delta   = d1;
    out_p2_host->old_elo = r2;
    out_p2_host->new_elo = new2;
    out_p2_host->delta   = d2;
    return 0;
}
```

## 5. Luồng xử lý và logic

```text
 trận kết thúc ─▶ đọc Elo hiện tại của 2 người từ CSDL
              ─▶ E = 1 / (1 + 10^((đối thủ - mình) / 400))
              ─▶ mới = cũ + 32 x (kết quả - E)      kết quả: thắng 1, hoà 0,5, thua 0
              ─▶ BEGIN IMMEDIATE
                   UPDATE users (người 1)
                   UPDATE users (người 2)
                   INSERT matches
                 COMMIT      (lỗi ở bất kỳ bước nào ─▶ ROLLBACK)
              ─▶ ELO_UPDATE cho từng người ─▶ ROOM_UPDATE mang Elo mới
```

| Elo | Dưới 900 | 900+ | 1100+ | 1300+ | 1500+ | 1700+ |
|---|---|---|---|---|---|---|
| Hạng | Bronze | Silver | Gold | Platinum | Diamond | Master |

## 6. Triển khai và phối hợp giữa các thành phần

- `game_session.c` chỉ nói "ai thắng, vì sao"; `elo.c` tính và ghi; `main.c` nối hai bên rồi gửi gói.
- Phần toán Elo tách khỏi phần CSDL nên unit test được mà không cần file.
- Elo mới được cập nhật ở ba nơi: CSDL, phiên đang đăng nhập và thông tin trong phòng, để trận đấu lại hiện đúng điểm.
- Hạng (Bronze, Silver...) không lưu trong CSDL: client suy ra từ Elo, đổi mốc hạng không phải sửa dữ liệu.

## 7. Lý do chọn giải pháp

- **Elo thay vì cộng điểm cố định:** thắng người mạnh được nhiều, thắng người yếu được ít, nên không cày điểm bằng tài khoản yếu được mãi.
- **Giao dịch:** nếu sập giữa chừng thì không có cảnh người này được cộng mà người kia chưa bị trừ.
- **Đọc Elo từ CSDL ngay trước khi tính**, không dùng số client gửi: client không thể khai điểm giả.
- **Lưu cả bảng `matches`:** kiểm tra lại được từng thay đổi điểm.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Hoà | `winner_id` là `NULL`, không ai cộng thắng hoặc thua; người điểm thấp hơn vẫn được cộng nhẹ |
| Điểm xuống dưới 0 | Chặn ở 0 |
| Một câu SQL lỗi | `ROLLBACK`, CSDL giữ nguyên như trước trận |
| Người thua đã thoát | Vẫn ghi điểm bình thường |

**Hai lỗi nhỏ nhóm đã biết, nên tránh lúc demo:**

1. Nếu **ghi CSDL thất bại** (ví dụ một cửa sổ `sqlite3` khác đang giữ khoá ghi), CSDL vẫn đúng nhưng Elo hiển thị trong phiên thành 0 đến khi đăng nhập lại. Khi demo chỉ dùng `SELECT`, đừng mở `BEGIN` hay `UPDATE` bằng tay.
2. Client tự đoán thắng hoặc thua theo dấu của số điểm thay đổi. Trận hoà giữa hai người lệch Elo có thể làm số W/L ở sảnh sai 1 đơn vị đến khi đăng nhập lại; số trong CSDL luôn đúng.
