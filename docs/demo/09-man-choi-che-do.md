# 09. Màn chơi và chế độ chơi

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 2,0 đến 3,0 | Ma Ngọc Thắng và Nguyễn Thiện Nam | `server/src/map_mode.c`, `client/res/maps/*.txt`, `client/src/tile/TileManager.java` |

**Một câu tóm tắt:** hai bản đồ (Classic Arena, Volcano Lava có dung nham) và hai chế độ kết hợp được với nhau (Sudden Death 99 giây, Double Damage); server tính luật, client chỉ vẽ.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Mở 2 client. Tạo phòng **Volcano Lava**, tích cả **Sudden Death 99s** và **Double Damage (x2)** để demo ba thứ trong một trận.

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Tạo phòng Classic Arena, chế độ mặc định, vào trận | Sân gạch, không có đồng hồ, không có nhãn x2 |
| 2 | Đầu hàng (ESC), về sảnh, tạo phòng Volcano với cả hai chế độ | Dòng `Che do: Sudden Death 99s + x2 Damage` |
| 3 | Vào trận, chờ hết đếm ngược | Đồng hồ `99s` bắt đầu chạy, có nhãn `x2 DMG` |
| 4 | P1 đi phải 3 ô rồi xuống 1 ô, đứng trên ô đỏ | Máu P1 giảm đều, khoảng 4 máu mỗi giây |
| 5 | P1 bước ra | Máu ngừng giảm |
| 6 | P1 bắn `F` trúng P2 | P2 mất 12 thay vì 6 |
| 7 | Chờ hết giờ (đồng hồ đổi màu đỏ từ 15 giây cuối) | Người nhiều máu hơn thắng, lý do "Het gio (Sudden Death)" |

![Bản đồ Volcano, đồng hồ và nhãn x2](images/05-arena.png)

Nếu không đủ thời gian chờ 99 giây, cho công cụ chạy sẵn ở cửa sổ khác từ đầu buổi: `python3 tests/demo_packets.py 9 --full`.

## 3. Chứng minh phần không thấy trên giao diện

Con số chính xác (30 tick một lần, 2 máu, dung nham không bị nhân đôi) đọc từ snapshot. Kết quả thật của `python3 tests/demo_packets.py 9 --full`:

```text
--- 1. Tao tran: map 1 (Volcano), mode 0x03 = Sudden Death | Double Damage
      => snapshot: map=1 mode=0x03 con lai=99 giay
  [DAT] server gui dung map va che do

--- 2. Dong ho 99 giay chi chay sau dem nguoc
  [DAT] sau 120 tick: 99 -> 97 giay

--- 3. P1 buoc vao dung nham (o cot 5, hang 7) va dung yen 3 giay
      => tick +21: hp 80 -> 78
      => tick +51: hp 78 -> 76
      => tick +81: hp 76 -> 74
      => tick +111: hp 74 -> 72
      => tick +141: hp 72 -> 70
      => tick +171: hp 70 -> 68
  [DAT] co BURNING bat, mat 2 hp moi 30 tick (dung nham khong nhan doi)

--- 4. Ra khoi dung nham: ngung chay
  [DAT] co BURNING tat, hp giu nguyen 68

--- 5. Double Damage: Fireball 6 x 2 = 12
  [DAT] hp P2: 80 -> 68

--- 6. P1 ban them 1 Fireball de hon mau, roi cho het 99 giay
      => hp luc het gio: 68 - 56
  A   S->C 0x31 GAME_OVER        st=0(OK) len=8
        aa 31 00 26 00 00 00 08 | 00 00 00 29 01 44 38 00
      => GAME_OVER: thang = a_8d48, ly do = TIMEOUT (het gio), hp 68-56
  [DAT] het gio, nguoi con nhieu mau hon thang
```

