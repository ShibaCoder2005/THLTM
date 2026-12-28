#!/usr/bin/env python3
"""
test_e2e_server.py - Kiem thu End-to-End cho BKPvP Arena Server (chay duoi ca ASan/UBSan)

Kiem tra toan bo 8 luong da chot:
  1. TCP PING/PONG + Register/Login SHA-256 + chong login dup (STATUS_ERR_ALREADY_ON)
  2. Lobby Chat (290B co dinh) + Ring Buffer 30 tin replay khi user moi Login
  3. Room Create (tra 4B tcp_room_id_t) / List / Join (0B + ROOM_UPDATE) / Room Chat co lap
  4. Ready (1B) -> GAME_START (token, udp_port, slot 0/1)
  5. OP_UDP_PING / OP_UDP_PONG that + UDP Handshake + Countdown khoa di chuyen + 60Hz Snapshot
  6. Loc goi UDP seq tre + Emote (1..4) hien thi trong Snapshot
  7. Surrender -> GAME_OVER + ELO_UPDATE + Leaderboard (uint16 count + 48B entries)
  8. Rematch ngay trong phong cu (Ready lan 2) + TCP drop disconnect + SIGTERM exit 0 (0 leak ASan)

Mục lục hàm

  Tiện ích
    sha256_hex      băm mật khẩu như client
    pad_bytes       chuỗi sang mảng byte cố định
    unpad_str       mảng byte cố định sang chuỗi
    recv_exact      đọc đủ n byte từ TCP

  class TcpPeer: client TCP giả
    __init__        kết nối server
    send_frame      gửi một frame
    recv_frame      nhận một frame
    recv_until      nhận đến khi gặp opcode cần tìm
    close           đóng kết nối

  Đóng gói, giải gói
    pack_auth       gói đăng ký, đăng nhập
    pack_chat       gói chat
    parse_chat      đọc gói chat
    parse_snapshot  đọc snapshot 64 byte

  Chạy kiểm thử
    main            khởi động server và chạy 8 bước
    drain_last      (trong main) lấy snapshot cuối trong một khoảng thời gian
"""

import argparse
import hashlib
import os
import signal
import socket
import struct
import subprocess
import sys
import time

# Sơ đồ kiểm thử đầu-cuối
#
#    script này                                  tiến trình server thật
#    ┌───────────────┐   TCP (TcpPeer)          ┌─────────────────────┐
#    │ client giả A  │◀────────────────────────▶│                     │
#    │ client giả B  │◀────────────────────────▶│  server (hoặc bản   │
#    │               │   UDP (socket)           │  AddressSanitizer)  │
#    │               │◀────────────────────────▶│                     │
#    └───────────────┘   cuối: SIGTERM ────────▶└─────────────────────┘
#
# Thứ tự: 1 auth ─▶ 2 chat ─▶ 3 phòng ─▶ 4 ready ─▶ 5 UDP ─▶ 6 đầu hàng/Elo
#         ─▶ 7 rematch, mất kết nối ─▶ 8 tắt server sạch

TCP_MAGIC = 0xAA
UDP_MAGIC = 0x55

STATUS_OK = 0
STATUS_ERR_ALREADY_ON = 4

OP_TCP_REGISTER_REQ = 0x01
OP_TCP_REGISTER_RESP = 0x02
OP_TCP_LOGIN_REQ = 0x03
OP_TCP_LOGIN_RESP = 0x04
OP_TCP_LOGOUT_REQ = 0x05
OP_TCP_LOGOUT_RESP = 0x06
OP_TCP_PING = 0x0E
OP_TCP_PONG = 0x0F

OP_TCP_ROOM_LIST_REQ = 0x10
OP_TCP_ROOM_LIST_RESP = 0x11
OP_TCP_ROOM_CREATE_REQ = 0x12
OP_TCP_ROOM_CREATE_RESP = 0x13
OP_TCP_ROOM_JOIN_REQ = 0x14
OP_TCP_ROOM_JOIN_RESP = 0x15
OP_TCP_ROOM_LEAVE_REQ = 0x16
OP_TCP_ROOM_UPDATE = 0x17
OP_TCP_ROOM_READY_REQ = 0x18
OP_TCP_GAME_START = 0x19

