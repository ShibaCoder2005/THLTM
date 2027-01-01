#!/usr/bin/env python3
"""Kiểm thử hàng đợi ghép trận tự động theo Elo (B5) trên server thật (ASan)."""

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

TCP_PORT = 16000
UDP_PORT = 16001
DISC_PORT = 16002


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


def tcp_recv_until(sock, target_op, max_msgs=12):
    seen = []
    for _ in range(max_msgs):
        op, st, _, pl = tcp_recv(sock)
        seen.append(op)
        if op == target_op:
            return st, pl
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
    st, _ = tcp_recv_until(s, 0x04)
    assert st == 0
    return s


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
                "--db", os.path.join(td, "mm.db"),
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

            a = reg_and_login("mm_alice")
            b = reg_and_login("mm_bob")
            c = reg_and_login("mm_charlie")
            socks = [a, b, c]

            # 1. Vào hàng đợi rồi hủy
            tcp_send(c, 0x20, struct.pack("!BB2s", 0xFF, 0, b"\x00\x00"))
            st, _ = tcp_recv_until(c, 0x21)
            assert st == 0
            tcp_send(c, 0x22)
            st, _ = tcp_recv_until(c, 0x23)
            assert st == 0
            print("[PASS] Queue join and leave OK")

            # 2. 2 người cùng Elo 1000 vào hàng đợi -> tự ghép & vào trận UDP
            tcp_send(a, 0x20, struct.pack("!BB2s", 1, 0, b"\x00\x00"))
            assert tcp_recv_until(a, 0x21)[0] == 0
            tcp_send(b, 0x20, struct.pack("!BB2s", 0xFF, 0, b"\x00\x00"))
            assert tcp_recv_until(b, 0x21)[0] == 0

            stm_a, pm_a = tcp_recv_until(a, 0x24)
            stm_b, pm_b = tcp_recv_until(b, 0x24)
            assert stm_a == 0 and stm_b == 0
            rid_a, opp_a = struct.unpack("!I32s", pm_a)
            rid_b, opp_b = struct.unpack("!I32s", pm_b)
            opp_a = opp_a.split(b"\x00", 1)[0].decode("utf-8")
            opp_b = opp_b.split(b"\x00", 1)[0].decode("utf-8")
            assert rid_a == rid_b and opp_a == "mm_bob" and opp_b == "mm_alice"

            stg_a, pg_a = tcp_recv_until(a, 0x19)
            stg_b, pg_b = tcp_recv_until(b, 0x19)
            assert stg_a == 0 and stg_b == 0
            tok_a, _, _, _, map_a, _, _, _, _ = struct.unpack("!IIHBBBBBB", pg_a)
            tok_b = struct.unpack("!IIHBBBBBB", pg_b)[0]
            assert map_a == 1, f"expected resolved map Volcano(1), got {map_a}"

            ua = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            ub = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            ua.settimeout(0.5)
            ub.settimeout(0.5)
            usocks = [ua, ub]
            ua.sendto(struct.pack("!BBHIB", 0x55, 0x40, 1, tok_a, 0), ("127.0.0.1", UDP_PORT))
            ub.sendto(struct.pack("!BBHIB", 0x55, 0x40, 1, tok_b, 1), ("127.0.0.1", UDP_PORT))

            got_snap = False
            for _ in range(10):
                d, _ = ua.recvfrom(256)
                if len(d) == 72 and d[0] == 0x55 and d[1] == 0x43:
                    got_snap = True
                    break
            assert got_snap, "matchmade game did not send UDP snapshot"
            print(f"[PASS] Auto-matched room #{rid_a} ({opp_b} vs {opp_a}), map={map_a}, UDP snapshots OK")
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
    print("ALL MATCHMAKING TESTS PASSED")


if __name__ == "__main__":
    main()
