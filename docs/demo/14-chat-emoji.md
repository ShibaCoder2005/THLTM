# 14. Chat (TCP) và biểu cảm nhanh (UDP)

| Điểm | Phụ trách | Tệp chính |
|---|---|---|
| 1,0 | Nguyễn Thiện Nam | `server/src/main.c`, `auth.c`, `game_session.c`, `client/src/net/*.java` |

**Một câu tóm tắt:** chat đi qua TCP vì không được mất chữ; biểu cảm trong trận đi qua UDP vì cần nhanh và mất một cái cũng không sao.

## 1. Môi trường demo

- Server: WSL (Ubuntu), chạy `cd server && ./run.sh --db /tmp/demo.db`.
- Client: Windows (`build.bat` rồi `run.bat`) hoặc WSL (`./build.sh && ./run.sh`), JDK 17 trở lên. Ô **Server IP** nhập địa chỉ `run.sh` in ra.
- Công cụ chứng minh: chạy tại thư mục gốc dự án trong WSL, ở cửa sổ thứ hai. Cách cài xem [chuẩn bị chung](README.md#chuẩn-bị-chung-làm-trước-buổi-demo).
- Mở 2 client (client thứ 3 để chứng minh chat phòng không lọt ra sảnh).

## 2. Kịch bản demo

| Bước | Thao tác | Kết quả cần chỉ ra |
|---|---|---|
| 1 | Client 1 và 2 ở sảnh, client 1 gõ chat rồi Enter | Cả hai thấy tin, đúng tên người gửi |
| 2 | Client 3 đăng nhập sau | Vẫn thấy các tin cũ (tối đa 30 tin gần nhất) |
| 3 | Client 1 và 2 vào một phòng, chat trong phòng | Chỉ hai người trong phòng thấy, client 3 ở sảnh không thấy |
| 4 | Vào trận, bấm `1` `2` `3` `4` | Bong bóng `(YAY!)`, `(AW...)`, `(THANKS~)`, `(HAHAHA)` trên đầu nhân vật ở cả hai màn hình, tự tắt sau 2 giây |

![Emote trên đầu hai nhân vật](images/05-arena.png)

## 3. Chứng minh phần không thấy trên giao diện

**Hai giao thức khác nhau cho hai tính năng.** Bắt gói khi chat và khi bấm emote:

```bash
sudo tcpdump -i any -nn -X 'tcp port 5500 or (udp port 5501 and udp[9] = 0x45)'
```

`udp[9]` là byte opcode (8 byte header UDP + byte thứ hai của gói); `0x45` là `EMOTE`. Trong Wireshark: `tcp.payload[1:1] == 35` cho chat, `udp.payload[1:1] == 45` cho emote.

**Kết quả thật của `python3 tests/demo_packets.py 14`** (có thử giả tên người gửi):

```text
--- 1. A chat o sanh, co tinh gia ten 'admin'
  A   C->S 0x35 CHAT_MSG         len=290
        aa 35 00 02 00 00 01 22 | 61 64 6d 69 6e 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 ...
      => B nhan duoc:  a_9f38: Xin chao tu sanh 9f38
  [DAT] server ghi de bang ten that cua phien

--- 2. A gui 35 tin; C dang nhap sau chi nhan lai 30 tin moi nhat
  [DAT] nhan 30 tin: 'tin 6' ... 'tin 35'

--- 3. Chat trong phong khong lot ra sanh
  A   C->S 0x35 CHAT_MSG         len=290
        aa 35 00 28 00 00 01 22 | 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 ...
  B   S->C 0x35 CHAT_MSG         st=0(OK) len=290
        aa 35 00 2b 00 00 01 22 | 61 5f 39 66 33 38 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 ...
      => B trong phong nhan duoc:  a_9f38: bi mat trong phong
  [DAT] C o sanh khong nhan duoc gi

--- 4. Emote qua UDP: P1 gui ma 1, P2 thay trong snapshot
  A   C->S 0x45 EMOTE            len=1
        55 45 00 01 1d 7a 9b 54 | 01
  [DAT] snapshot gui cho P2 co emote_id = 1 cua P1

--- 5. Ma emote khong hop le (9) bi bo qua
  A   C->S 0x45 EMOTE            len=1
        55 45 00 21 1d 7a 9b 54 | 09
  [DAT] emote van la 1
      => emote tu tat o tick 300 (bat o tick ~31; dem 120 tick, dung lai trong luc dem nguoc)
```

## 4. Mã nguồn tương ứng

| Chức năng | Vị trí |
|---|---|
| Xử lý chat trên server | [`main.c:310`](../../server/src/main.c#L310) `handle_chat_msg()` |
| Lưu và phát lại 30 tin | [`auth.c:179`](../../server/src/auth.c#L179) `lobby_chat_push()`, [`auth.c:193`](../../server/src/auth.c#L193) `lobby_chat_replay()` |
| Đóng gói chat 290 byte | [`PacketCodec.java:255`](../../client/src/net/PacketCodec.java#L255) `encodeChatMsg()` |
| Gửi emote | [`UdpClient.java:108`](../../client/src/net/UdpClient.java#L108) `queueEmote()` |
| Nhận emote trên server | [`game_session.c:230`](../../server/src/game_session.c#L230) `apply_emote()` |
| Vẽ bong bóng | [`Fighter.java:444`](../../client/src/entity/Fighter.java#L444) `drawEmoteBox()` |

[`main.c:310`](../../server/src/main.c#L310-L349)

```c
static void handle_chat_msg(server_ctx_t *ctx, client_session_t *s,
                            const uint8_t *payload, uint32_t len) {
    tcp_chat_msg_t msg;
    uint16_t mlen;
    room_t *r;

    if (len != sizeof(tcp_chat_msg_t)) {
        queue_to_session(ctx, s, OP_TCP_CHAT_MSG, STATUS_ERR_INVALID, NULL, 0);
        return;
    }
    memcpy(&msg, payload, sizeof(msg));
    /* Chống giả mạo tên người gửi */
    util_copy_str(msg.sender, sizeof(msg.sender), s->username);
    mlen = ntohs(msg.msg_len);
    if (mlen > MAX_CHAT_MSG_LEN) {
        mlen = (uint16_t)MAX_CHAT_MSG_LEN;
    }
    msg.msg_len = htons(mlen);
    if (mlen < MAX_CHAT_MSG_LEN) {
        memset(msg.text + mlen, 0, MAX_CHAT_MSG_LEN - mlen);
    }

    r = room_find_by_user(&ctx->rm, s->user_id);
    if (r != NULL) {
        /* Chat trong phòng: chỉ gửi cho 2 thành viên phòng */
        send_to_room(ctx, r, OP_TCP_CHAT_MSG, &msg, sizeof(msg));
        return;
    }

    if (s->state == SESS_IN_LOBBY) {
        size_t i;
        lobby_chat_push(&ctx->sm.lobby_chat, &msg);
        for (i = 0; i < MAX_ONLINE_USERS; i++) {
            client_session_t *dst = &ctx->sm.slots[i];
            if (dst->active && dst->state == SESS_IN_LOBBY) {
                queue_to_session(ctx, dst, OP_TCP_CHAT_MSG, STATUS_OK, &msg, sizeof(msg));
            }
        }
    }
}
```

[`UdpClient.java:108`](../../client/src/net/UdpClient.java#L108-L113)

```java
public synchronized void queueEmote(int emoteId) {
    if (emoteId >= Protocol.EMOTE_YAY && emoteId <= Protocol.EMOTE_HAHAHA) {
        pendingEmote = emoteId;
        sendRaw(PacketCodec.encodeUdpEmote(nextSeq(), sessionToken, emoteId));
    }
}
```

## 5. Luồng xử lý và logic

```text
 CHAT   client ── CHAT_MSG (0x35: tên 32 │ độ dài 2 │ chữ 256) ──TCP──▶ server
                      ghi đè tên bằng tên của phiên ─▶ cắt độ dài về 256
                      ├─ đang ở phòng ─▶ gửi 2 người trong phòng
                      └─ đang ở sảnh  ─▶ lưu vòng đệm 30 tin ─▶ gửi mọi người ở sảnh

 EMOTE  phím 1..4 ── EMOTE (0x45, 1 byte) ──UDP──▶ server bật emote 120 tick
                  └─ kèm thêm trong INPUT kế tiếp (phòng khi gói trên mất)
        server ── SNAPSHOT mang emote_id ──▶ cả hai client cùng vẽ
```

Vòng đệm: ghi vào vị trí `head` rồi tiến 1; đủ 30 tin thì tin cũ nhất bị ghi đè.

## 6. Triển khai và phối hợp giữa các thành phần

- Một opcode chat cho cả sảnh và phòng: server tự biết người gửi đang ở đâu, client không phải khai.
- Emote không có gói trả về riêng: nó đi nhờ trong snapshot, vốn đã gửi 60 lần/giây.
- Client dựa vào màn hình hiện tại để đưa tin vào khung chat sảnh hoặc phòng.

## 7. Lý do chọn giải pháp

| | Chat | Emote |
|---|---|---|
| Mất tin | Không chấp nhận được | Chấp nhận được |
| Thứ tự | Phải đúng | Không quan trọng |
| Độ trễ | Vài trăm ms vẫn ổn | Cần tức thì |
| Chọn | **TCP** | **UDP** |

- **Gói chat cố định 290 byte:** đơn giản, kiểm tra độ dài một lần. Đánh đổi: tin ngắn vẫn tốn 290 byte.
- **Vòng đệm trong RAM thay vì CSDL:** lịch sử sảnh chỉ để người mới bắt nhịp, không cần lưu lâu; bộ nhớ cố định.

## 8. Xử lý ngoại lệ và lỗi

| Tình huống | Cách xử lý |
|---|---|
| Giả tên người gửi | Server ghi đè bằng tên của phiên |
| Tin rỗng | Client không gửi |
| Tin dài hơn 256 byte | Bị cắt; server cắt lại lần nữa, không tin client |
| Gói chat sai độ dài | `ERR_INVALID`, không phát cho ai |
| Mã emote ngoài 1 đến 4 | Bỏ qua |
| Emote gửi trong lúc đếm ngược | Hiện ngay; thời gian 2 giây chỉ bắt đầu trừ khi trận chạy |
| Người nhận mạng chậm, bộ đệm gửi đầy | Bỏ tin cho riêng người đó, không ảnh hưởng người khác |

**Giới hạn:** chưa có chống spam và lọc từ. Tin sảnh mất khi khởi động lại server.
