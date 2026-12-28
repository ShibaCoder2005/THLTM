#!/usr/bin/env python3
"""
demo_packets.py - Đóng vai client, in từng gói tin thô để chứng minh từng tính năng.

    Dùng:  python3 tests/demo_packets.py <mục> [--host H] [--tcp-port N] [--udp-port N]

    Mục: 1..12, 14, 15, 16  (mục 13 là giao diện, xem bằng mắt)

Server phải đang chạy (cd server && ./run.sh --db /tmp/demo.db). Script tự tạo tài khoản
tên ngẫu nhiên nên hãy dùng CSDL demo riêng, tránh lẫn vào bảng xếp hạng thật.

    C->S 0x03 LOGIN_REQ    st=0 len=96  aa 03 00 01 00 00 00 60 | 61 6c ...
     │    │                 │    │      └── 8 byte header ─────┘ └ payload
     │    └ opcode          │    └ độ dài payload
     └ hướng                └ mã trạng thái

Mục lục hàm

  In ấn
    step              in tiêu đề một bước
    note              in dòng giải thích
    check             in [DAT] hoặc [SAI], sai thì dừng
    show              in một gói tin dạng hex

  class Peer: client TCP có in gói
    __init__          kết nối server, đặt tên tài khoản
    send_frame        in rồi gửi một frame
    recv_frame        nhận một frame rồi in
    recv_until        nhận đến khi gặp opcode cần tìm
    ask               gửi yêu cầu rồi chờ trả lời
    closed_by_server  server có đóng kết nối không

  Tiện ích
    login             đăng ký và đăng nhập nhanh, không in
    room_req          gói tạo phòng
    parse_chat        đọc gói chat
    show_room         in trạng thái phòng
    snap_of           đọc snapshot thành dict

  class Player: kênh UDP của một người
    __init__          đọc GAME_START, mở socket UDP
    send              gửi một gói UDP
    buttons           gửi INPUT
    recv              nhận gói theo opcode

  class Match: một trận hai người
    __init__          tạo phòng, vào phòng, bắt đầu trận
    ready             hai bên Ready và handshake
    tick              một nhịp: nhận snapshot, gửi phím hai bên
    run               chạy n nhịp
    wait_start        chờ hết đếm ngược
    until             chạy đến khi thoả điều kiện
    over              đọc GAME_OVER
    elo               đọc ELO_UPDATE

  Kịch bản từng mục
    m1                xử lý truyền dòng
    m2                vào/ra socket
    m3                đăng ký tài khoản
    reg               (trong m3) thử một yêu cầu đăng ký
    m4                đăng nhập, phiên
    req               (trong m4) thử một yêu cầu
    m5                tạo phòng
    create            (trong m5) thử một yêu cầu tạo phòng
    m6                hiển thị và tham gia phòng
    m7                gameplay thời gian thực
    m8                cơ chế game
    hp                (trong m8) máu hiện tại của P2
    cast              (trong m8) bắn một kỹ năng và kiểm tra sát thương
    m9                màn chơi, chế độ chơi
    m10               dừng trò chơi
    case              (trong m10) thử một kiểu dừng trận
    silence, act      (trong m10) giả lập mất mạng: ngừng gửi UDP
    m11               lưu điểm, Elo
    m12               bảng xếp hạng
    m14               chat và biểu cảm
    m15               đo độ trễ
    m16               bắn dữ liệu rác
    main              đọc tham số, chạy mục được chọn
"""
import argparse
import random
import socket
import struct
import sys
import time

from test_e2e_server import (TcpPeer, pack_auth, pack_chat, pad_bytes, parse_snapshot,
                             sha256_hex, unpad_str)

STATUS = ["OK", "ERR_INVALID", "ERR_EXISTS", "ERR_AUTH", "ERR_ALREADY_ON", "ERR_UNAUTHORIZED",
          "ERR_ROOM_FULL", "ERR_NOT_FOUND", "ERR_BAD_STATE", "ERR_INTERNAL"]
OPS = {0x01: "REGISTER_REQ", 0x02: "REGISTER_RESP", 0x03: "LOGIN_REQ", 0x04: "LOGIN_RESP",
       0x05: "LOGOUT_REQ", 0x06: "LOGOUT_RESP", 0x0E: "PING", 0x0F: "PONG",
       0x10: "ROOM_LIST_REQ", 0x11: "ROOM_LIST_RESP", 0x12: "ROOM_CREATE_REQ",
       0x13: "ROOM_CREATE_RESP", 0x14: "ROOM_JOIN_REQ", 0x15: "ROOM_JOIN_RESP",
       0x16: "ROOM_LEAVE_REQ", 0x17: "ROOM_UPDATE", 0x18: "ROOM_READY_REQ", 0x19: "GAME_START",
       0x30: "SURRENDER_REQ", 0x31: "GAME_OVER", 0x32: "ELO_UPDATE", 0x33: "LEADERBOARD_REQ",
       0x34: "LEADERBOARD_RESP", 0x35: "CHAT_MSG",
       0x40: "HANDSHAKE", 0x41: "HANDSHAKE_ACK", 0x42: "INPUT", 0x43: "SNAPSHOT",
       0x45: "EMOTE", 0x46: "UDP_PING", 0x47: "UDP_PONG"}
