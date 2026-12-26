# Kịch bản demo theo 16 tính năng

Mỗi tính năng một tài liệu, cùng 8 mục: môi trường, kịch bản, cách chứng minh phần ẩn, mã nguồn, luồng xử lý, phối hợp thành phần, lý do kỹ thuật, xử lý lỗi.

| # | Tính năng | Điểm | Phụ trách | Thấy trên giao diện? | Lệnh chứng minh |
|---|---|---|---|---|---|
| 1 | [Xử lý truyền dòng](01-xu-ly-truyen-dong.md) | bắt buộc | Thắng | Không | `demo_packets.py 1`, `strace` |
| 2 | [Vào/ra socket trên server](02-vao-ra-socket-server.md) | bắt buộc | Phong | Không | `demo_packets.py 2`, `strace` |
| 3 | [Đăng ký, quản lý tài khoản](03-dang-ky-tai-khoan.md) | 1,0 | Phong | Một phần | `demo_packets.py 3`, `tcpdump`, `sqlite3` |
| 4 | [Đăng nhập, quản lý phiên](04-dang-nhap-phien.md) | 2,0 | Phong | Một phần | `demo_packets.py 4` |
| 5 | [Tạo phòng](05-tao-phong.md) | 1,0 | Thắng | Có | `demo_packets.py 5` |
| 6 | [Hiển thị và tham gia phòng](06-hien-thi-tham-gia-phong.md) | 1,0 | Thắng | Có | `demo_packets.py 6` |
| 7 | [Gameplay online thời gian thực](07-gameplay-online.md) | 5,0 đến 8,0 | Phong, Nam (Thắng: seq, sticky) | Một phần | `demo_packets.py 7`, Wireshark |
| 8 | [Cơ chế game](08-co-che-game.md) | trong mục 7 | Cả nhóm | Có | `demo_packets.py 8` |
| 9 | [Màn chơi, chế độ chơi](09-man-choi-che-do.md) | 2,0 đến 3,0 | Thắng, Nam | Có | `demo_packets.py 9` |
| 10 | [Dừng trò chơi](10-dung-tro-choi.md) | 0,5 | Phong | Có | `demo_packets.py 10` |
| 11 | [Lưu điểm số, thứ hạng](11-luu-diem-elo.md) | 1,0 | Thắng | Một phần | `demo_packets.py 11`, `sqlite3` |
| 12 | [Bảng xếp hạng](12-leaderboard.md) | 1,0 | Nam | Có | `demo_packets.py 12`, `sqlite3` |
| 13 | [Giao diện đồ hoạ](13-giao-dien.md) | 3,0 | Nam | Có | xem trực tiếp |
| 14 | [Chat TCP, emoji UDP](14-chat-emoji.md) | 1,0 | Nam | Một phần | `demo_packets.py 14`, `tcpdump` |
| 15 | [Hiển thị ping](15-ping.md) | 1,0 | Thắng | Có | `demo_packets.py 15`, `test_ping_jitter.py` |
| 16 | [Sạch rò rỉ bộ nhớ](16-asan.md) | 1,0 | Thắng | Không | `make asan`, `demo_packets.py 16` |

Danh sách, điểm và phân công lấy từ [`development_plan.md`](../development_plan.md). Đối chiếu lại với file Excel "Thông tin bài tập lớn" trước khi nộp.

## Chuẩn bị chung (làm trước buổi demo)

```text
 ┌──────── Windows ────────┐                 ┌──────────── WSL ────────────┐
 │ Client 1, Client 2      │ ── TCP 5500 ──▶ │ Cửa sổ 1: server            │
 │ (run.bat, chạy 2 lần)   │ ── UDP 5501 ──▶ │ Cửa sổ 2: công cụ chứng minh│
 └─────────────────────────┘                 └─────────────────────────────┘
```

**1. Cài công cụ (WSL)**

```bash
sudo apt update && sudo apt install -y build-essential libsqlite3-dev sqlite3 python3 strace tcpdump
```

**2. Chạy server với CSDL riêng cho demo (WSL, cửa sổ 1)**

```bash
cd server && ./run.sh --db /tmp/demo.db
```

Ghi lại địa chỉ ở dòng `Trong client, nhập Server IP: ...`. Muốn làm lại từ đầu thì tắt server rồi xoá `/tmp/demo.db`.

**3. Build lại client rồi mở 2 cửa sổ (Windows, `cmd`)**

```cmd
cd client
build.bat
start run.bat
start run.bat
```

Luôn chạy `build.bat` sau khi cập nhật mã: `run.bat` không tự build lại khi đã có bản cũ.