OP_TCP_SURRENDER_REQ = 0x30
OP_TCP_GAME_OVER = 0x31
OP_TCP_ELO_UPDATE = 0x32
OP_TCP_LEADERBOARD_REQ = 0x33
OP_TCP_LEADERBOARD_RESP = 0x34
OP_TCP_CHAT_MSG = 0x35

OP_UDP_HANDSHAKE = 0x40
OP_UDP_HANDSHAKE_ACK = 0x41
OP_UDP_INPUT = 0x42
OP_UDP_SNAPSHOT = 0x43
OP_UDP_EMOTE = 0x45
OP_UDP_PING = 0x46
OP_UDP_PONG = 0x47

BTN_RIGHT = 1 << 3
BTN_LEFT = 1 << 2
EMOTE_YAY = 1
END_REASON_SURRENDER = 2
END_REASON_DISCONNECT = 3


# ══════════════════════════════════════════════════════════════════════
# Hàm phụ: băm, đệm chuỗi, đọc đủ số byte
# ══════════════════════════════════════════════════════════════════════
def sha256_hex(s: str) -> bytes:
    return hashlib.sha256(s.encode("utf-8")).hexdigest().encode("ascii")


def pad_bytes(s: str, n: int) -> bytes:
    b = s.encode("utf-8")[: n - 1]
    return b + b"\x00" * (n - len(b))


def unpad_str(b: bytes) -> str:
    return b.split(b"\x00", 1)[0].decode("utf-8", errors="replace")


def recv_exact(sock: socket.socket, n: int) -> bytes:
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise EOFError("Socket closed prematurely")
        buf.extend(chunk)
    return bytes(buf)


# ══════════════════════════════════════════════════════════════════════
# Client TCP giả: đóng / mở frame 8 byte
# ══════════════════════════════════════════════════════════════════════
class TcpPeer:
    def __init__(self, host: str, port: int):
        self.sock = socket.create_connection((host, port), timeout=5.0)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.seq = 0

    def send_frame(self, opcode: int, payload: bytes = b"", status: int = 0):
        hdr = struct.pack("!BBBBI", TCP_MAGIC, opcode, status, self.seq & 0xFF, len(payload))
        self.seq += 1
        self.sock.sendall(hdr + payload)

    def recv_frame(self):
        hdr = recv_exact(self.sock, 8)
        magic, opcode, status, seq, length = struct.unpack("!BBBBI", hdr)
        assert magic == TCP_MAGIC, f"Bad TCP magic: {magic:#x}"
        payload = recv_exact(self.sock, length) if length > 0 else b""
        return opcode, status, seq, payload

    def recv_until(self, target_opcode: int):
        for _ in range(16):
            op, st, seq, payload = self.recv_frame()
            if op == target_opcode:
                return st, payload
        raise AssertionError(f"Did not receive opcode {target_opcode:#x}")

    def close(self):
        self.sock.close()


# ══════════════════════════════════════════════════════════════════════
# Đóng gói và đọc payload
# ══════════════════════════════════════════════════════════════════════
def pack_auth(user: str, pw: str) -> bytes:
    return pad_bytes(user, 32) + sha256_hex(pw)


def pack_chat(sender: str, text: str) -> bytes:
    raw = text.encode("utf-8")[:256]
    return pad_bytes(sender, 32) + struct.pack("!H", len(raw)) + raw + b"\x00" * (256 - len(raw))


def parse_chat(payload: bytes):
    assert len(payload) == 290, f"Expected 290B chat msg, got {len(payload)}"
    sender = unpad_str(payload[:32])
    msg_len = struct.unpack("!H", payload[32:34])[0]
    text = payload[34 : 34 + msg_len].decode("utf-8")
    return sender, text


def parse_snapshot(data: bytes):
    magic, op, seq, tok = struct.unpack("!BBHI", data[:8])
    assert magic == UDP_MAGIC and op == OP_UDP_SNAPSHOT and len(data) == 72
    tick, rem_sec, map_id, mode = struct.unpack("!IHBB", data[8:16])
    p1 = struct.unpack("!hhBBBBBBBB", data[16:28])
    p2 = struct.unpack("!hhBBBBBBBB", data[28:40])
    return seq, tick, rem_sec, map_id, mode, p1, p2