END = ["KO", "TIMEOUT (het gio)", "SURRENDER (dau hang)", "DISCONNECT (mat ket noi)"]
UP, DOWN, LEFT, RIGHT, ATTACK, FIRE, PLASMA, BLOCK = (1 << i for i in range(8))

ARGS = None
TAG = "%04x" % random.randrange(65536)   # hậu tố để tên không trùng giữa các lần chạy


# ══════════════════════════════════════════════════════════════════════
# In ấn
# ══════════════════════════════════════════════════════════════════════
def step(text):
    print(f"\n--- {text}")


def note(text):
    print(f"      => {text}")


def check(ok, text):
    print(f"  [{'DAT' if ok else 'SAI'}] {text}")
    if not ok:
        sys.exit(1)


def show(who, arrow, op, st, data, header=8):
    body = data[header:]
    dots = " ..." if len(body) > 24 else ""
    status = f"st={st}({STATUS[st]}) " if st is not None else ""
    print(f"  {who:<4}{arrow} 0x{op:02x} {OPS.get(op, '?'):<16} {status}len={len(body)}")
    print(f"        {data[:header].hex(' ')} | {body[:24].hex(' ')}{dots}")


# ══════════════════════════════════════════════════════════════════════
# Client TCP có in gói
# ══════════════════════════════════════════════════════════════════════
class Peer(TcpPeer):
    def __init__(self, name="A"):
        super().__init__(ARGS.host, ARGS.tcp_port)
        self.name, self.quiet, self.uid = name, False, 0
        self.user = f"{name.lower()}_{TAG}"

    def send_frame(self, opcode, payload=b"", status=0):
        if not self.quiet:
            hdr = struct.pack("!BBBBI", 0xAA, opcode, status, self.seq & 0xFF, len(payload))
            show(self.name, "C->S", opcode, None, hdr + payload)
        super().send_frame(opcode, payload, status)

    def recv_frame(self, only=None):
        """only: chỉ in gói có opcode này."""
        op, st, seq, pl = super().recv_frame()
        if not self.quiet and only in (None, op):
            show(self.name, "S->C", op, st, struct.pack("!BBBBI", 0xAA, op, st, seq, len(pl)) + pl)
        return op, st, seq, pl

    def recv_until(self, target_opcode):
        """Bỏ qua (không in) gói khác loại, ví dụ 30 tin chat sảnh phát lại sau khi đăng nhập."""
        while True:
            op, st, _, pl = self.recv_frame(only=target_opcode)
            if op == target_opcode:
                return st, pl

    def ask(self, req, payload, resp):
        self.send_frame(req, payload)
        return self.recv_until(resp)

    def closed_by_server(self, timeout=2.0):
        self.sock.settimeout(timeout)
        try:
            return self.sock.recv(1) == b""
        except ConnectionResetError:
            return True
        except socket.timeout:
            return False


def login(name):
    """Đăng ký + đăng nhập, không in gói."""
    p = Peer(name)
    p.quiet = True
    p.ask(0x01, pack_auth(p.user, "123456"), 0x02)
    st, pl = p.ask(0x03, pack_auth(p.user, "123456"), 0x04)
    if st != 0:
        sys.exit(f"Khong dang nhap duoc {p.user}: {STATUS[st]}")
    p.uid = struct.unpack("!I", pl[:4])[0]
    p.quiet = False
    return p


def room_req(name, map_id=0, mode=0):
    return struct.pack("!32sBBH", pad_bytes(name, 32), map_id, mode, 0)


def parse_chat(pl):
    n = struct.unpack("!H", pl[32:34])[0]
    return unpad_str(pl[:32]), pl[34:34 + n].decode("utf-8", errors="replace")


def show_room(pl):
    rid = struct.unpack("!I", pl[:4])[0]
    p1_ready, p2_ready = pl[38], pl[39]
    u1, u2, e1, e2 = struct.unpack("!IIii", pl[40:56])
    n1, n2 = unpad_str(pl[56:88]), unpad_str(pl[88:120])
    note(f"phong #{rid} '{unpad_str(pl[4:36])}' map={pl[36]} mode={pl[37]:#04x} | "
         f"P1={n1}(id {u1}, elo {e1}, ready {p1_ready}) | P2={n2 or '-'}(id {u2}, elo {e2}, ready {p2_ready})")


# ══════════════════════════════════════════════════════════════════════
# Trận đấu: 2 client TCP + 2 socket UDP
# ══════════════════════════════════════════════════════════════════════
class Player:
    def __init__(self, tcp, gs):
        self.tcp = tcp
        self.token, _, _, self.slot, self.map, self.mode, self.countdown, _ = struct.unpack("!IIHBBBBH", gs)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.settimeout(1.0)
        self.seq, self.silent, self.snap = 0, False, None

    def send(self, op, payload=b"", seq=None, token=None, log=False):
        if seq is None:
            seq, self.seq = self.seq, self.seq + 1
        data = struct.pack("!BBHI", 0x55, op, seq & 0xFFFF, self.token if token is None else token) + payload
        if log:
            show(self.tcp.name, "C->S", op, None, data)
        self.sock.sendto(data, (ARGS.host, ARGS.udp_port))

    def buttons(self, b=0, emote=0, seq=None, log=False):
        self.send(0x42, struct.pack("!IBBH", self.seq, b, emote, 0), seq=seq, log=log)

    def recv(self, want, log=False):
        while True:
            data, _ = self.sock.recvfrom(512)
            if data[1] == want:
                if log:
                    show(self.tcp.name, "S->C", want, None, data)
                return data


