#!/usr/bin/env python3
"""Kiểm thử chế độ Khán giả thời gian thực 1-N (B1) trên server thật (ASan)."""

import hashlib
import os
import signal
import socket
import struct
import subprocess
import tempfile
import time

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SERVER_BIN = os.path.join(REPO_ROOT, "server", "server")

TCP_PORT = 15900
UDP_PORT = 15901
DISC_PORT = 15902


def recv_exact(sock, n):
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise RuntimeError("EOF from server")
        buf.extend(chunk)
    return bytes(buf)


def tcp_send(sock, opcode, payload=b"", seq=0):
    sock.sendall(struct.pack("!BBBBI", 0xAA, opcode, 0, seq & 0xFF, len(payload)) + payload)


def tcp_recv(sock):
    hdr = recv_exact(sock, 8)
    magic, op, st, seq, length = struct.unpack("!BBBBI", hdr)
    assert magic == 0xAA
    pl = recv_exact(sock, length) if length > 0 else b""
    return op, st, seq, pl


def tcp_recv_until(sock, target_op, max_msgs=10):
    seen = []
    for _ in range(max_msgs):
        op, st, seq, pl = tcp_recv(sock)
        seen.append(op)
        if op == target_op:
            return st, pl, seen
    raise AssertionError(f"did not see {target_op:#x}, seen={[hex(x) for x in seen]}")


def pad_cstr(s, size):
    b = s.encode("utf-8")[: size - 1]
    return b + b"\x00" * (size - len(b))


def reg_and_login(user):
    s = socket.create_connection(("127.0.0.1", TCP_PORT), timeout=3.0)
    pw = hashlib.sha256(b"pass1234").hexdigest().encode("ascii")
    pl = pad_cstr(user, 32) + pw
    tcp_send(s, 0x01, pl)
    assert tcp_recv(s)[1] == 0
    tcp_send(s, 0x03, pl)
    st, _, _ = tcp_recv_until(s, 0x04)
    assert st == 0
    return s


def send_udp(sock, op, seq, token, pl=b""):
    sock.sendto(struct.pack("!BBHI", 0x55, op, seq & 0xFFFF, token) + pl, ("127.0.0.1", UDP_PORT))