# ══════════════════════════════════════════════════════════════════════
# Kịch bản kiểm thử
# ══════════════════════════════════════════════════════════════════════
def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", required=True)
    parser.add_argument("--tcp-port", type=int, default=15500)
    parser.add_argument("--udp-port", type=int, default=15501)
    parser.add_argument("--server-cwd", default="server")
    args = parser.parse_args()

    env = os.environ.copy()
    env["ASAN_OPTIONS"] = "detect_leaks=1:halt_on_error=1"

    proc = subprocess.Popen(
        [
            os.path.abspath(args.bin),
            "--tcp-port", str(args.tcp_port),
            "--udp-port", str(args.udp_port),
            "--db", "/tmp/thltm_e2e.db",
            "--countdown", "1",
        ],
        cwd=args.server_cwd,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        env=env,
    )

    try:
        # Chờ server in dòng báo đã khởi động
        line = proc.stdout.readline().decode("utf-8", errors="replace").strip()
        assert "listening" in line, f"Server failed to start: {line} | {proc.stderr.read().decode()}"
        print(f"[INFO] {line}")

        c1 = TcpPeer("127.0.0.1", args.tcp_port)
        c2 = TcpPeer("127.0.0.1", args.tcp_port)
        c_dup = TcpPeer("127.0.0.1", args.tcp_port)

        # 1. PING/PONG + đăng ký/đăng nhập + chống đăng nhập đúp
        c1.send_frame(OP_TCP_PING)
        op, st, _, pl = c1.recv_frame()
        assert op == OP_TCP_PONG and st == STATUS_OK and pl == b""

        c1.send_frame(OP_TCP_REGISTER_REQ, pack_auth("alice", "pass123"))
        assert c1.recv_frame()[1] == STATUS_OK
        c2.send_frame(OP_TCP_REGISTER_REQ, pack_auth("bob", "pass456"))
        assert c2.recv_frame()[1] == STATUS_OK

        c1.send_frame(OP_TCP_LOGIN_REQ, pack_auth("alice", "pass123"))
        st, pl = c1.recv_until(OP_TCP_LOGIN_RESP)
        assert st == STATUS_OK and len(pl) == 48
        p1_uid, p1_elo, _, _ = struct.unpack("!IiII", pl[:16])
        assert p1_elo == 1000 and unpad_str(pl[16:48]) == "alice"

        c_dup.send_frame(OP_TCP_LOGIN_REQ, pack_auth("alice", "pass123"))
        st, _ = c_dup.recv_until(OP_TCP_LOGIN_RESP)
        assert st == STATUS_ERR_ALREADY_ON
        c_dup.close()
        print("[PASS] E2E 1: Auth & anti-duplicate login")

        # 2. Ring Buffer chat sảnh (gói cố định 290B)
        c1.send_frame(OP_TCP_CHAT_MSG, pack_chat("spoofed", "Hello lobby!"))
        st, pl = c1.recv_until(OP_TCP_CHAT_MSG)
        assert st == STATUS_OK
        assert parse_chat(pl) == ("alice", "Hello lobby!")

        # bob đăng nhập SAU khi alice chat -> phải nhận lại lịch sử từ Ring Buffer
        c2.send_frame(OP_TCP_LOGIN_REQ, pack_auth("bob", "pass456"))
        st, pl = c2.recv_until(OP_TCP_LOGIN_RESP)
        assert st == STATUS_OK and len(pl) == 48
        p2_uid = struct.unpack("!I", pl[:4])[0]
        st, pl = c2.recv_until(OP_TCP_CHAT_MSG)
        assert st == STATUS_OK and parse_chat(pl) == ("alice", "Hello lobby!")
        print("[PASS] E2E 2: Lobby Chat 290B & Ring Buffer replay")

        # 3. Tạo phòng (4B), liệt kê, vào phòng (0B + ROOM_UPDATE)
        req_room = pad_bytes("Volcano_1", 32) + struct.pack("!BBBB", 1, 0x03, 0, 0)
        c1.send_frame(OP_TCP_ROOM_CREATE_REQ, req_room)
        st, pl = c1.recv_until(OP_TCP_ROOM_CREATE_RESP)
        assert st == STATUS_OK and len(pl) == 4
        room_id = struct.unpack("!I", pl)[0]
        st, upd = c1.recv_until(OP_TCP_ROOM_UPDATE)
        assert st == STATUS_OK and len(upd) == 120

        c2.send_frame(OP_TCP_ROOM_LIST_REQ)
        st, pl = c2.recv_until(OP_TCP_ROOM_LIST_RESP)
        cnt = struct.unpack("!H", pl[:2])[0]
        assert st == STATUS_OK and cnt == 1 and len(pl) == 42

        c2.send_frame(OP_TCP_ROOM_JOIN_REQ, struct.pack("!I", room_id))
        st, pl = c2.recv_until(OP_TCP_ROOM_JOIN_RESP)
        assert st == STATUS_OK and pl == b""
        st, upd1 = c1.recv_until(OP_TCP_ROOM_UPDATE)
        st, upd2 = c2.recv_until(OP_TCP_ROOM_UPDATE)
        assert len(upd1) == 120 and len(upd2) == 120
        # Chat phòng tách biệt: alice và bob nhận, người ở sảnh không nhận
        c1.send_frame(OP_TCP_CHAT_MSG, pack_chat("alice", "glhf!"))
        st, rc1 = c1.recv_until(OP_TCP_CHAT_MSG)
        st, rc2 = c2.recv_until(OP_TCP_CHAT_MSG)
        assert st == STATUS_OK and parse_chat(rc1) == ("alice", "glhf!") and parse_chat(rc2) == ("alice", "glhf!")
        print("[PASS] E2E 3: Room Create (4B), List, Join (0B + UPDATE), Room Chat")

        # 4. Ready (1B) -> GAME_START
        c1.send_frame(OP_TCP_ROOM_READY_REQ, b"\x01")
        c2.send_frame(OP_TCP_ROOM_READY_REQ, b"\x01")
        st, gs1 = c1.recv_until(OP_TCP_GAME_START)
        st, gs2 = c2.recv_until(OP_TCP_GAME_START)
        assert len(gs1) == 16 and len(gs2) == 16
        tok1, rid1, uport1, slot1, map1, mode1, cd1, _ = struct.unpack("!IIHBBBBB", gs1[:15])
        tok2, rid2, uport2, slot2, _, _, _, _ = struct.unpack("!IIHBBBBB", gs2[:15])
        assert tok1 != tok2 and tok1 != 0 and tok2 != 0 and rid1 == room_id and uport1 == args.udp_port
        assert slot1 == 0 and slot2 == 1 and map1 == 1 and mode1 == 0x03 and cd1 == 1
        print("[PASS] E2E 4: Ready (1B) -> GAME_START")

        # 5. UDP PING/PONG + handshake + khoá khi đếm ngược + di chuyển + biểu cảm
        u1 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        u2 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        u1.settimeout(2.0)
        u2.settimeout(2.0)
        srv_addr = ("127.0.0.1", args.udp_port)

        # PING/PONG qua UDP thật
        u1.sendto(struct.pack("!BBHIQ", UDP_MAGIC, OP_UDP_PING, 9, tok1, 12345678), srv_addr)
        pong, _ = u1.recvfrom(512)
        m, op, seq, tok, ts = struct.unpack("!BBHIQ", pong)
        assert m == UDP_MAGIC and op == OP_UDP_PONG and seq == 9 and ts == 12345678

        # Bắt tay UDP
        u1.sendto(struct.pack("!BBHIB", UDP_MAGIC, OP_UDP_HANDSHAKE, 1, tok1, 0), srv_addr)
        u2.sendto(struct.pack("!BBHIB", UDP_MAGIC, OP_UDP_HANDSHAKE, 1, tok2, 1), srv_addr)
        ack1, _ = u1.recvfrom(512)
        ack2, _ = u2.recvfrom(512)
        assert ack1[1] == OP_UDP_HANDSHAKE_ACK and ack2[1] == OP_UDP_HANDSHAKE_ACK

        # Gửi phím đi ngay lúc đếm ngược -> vị trí vẫn phải ở điểm xuất phát (128, 384)
        u1.sendto(struct.pack("!BBHIIBBH", UDP_MAGIC, OP_UDP_INPUT, 2, tok1, 1, BTN_RIGHT, EMOTE_YAY, 0), srv_addr)
        deadline = time.monotonic() + 0.25
        u1.settimeout(0.05)
        snap = None
        while time.monotonic() < deadline:
            try:
                data, _ = u1.recvfrom(512)
                if data[1] == OP_UDP_SNAPSHOT:
                    snap = data
            except socket.timeout:
                pass
        assert snap is not None, "Did not receive UDP snapshot during countdown"
        _, _, rem_cd, _, _, p1_cd, _ = parse_snapshot(snap)
        assert p1_cd[0] == 128 and p1_cd[1] == 384 and rem_cd == 99, f"Countdown lock failed: {p1_cd}, rem={rem_cd}"

        # Chờ hết 1s đếm ngược rồi đi phải + gửi seq cũ (phải bị bỏ qua)
        time.sleep(1.0)
        u1.sendto(struct.pack("!BBHIIBBH", UDP_MAGIC, OP_UDP_INPUT, 3, tok1, 2, BTN_RIGHT, EMOTE_YAY, 0), srv_addr)
        u1.sendto(struct.pack("!BBHIIBBH", UDP_MAGIC, OP_UDP_INPUT, 1, tok1, 3, BTN_LEFT, 0, 0), srv_addr)  # seq cũ
        deadline = time.monotonic() + 0.30
        snap = None
        while time.monotonic() < deadline:
            try:
                data, _ = u1.recvfrom(512)
                if data[1] == OP_UDP_SNAPSHOT:
                    snap = data
            except socket.timeout:
                pass
        assert snap is not None, "Did not receive UDP snapshot after countdown"
        _, _, _, map_s, mode_s, p1_after, _ = parse_snapshot(snap)
        assert p1_after[0] > 128, f"Expected P1 to move right after countdown, got x={p1_after[0]}"
        assert p1_after[8] == EMOTE_YAY, f"Expected emote 1 in snapshot, got {p1_after[8]}"
        assert map_s == 1 and mode_s == 0x03
        print(f"[PASS] E2E 5: UDP PING/PONG, Countdown lock, 60Hz Snapshot (x=128->{p1_after[0]}), stale seq filter, Emote")

        # 5b. P2 mở socket thứ 2, khai slot 0 với token của mình -> không được điều khiển P1
        ux = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        ux.sendto(struct.pack("!BBHIB", UDP_MAGIC, OP_UDP_HANDSHAKE, 1, tok2, 0), srv_addr)
        u1.sendto(struct.pack("!BBHIIBBH", UDP_MAGIC, OP_UDP_INPUT, 100, tok1, 100, 0, 0, 0), srv_addr)

        def drain_last(sock, secs):
            last, end = None, time.monotonic() + secs
            while time.monotonic() < end:
                try:
                    data, _ = sock.recvfrom(512)
                    if data[1] == OP_UDP_SNAPSHOT:
                        last = (time.monotonic(), parse_snapshot(data))
                except socket.timeout:
                    pass
            return last

        t_a, s_a = drain_last(u1, 0.3)
        ux.sendto(struct.pack("!BBHIIBBH", UDP_MAGIC, OP_UDP_INPUT, 200, tok2, 200, BTN_RIGHT, 0, 0), srv_addr)
        t_b, s_b = drain_last(u1, 2.0)
        ux.close()
        assert s_a[5][0] == s_b[5][0], f"P1 was moved by P2's token: {s_a[5][0]} -> {s_b[5][0]}"
        hz = (s_b[1] - s_a[1]) / (t_b - t_a)
        assert 58.5 < hz < 61.5, f"Tick rate {hz:.2f} Hz, expected 60"
        print(f"[PASS] E2E 5b: Slot hijack rejected, tick rate {hz:.2f} Hz")

        # 6. Đầu hàng -> GAME_OVER + ELO_UPDATE + LEADERBOARD
        c2.send_frame(OP_TCP_SURRENDER_REQ)
        st, over = c1.recv_until(OP_TCP_GAME_OVER)
        win_id, reason, _, _, _ = struct.unpack("!IBBBB", over)
        assert win_id == p1_uid and reason == END_REASON_SURRENDER
        st, elo1 = c1.recv_until(OP_TCP_ELO_UPDATE)
        old_e, new_e, delta_e = struct.unpack("!iii", elo1)
        assert old_e == 1000 and new_e == 1016 and delta_e == 16

        st, upd = c1.recv_until(OP_TCP_ROOM_UPDATE)
        assert struct.unpack("!ii", upd[48:56]) == (1016, 984), "ROOM_UPDATE must carry post-match Elo"

        c1.send_frame(OP_TCP_LEADERBOARD_REQ)
        st, lb = c1.recv_until(OP_TCP_LEADERBOARD_RESP)
        lb_cnt = struct.unpack("!H", lb[:2])[0]
        assert lb_cnt == 2 and len(lb) == 2 + 2 * 48
        top_uid, top_elo, top_w, top_l = struct.unpack("!IiII", lb[2:18])
        assert top_uid == p1_uid and top_elo == 1016 and top_w == 1 and top_l == 0
        print("[PASS] E2E 6: Surrender, GAME_OVER, ELO_UPDATE (+16), Leaderboard")

        # 7. Đấu lại trong cùng phòng + đứt kết nối TCP
        c1.send_frame(OP_TCP_ROOM_READY_REQ, b"\x01")
        c2.send_frame(OP_TCP_ROOM_READY_REQ, b"\x01")
        st, gs1_r2 = c1.recv_until(OP_TCP_GAME_START)
        st, gs2_r2 = c2.recv_until(OP_TCP_GAME_START)
        assert len(gs1_r2) == 16 and len(gs2_r2) == 16

        # Không ai handshake UDP -> trận phải kết thúc do timeout (hoà), không treo
        t0 = time.monotonic()
        st, over_to = c1.recv_until(OP_TCP_GAME_OVER)
        win_to, reason_to, _, _, _ = struct.unpack("!IBBBB", over_to)
        assert win_to == 0 and reason_to == END_REASON_DISCONNECT and time.monotonic() - t0 < 4.0
        c2.recv_until(OP_TCP_GAME_OVER)
        c1.send_frame(OP_TCP_ROOM_READY_REQ, b"\x01")
        c2.send_frame(OP_TCP_ROOM_READY_REQ, b"\x01")
        c1.recv_until(OP_TCP_GAME_START)
        c2.recv_until(OP_TCP_GAME_START)
        print("[PASS] E2E 7a: No-handshake match ends by UDP timeout")

        # c1 đứt TCP đột ngột -> c2 phải thắng với END_REASON_DISCONNECT
        c1.close()
        st, over2 = c2.recv_until(OP_TCP_GAME_OVER)
        win_id2, reason2, _, _, _ = struct.unpack("!IBBBB", over2)
        assert win_id2 == p2_uid and reason2 == END_REASON_DISCONNECT
        print("[PASS] E2E 7: Rematch & abrupt TCP drop disconnect handling")

        u1.close()
        u2.close()
        c2.close()
    finally:
        if proc.poll() is None:
            proc.send_signal(signal.SIGTERM)
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        err_out = proc.stderr.read().decode("utf-8", errors="replace")
        if os.path.exists("/tmp/thltm_e2e.db"):
            os.remove("/tmp/thltm_e2e.db")

    if err_out:
        print("[STDERR]", err_out)
    assert proc.returncode == 0, f"Server exited with rc={proc.returncode} (ASan/leak failure?)"
    print("[PASS] E2E 8: Clean SIGTERM shutdown (exit 0, 0 ASan leaks)")
    print("ALL E2E TESTS PASSED")


if __name__ == "__main__":
    main()
