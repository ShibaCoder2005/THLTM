#!/usr/bin/env python3
"""Kiểm thử Rate Limiting / Anti-Flood TCP & UDP (B3) trên server thật (ASan)."""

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

TCP_PORT = 15800
UDP_PORT = 15801
DISC_PORT = 15802

STATUS_OK = 0
STATUS_ERR_RATE_LIMIT = 10


def recv_exact(sock, n):
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            return None
        buf.extend(chunk)
    return bytes(buf)


def tcp_send(sock, opcode, payload=b"", seq=0):
    hdr = struct.pack("!BBBBI", 0xAA, opcode, 0, seq & 0xFF, len(payload))
    sock.sendall(hdr + payload)


def tcp_recv(sock):
    hdr = recv_exact(sock, 8)
    if hdr is None:
        return None
    magic, op, st, seq, length = struct.unpack("!BBBBI", hdr)
    assert magic == 0xAA, f"bad magic: {magic:#x}"
    pl = recv_exact(sock, length) if length > 0 else b""
    if length > 0 and pl is None:
        return None
    return op, st, seq, pl


def pad_cstr(s, size):
    b = s.encode("utf-8")[: size - 1]
    return b + b"\x00" * (size - len(b))


def make_chat_payload(sender, text):
    tb = text.encode("utf-8")[:256]
    return pad_cstr(sender, 32) + struct.pack("!H", len(tb)) + tb + b"\x00" * (256 - len(tb))


