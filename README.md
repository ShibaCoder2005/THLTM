# THLTM — BKPvP Arena Online (Nhóm 2, IT4062)

Dự án Bài tập lớn Lập trình mạng (IT4062): chuyển đổi game đối kháng 2D top-down 1v1 **BKPvP Arena** (Java Swing) sang kiến trúc **Hybrid Dual-Channel Authoritative Server** (**C Linux TCP/UDP** + **Java Swing Client**).

## Thành viên nhóm
- **Nguyễn Anh Phong** (20230096) — Backend & Server Core
- **Ma Ngọc Thắng** (20235829) — Protocol, Framing, Room, Modes, Elo, RTT, ASAN
- **Nguyễn Thiện Nam** (20235790) — Client Java Engine, UI/UX, LERP, Leaderboard, Chat/Emoji

## Cấu trúc thư mục
```text
THLTM/
├── protocol/      # Single Source of Truth: protocol.h & protocol_spec.md
├── server/        # Server C Linux (TCP 5500 + UDP 5501, epoll, SQLite)
│   ├── include/
│   ├── src/
│   ├── run.sh     # build + chạy trong WSL
│   ├── data/      # CSDL SQLite bkpvp.db (server tự tạo bảng khi khởi động)
│   └── Makefile
├── client/        # Client Java Swing (kế thừa BKPvP Arena)
│   ├── src/
│   ├── res/
│   ├── config.txt
│   ├── build.sh / run.sh
│   └── build.bat / run.bat
├── docs/          # system_spec.md, network_design_spec.md, development_plan.md
└── tests/         # Kế hoạch & script kiểm thử (unit, stress, RTT P95/P99, ASAN)
```

## Chạy trên Windows (WSL)

```text
  ┌──────────── Windows ────────────┐            ┌──────── WSL (Ubuntu) ────────┐
  │ Client Java                     │ TCP 5500   │ Server C                     │
  │ client\build.bat, run.bat       │ ─────────▶ │ server/run.sh                │
  │ (hoặc chạy client trong WSL)    │ UDP 5501   │ (epoll chỉ có trên Linux)    │
  └─────────────────────────────────┘            └──────────────────────────────┘
```

**1. Server (trong WSL)**
```bash
sudo apt update && sudo apt install -y build-essential libsqlite3-dev
cd server && ./run.sh
```
Script in ra dòng `Trong client, nhập Server IP: ...`.

**2. Client (chọn một cách), cần JDK 17 trở lên**

- Trên Windows (có âm thanh), trong `cmd`:
  ```cmd
  cd client
  build.bat
  run.bat
  ```
- Trong WSL (cần WSLg, thường không có tiếng):
  ```bash
  sudo apt install -y openjdk-17-jdk
  cd client && ./build.sh && ./run.sh
  ```

Ở màn đăng nhập, nhập **Server IP** mà `server/run.sh` đã in ra.

**Khi gặp lỗi**

| Hiện tượng | Cách xử lý |
|---|---|
| Đăng nhập được nhưng vào trận thì mất kết nối sau vài giây | UDP không đến server: dùng đúng IP do `run.sh` in ra, không dùng `127.0.0.1` |
| `bash\r: No such file or directory` | Bản clone cũ còn xuống dòng kiểu Windows: clone lại |
| Server báo lỗi CSDL khi mã nguồn nằm ở `/mnt/c`, `/mnt/d` | Chạy `./run.sh --db ~/bkpvp.db` |
| Chơi giữa 2 máy qua mạng LAN | Bật [mirrored networking](https://learn.microsoft.com/windows/wsl/networking) và mở cổng 5500/TCP, 5501/UDP trong tường lửa |

## Tài liệu chính
- [Kịch bản demo theo 16 tính năng](docs/demo/README.md)
- [Đặc tả giao thức byte-level](protocol/protocol_spec.md) · [protocol/protocol.h](protocol/protocol.h)
- [Đặc tả hệ thống](docs/system_spec.md)
- [Đặc tả thiết kế mạng](docs/network_design_spec.md)
- [Kế hoạch phát triển & bảng phân công](docs/development_plan.md)
