# Tests (`tests/`)

Thư mục chứa các kịch bản kiểm thử cho **BKPvP Arena (THLTM - Nhóm 2)**:

1. **`test_unit_server.c` (dự kiến):** kiểm thử đóng/mở khung TCP (`send_all`/`recv_all`), kiểm tra `magic`/`length`, xác thực SHA-256, công thức Elo và quản lý phòng (tối đa 20 phòng, chống trùng tên).
2. **`test_stress_rooms.sh` (dự kiến):** mở đồng thời nhiều kết nối TCP/UDP giả lập tạo và vào đủ 20 phòng, xác minh server không rò rỉ socket/memory và từ chối phòng thứ 21 đúng mã lỗi `STATUS_ERR_ROOM_FULL`.
3. **`test_ping_jitter.py` (dự kiến — STT 15):** gửi liên tục `OP_UDP_PING` và `OP_TCP_PING`, đo phân vị độ trễ RTT (**avg, P95, P99**) trong điều kiện bình thường và có jitter/mất gói giả lập (ví dụ `tc netem` trên Linux).
4. **Kiểm tra AddressSanitizer (STT 16):** chạy `make -C server asan` và thực hiện toàn bộ luồng đăng ký → tạo phòng → đấu → ngắt kết nối đột ngột (`kill -9`) để xác nhận **0 memory leak / 0 undefined behavior**.
