# 08. Xử lý cơ chế game

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| Tính chung trong mục 7 | Cả nhóm | `server/src/game_session.c`, `map_mode.c`, `protocol/protocol.h` |

**Một câu tóm tắt:** luật chiến đấu (di chuyển, va chạm, kiếm, đạn, đỡ, hồi chiêu, KO) được server tính theo tick với số nguyên, hai người chơi luôn thấy cùng một kết quả.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Mở 2 client. Tạo phòng Classic Arena, chế độ Standard để số sát thương là gốc.

| Hành động (online) | Phím |
|---|---|
| Di chuyển | `W A S D` hoặc mũi tên |
| Chém kiếm | `J` hoặc `L` |
| Đỡ đòn | giữ `K` hoặc `/` |
| Fireball / Plasma | `F` hoặc `.` / `I` hoặc `,` |

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | P1 đi vào tường và vào người P2 | Bị chặn, không đi xuyên |
| 2 | P1 đứng cách P2 dưới 4 ô, bắn `F`, 1 giây sau bắn `I` | Máu P2 giảm 6, rồi giảm 12 |
| 3 | P2 giữ `K`, P1 bắn `I` | Đạn biến mất, máu P2 không đổi |
| 4 | P1 bấm `F` rồi bấm `I` ngay lập tức | `I` không ra: hai kỹ năng chung hồi chiêu 40 tick (0,67 giây) |
| 5 | P1 áp sát, bấm `J` một lần | Máu P2 giảm đúng 4, không giảm liên tục trong lúc kiếm vung |
| 6 | P2 bắn, P1 chém đúng lúc đạn tới | Đạn bị phá |
| 7 | Đánh đến khi hết máu | Màn kết quả: "... thang!", lý do `K.O.` |

## 3. Chứng minh phần không thấy trên giao diện

Mắt thường không đọc được con số chính xác; công cụ đọc HP, toạ độ và hồi chiêu ngay trong snapshot server gửi. Kết quả thật của `python3 tests/demo_packets.py 8`:

```text
--- 1. P1 di lai gan P2 (con khoang 100 px)
      => x P1 = 988, x P2 = 1088, hp P2 = 80

--- 2. Fireball: -6
      => dan: chu=0 loai=1 huong=3 x=1013 y=384, hoi chieu = 39
  [DAT] hp P2: 80 -> 74 (-6)

--- 3. Plasma: -12
      => dan: chu=0 loai=2 huong=3 x=1021 y=384, hoi chieu = 39
  [DAT] hp P2: 74 -> 62 (-12)

--- 4. P2 giu phim DO, P1 ban Plasma
  [DAT] co BLOCKING bat, hp P2 van = 62

--- 5. Hoi chieu chung 40 tick: ban Fireball roi bam Plasma ngay
  [DAT] Plasma khong ra vi con hoi chieu 36 tick

--- 6. Lai gan roi chem kiem: -4 moi nhat, moi nhat chi trung 1 lan
      => x P1 = 1068, x P2 = 1088 (bi chan, khong di xuyen nhau)
  [DAT] hp P2: 56 -> 52

--- 7. Chem lien tuc den khi KO
  A   S->C 0x31 GAME_OVER        st=0(OK) len=8
        aa 31 00 08 00 00 00 08 | 00 00 00 1e 00 50 00 00
      => GAME_OVER: thang = a_5f46, ly do = KO, hp 80-0
  [DAT] P1 thang bang KO
```