def main():
    assert os.path.exists(SERVER_BIN), f"missing {SERVER_BIN}; build server first"
    with tempfile.TemporaryDirectory() as td:
        db_path = os.path.join(td, "rl_test.db")
        env = os.environ.copy()
        env["ASAN_OPTIONS"] = "detect_leaks=1:halt_on_error=1"
        proc = subprocess.Popen(
            [
                SERVER_BIN,
                "--tcp-port", str(TCP_PORT),
                "--udp-port", str(UDP_PORT),
                "--discovery-port", str(DISC_PORT),
                "--trust-loopback", "0",
                "--max-per-ip", "4",
                "--max-chat-mps", "3",
                "--max-udp-pps", "100",
                "--db", db_path,
                "--countdown", "0",
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=env,
        )
        conns = []
        try:
            # Chờ server mở cổng
            ready = False
            for _ in range(30):
                try:
                    t = socket.create_connection(("127.0.0.1", TCP_PORT), timeout=0.2)
                    t.close()
                    ready = True
                    break
                except OSError:
                    time.sleep(0.05)
            assert ready, "server did not start"

            # 1. Giới hạn max-per-ip = 4
            for i in range(4):
                c = socket.create_connection(("127.0.0.1", TCP_PORT), timeout=2.0)
                tcp_send(c, 0x0E)
                r = tcp_recv(c)
                assert r is not None and r[0] == 0x0F and r[1] == STATUS_OK, f"conn {i} failed: {r}"
                conns.append(c)

            rejected = 0
            for i in range(2):
                c = socket.create_connection(("127.0.0.1", TCP_PORT), timeout=2.0)
                try:
                    tcp_send(c, 0x0E)
                    r = tcp_recv(c)
                    if r is None:
                        rejected += 1
                except (ConnectionResetError, BrokenPipeError):
                    rejected += 1
                finally:
                    c.close()
            assert rejected == 2, f"expected 2 rejected connections, got {rejected}"

            # Đóng 1 kết nối cũ -> kết nối mới được chấp nhận lại
            conns.pop().close()
            time.sleep(0.05)
            c_new = socket.create_connection(("127.0.0.1", TCP_PORT), timeout=2.0)
            tcp_send(c_new, 0x0E)
            r = tcp_recv(c_new)
            assert r is not None and r[0] == 0x0F and r[1] == STATUS_OK, f"re-connect failed: {r}"
            conns.append(c_new)
            print("[PASS] TCP max-per-ip=4 enforced and released on disconnect")

            # 2. Chat spam rate limit (burst=5, refill=3/s)
            chat_sock = conns[0]
            pw_hash = hashlib.sha256(b"pass1234").hexdigest().encode("ascii")
            auth_pl = pad_cstr("spammer1", 32) + pw_hash
            tcp_send(chat_sock, 0x01, auth_pl)
            assert tcp_recv(chat_sock)[1] == STATUS_OK
            tcp_send(chat_sock, 0x03, auth_pl)
            assert tcp_recv(chat_sock)[1] == STATUS_OK

            ok_cnt = 0
            rl_cnt = 0
            for i in range(10):
                tcp_send(chat_sock, 0x35, make_chat_payload("spammer1", f"spam_{i}"), seq=i)
                r = tcp_recv(chat_sock)
                assert r is not None and r[0] == 0x35, f"unexpected chat reply: {r}"
                if r[1] == STATUS_OK:
                    ok_cnt += 1
                elif r[1] == STATUS_ERR_RATE_LIMIT:
                    rl_cnt += 1
            assert ok_cnt == 5 and rl_cnt == 5, f"expected 5 OK + 5 RATE_LIMIT, got {ok_cnt} OK + {rl_cnt} RL"

            # Chờ nạp lại token (> 0.4s -> >= 1 token ở 3/s)
            time.sleep(0.55)
            tcp_send(chat_sock, 0x35, make_chat_payload("spammer1", "after_refill"), seq=99)
            r = tcp_recv(chat_sock)
            assert r is not None and r[0] == 0x35 and r[1] == STATUS_OK, f"expected refill OK, got {r}"
            print(f"[PASS] Chat rate limit: {ok_cnt} OK, {rl_cnt} RATE_LIMIT(10), refill OK")

            # 3. UDP Flood (500 gói PING dồn dập, burst=100)
            usock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            usock.settimeout(0.25)
            ts = int(time.monotonic() * 1000)
            for i in range(500):
                pkt = struct.pack("!BBHIQ", 0x55, 0x46, i & 0xFFFF, 0, ts)
                usock.sendto(pkt, ("127.0.0.1", UDP_PORT))
            pongs = 0
            while True:
                try:
                    data, _ = usock.recvfrom(64)
                    if len(data) == 16 and data[0] == 0x55 and data[1] == 0x47:
                        pongs += 1
                except socket.timeout:
                    break
            usock.close()
            assert 1 <= pongs <= 160, f"expected UDP flood to be capped near 100, got {pongs} pongs"

            # Server vẫn phục vụ TCP PING nhanh tức thì
            t0 = time.monotonic()
            tcp_send(conns[1], 0x0E)
            r = tcp_recv(conns[1])
            rtt_ms = (time.monotonic() - t0) * 1000.0
            assert r is not None and r[0] == 0x0F and r[1] == STATUS_OK
            assert rtt_ms < 20.0, f"TCP PING too slow during flood: {rtt_ms:.2f}ms"
            print(f"[PASS] UDP flood capped ({pongs}/500 pongs); TCP PING unaffected ({rtt_ms:.2f} ms)")

            # 4. LAN Discovery flood (20 gói dồn dập, burst=10)
            dsock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            dsock.settimeout(0.25)
            req_d = struct.pack("!4sHH", b"BKPV", 1, 0)
            for _ in range(20):
                dsock.sendto(req_d, ("127.0.0.1", DISC_PORT))
            dresp = 0
            while True:
                try:
                    data, _ = dsock.recvfrom(128)
                    if len(data) == 48 and data[:4] == b"BKPR":
                        dresp += 1
                except socket.timeout:
                    break
            dsock.close()
            assert 1 <= dresp <= 12, f"expected discovery flood capped near 10, got {dresp}"
            print(f"[PASS] LAN discovery flood capped ({dresp}/20 responses)")
        finally:
            for c in conns:
                try:
                    c.close()
                except OSError:
                    pass
            proc.send_signal(signal.SIGTERM)
            out, err = proc.communicate(timeout=5)
            err_txt = err.decode("utf-8", errors="replace")
            assert proc.returncode == 0, f"server exit={proc.returncode}, stderr={err_txt}"
            # Chỉ cho phép đúng các dòng log [RATE_LIMIT] rejected TCP connection; không được có lỗi ASan/LSan
            assert "ERROR: AddressSanitizer" not in err_txt and "LeakSanitizer" not in err_txt and "runtime error:" not in err_txt, err_txt
            print("[PASS] Clean SIGTERM exit 0 (0 ASan/UBSan errors)")
    print("ALL RATE LIMIT TESTS PASSED")


if __name__ == "__main__":
    main()