def snap_of(data):
    _, tick, rem, mp, mode, p1, p2 = parse_snapshot(data)
    projs = [struct.unpack("!BBBBhh", data[40 + 8 * i:48 + 8 * i]) for i in range(4)]
    return {"tick": tick, "rem": rem, "map": mp, "mode": mode, "p": (p1, p2), "projs": projs}


class Match:
    """x, y, hp, dir, flags, sprite, atk, cooldown, emote = chỉ số 0..8 của snap['p'][i]"""

    def __init__(self, map_id=0, mode=0, log=False, a=None, b=None):
        self.a, self.b = a or login("A"), b or login("B")
        self.a.quiet = self.b.quiet = not log
        st, pl = self.a.ask(0x12, room_req(f"demo {TAG} {random.randrange(1000)}", map_id, mode), 0x13)
        if st != 0:
            sys.exit(f"Khong tao duoc phong: {STATUS[st]}")
        self.rid = pl
        self.b.ask(0x14, self.rid, 0x15)
        self.ready()

    def ready(self, handshake=True):
        self.a.send_frame(0x18, b"\x01")
        self.b.send_frame(0x18, b"\x01")
        self.p = [Player(self.a, self.a.recv_until(0x19)[1]), Player(self.b, self.b.recv_until(0x19)[1])]
        self.a.quiet = self.b.quiet = False
        if handshake:
            for p in self.p:
                p.send(0x40, bytes([p.slot, 0, 0, 0]))
                p.recv(0x41)

    def tick(self, b1=0, b2=0, e1=0):
        """Một nhịp: nhận 1 snapshot rồi gửi INPUT của cả hai, giống client thật."""
        s = snap_of(self.p[0].recv(0x43))
        for p, b, e in ((self.p[0], b1, e1), (self.p[1], b2, 0)):
            if not p.silent:
                p.buttons(b, e)
        self.snap = s
        return s

    def run(self, n, b1=0, b2=0):
        for _ in range(n):
            self.tick(b1, b2)
        return self.snap

    def wait_start(self):
        self.run(self.p[0].countdown * 60 + 5)

    def until(self, cond, b1=0, b2=0, limit=600):
        for _ in range(limit):
            if cond(self.tick(b1, b2)):
                return self.snap
        sys.exit("  [SAI] cho qua lau khong dat dieu kien")

    def over(self, who):
        _, pl = who.recv_until(0x31)
        win, reason, h1, h2, _ = struct.unpack("!IBBBB", pl)
        name = {0: "HOA", self.a.uid: self.a.user, self.b.uid: self.b.user}.get(win, "?")
        note(f"GAME_OVER: thang = {name}, ly do = {END[reason]}, hp {h1}-{h2}")
        return win, reason

    def elo(self, who):
        old, new, delta = struct.unpack("!iii", who.recv_until(0x32)[1])
        note(f"ELO_UPDATE cua {who.user}: {old} -> {new} ({delta:+d})")
        return old, new, delta


# ══════════════════════════════════════════════════════════════════════
# Kịch bản từng mục
# ══════════════════════════════════════════════════════════════════════
def m1():
    """Xử lý truyền dòng"""
    ping = struct.pack("!BBBBI", 0xAA, 0x0E, 0, 7, 0)
    p = Peer("A")
    step("1. Goi bi CAT: gui 1 frame PING 8 byte, moi lan 1 byte, cach nhau 100 ms")
    for i in range(8):
        p.sock.sendall(ping[i:i + 1])
        print(f"  A   gui byte {i + 1}/8: {ping[i]:02x}")
        time.sleep(0.1)
    check(p.recv_frame()[0] == 0x0F, "server cho du 8 byte roi moi tra dung 1 PONG")

    step("2. Goi bi DINH: 3 frame PING trong 1 lan send() 24 byte")
    p.sock.sendall(ping * 3)
    check([p.recv_frame()[0] for _ in range(3)] == [0x0F] * 3, "server tach ra dung 3 frame, tra 3 PONG")

    step("3. Vua dinh vua cat: 1 frame ruoi, 200 ms sau moi gui nua con lai")
    p.sock.sendall(ping + ping[:4])
    p.recv_frame()
    p.sock.settimeout(0.2)
    try:
        p.sock.recv(1)
        check(False, "server tra loi khi frame chua du")
    except socket.timeout:
        note("nua frame sau nam cho trong rbuf, server chua tra loi")
    p.sock.settimeout(5)
    p.sock.sendall(ping[4:])
    check(p.recv_frame()[0] == 0x0F, "ghep du frame thu hai, tra PONG")

    for i, title, bad in ((4, "magic sai (0xAB)", b"\xab\x0e\x00\x00\x00\x00\x00\x00"),
                          (5, "length = 65537 > 65536", struct.pack("!BBBBI", 0xAA, 0x0E, 0, 0, 65537))):
        step(f"{i}. Header hong: {title}: {bad.hex(' ')}")
        q = Peer("X")
        q.sock.sendall(bad)
        check(q.closed_by_server(), "server dong ket noi nay")
    p.ask(0x0E, b"", 0x0F)
    check(True, "ket noi A khong bi anh huong")


