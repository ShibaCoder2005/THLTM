# BKPvP Arena — Java 2D PvP

Game đối kháng 1 vs 1 trên cùng máy, dùng logic **combat** và **di chuyển** của project BKMon (Java Swing).

Hai đấu sĩ đứng hai phía đấu trường: chém cận chiến, skill đạn, né, sprint và hồi mana.

## Yêu cầu

- **JDK 17 trở lên** (khuyến nghị JDK 22+; Eclipse cấu hình `JavaSE-22`)
- Chạy từ **thư mục gốc** của project (nơi có `config.txt`)

```bash
java -version
javac -version
```

## Điều khiển

| | P1 | P2 |
|---|---|---|
| Di chuyển | `W A S D` | Phím mũi tên |
| Chém | `J` | `L` hoặc Numpad 1 |
| Cầu lửa | `F` | `.` hoặc Numpad 2 |
| Plasma | `I` | `,` hoặc Numpad 3 |
| Chạy | `Shift` | `Ctrl` |
| Hồi mana | `K` (giữ) | `/` hoặc Numpad 0 (giữ) |
| Tạm dừng | `P` | `P` |

Menu: `W/S` hoặc mũi tên, `J` / `Enter` để chọn.

## Chạy bằng Terminal

### 1. Biên dịch

```bash
cd /đường/dẫn/tới/PvP-Game
javac -d bin -sourcepath src $(find src -name "*.java")
```

### 2. Chạy game

```bash
java -cp "bin:res" main.Main
```

Trên Windows dùng `;`:

```bash
java -cp "bin;res" main.Main
```

### Một lệnh (macOS / Linux)

```bash
cd /đường/dẫn/tới/PvP-Game
javac -d bin -sourcepath src $(find src -name "*.java") && java -cp "bin:res" main.Main
```

## Combat & di chuyển (giống BKMon)

- 4 hướng, collision tile, sprint (5 → 8), hai phím ngược chiều thì đứng yên
- Walk animation 3 frame / hướng
- Chém: hitbox `attackArea` phía trước, sát thương `attack - defense` (tối thiểu 0)
- Invincible ~60 frame sau khi trúng, knockback, chí mạng / hồi máu khi đánh (nếu vũ khí có)
- Skill projectile tốn mana, cooldown `shotAvailableCounter == 20`

Khác BKMon: hai người chơi trên một bàn phím, không NPC/quest, máu cân cho trận PvP (80 HP).
