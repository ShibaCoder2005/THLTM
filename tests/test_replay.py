#!/usr/bin/env python3
"""Kiểm thử Network Replay qua TCP chunked transfer (B7) trên server thật (ASan)."""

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

TCP_PORT = 16200
UDP_PORT = 16201
DISC_PORT = 16202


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


def tcp_recv_until(sock, target_op, max_msgs=20):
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
    s = socket.create_connection(("127.0.0.1", TCP_PORT), timeout=5.0)
    pw = hashlib.sha256(b"pass1234").hexdigest().encode("ascii")
    pl = pad_cstr(user, 32) + pw
    tcp_send(s, 0x01, pl)
    assert tcp_recv(s)[1] == 0
    tcp_send(s, 0x03, pl)
    st, _ = tcp_recv_until(s, 0x04)
    assert st == 0
    return s


def download_replay(sock, match_id):
    tcp_send(sock, 0x2C, struct.pack("!I", match_id))
    st, pl = tcp_recv_until(sock, 0x2D)
    if st != 0:
        return st, None, 0
    mid, total_bytes, total_chunks = struct.unpack("!III", pl)
    assert mid == match_id
    out = bytearray()
    for expected_idx in range(total_chunks):
        st_c, pl_c = tcp_recv_until(sock, 0x2E)
        assert st_c == 0
        cidx, dlen = struct.unpack("!II", pl_c[:8])
        assert cidx == expected_idx, f"expected chunk {expected_idx}, got {cidx}"
        assert dlen == len(pl_c) - 8
        out.extend(pl_c[8:])
    assert len(out) == total_bytes, f"size mismatch {len(out)} != {total_bytes}"
    return 0, bytes(out), total_chunks


def main():
    assert os.path.exists(SERVER_BIN)
    with tempfile.TemporaryDirectory() as td:
        rep_dir = os.path.join(td, "replays")
        env = os.environ.copy()
        env["ASAN_OPTIONS"] = "detect_leaks=1:halt_on_error=1"
        proc = subprocess.Popen(
            [
                SERVER_BIN,
                "--tcp-port", str(TCP_PORT),
                "--udp-port", str(UDP_PORT),
                "--discovery-port", str(DISC_PORT),
                "--db", os.path.join(td, "replay.db"),
                "--replay-dir", rep_dir,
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

            p1 = reg_and_login("rp_alice")
            p2 = reg_and_login("rp_bob")
            socks = [p1, p2]

            # Chơi 1 trận ngắn ~1.3s rồi P2 surrender để server chốt tệp .rep
            tcp_send(p1, 0x12, pad_cstr("ReplayRoom", 32) + struct.pack("!BB2s", 1, 0, b"\x00\x00"))
            st, pl = tcp_recv_until(p1, 0x13)
            assert st == 0
            room_id = struct.unpack("!I", pl)[0]
            tcp_send(p2, 0x14, struct.pack("!I", room_id))
            assert tcp_recv_until(p2, 0x15)[0] == 0
            tcp_send(p1, 0x18, b"\x01")
            tcp_send(p2, 0x18, b"\x01")

            tok1 = struct.unpack("!IIHBBBBBB", tcp_recv_until(p1, 0x19)[1])[0]
            tok2 = struct.unpack("!IIHBBBBBB", tcp_recv_until(p2, 0x19)[1])[0]

            u1 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            u2 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            usocks = [u1, u2]
            u1.sendto(struct.pack("!BBHIB", 0x55, 0x40, 1, tok1, 0), ("127.0.0.1", UDP_PORT))
            u2.sendto(struct.pack("!BBHIB", 0x55, 0x40, 1, tok2, 1), ("127.0.0.1", UDP_PORT))
            time.sleep(1.3)
            tcp_send(p2, 0x30)  # SURRENDER
            assert tcp_recv_until(p1, 0x31)[0] == 0
            assert tcp_recv_until(p2, 0x31)[0] == 0

            # 1. Lấy danh sách replay
            tcp_send(p1, 0x2A)
            st_l, pl_l = tcp_recv_until(p1, 0x2B)
            assert st_l == 0
            count = struct.unpack("!H", pl_l[:2])[0]
            assert count >= 1, f"expected >= 1 replay, got {count}"
            mid, map_id, mode_f, _, frame_count, total_bytes = struct.unpack("!IBB2sII", pl_l[2:18])
            assert map_id == 1 and frame_count >= 40
            assert total_bytes == 16 + frame_count * 64
            print(f"[PASS] Replay list OK: match_id={mid}, map={map_id}, frames={frame_count}, bytes={total_bytes}")

            # 2. Tải replay của trận vừa chơi
            st_d, raw, chunks = download_replay(p1, mid)
            assert st_d == 0 and raw[:4] == b"BKRP"
            hdr_mid, _, _, tick_hz, hdr_fc = struct.unpack("!IBBHI", raw[4:16])
            assert hdr_mid == mid and tick_hz == 60 and hdr_fc == frame_count
            ticks = [struct.unpack("!I", raw[16 + i * 64 : 20 + i * 64])[0] for i in range(hdr_fc)]
            assert all(ticks[i] < ticks[i + 1] for i in range(len(ticks) - 1))
            print(f"[PASS] Downloaded match #{mid} in {chunks} chunk(s), ticks strictly increasing ({ticks[0]}..{ticks[-1]})")

            # 3. Yêu cầu match_id không tồn tại -> STATUS_ERR_NOT_FOUND (7)
            st_nf, _, _ = download_replay(p1, 999999)
            assert st_nf == 7, f"expected NOT_FOUND(7), got {st_nf}"
            print("[PASS] Missing replay rejected with STATUS_ERR_NOT_FOUND (7)")

            # 4. Kiểm tra streaming nhiều chunk (> 100 KB, > TCP_CONN_BUF_CAP 69 KB)
            synth_frames = 1600
            synth_path = os.path.join(rep_dir, "match_99.rep")
            with open(synth_path, "wb") as f:
                f.write(struct.pack("!4sIBBHI", b"BKRP", 99, 0, 0, 60, synth_frames))
                for i in range(1, synth_frames + 1):
                    f.write(struct.pack("!I", i) + b"\x00" * 60)
            st_big, big_raw, big_chunks = download_replay(p1, 99)
            assert st_big == 0 and big_chunks == 7 and len(big_raw) == 16 + synth_frames * 64
            last_tick = struct.unpack("!I", big_raw[-64:-60])[0]
            assert last_tick == synth_frames
            print(f"[PASS] Multi-chunk EPOLLOUT streaming OK: {len(big_raw)} bytes in {big_chunks} chunks (no wbuf overflow)")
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
    print("ALL REPLAY TESTS PASSED")


if __name__ == "__main__":
    main()