def m2():
    """Cơ chế vào/ra socket"""
    step("1. Mot client treo giua chung (gui 4 byte roi im lang) khong chan client khac")
    slow = Peer("SLOW")
    slow.sock.sendall(b"\xaa\x0e\x00\x00")
    p = Peer("A")
    p.quiet = True
    t0 = time.monotonic()
    for _ in range(200):
        p.ask(0x0E, b"", 0x0F)
    dt = (time.monotonic() - t0) * 1000
    check(dt < 2000, f"200 lan PING/PONG xong trong {dt:.0f} ms trong khi SLOW van treo")

    step("2. Mo them ket noi den khi server het cho (toi da 64 phien)")
    alive = [slow, p]
    while len(alive) < 80:
        q = Peer("X")
        q.quiet = True
        try:
            q.ask(0x0E, b"", 0x0F)
        except (EOFError, ConnectionResetError, BrokenPipeError):
            break
        alive.append(q)
    note(f"{len(alive)} ket noi duoc phuc vu, ket noi tiep theo bi dong ngay")
    check(len(alive) <= 64, "khong vuot 64 phien (it hon 64 neu dang co client khac ket noi)")

    step("3. Tat ca ket noi cung gui PING mot luc")
    for q in alive[1:]:
        q.send_frame(0x0E)
    check(all(q.recv_frame()[0] == 0x0F for q in alive[1:]),
          f"ca {len(alive) - 1} ket noi deu nhan PONG tu mot tien trinh, mot luong")


def m3():
    """Đăng ký và quản lý tài khoản"""
    p = Peer("A")

    def reg(title, payload, want):
        step(title)
        st, _ = p.ask(0x01, payload, 0x02)
        check(st == want, f"tra ve {STATUS[st]}")

    note(f"SHA-256('123456') = {sha256_hex('123456').decode()}")
    reg(f"1. Dang ky '{p.user}' / '123456' (tren duong truyen chi co ban bam)", pack_auth(p.user, "123456"), 0)
    reg("2. Dang ky lai dung ten do", pack_auth(p.user, "khac"), 2)
    reg("3. Ten qua ngan: 'ab'", pack_auth("ab", "123456"), 1)
    reg("4. Ten co ky tu la, thu SQL injection: x'; DROP TABLE users;--", pack_auth("x'; DROP TABLE users;--", "1"), 1)
    reg("5. Gui mat khau tho, khong bam", pad_bytes(p.user + "2", 32) + pad_bytes("123456", 64), 1)
    reg("6. Payload thieu byte (95 thay vi 96)", pack_auth(p.user + "3", "123456")[:-1], 1)


def m4():
    """Đăng nhập và quản lý phiên"""
    a, b = Peer("A"), Peer("B")
    a.quiet = True
    a.ask(0x01, pack_auth(a.user, "123456"), 0x02)
    a.quiet = False

    def req(p, title, op, payload, resp, want):
        step(title)
        st, pl = p.ask(op, payload, resp)
        check(st == want, f"tra ve {STATUS[st]}")
        return pl

    cred = pack_auth(a.user, "123456")
    req(a, "1. Chua dang nhap ma xin danh sach phong", 0x10, b"", 0x10, 5)
    req(a, "2. Sai mat khau", 0x03, pack_auth(a.user, "sai"), 0x04, 3)
    req(a, "3. Ten khong ton tai (cung ma loi, khong lo ten nao co that)", 0x03, pack_auth("khongco_" + TAG, "123456"), 0x04, 3)
    pl = req(a, "4. Dang nhap dung", 0x03, cred, 0x04, 0)
    note("user_id=%d elo=%d thang=%d thua=%d ten=%s" % (*struct.unpack("!IiII", pl[:16]), unpad_str(pl[16:48])))
    req(b, "5. May B dang nhap cung tai khoan", 0x03, cred, 0x04, 4)
    req(a, "6. May A dang nhap lan nua tren phien dang mo", 0x03, cred, 0x04, 8)
    req(a, "7. May A dang xuat", 0x05, b"", 0x06, 0)
    req(b, "8. Bay gio may B dang nhap duoc", 0x03, cred, 0x04, 0)
    step("9. B tat chuong trinh (socket dong), A dang nhap lai ngay")
    b.close()
    time.sleep(0.1)
    st, _ = a.ask(0x03, cred, 0x04)
    check(st == 0, "phien cua B da duoc giai phong")


def m5():
    """Tạo phòng chơi"""
    a, b = login("A"), login("B")

    def create(p, title, payload, want):
        step(title)
        st, pl = p.ask(0x12, payload, 0x13)
        check(st == want, f"tra ve {STATUS[st]}")
        return pl

    name = f"Phong {TAG}"
    create(a, "1. Ten chi co dau cach", room_req("     "), 1)
    create(a, "2. Ten 2 ky tu", room_req("ab"), 1)
    create(a, "3. Ma ban do khong ton tai (map=9)", room_req(name, 9), 1)
    pl = create(a, "4. Tao phong hop le: map Volcano, mode 0x03 (Sudden Death + x2)", room_req(name, 1, 3), 0)
    note(f"room_id = {struct.unpack('!I', pl)[0]}")
    show_room(a.recv_until(0x17)[1])
    create(a, "5. Dang o phong ma tao them phong", room_req(name + "b"), 8)
    create(b, "6. Nguoi khac tao phong trung ten", room_req(name), 2)
    step("7. Tao den khi du 20 phong")
    made, st = [], 0
    while st == 0 and len(made) < 25:
        q = login(f"q{len(made)}")
        q.quiet = True
        st, _ = q.ask(0x12, room_req(f"{name} {len(made)}"), 0x13)
        made.append(q)
    note(f"tao them duoc {len(made) - 1} phong, phong ke tiep bi tu choi: {STATUS[st]}")
    check(st == 6, "server dung o gioi han 20 phong")