def main():
    assert os.path.exists(SERVER_BIN)
    with tempfile.TemporaryDirectory() as td:
        env = os.environ.copy()
        env["ASAN_OPTIONS"] = "detect_leaks=1:halt_on_error=1"
        proc = subprocess.Popen(
            [
                SERVER_BIN,
                "--tcp-port", str(TCP_PORT),
                "--udp-port", str(UDP_PORT),
                "--discovery-port", str(DISC_PORT),
                "--db", os.path.join(td, "spec.db"),
                "--countdown", "0",
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=env,
        )
        socks = []
        usocks = []
        try:
            ready = False
            for _ in range(30):
                try:
                    t = socket.create_connection(("127.0.0.1", TCP_PORT), timeout=0.2)
                    t.close()
                    ready = True
                    break
                except OSError:
                    time.sleep(0.05)
            assert ready

            p1 = reg_and_login("spec_p1")
            p2 = reg_and_login("spec_p2")
            v1 = reg_and_login("viewer_1")
            v2 = reg_and_login("viewer_2")
            socks = [p1, p2, v1, v2]

            # Tạo phòng và bắt đầu trận
            tcp_send(p1, 0x12, pad_cstr("SpecArena", 32) + struct.pack("!BB2s", 0, 0, b"\x00\x00"))
            st, pl, _ = tcp_recv_until(p1, 0x13)
            assert st == 0
            room_id = struct.unpack("!I", pl)[0]
            tcp_send(p2, 0x14, struct.pack("!I", room_id))
            tcp_recv_until(p1, 0x17)
            tcp_recv_until(p2, 0x17)

            tcp_send(p1, 0x18, b"\x01")
            tcp_send(p2, 0x18, b"\x01")
            st1, g1, _ = tcp_recv_until(p1, 0x19)
            st2, g2, _ = tcp_recv_until(p2, 0x19)
            assert st1 == 0 and st2 == 0
            tok1 = struct.unpack("!IIHBBBBBB", g1)[0]
            tok2 = struct.unpack("!IIHBBBBBB", g2)[0]

            up1 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            up2 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            uv1 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            uv2 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            for u in (up1, up2, uv1, uv2):
                u.settimeout(0.4)
            usocks = [up1, up2, uv1, uv2]

            send_udp(up1, 0x40, 1, tok1, b"\x00")
            send_udp(up2, 0x40, 1, tok2, b"\x01")

            # 2 khán giả vào xem
            tcp_send(v1, 0x1A, struct.pack("!I", room_id))
            sv1, pv1, _ = tcp_recv_until(v1, 0x1B)
            assert sv1 == 0
            stok1, srid1, sport1, sslot1, _, _, _, _, _ = struct.unpack("!IIHBBBBBB", pv1)
            assert sslot1 == 0xFF and (stok1 & 0x80000000) != 0 and srid1 == room_id and sport1 == UDP_PORT

            tcp_send(v2, 0x1A, struct.pack("!I", room_id))
            sv2, pv2, _ = tcp_recv_until(v2, 0x1B)
            assert sv2 == 0
            stok2 = struct.unpack("!IIHBBBBBB", pv2)[0]
            assert (stok2 & 0x80000000) != 0 and stok2 != stok1

            send_udp(uv1, 0x40, 1, stok1, b"\xff")
            send_udp(uv2, 0x40, 1, stok2, b"\xff")

            # Khán giả thử gửi INPUT -> phải bị bỏ qua (P1 giữ nguyên pos_x=128)
            send_udp(uv1, 0x42, 2, stok1, struct.pack("!IBBH", 1, 0x08, 0, 0))
            got_v1 = 0
            got_v2 = 0
            p1_x = None
            t_end = time.monotonic() + 0.35
            while time.monotonic() < t_end:
                send_udp(up1, 0x44, 2, tok1)
                send_udp(up2, 0x44, 2, tok2)
                send_udp(uv1, 0x44, 3, stok1)
                send_udp(uv2, 0x44, 3, stok2)
                for idx, u in ((1, uv1), (2, uv2)):
                    try:
                        d, _ = u.recvfrom(256)
                        if len(d) == 72 and d[0] == 0x55 and d[1] == 0x43:
                            if idx == 1:
                                got_v1 += 1
                                p1_x = struct.unpack("!h", d[16:18])[0]
                            else:
                                got_v2 += 1
                    except socket.timeout:
                        pass
                time.sleep(0.01)

            assert got_v1 >= 5 and got_v2 >= 5, f"spectators missed snapshots: v1={got_v1}, v2={got_v2}"
            assert p1_x == 128, f"spectator INPUT leaked into P1 pos_x={p1_x}"
            print(f"[PASS] Both spectators received snapshots (v1={got_v1}, v2={got_v2}); spectator INPUT ignored")

            # 1 khán giả ngắt TCP đột ngột -> trận KHÔNG kết thúc
            v1.close()
            socks.remove(v1)
            time.sleep(0.1)

            # P1 đầu hàng -> v2 nhận GAME_OVER, KHÔNG nhận ELO_UPDATE
            tcp_send(p1, 0x30)
            st_over, _, _ = tcp_recv_until(v2, 0x31)
            assert st_over == 0
            v2.settimeout(0.25)
            saw_elo = False
            try:
                while True:
                    op, _, _, _ = tcp_recv(v2)
                    if op == 0x32:
                        saw_elo = True
            except (socket.timeout, OSError):
                pass
            assert not saw_elo, "spectator must NOT receive ELO_UPDATE"
            print("[PASS] Spectator disconnect harmless; survivor got GAME_OVER without ELO_UPDATE")
        finally:
            for s in socks:
                try:
                    s.close()
                except OSError:
                    pass
            for u in usocks:
                u.close()
            proc.send_signal(signal.SIGTERM)
            _, err = proc.communicate(timeout=5)
            err_txt = err.decode("utf-8", errors="replace")
            assert proc.returncode == 0, err_txt
            assert "ERROR: AddressSanitizer" not in err_txt and "LeakSanitizer" not in err_txt and "runtime error:" not in err_txt, err_txt
            print("[PASS] Clean SIGTERM exit 0 (0 ASan/UBSan errors)")
    print("ALL SPECTATOR TESTS PASSED")


if __name__ == "__main__":
    main()