**4. Thử công cụ (WSL, cửa sổ 2, tại thư mục gốc dự án)**

```bash
python3 tests/demo_packets.py 15
```

Thấy `MUC 15: TAT CA DAT` là sẵn sàng.

## Công cụ chứng minh

Server **không in log từng gói** để giữ nhịp 60 Hz, nên nhóm chứng minh bằng cách quan sát từ bên ngoài:

| Công cụ | Trả lời câu hỏi | Dùng khi |
|---|---|---|
| `tests/demo_packets.py N` | Gói nào được gửi, server trả gì? Có cả ca sai mà giao diện không cho bấm | Hầu hết các mục |
| `tcpdump`, Wireshark | Trên đường truyền thật có gì? | 3, 7, 14 |
| `strace` | Server gọi hàm hệ thống nào? | 1, 2 |
| `sqlite3` | Dữ liệu đã nằm trên đĩa chưa? | 3, 11, 12 |
| `make test`, `test_e2e_server.py` | Các luật có được kiểm thử tự động không? | Khi bị hỏi thêm |

`demo_packets.py` là client giả viết bằng Python, chạy với đúng server thật. Cách đọc một dòng:

```text
  A   C->S 0x03 LOGIN_REQ        len=96
        aa 03 00 04 00 00 00 60 | 61 5f 34 32 ...
        │  │  │  │  └ độ dài payload (0x60 = 96)   └ payload
        │  │  │  └ số thứ tự
        │  │  └ mã trạng thái (0 = OK)
        │  └ opcode
        └ magic: aa = TCP, 55 = UDP
```

**Wireshark trên Windows.** Cách chắc chắn nhất là bắt trong WSL rồi mở file trên Windows:

```bash
sudo tcpdump -i any -nn -w /tmp/demo.pcap 'port 5500 or port 5501'
```

```bash
cp /tmp/demo.pcap /mnt/c/Users/Public/
```

| Bộ lọc Wireshark | Hiện gì |
|---|---|
| `tcp.port == 5500` | Toàn bộ kênh TCP |
| `udp.port == 5501` | Toàn bộ kênh UDP |
| `tcp.payload[0:2] == aa:03` | Gói đăng nhập |
| `tcp.payload[1:1] == 35` | Chat |
| `udp.payload[1:1] == 42` | Phím bấm (INPUT) |
| `udp.payload[1:1] == 43` | Snapshot |
| `udp.payload[1:1] == 45` | Emote |

## Thứ tự demo gợi ý

Một lượt chơi liền mạch đi qua gần hết các mục, chỉ dừng lại mở cửa sổ chứng minh ở chỗ cần:

| Chặng | Việc làm | Mục |
|---|---|---|
| 1 | Mở client, đăng ký, đăng nhập, thử đăng nhập đúp | 13, 3, 4 |
| 2 | Chat ở sảnh, tạo phòng Volcano với cả hai chế độ, người kia vào | 14, 5, 6 |
| 3 | Đấu: di chuyển, kỹ năng, đỡ, dung nham, emote, chỉ vào ping | 7, 8, 9, 14, 15 |
| 4 | Bấm ESC, xem Elo, đấu lại rồi đóng cửa sổ một bên | 10, 11 |
| 5 | Mở bảng xếp hạng, so với `sqlite3` | 12, 11 |
| 6 | Chuyển sang WSL: truyền dòng, `epoll`, AddressSanitizer | 1, 2, 16 |

## Sự cố thường gặp khi demo

| Hiện tượng | Nguyên nhân và cách xử lý |
|---|---|
| Hình nền game đè lên màn đăng nhập | Đang chạy bản client cũ: chạy lại `build.bat` |
| Vào trận khoảng 3 giây rồi mất kết nối | UDP không tới server: dùng đúng IP mà `run.sh` in ra, không dùng `127.0.0.1` |
| Công cụ báo "Khong ket noi duoc" | Server chưa chạy, hoặc đang chạy ở cổng khác (`--tcp-port`, `--udp-port`) |
| Chat sảnh có ký tự rác | Vừa chạy mục 16 trên server demo: khởi động lại server. Nên chạy mục 16 trên bản ASan ở cổng 5600 |
| Bảng xếp hạng nhiều tên lạ `a_xxxx` | Tài khoản do công cụ tạo: xoá `/tmp/demo.db` trước buổi demo |

**Phạm vi đã kiểm tra:** các kết quả trong tài liệu là kết quả thật, chạy trên Linux với cả hai client và server cùng máy. Chưa chạy thử trên Windows + WSL thật và Wireshark bản Windows; hãy tổng duyệt một lần trên máy sẽ demo.