def m6():
    """Hiển thị phòng và tham gia"""
    a, b, c = login("A"), login("B"), login("C")
    a.quiet = True
    _, rid = a.ask(0x12, room_req(f"Phong {TAG}", 1, 1), 0x13)
    a.recv_until(0x17)
    a.quiet = False

    step("1. B xin danh sach phong: 2 byte so luong + 40 byte moi phong")
    _, pl = b.ask(0x10, b"", 0x11)
    for i in range(struct.unpack("!H", pl[:2])[0]):
        r = pl[2 + 40 * i:42 + 40 * i]
        note(f"#{struct.unpack('!I', r[:4])[0]} '{unpad_str(r[4:36])}' {r[36]}/2 trang thai={r[37]} map={r[38]} mode={r[39]:#04x}")

    step("2. Vao phong khong ton tai (id 999999)")
    check(b.ask(0x14, struct.pack("!I", 999999), 0x15)[0] == 7, "tra ve ERR_NOT_FOUND")
    step("3. B vao phong: B nhan JOIN_RESP, ca A va B cung nhan ROOM_UPDATE")
    check(b.ask(0x14, rid, 0x15)[0] == 0, "vao duoc phong")
    show_room(b.recv_until(0x17)[1])
    show_room(a.recv_until(0x17)[1])
    step("4. C vao phong da du 2 nguoi")
    check(c.ask(0x14, rid, 0x15)[0] == 6, "tra ve ERR_ROOM_FULL")
    step("5. Chu phong A roi di: B duoc len lam chu phong (P1)")
    a.send_frame(0x16)
    pl = b.recv_until(0x17)[1]
    show_room(pl)
    check(struct.unpack("!I", pl[40:44])[0] == b.uid, "P1 bay gio la B")
    step("6. B roi not: phong bi xoa khoi danh sach")
    b.send_frame(0x16)
    _, pl = c.ask(0x10, b"", 0x11)
    ids = [pl[2 + 40 * i:6 + 40 * i] for i in range(struct.unpack("!H", pl[:2])[0])]
    check(rid not in ids, "phong khong con trong danh sach")


def m7():
    """Gameplay online thời gian thực"""
    step("1. Hai nguoi vao phong, Ready, nhan GAME_START mang token rieng")
    m = Match(log=True)
    p1, p2 = m.p
    note(f"token P1 = {p1.token:#010x}, token P2 = {p2.token:#010x}")
    step("2. UDP handshake va 1 snapshot tho")
    p1.send(0x40, bytes([p1.slot, 0, 0, 0]), log=True)
    p1.recv(0x41, log=True)
    p1.recv(0x43, log=True)
    step("3. Trong dem nguoc: giu phim PHAI nhung nhan vat khong di")
    s = m.run(30, RIGHT)
    check(s["p"][0][0] == 128, f"P1 van o x = {s['p'][0][0]}")
    m.wait_start()
    step("4. Sau dem nguoc: di chuyen 5 px moi tick")
    m.run(4, RIGHT)
    s1 = m.snap
    s2 = m.run(20, RIGHT)
    d, t = s2["p"][0][0] - s1["p"][0][0], s2["tick"] - s1["tick"]
    check(d == 5 * t, f"tick {s1['tick']}->{s2['tick']}: x {s1['p'][0][0]}->{s2['p'][0][0]}, {d} px / {t} tick")
    step("5. Do tan so snapshot trong 2 giay")
    t0, k0 = time.monotonic(), m.tick()["tick"]
    m.run(120)
    hz = (m.snap["tick"] - k0) / (time.monotonic() - t0)
    check(58 < hz < 62, f"{hz:.2f} tick/giay")
    step("6. Goi den tre: gui INPUT(TRAI) voi seq cu hon seq moi nhat")
    x = m.run(5)["p"][0][0]
    p1.buttons(LEFT, seq=p1.seq - 20, log=True)
    s = m.run(5)
    check(s["p"][0][0] == x, f"bi bo qua, x van = {x}")
    step("7. Sticky input: bam CHEM trong dung 1 goi, bo doi 1 goi 'khong bam' di kem ngay sau")
    p1.buttons(ATTACK, log=True)
    p1.buttons(0, log=True)
    s = m.run(4)
    check(s["p"][0][4] & 2, "server van ghi nhan nhat chem (co ATTACKING bat)")
    step("8. Gui INPUT voi token bia dat")
    m.run(30)
    x = m.snap["p"][1][0]
    for i in range(10):
        p2.send(0x42, struct.pack("!IBBH", 0, LEFT, 0, 0), seq=60000 + i, token=0x12345678, log=(i == 0))
    s = m.run(5)
    check(s["p"][1][0] == x, "server bo qua, P2 khong di chuyen")
    m.a.close()
    m.b.close()


