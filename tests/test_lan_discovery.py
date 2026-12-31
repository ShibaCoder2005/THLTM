#!/usr/bin/env python3
"""Kiểm thử LAN UDP Broadcast Discovery (B2) trên server thật."""

import hashlib
import os
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SERVER_BIN = os.path.join(REPO_ROOT, "server", "server")

TCP_PORT = 15700
UDP_PORT = 15701
DISC_PORT = 15702
SERVER_NAME = "Test-LAN-Srv"


def recv_exact(sock, n):
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise RuntimeError("EOF from server")
        buf.extend(chunk)
    return bytes(buf)


def tcp_send(sock, opcode, payload=b"", seq=0):
    hdr = struct.pack("!BBBBI", 0xAA, opcode, 0, seq & 0xFF, len(payload))
    sock.sendall(hdr + payload)


def tcp_recv(sock):
    hdr = recv_exact(sock, 8)
    magic, op, st, seq, length = struct.unpack("!BBBBI", hdr)
    assert magic == 0xAA, f"bad magic: {magic:#x}"
    pl = recv_exact(sock, length) if length > 0 else b""
    return op, st, seq, pl


def pad_cstr(s, size):
    b = s.encode("utf-8")[: size - 1]
    return b + b"\x00" * (size - len(b))


def send_discovery(raw_pkt, timeout=0.4):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    sock.settimeout(timeout)
    try:
        sock.sendto(raw_pkt, ("127.0.0.1", DISC_PORT))
        data, addr = sock.recvfrom(256)
        return data, addr
    except socket.timeout:
        return None, None
    finally:
        sock.close()


def parse_resp(data):
    assert len(data) == 48, f"expected 48B response, got {len(data)}B"
    magic, tcp_p, udp_p, online, rooms, flags, reserved, raw_name = struct.unpack("!4sHHBBBB36s", data)
    assert magic == b"BKPR", f"bad resp magic: {magic!r}"
    name = raw_name.split(b"\x00", 1)[0].decode("utf-8")
    return {
        "tcp_port": tcp_p,
        "udp_port": udp_p,
        "online_count": online,
        "room_count": rooms,
        "flags": flags,
        "server_name": name,
    }


def main():
    assert os.path.exists(SERVER_BIN), f"missing {SERVER_BIN}; build server first"
    with tempfile.TemporaryDirectory() as td:
        db_path = os.path.join(td, "disc_test.db")
        env = os.environ.copy()
        env["ASAN_OPTIONS"] = "detect_leaks=1:halt_on_error=1"
        proc = subprocess.Popen(
            [
                SERVER_BIN,
                "--tcp-port", str(TCP_PORT),
                "--udp-port", str(UDP_PORT),
                "--discovery-port", str(DISC_PORT),
                "--server-name", SERVER_NAME,
                "--db", db_path,
                "--countdown", "0",
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=env,
        )
        tcp = None
        try:
            # Chờ server sẵn sàng
            ready = False
            req_ok = struct.pack("!4sHH", b"BKPV", 1, 0)
            for _ in range(30):
                data, _ = send_discovery(req_ok, timeout=0.1)
                if data is not None:
                    ready = True
                    break
                time.sleep(0.05)
            assert ready, "server did not answer discovery probe"

            # 1. Sai magic và sai version phải bị bỏ qua
            bad_magic, _ = send_discovery(struct.pack("!4sHH", b"XXXX", 1, 0), timeout=0.25)
            assert bad_magic is None, "expected bad magic to be ignored"
            bad_ver, _ = send_discovery(struct.pack("!4sHH", b"BKPV", 99, 0), timeout=0.25)
            assert bad_ver is None, "expected bad version to be ignored"
            print("[PASS] Invalid discovery magic/version ignored")

            # 2. Gói hợp lệ lúc server rỗng
            data, _ = send_discovery(req_ok)
            assert data is not None
            info = parse_resp(data)
            assert info["tcp_port"] == TCP_PORT
            assert info["udp_port"] == UDP_PORT
            assert info["online_count"] == 0
            assert info["room_count"] == 0
            assert info["server_name"] == SERVER_NAME
            print(f"[PASS] Empty server discovery: {info}")

            # 3. Đăng ký + đăng nhập + tạo 1 phòng -> xác nhận online=1, rooms=1
            tcp = socket.create_connection(("127.0.0.1", TCP_PORT), timeout=3.0)
            pw_hash = hashlib.sha256(b"pass1234").hexdigest().encode("ascii")
            auth_pl = pad_cstr("lan_tester", 32) + pw_hash
            tcp_send(tcp, 0x01, auth_pl)
            op, st, _, _ = tcp_recv(tcp)
            assert op == 0x02 and st == 0, f"register failed: op={op:#x}, st={st}"

            tcp_send(tcp, 0x03, auth_pl)
            op, st, _, _ = tcp_recv(tcp)
            assert op == 0x04 and st == 0, f"login failed: op={op:#x}, st={st}"

            room_pl = pad_cstr("Room-LAN-1", 32) + struct.pack("!BB2s", 0, 0, b"\x00\x00")
            tcp_send(tcp, 0x12, room_pl)
            op, st, _, _ = tcp_recv(tcp)
            assert op == 0x13 and st == 0, f"create room failed: op={op:#x}, st={st}"

            data2, _ = send_discovery(req_ok)
            assert data2 is not None
            info2 = parse_resp(data2)
            assert info2["online_count"] == 1, f"expected online=1, got {info2}"
            assert info2["room_count"] == 1, f"expected rooms=1, got {info2}"
            print(f"[PASS] Active server discovery: {info2}")
        finally:
            if tcp is not None:
                tcp.close()
            proc.send_signal(signal.SIGTERM)
            out, err = proc.communicate(timeout=5)
            assert proc.returncode == 0, f"server exit={proc.returncode}, stderr={err.decode(errors='replace')}"
            assert err == b"", f"unexpected stderr/ASAN: {err.decode(errors='replace')}"
            print("[PASS] Clean SIGTERM exit 0 (0 stderr)")
    print("ALL LAN DISCOVERY TESTS PASSED")


if __name__ == "__main__":
    main()