**Bản đồ hai bên giống nhau:** server nhúng bản đồ trong mã C, client đọc file `.txt`. Hàm `test_map_mode` so từng ô của hai bản, lệch một ô là hỏng: `cd server && make test`.

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Nạp bản đồ | [`map_mode.c:64`](../../server/src/map_mode.c#L64) `map_load_builtin()` |
| Kiểm tra ô tường, ô dung nham | [`map_mode.c:78`](../../server/src/map_mode.c#L78) `map_is_solid_tile()`, [`map_mode.c:88`](../../server/src/map_mode.c#L88) `map_is_lava_tile()` |
| Đốt máu | [`map_mode.c:150`](../../server/src/map_mode.c#L150) `mode_tick_lava()` |
| Nhân sát thương | [`map_mode.c:140`](../../server/src/map_mode.c#L140) `mode_scale_damage()` |
| Số giây còn lại | [`map_mode.c:180`](../../server/src/map_mode.c#L180) `mode_remaining_sec()` |
| Phân thắng thua khi hết giờ | [`map_mode.c:194`](../../server/src/map_mode.c#L194) `mode_check_sudden_death()` |
| Bản đồ phía client | [`arena.txt`](../../client/res/maps/arena.txt), [`volcano.txt`](../../client/res/maps/volcano.txt) |
| Vẽ đồng hồ và nhãn x2 | [`UI.java:106`](../../client/src/main/UI.java#L106) `drawOnlineHud()` |

[`map_mode.c:150`](../../server/src/map_mode.c#L150-L177)

```c
int mode_tick_lava(const arena_map_t *map,
                   int pos_x,
                   int pos_y,
                   uint8_t *hp,
                   uint8_t *state_flags,
                   lava_burn_state_t *burn) {
    if (map->map_id != MAP_VOLCANO_LAVA || !map_fighter_on_lava(map, pos_x, pos_y)) {
        *state_flags &= (uint8_t)(~FSTATE_BURNING);
        burn->ticks_on_lava = 0;
        return 0;
    }

    *state_flags |= (uint8_t)FSTATE_BURNING;
    burn->ticks_on_lava++;
    if (burn->ticks_on_lava >= (uint16_t)LAVA_BURN_INTERVAL) {
        int dmg = LAVA_BURN_DAMAGE;
        int actual;

        burn->ticks_on_lava = 0;
        if (*hp == 0) {
            return 0;
        }
        actual = (*hp < (uint8_t)dmg) ? (int)(*hp) : dmg;
        *hp = (uint8_t)(*hp - (uint8_t)actual);
        return actual;
    }
    return 0;
}
```

[`map_mode.c:194`](../../server/src/map_mode.c#L194-L213)

```c
sudden_death_result_t mode_check_sudden_death(uint32_t elapsed_ticks,
                                              uint8_t mode_flags,
                                              uint8_t p1_hp,
                                              uint8_t p2_hp) {
    uint32_t limit_ticks = (uint32_t)SUDDEN_DEATH_SEC * TICK_RATE_HZ;

    if ((mode_flags & MODE_SUDDEN_DEATH) == 0) {
        return SD_ONGOING;
    }
    if (elapsed_ticks < limit_ticks) {
        return SD_ONGOING;
    }
    if (p1_hp > p2_hp) {
        return SD_P1_WIN;
    }
    if (p2_hp > p1_hp) {
        return SD_P2_WIN;
    }
    return SD_DRAW;
}
```

## 5. Luồng xử lý và logic

```text
 chọn ở hộp thoại ─▶ phòng lưu map_id, mode_flags ─▶ battle_start chép sang trận
        │
        ├─ nạp bản đồ 20 x 12 ô (0 = nền, tường không đi qua được, 4 = dung nham)
        ├─ Double Damage: nhân 2 khi sinh đạn hoặc khi kiếm trúng
        ├─ Dung nham   : mỗi tick đứng trên ô 4, bộ đếm +1; đủ 30 thì trừ 2 máu, đếm lại
        └─ Sudden Death: battle_elapsed_ticks đủ 99 x 60 thì so máu
```

Đồng hồ đếm theo tick **sau** đếm ngược, nên 3 giây chuẩn bị không bị trừ vào 99 giây.

## 6. Triển khai và phối hợp giữa các thành phần

- `map_mode.c` không biết gì về trận đấu hay mạng: chỉ nhận toạ độ, máu, cờ chế độ và trả kết quả.
- `game_session.c` gọi `mode_tick_lava` ở cuối mỗi lần cập nhật đấu sĩ và `mode_check_sudden_death` ở cuối tick.
- Snapshot mang `map_id`, `mode_flags`, `remaining_sec`: client vẽ đồng hồ theo số của server, không tự đếm.

## 7. Lý do chọn giải pháp

- **Bitmask chế độ:** hai chế độ kết hợp thành 4 kiểu chơi mà không cần viết thêm trường hợp riêng.
- **Bản đồ nhúng trong mã server:** không phụ thuộc đường dẫn file khi triển khai, client sửa file bản đồ cũng không đi xuyên tường được.
- **Bản đồ dạng số trong file văn bản ở client:** dễ sửa và xem bằng mắt.
- **Dung nham không nhân đôi theo Double Damage:** chế độ này chỉ dành cho đòn đánh, tránh sân trở nên không thể đi qua.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Toạ độ ngoài bản đồ | Coi như tường |
| Chết cháy trên dung nham | Bật cờ `DYING`, kết thúc như KO |
| Hết giờ mà bằng máu | Hoà |
| KO đúng tick cuối cùng | KO được xét trước hết giờ |
| Ra khỏi dung nham trước khi đủ 30 tick | Bộ đếm về 0, không mất máu |
| `map_id` hoặc chế độ lạ | Bị từ chối từ lúc tạo phòng (`ERR_INVALID`) |