def m8():
    """Cơ chế game: kiếm, đạn, đỡ, hồi chiêu, KO"""
    m = Match()
    m.wait_start()
    hp = lambda: m.snap["p"][1][2]
    step("1. P1 di lai gan P2 (con khoang 100 px)")
    m.until(lambda s: s["p"][1][0] - s["p"][0][0] <= 100, RIGHT)
    note(f"x P1 = {m.snap['p'][0][0]}, x P2 = {m.snap['p'][1][0]}, hp P2 = {hp()}")

    def cast(title, btn, dmg):
        step(title)
        before = hp()
        m.until(lambda s: s["p"][0][7] == 0)
        m.run(2, btn)
        cd = max(m.tick()["p"][0][7] for _ in range(3))
        seen = [p for p in m.snap["projs"] if p[0]]
        for p in seen:
            note(f"dan: chu={p[1]} loai={p[2]} huong={p[3]} x={p[4]} y={p[5]}, hoi chieu = {cd}")
        m.run(60)
        check(before - hp() == dmg, f"hp P2: {before} -> {hp()} (-{before - hp()})")

    cast("2. Fireball: -6", FIRE, 6)
    cast("3. Plasma: -12", PLASMA, 12)
    step("4. P2 giu phim DO, P1 ban Plasma")
    before = hp()
    m.until(lambda s: s["p"][0][7] == 0, 0, BLOCK)
    m.run(2, PLASMA, BLOCK)
    s = m.run(60, 0, BLOCK)
    check(hp() == before and s["p"][1][4] & 4, f"co BLOCKING bat, hp P2 van = {before}")
    m.run(5)
    step("5. Hoi chieu chung 40 tick: ban Fireball roi bam Plasma ngay")
    m.until(lambda s: s["p"][0][7] == 0)
    m.run(2, FIRE)
    s = m.run(4, PLASMA)
    check(not s["projs"][1][0], f"Plasma khong ra vi con hoi chieu {s['p'][0][7]} tick")
    m.run(60)
    step("6. Lai gan roi chem kiem: -4 moi nhat, moi nhat chi trung 1 lan")
    m.run(40, RIGHT)
    note(f"x P1 = {m.snap['p'][0][0]}, x P2 = {m.snap['p'][1][0]} (bi chan, khong di xuyen nhau)")
    before = hp()
    m.run(1, ATTACK)
    m.run(40)
    check(before - hp() == 4, f"hp P2: {before} -> {hp()}")
    step("7. Chem lien tuc den khi KO")
    while True:
        try:
            m.tick(ATTACK)
            last = hp()
        except socket.timeout:
            break
        if last == 0:
            break
    win, reason = m.over(m.a)
    check(win == m.a.uid and reason == 0, "P1 thang bang KO")


def m9():
    """Màn chơi và chế độ chơi"""
    step("1. Tao tran: map 1 (Volcano), mode 0x03 = Sudden Death | Double Damage")
    m = Match(1, 3)
    m.wait_start()
    note(f"snapshot: map={m.snap['map']} mode={m.snap['mode']:#04x} con lai={m.snap['rem']} giay")
    check(m.snap["map"] == 1 and m.snap["mode"] == 3, "server gui dung map va che do")
    step("2. Dong ho 99 giay chi chay sau dem nguoc")
    r0 = m.snap["rem"]
    r1 = m.run(120)["rem"]
    check(r0 - r1 == 2, f"sau 120 tick: {r0} -> {r1} giay")
    step("3. P1 buoc vao dung nham (o cot 5, hang 7) va dung yen 3 giay")
    m.until(lambda s: s["p"][0][0] >= 5 * 64, RIGHT)
    m.until(lambda s: s["p"][0][1] >= 7 * 64, DOWN)
    t0, h0, log = m.snap["tick"], m.snap["p"][0][2], []
    for _ in range(180):
        s = m.tick()
        if s["p"][0][2] != h0:
            log.append((s["tick"] - t0, h0, s["p"][0][2]))
            h0 = s["p"][0][2]
    for t, x, y in log:
        note(f"tick +{t}: hp {x} -> {y}")
    gaps = {b[0] - a[0] for a, b in zip(log, log[1:])}
    check(gaps == {30} and s["p"][0][4] & 16, "co BURNING bat, mat 2 hp moi 30 tick (dung nham khong nhan doi)")
    step("4. Ra khoi dung nham: ngung chay")
    m.until(lambda s: s["p"][0][1] <= 6 * 64, UP)
    m.run(3)
    h = m.snap["p"][0][2]
    s = m.run(60)
    check(s["p"][0][2] == h and not s["p"][0][4] & 16, f"co BURNING tat, hp giu nguyen {h}")
    step("5. Double Damage: Fireball 6 x 2 = 12")
    m.until(lambda s: s["p"][1][0] - s["p"][0][0] <= 200, RIGHT)
    before = m.snap["p"][1][2]
    m.run(2, FIRE)
    after = m.run(60)["p"][1][2]
    check(before - after == 12, f"hp P2: {before} -> {after}")
    if ARGS.full:
        step("6. P1 ban them 1 Fireball de hon mau, roi cho het 99 giay")
        m.run(2, FIRE)
        while True:
            try:
                last = m.tick()
            except socket.timeout:
                break
            if last["rem"] == 0:
                break
        note(f"hp luc het gio: {last['p'][0][2]} - {last['p'][1][2]}")
        win, reason = m.over(m.a)
        check(win == m.a.uid and reason == 1, "het gio, nguoi con nhieu mau hon thang")
    else:
        note("them --full de cho het 99 giay va xem ket qua het gio")


