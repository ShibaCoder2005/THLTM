# 16. Sạch rò rỉ bộ nhớ (AddressSanitizer)

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 1,0 | Ma Ngọc Thắng | `server/Makefile`, `tests/test_unit_server.c`, `tests/test_e2e_server.py` |

**Một câu tóm tắt:** build server với AddressSanitizer, LeakSanitizer và UBSan rồi cho chạy unit test, trận đấu thật và dữ liệu rác; chương trình thoát mã 0, không có báo lỗi nào.

## 1. Môi trường demo

- Chỉ cần WSL (hoặc Linux) với `gcc`, `make`, `libsqlite3-dev`, `python3`. Không cần client.
- **Cảnh báo:** `make asan` tự chạy `make clean`, lệnh này **xoá `server/data/*.db`** (mất tài khoản). Build ở một bản sao để không đụng dữ liệu:

```bash
cp -r . /tmp/thltm-asan && make -C /tmp/thltm-asan/server asan
```

(Chạy lệnh trên tại thư mục gốc của dự án.)

## 2. Kịch bản demo

| Bước | Lệnh | Kết quả cần chỉ ra |
|---|---|---|
| 1 | `cd /tmp/thltm-asan/server && ldd ./server \| grep -i san` | Có `libasan` và `libubsan`: đây đúng là bản có kiểm tra |
| 2 | `make test-asan` | Toàn bộ unit test đạt, không có dòng `ERROR` |
| 3 | `./server --tcp-port 5600 --udp-port 5601 --db /tmp/asan.db; echo "ma thoat = $?"` | Server ASan chạy, chờ kết nối |
| 4 | Ở cửa sổ khác, tại thư mục gốc: `python3 tests/demo_packets.py 16 --tcp-port 5600 --udp-port 5601` | Bắn dữ liệu rác, sau đó vẫn đấu được một trận |
| 5 | Chạy thêm các mục 7, 10, 11 với cùng hai tham số cổng | Đi qua mọi đường xử lý chính |
| 6 | Về cửa sổ server, bấm Ctrl+C | `ma thoat = 0`, không có báo cáo rò rỉ |

## 3. Chứng minh phần không thấy trên giao diện

Toàn bộ tính năng này không có giao diện. Ba bằng chứng:

**a) Kết quả thật khi server ASan nhận dữ liệu rác rồi được tắt:**

```text
--- 1. 300 ket noi TCP gui byte ngau nhien roi dut dot ngot

--- 2. 2000 frame dung header nhung opcode, do dai va noi dung ngau nhien (da dang nhap)

--- 3. 5000 goi UDP ngau nhien

--- 4. Choi tron 1 tran sau khi bi ban rac
  B   C->S 0x30 SURRENDER_REQ    len=0
        aa 30 00 04 00 00 00 00 |
  A   S->C 0x31 GAME_OVER        st=0(OK) len=8
        aa 31 00 19 00 00 00 08 | 00 00 00 02 02 50 50 00
      => GAME_OVER: thang = a_104c, ly do = SURRENDER (dau hang), hp 80-80
  [DAT] server van chay dung; bam Ctrl+C o cua so server de xem bao cao ro ri
```

```text
BKPvP Arena Server listening (TCP:5600, UDP:5601, countdown=3s)
ma thoat = 0
```

**b) Chứng minh công cụ thật sự bắt được lỗi**, để "không báo gì" có ý nghĩa. Biên dịch một chương trình cố ý rò rỉ với cùng cờ:

```bash
printf '#include <stdlib.h>\nint main(void){ volatile char *p = malloc(100); p[0] = 1; p = 0; return 0; }\n' > /tmp/leak.c
gcc -g -fsanitize=address,undefined /tmp/leak.c -o /tmp/leak && /tmp/leak; echo "ma thoat = $?"
```

```text
==3274==ERROR: LeakSanitizer: detected memory leaks
Direct leak of 100 byte(s) in 1 object(s) allocated from:
    #0 0x7f7835efd9c7 in malloc ../../../../src/libsanitizer/asan/asan_malloc_linux.cpp:69
    #1 0x55feafd9c21e in main /tmp/leak.c:2
SUMMARY: AddressSanitizer: 100 byte(s) leaked in 1 allocation(s).
ma thoat = 1
```

**c) Kiểm thử đầu cuối tự động trên bản ASan:**

```bash
rm -f /tmp/thltm_e2e.db
python3 tests/test_e2e_server.py --bin /tmp/thltm-asan/server/server --tcp-port 26500 --udp-port 26501
```

