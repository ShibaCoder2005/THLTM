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

## Chạy bản game offline gốc (`client/`)
- **Linux / macOS / WSL:**
  ```bash
  cd client && ./build.sh && ./run.sh
  ```
- **Windows:**
  ```cmd
  cd client && build.bat && run.bat
  ```

## Tài liệu chính
- [Đặc tả giao thức byte-level](protocol/protocol_spec.md) · [protocol/protocol.h](protocol/protocol.h)
- [Đặc tả hệ thống](docs/system_spec.md)
- [Đặc tả thiết kế mạng](docs/network_design_spec.md)
- [Kế hoạch phát triển & bảng phân công](docs/development_plan.md)