def m10():
    """Dừng trò chơi"""
    def case(title, act, winner, reason, watcher="a"):
        step(title)
        m = Match()
        m.wait_start()
        t0 = time.monotonic()
        act(m)
        win, why = m.over(getattr(m, watcher))
        check(win == (getattr(m, winner).uid if winner else 0) and why == reason,
              f"dung ket qua, sau {time.monotonic() - t0:.2f} giay")
        m.a.close()
        m.b.close()

    def silence(who):
        def act(m):
            m.p[0].sock.settimeout(0.1)
            m.p[1].silent = True
            m.p[0].silent = who == "ca hai"
            end = time.monotonic() + 5
            while time.monotonic() < end:
                try:
                    m.tick()
                except socket.timeout:
                    return
        return act

    case("1. B bam ESC (SURRENDER_REQ)", lambda m: m.b.send_frame(0x30), "a", 2)
    case("2. B roi phong giua tran (ROOM_LEAVE_REQ)", lambda m: m.b.send_frame(0x16), "a", 2)
    case("3. B tat cua so: socket TCP dong", lambda m: m.b.close(), "a", 3)
    case("4. B rut day mang: TCP con mo nhung UDP im lang", silence("b"), "a", 3)
    case("5. Ca hai cung im lang", silence("ca hai"), None, 3)


def m11():
    """Lưu điểm số và thứ hạng"""
    a = b = None
    ra = rb = 1000
    for i, loser in enumerate("bba"):
        step(f"Tran {i + 1}: {'B' if loser == 'b' else 'A'} dau hang")
        if i == 0:
            m = Match()
            a, b = m.a, m.b
        else:
            m.ready()
        getattr(m, loser).send_frame(0x30)
        m.over(a)
        old, new, delta = m.elo(a)
        m.over(b)
        m.elo(b)
        exp = 1 / (1 + 10 ** ((rb - ra) / 400))
        want = round(32 * ((loser == "b") - exp))
        note(f"cong thuc: E = {exp:.4f}, 32 x ({int(loser == 'b')} - {exp:.4f}) = {want:+d}")
        check(delta == want, "khop cong thuc Elo")
        ra, rb = new, rb - delta
    print(f"\nDoi chieu CSDL:\n  sqlite3 /tmp/demo.db \"SELECT id,username,elo_rating,wins,losses FROM users "
          f"WHERE username IN ('{a.user}','{b.user}');\"\n"
          f"  sqlite3 /tmp/demo.db \"SELECT * FROM matches ORDER BY id DESC LIMIT 3;\"")


def m12():
    """Bảng xếp hạng"""
    step("1. Chua dang nhap ma xin bang xep hang")
    p = Peer("X")
    check(p.ask(0x33, b"", 0x33)[0] == 5, "tra ve ERR_UNAUTHORIZED")
    step("2. Mot tran dau de co nguoi hon diem")
    m = Match()
    m.b.send_frame(0x30)
    m.elo(m.a)
    step("3. Xin bang xep hang: 2 byte so dong + 48 byte moi dong")
    _, pl = m.a.ask(0x33, b"", 0x34)
    n = struct.unpack("!H", pl[:2])[0]
    rows = []
    for i in range(n):
        r = pl[2 + 48 * i:50 + 48 * i]
        uid, elo, w, l = struct.unpack("!IiII", r[:16])
        rows.append((elo, w))
        print(f"      #{i + 1:<3}{unpad_str(r[16:48]):<22} elo={elo:<5} W/L={w}/{l}  (id {uid})")
    check(n <= 10 and rows == sorted(rows, reverse=True), f"{n} dong (toi da 10), giam dan theo Elo roi so tran thang")


