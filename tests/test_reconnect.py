#!/usr/bin/env python3
"""Kiểm thử Mid-Match Reconnect với grace period (B6) trên server thật (ASan)."""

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

TCP_PORT = 16100
UDP_PORT = 16101
DISC_PORT = 16102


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


def tcp_recv_until(sock, target_op, max_msgs=15):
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


def reg_and_login(user, register=True):
    s = socket.create_connection(("127.0.0.1", TCP_PORT), timeout=6.0)
    pw = hashlib.sha256(b"pass1234").hexdigest().encode("ascii")
    pl = pad_cstr(user, 32) + pw
    if register:
        tcp_send(s, 0x01, pl)
        assert tcp_recv(s)[1] == 0
    tcp_send(s, 0x03, pl)
    st, lp = tcp_recv_until(s, 0x04)
    assert st == 0
    uid = struct.unpack("!IiII32s", lp)[0]
    return s, uid


def wait_snapshot(usock, min_ticks=1):
    got = 0
    for _ in range(25):
        d, _ = usock.recvfrom(256)
        if len(d) == 72 and d[0] == 0x55 and d[1] == 0x43:
            got += 1
            if got >= min_ticks:
                return struct.unpack("!I", d[8:12])[0]
    raise AssertionError("did not receive UDP snapshot")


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
                "--db", os.path.join(td, "recon.db"),
                "--countdown", "0",
                "--reconnect-grace-sec", "3",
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

            p1, p1_uid = reg_and_login("rc_alice", True)
            p2, p2_uid = reg_and_login("rc_bob", True)
            socks = [p1, p2]

            # Tạo phòng, vào phòng, ready cả 2
            tcp_send(p1, 0x12, pad_cstr("ReconRoom", 32) + struct.pack("!BB2s", 0, 0, b"\x00\x00"))
            st, pl = tcp_recv_until(p1, 0x13)
            assert st == 0
            room_id = struct.unpack("!I", pl)[0]
            tcp_send(p2, 0x14, struct.pack("!I", room_id))
            assert tcp_recv_until(p2, 0x15)[0] == 0
            tcp_send(p1, 0x18, b"\x01")
            tcp_send(p2, 0x18, b"\x01")

            st1, gs1 = tcp_recv_until(p1, 0x19)
            st2, gs2 = tcp_recv_until(p2, 0x19)
            assert st1 == 0 and st2 == 0
            tok1 = struct.unpack("!IIHBBBBBB", gs1)[0]
            tok2 = struct.unpack("!IIHBBBBBB", gs2)[0]

            u1 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            u2 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            u1.settimeout(1.0)
            u2.settimeout(1.0)
            usocks = [u1, u2]
            u1.sendto(struct.pack("!BBHIB", 0x55, 0x40, 1, tok1, 0), ("127.0.0.1", UDP_PORT))
            u2.sendto(struct.pack("!BBHIB", 0x55, 0x40, 1, tok2, 1), ("127.0.0.1", UDP_PORT))
            wait_snapshot(u1, 2)
            wait_snapshot(u2, 2)

            # Case A: P2 rớt TCP -> P1 nhận MATCH_PAUSED (0x28)
            p2.close()
            st_p, pl_p = tcp_recv_until(p1, 0x28)
            assert st_p == 0 and len(pl_p) == 4
            paused_slot, grace_sec = pl_p[0], pl_p[1]
            assert paused_slot == 1 and grace_sec == 3
            print(f"[PASS] Case A1: P1 received MATCH_PAUSED (slot={paused_slot}, grace={grace_sec}s)")

            # P2 mở TCP mới và login lại
            p2_new, _ = reg_and_login("rc_bob", False)
            socks = [p1, p2_new]

            # Case B: Sai token -> STATUS_ERR_NO_RECON (12)
            tcp_send(p2_new, 0x26, struct.pack("!I", tok2 ^ 0x1234))
            st_bad, _ = tcp_recv_until(p2_new, 0x27)
            assert st_bad == 12, f"expected STATUS_ERR_NO_RECON(12), got {st_bad}"
            print("[PASS] Case B: Wrong token rejected with STATUS_ERR_NO_RECON (12)")

            # Case A2: Đúng token cũ -> RECONNECT_RESP với token mới + MATCH_RESUMED cho cả 2
            tcp_send(p2_new, 0x26, struct.pack("!I", tok2))
            st_ok, pl_ok = tcp_recv_until(p2_new, 0x27)
            assert st_ok == 0 and len(pl_ok) == 16
            new_tok2 = struct.unpack("!IIHBBBBBB", pl_ok)[0]
            assert new_tok2 != 0 and new_tok2 != tok2

            assert tcp_recv_until(p1, 0x29)[0] == 0
            assert tcp_recv_until(p2_new, 0x29)[0] == 0

            # Handshake UDP lại bằng token mới và xác nhận nhận snapshot
            u2_new = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            u2_new.settimeout(1.0)
            usocks.append(u2_new)
            u2_new.sendto(struct.pack("!BBHIB", 0x55, 0x40, 1, new_tok2, 1), ("127.0.0.1", UDP_PORT))
            wait_snapshot(u2_new, 2)
            print(f"[PASS] Case A2: Reconnected with new token ({tok2:#x} -> {new_tok2:#x}), match resumed & snapshots OK")

            # Case C: P2 rớt lần 2 và KHÔNG quay lại -> sau grace 3s, P1 thắng END_REASON_DISCONNECT (3)
            p2_new.close()
            st_p2, _ = tcp_recv_until(p1, 0x28)
            assert st_p2 == 0
            st_go, pl_go = tcp_recv_until(p1, 0x31, max_msgs=20)
            assert st_go == 0 and len(pl_go) == 8
            winner_id, reason = struct.unpack("!IB", pl_go[:5])
            assert winner_id == p1_uid and reason == 3, f"winner={winner_id}, reason={reason}"
            print("[PASS] Case C: Grace timeout triggered END_REASON_DISCONNECT forfeit (P1 wins)")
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
    print("ALL RECONNECT TESTS PASSED")


if __name__ == "__main__":
    main()