Dòng cuối phải là `ALL E2E TESTS PASSED`. Bước E2E 8 gửi `SIGTERM` và bắt buộc mã thoát bằng 0.

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Cờ biên dịch `ASAN_FLAGS`, đích `asan`, `test-asan` | [`server/Makefile`](../../server/Makefile) |
| Dọn dẹp khi thoát | [`main.c:667`](../../server/src/main.c#L667) `main()` mục `[9.5]` |
| Đóng mọi phiên | [`auth.c:32`](../../server/src/auth.c#L32) `sess_mgr_free_all()` |
| Sao chép chuỗi luôn có kết thúc | [`utils.c:42`](../../server/src/utils.c#L42) `util_copy_str()` |
| Chặn độ dài trước khi chép | [`net_tcp.c:69`](../../server/src/net_tcp.c#L69) `tcp_conn_pop_frame()` |

[`main.c:828`](../../server/src/main.c#L828-L835)

```c
    /* ---- [9.5] dọn dẹp khi nhận tín hiệu dừng ---- */
    sess_mgr_free_all(&ctx.sm);
    close(ctx.listen_fd);
    close(ctx.udp_fd);
    close(ctx.epoll_fd);
    sqlite3_close(ctx.db);
    return 0;
}
```

[`utils.c:42`](../../server/src/utils.c#L42-L45)

```c
void util_copy_str(char *dst, size_t dst_size, const char *src) {
    strncpy(dst, src, dst_size - 1);
    dst[dst_size - 1] = '\0';
}
```

## 5. Luồng xử lý và logic

```text
 mã C ──gcc -fsanitize=address,undefined──▶ server có chèn kiểm tra ở mỗi lần đọc/ghi bộ nhớ
                                               │
     đọc/ghi ngoài vùng, dùng sau khi free ────┼─▶ dừng ngay, in dòng mã gây lỗi, thoát khác 0
     tràn số nguyên, dịch bit sai (UBSan) ─────┼─▶ in cảnh báo
     thoát mà còn vùng nhớ chưa giải phóng ────┴─▶ LeakSanitizer in báo cáo, thoát khác 0

 Ctrl+C ─▶ g_running = 0 ─▶ ra khỏi vòng lặp ─▶ đóng phiên, socket, epoll, CSDL ─▶ return 0 ─▶ quét rò rỉ
```

Phải thoát êm qua `return 0`: nếu bị `kill -9` thì bước quét rò rỉ không chạy.

## 6. Triển khai và phối hợp giữa các thành phần

- `Makefile` dùng chung danh sách file nguồn cho bản thường và bản ASan, chỉ khác cờ biên dịch.
- Unit test chạy phần logic, E2E chạy server thật qua mạng, công cụ demo bắn dữ liệu sai: ba lớp bổ sung nhau.
- Xử lý tín hiệu trong `main.c` là điều kiện để E2E kiểm tra được mã thoát.

## 7. Lý do chọn giải pháp

- **Phòng trước, kiểm sau:** mã server không gọi `malloc` lần nào. Phiên, phòng, trận đều là mảng cố định, nên nguồn rò rỉ chỉ còn là tài nguyên SQLite và socket. Kiểm tra: `grep -rn "malloc\|calloc" server/src` không ra kết quả nào.
- **AddressSanitizer thay vì Valgrind:** chương trình chậm khoảng 2 lần thay vì hàng chục lần, nên server vẫn giữ được 60 Hz khi kiểm tra; bắt được cả tràn mảng trên stack và biến toàn cục.
- **Chỉ bật khi kiểm tra:** bản phát hành dùng `-O2`, không tốn thêm bộ nhớ.

## 8. Xử lý ngoại lệ và lỗi

| Nguy cơ | Cách phòng |
|---|---|
| Client khai `length` rất lớn | Chặn ở 65536 trước khi chép |
| Payload ngắn hơn cấu trúc | So `length` với `sizeof` trước `memcpy` |
| Chuỗi không có ký tự kết thúc | `util_copy_str` luôn đặt `'\0'`; tên phòng kiểm tra bằng `strnlen` |
| Lệnh SQLite không giải phóng | Mỗi `prepare` thành công đều đi tới `finalize` |
| Phiên bị xoá khi đang xử lý frame của nó | Đặt `s = NULL` và thoát vòng lặp |
| Lỗi giữa lúc khởi động | Thoát mã 1; hệ điều hành thu hồi tài nguyên |

**Giới hạn:** AddressSanitizer chỉ phát hiện lỗi trên đoạn mã **đã chạy qua**. "Không báo lỗi" nghĩa là sạch trên các kịch bản đã thử, không phải chứng minh tuyệt đối. Phần Java không thuộc phạm vi này vì có bộ dọn rác.