Unit test không phủ các luật đánh nhau, nên công cụ này là bằng chứng chính của mục 8.

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Hằng số cân bằng (máu, sát thương, tốc độ) | [`protocol/protocol.h`](../../protocol/protocol.h) mục 2 |
| Cập nhật một đấu sĩ | [`game_session.c:368`](../../server/src/game_session.c#L368) `update_fighter()` |
| Vùng chém theo hướng | [`game_session.c:103`](../../server/src/game_session.c#L103) `sword_hit_rect()` |
| Trừ máu | [`game_session.c:310`](../../server/src/game_session.c#L310) `apply_damage()` |
| Sinh đạn | [`game_session.c:329`](../../server/src/game_session.c#L329) `spawn_projectile()` |
| Bay và trúng đạn | [`game_session.c:496`](../../server/src/game_session.c#L496) `update_projectiles()` |
| Hai hình chữ nhật giao nhau | [`game_session.c:72`](../../server/src/game_session.c#L72) `rects_overlap()` |
| Va chạm tường | [`map_mode.c:116`](../../server/src/map_mode.c#L116) `map_fighter_collides_solid()` |

[`game_session.c:310`](../../server/src/game_session.c#L310-L321)

```c
static void apply_damage(battle_slot_t *target, int dmg) {
    if ((target->state_flags & (FSTATE_DYING | FSTATE_BLOCKING)) != 0) {
        return;
    }
    if (target->hp <= (uint8_t)dmg) {
        target->hp = 0;
        target->state_flags &= (uint8_t)(~FSTATE_ALIVE);
        target->state_flags |= (uint8_t)FSTATE_DYING;
    } else {
        target->hp = (uint8_t)(target->hp - (uint8_t)dmg);
    }
}
```

[`game_session.c:496`](../../server/src/game_session.c#L496-L530)

```c
static void update_projectiles(battle_session_t *b) {
    size_t i;
    for (i = 0; i < MAX_PROJECTILES; i++) {
        battle_proj_t *p = &b->projs[i];
        battle_slot_t *opp;

        if (!p->active) {
            continue;
        }
        switch (p->direction) {
            case DIR_UP:    p->pos_y = (int16_t)(p->pos_y - p->speed); break;
            case DIR_DOWN:  p->pos_y = (int16_t)(p->pos_y + p->speed); break;
            case DIR_LEFT:  p->pos_x = (int16_t)(p->pos_x - p->speed); break;
            case DIR_RIGHT: p->pos_x = (int16_t)(p->pos_x + p->speed); break;
            default: break;
        }

        if (map_fighter_collides_solid(&b->map, p->pos_x, p->pos_y)) {
            p->active = 0u;
            continue;
        }

        opp = &b->players[1 - p->owner];
        if (rects_overlap(fighter_solid_rect(p->pos_x, p->pos_y), fighter_solid_rect(opp->pos_x, opp->pos_y))) {
            apply_damage(opp, p->damage);
            p->active = 0u;
            continue;
        }

        p->life_ticks--;
        if (p->life_ticks <= 0) {
            p->active = 0u;
        }
    }
}
```

## 5. Luồng xử lý và logic

Mỗi tick (1/60 giây):

```text
 kiểm tra mất mạng ─▶ còn đếm ngược? dừng ─▶ đấu sĩ P1 ─▶ đấu sĩ P2 ─▶ 4 ô đạn ─▶ KO? ─▶ hết giờ?

 Mỗi đấu sĩ:  đang chém? ─▶ đếm khung chém
              giữ đỡ?    ─▶ đứng yên, bật cờ BLOCKING
              còn lại    ─▶ đi 5 px nếu không vướng ─▶ chém, hoặc Plasma, hoặc Fireball
```

| Đòn | Sát thương | Chi tiết |
|---|---|---|
| Kiếm | 4 | Tick 1 đến 5 vung, tick 6 đến 25 có thể trúng, mỗi nhát trúng tối đa 1 lần, phá được đạn |
| Fireball | 6 | 5 px/tick, tối đa 50 tick (khoảng 250 px) |
| Plasma | 12 | 7 px/tick, tối đa 75 tick (khoảng 525 px) |

Hình vẽ to 64x64 nhưng vùng va chạm chỉ 16x16 ở giữa, nên đi sát tường không bị kẹt.

## 6. Triển khai và phối hợp giữa các thành phần

- `game_session.c` gọi `map_mode.c` để hỏi "chỗ này có tường không", "có dung nham không" và "sát thương nhân mấy".
- `battle_tick` không gọi socket hay CSDL. Khi có KO, nó chỉ đặt cờ `finished`; `main.c` thấy cờ rồi gọi `finish_battle`.
- Client online **không tính luật**, chỉ vẽ theo snapshot. Chế độ offline có bản tính riêng bằng Java (`Fighter.java`, `CollisionChecker.java`).

## 7. Lý do chọn giải pháp

- **Đếm bằng tick thay vì giây:** kết quả lặp lại được, dễ kiểm chứng, không phụ thuộc tốc độ máy.
- **Số nguyên, không dùng số thực:** vị trí luôn là bội số pixel, không có sai số cộng dồn.
- **Va chạm hình chữ nhật (AABB):** 4 phép so sánh, đủ chính xác cho game nhìn từ trên xuống.
- **Mỗi người 2 ô đạn cố định:** snapshot luôn 64 byte, không cần gửi danh sách độ dài thay đổi.
- **Chung hồi chiêu:** không thể xả hai kỹ năng cùng lúc.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Giữ hai phím ngược nhau | Đứng yên |
| Giữ hai phím vuông góc | Không đi chéo, ưu tiên lên, xuống, trái, phải |
| Sát thương lớn hơn máu còn lại | Máu về 0, không bị tràn số âm |
| Đánh người đã ngã | Bỏ qua (cờ `DYING`) |
| Đạn cũ còn bay mà bấm bắn tiếp | Không sinh viên thứ hai cùng loại |
| Hai viên đạn cùng hạ gục nhau trong 1 tick | Hoà |

**Chi tiết nên biết:** P1 được xử lý trước P2 trong mỗi tick. Nếu cả hai cùng có nhát kiếm kết liễu ở đúng một tick, P2 ngã trước và P1 thắng. Trường hợp này rất hiếm (lệch 1/60 giây).