def m14():
    """Chat TCP và Emoji UDP"""
    a, b = login("A"), login("B")

    step("1. A chat o sanh, co tinh gia ten 'admin'")
    b.quiet = True
    text = f"Xin chao tu sanh {TAG}"
    a.send_frame(0x35, pack_chat("admin", text))
    while True:
        who, got = parse_chat(b.recv_until(0x35)[1])
        if got == text:
            break
    note(f"B nhan duoc:  {who}: {got}")
    check(who == a.user, "server ghi de bang ten that cua phien")
    step("2. A gui 35 tin; C dang nhap sau chi nhan lai 30 tin moi nhat")
    a.quiet = True
    for i in range(35):
        a.send_frame(0x35, pack_chat("", f"tin {i + 1}"))
    time.sleep(0.2)
    c = login("C")
    c.quiet = True
    c.sock.settimeout(0.5)
    texts = []
    try:
        while True:
            texts.append(parse_chat(c.recv_until(0x35)[1])[1])
    except socket.timeout:
        pass
    c.sock.settimeout(5)
    check(texts == [f"tin {i}" for i in range(6, 36)], f"nhan {len(texts)} tin: '{texts[0]}' ... '{texts[-1]}'")
    step("3. Chat trong phong khong lot ra sanh")
    a.quiet = b.quiet = True
    m = Match(a=a, b=b)
    a.send_frame(0x35, pack_chat("", "bi mat trong phong"))
    note("B trong phong nhan duoc:  %s: %s" % parse_chat(b.recv_until(0x35)[1]))
    c.sock.settimeout(0.5)
    try:
        c.recv_until(0x35)
        check(False, "C o sanh nhan duoc tin trong phong")
    except socket.timeout:
        check(True, "C o sanh khong nhan duoc gi")
    step("4. Emote qua UDP: P1 gui ma 1, P2 thay trong snapshot")
    m.p[0].send(0x45, b"\x01", log=True)
    m.until(lambda s: s["p"][0][8] == 1, limit=120)
    t0 = m.snap["tick"]
    seen = [snap_of(m.p[1].recv(0x43))["p"][0][8] for _ in range(t0)]
    check(1 in seen, "snapshot gui cho P2 co emote_id = 1 cua P1")
    step("5. Ma emote khong hop le (9) bi bo qua")
    m.p[0].send(0x45, b"\x09", log=True)
    m.run(20)
    check(m.snap["p"][0][8] == 1, "emote van la 1")
    m.wait_start()
    s = m.until(lambda s: s["p"][0][8] == 0)
    note(f"emote tu tat o tick {s['tick']} (bat o tick ~{t0}; dem 120 tick, dung lai trong luc dem nguoc)")


def m15():
    """Hiển thị độ trễ mạng"""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(1.0)
    rtts = []
    for seq in range(5):
        now = int(time.monotonic() * 1000)
        pkt = struct.pack("!BBHIQ", 0x55, 0x46, seq, 0, now)
        t0 = time.perf_counter()
        sock.sendto(pkt, (ARGS.host, ARGS.udp_port))
        data, _ = sock.recvfrom(512)
        rtts.append((time.perf_counter() - t0) * 1000)
        show("A", "C->S", 0x46, None, pkt)
        show("A", "S->C", 0x47, None, data)
        check(data[1] == 0x47 and data[2:] == pkt[2:], f"PONG tra nguyen seq, token, timestamp; RTT = {rtts[-1]:.3f} ms")
        time.sleep(0.2)
    print("\nDo nhieu mau:  python3 tests/test_ping_jitter.py --host", ARGS.host, "--port", ARGS.udp_port)


def m16():
    """Bắn dữ liệu rác vào server bản AddressSanitizer"""
    rng = random.Random(16)
    step("1. 300 ket noi TCP gui byte ngau nhien roi dut dot ngot")
    for _ in range(300):
        s = socket.create_connection((ARGS.host, ARGS.tcp_port), timeout=5)
        s.sendall(rng.choice([b"", b"\xaa"]) + rng.randbytes(rng.randrange(1, 400)))
        s.close()
    step("2. 2000 frame dung header nhung opcode, do dai va noi dung ngau nhien (da dang nhap)")
    p = login("F")
    p.quiet = True
    for i in range(2000):
        n = rng.choice([0, 1, 4, 36, 96, 290, rng.randrange(600)])
        p.send_frame(rng.choice([0x10, 0x12, 0x14, 0x16, 0x18, 0x30, 0x33, 0x35, rng.randrange(256)]), rng.randbytes(n))
        if i % 100 == 99:
            p.sock.setblocking(False)
            try:
                while p.sock.recv(65536):
                    pass
            except BlockingIOError:
                pass
            p.sock.settimeout(5)
    p.close()
    step("3. 5000 goi UDP ngau nhien")
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    for i in range(5000):
        u.sendto(b"\x55" + bytes([rng.randrange(0x3E, 0x49)]) + rng.randbytes(rng.randrange(0, 90)),
                 (ARGS.host, ARGS.udp_port))
        if i % 200 == 199:
            time.sleep(0.01)
    step("4. Choi tron 1 tran sau khi bi ban rac")
    m = Match()
    m.wait_start()
    m.run(30, RIGHT, LEFT | FIRE)
    m.b.send_frame(0x30)
    check(m.over(m.a)[1] == 2, "server van chay dung; bam Ctrl+C o cua so server de xem bao cao ro ri")


def main():
    global ARGS
    todo = {k[1:]: f for k, f in globals().items() if k[0] == "m" and k[1:].isdigit()}
    ap = argparse.ArgumentParser(description="In goi tin tho de chung minh tung tinh nang")
    ap.add_argument("muc", choices=list(todo), help="so thu tu tinh nang (13 xem bang giao dien)")
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--tcp-port", type=int, default=5500)
    ap.add_argument("--udp-port", type=int, default=5501)
    ap.add_argument("--full", action="store_true", help="muc 9: cho het 99 giay")
    ARGS = ap.parse_args()
    print(f"===== MUC {ARGS.muc}: {todo[ARGS.muc].__doc__} =====")
    try:
        todo[ARGS.muc]()
    except ConnectionRefusedError:
        sys.exit(f"Khong ket noi duoc {ARGS.host}:{ARGS.tcp_port}. Server da chay chua?")
    print(f"\nMUC {ARGS.muc}: TAT CA DAT")


if __name__ == "__main__":
    main()
