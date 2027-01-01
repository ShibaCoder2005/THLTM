#!/usr/bin/env python3
"""Kiểm thử TCP TLS 1.2/1.3 non-blocking OpenSSL (B4) trên server thật (ASan)."""

import hashlib
import os
import signal
import socket
import ssl
import struct
import subprocess
import tempfile
import time

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SERVER_BIN = os.path.join(REPO_ROOT, "server", "server")

TCP_PORT = 16300
UDP_PORT = 16301
DISC_PORT = 16302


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


def open_tls(ssl_ctx):
    raw = socket.create_connection(("127.0.0.1", TCP_PORT), timeout=5.0)
    tls = ssl_ctx.wrap_socket(raw, server_hostname="localhost")
    return tls


def reg_and_login(ssl_ctx, user):
    s = open_tls(ssl_ctx)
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
        cert = os.path.join(td, "server.crt")
        key = os.path.join(td, "server.key")
        subprocess.run(
            [
                "openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                "-keyout", key, "-out", cert, "-days", "1",
                "-subj", "/CN=localhost",
                "-addext", "subjectAltName=DNS:localhost,IP:127.0.0.1",
            ],
            check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )

        env = os.environ.copy()
        env["ASAN_OPTIONS"] = "detect_leaks=1:halt_on_error=1"
        proc = subprocess.Popen(
            [
                SERVER_BIN,
                "--tcp-port", str(TCP_PORT),
                "--udp-port", str(UDP_PORT),
                "--discovery-port", str(DISC_PORT),
                "--db", os.path.join(td, "tls.db"),
                "--replay-dir", os.path.join(td, "replays"),
                "--countdown", "0",
                "--tls", "--cert", cert, "--key", key,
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

            # 1. Discovery phải bật cờ DISCOVERY_FLAG_TLS (bit 0)
            ds = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            ds.settimeout(1.0)
            ds.sendto(struct.pack("!4sHH", b"BKPV", 1, 0), ("127.0.0.1", DISC_PORT))
            ddata, _ = ds.recvfrom(128)
            ds.close()
            assert len(ddata) == 48 and ddata[:4] == b"BKPR"
            flags = ddata[10]
            assert (flags & 1) == 1, f"expected DISCOVERY_FLAG_TLS bit 0 set, got flags={flags}"
            print(f"[PASS] LAN Discovery advertises DISCOVERY_FLAG_TLS (flags={flags})")

            # 2. Plaintext TCP client gửi OP_TCP_PING phải bị từ chối/đóng kết nối
            plain = socket.create_connection(("127.0.0.1", TCP_PORT), timeout=2.0)
            tcp_send(plain, 0x0E)
            rejected = False
            try:
                resp = plain.recv(64)
                if resp == b"" or resp[0] != 0xAA:
                    rejected = True
            except OSError:
                rejected = True
            plain.close()
            assert rejected, "TLS server unexpectedly accepted plaintext TCP frame!"
            print("[PASS] Plaintext TCP client rejected by TLS server")

            # 3. Client TLS hợp lệ (xác thực trực tiếp cert tự ký)
            ssl_ctx = ssl.create_default_context(cafile=cert)
            p1 = reg_and_login(ssl_ctx, "tls_alice")
            p2 = reg_and_login(ssl_ctx, "tls_bob")
            socks = [p1, p2]
            ver = p1.version()
            cipher = p1.cipher()[0]
            print(f"[PASS] TLS handshake verified ({ver}, cipher={cipher})")

            # 4. Ping/Pong & Chat qua TLS
            tcp_send(p1, 0x0E)
            assert tcp_recv_until(p1, 0x0F)[0] == 0
            msg = b"hello over tls"
            chat_pl = pad_cstr("tls_alice", 32) + struct.pack("!H", len(msg)) + msg + b"\x00" * (256 - len(msg))
            tcp_send(p1, 0x35, chat_pl)
            st_c, pl_c = tcp_recv_until(p2, 0x35)
            assert st_c == 0 and pl_c[34 : 34 + len(msg)] == msg
            print("[PASS] PING/PONG and 290B Chat over TLS OK")

            # 5. Đấu trận (TCP qua TLS + UDP gameplay)
            tcp_send(p1, 0x12, pad_cstr("TlsRoom", 32) + struct.pack("!BB2s", 0, 0, b"\x00\x00"))
            st, pl = tcp_recv_until(p1, 0x13)
            assert st == 0
            rid = struct.unpack("!I", pl)[0]
            tcp_send(p2, 0x14, struct.pack("!I", rid))
            assert tcp_recv_until(p2, 0x15)[0] == 0
            tcp_send(p1, 0x18, b"\x01")
            tcp_send(p2, 0x18, b"\x01")
            tok1 = struct.unpack("!IIHBBBBBB", tcp_recv_until(p1, 0x19)[1])[0]
            tok2 = struct.unpack("!IIHBBBBBB", tcp_recv_until(p2, 0x19)[1])[0]

            u1 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            u2 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            u1.settimeout(1.0)
            usocks = [u1, u2]
            u1.sendto(struct.pack("!BBHIB", 0x55, 0x40, 1, tok1, 0), ("127.0.0.1", UDP_PORT))
            u2.sendto(struct.pack("!BBHIB", 0x55, 0x40, 1, tok2, 1), ("127.0.0.1", UDP_PORT))
            got_snap = False
            for _ in range(10):
                d, _ = u1.recvfrom(256)
                if len(d) == 72 and d[0] == 0x55 and d[1] == 0x43:
                    got_snap = True
                    break
            assert got_snap, "did not receive UDP snapshot"
            tcp_send(p2, 0x30)
            assert tcp_recv_until(p1, 0x31)[0] == 0
            assert tcp_recv_until(p2, 0x31)[0] == 0
            print("[PASS] Full match (TLS TCP control + UDP 60Hz snapshots) OK")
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
            print("[PASS] Clean SIGTERM exit 0 (0 ASan/UBSan/LSan errors)")
    print("ALL TLS TESTS PASSED")


if __name__ == "__main__":
    main()
