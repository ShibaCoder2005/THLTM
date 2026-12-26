# Tests (`tests/`)

Thư mục chứa các kịch bản kiểm thử cho **BKPvP Arena (THLTM - Nhóm 2)**:

1. **`test_unit_server.c` (đã triển khai):** kiểm thử độc lập các module `utils`, `net_tcp` (fragmented/coalesced stream, sai `magic`/quá `MAX_TCP_PAYLOAD`, bộ đệm đầy), `room` (tối đa 20 phòng, chống trùng tên, chuyển quyền Host, Ready → `GAME_START`), `map_mode` (map tích hợp khớp `arena.txt`/`volcano.txt`, dung nham `-2 HP / 30 tick`, Sudden Death `99s`, x2 sát thương), và `elo` (công thức `K=32`, floor `0`; đăng ký/đăng nhập, ghi trận và leaderboard trên SQLite3).
2. **`test_ping_jitter.py` (đã triển khai — STT 15):** gửi liên tục `OP_UDP_PING (0x46)` và đo phân vị độ trễ RTT (**Min / Avg / P50 / P95 / P99 / Max / Jitter / Loss%**) theo đúng `protocol.h`.
3. **Kiểm tra AddressSanitizer (STT 16):** biên dịch với `-fsanitize=address,undefined` và `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1` để xác nhận **0 memory leak / 0 undefined behavior**.
4. **`test_stress_rooms.sh` (dự kiến — sau khi tích hợp `main.c`):** mở đồng thời nhiều kết nối TCP/UDP tạo đủ 20 phòng và từ chối phòng thứ 21.
5. **`demo_packets.py` (đã triển khai):** đóng vai client, in từng gói tin thô để chứng minh 15 tính năng (mọi mục trừ giao diện) với server đang chạy. Cách dùng: [docs/demo](../docs/demo/README.md).

## Lệnh chạy nhanh (trên Linux / WSL)

```bash
# Kiểm tra struct size & chuẩn C99 của protocol.h
make -C server check-proto

# Chạy bộ unit test C
make -C server test

# Chạy bộ unit test dưới AddressSanitizer + UBSan (kiểm tra rò rỉ bộ nhớ)
make -C server test-asan

# Tự kiểm tra công cụ đo RTT P95/P99 với mock responder cục bộ
python3 tests/test_ping_jitter.py --self-test --count 50 --interval-ms 2 --sim-delay-ms 4 --sim-jitter-ms 2

# Đo trực tiếp với server thật khi đã chạy cổng UDP 5501
python3 tests/test_ping_jitter.py --host 127.0.0.1 --port 5501 --token <SESSION_TOKEN> --count 100
```
