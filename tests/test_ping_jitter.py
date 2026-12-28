#!/usr/bin/env python3
"""
test_ping_jitter.py - Cong cu do RTT / Jitter / P95 / P99 qua UDP (STT 15)

Giao thuc bam sat protocol/protocol.h:
  - udp_header_t:   !BBHI (magic=0x55, opcode, seq uint16, session_token uint32)
  - udp_ping_pkt_t: !Q    (client_send_ms uint64 big-endian)
  - OP_UDP_PING = 0x46, OP_UDP_PONG = 0x47

Vi du su dung:
  python3 tests/test_ping_jitter.py --self-test --count 50 --interval-ms 2 --sim-delay-ms 4 --sim-jitter-ms 2
  python3 tests/test_ping_jitter.py --host 127.0.0.1 --port 5501 --token 12345 --count 100

Mục lục hàm
    percentile  tính phân vị P50, P95, P99

  class MockPongServer: server giả cho --self-test
    __init__    mở socket UDP, đặt độ trễ và tỉ lệ mất gói
    start       chạy luồng trả lời
    stop        dừng luồng, đóng socket
    _serve      nhận PING, trả PONG

  Đo
    run_probe   gửi PING liên tục, ghi lại RTT và số gói mất
    main        đọc tham số, đo, in báo cáo
"""

import argparse
import random
import socket
import struct
import sys
import threading
import time

# Cách đo
#
#    probe                          server
#      │── PING(seq, t_gui) ──────────▶│
#      │◀───────────── PONG(seq, t_gui)│      (server chỉ trả nguyên)
#      │  RTT = t_nhan - t_gui
#
#    RTT của mọi gói ─▶ sắp xếp ─▶ Min / Avg / P50 / P95 / P99 / Max
#    jitter: độ dao động giữa các RTT ; loss: số PING không có PONG
#    P95 = 95% số gói có RTT không lớn hơn giá trị này

UDP_MAGIC = 0x55
OP_UDP_PING = 0x46
OP_UDP_PONG = 0x47

HDR_FMT = "!BBHI"
PING_FMT = "!Q"
PKT_FMT = "!BBHIQ"
PKT_SIZE = struct.calcsize(PKT_FMT)  # 16 byte


def percentile(sorted_vals, pct):
    if not sorted_vals:
        return 0.0
    if len(sorted_vals) == 1:
        return sorted_vals[0]
    k = (len(sorted_vals) - 1) * (pct / 100.0)
    f = int(k)
    c = min(f + 1, len(sorted_vals) - 1)
    if f == c:
        return sorted_vals[f]
    return sorted_vals[f] + (sorted_vals[c] - sorted_vals[f]) * (k - f)


class MockPongServer:
    """UDP echo responder cuc bo phuc vu --self-test khi chua co server chinh."""

    def __init__(self, delay_ms=0.0, jitter_ms=0.0, loss_rate=0.0):
        self.delay_ms = max(0.0, delay_ms)
        self.jitter_ms = max(0.0, jitter_ms)
        self.loss_rate = min(1.0, max(0.0, loss_rate))
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.settimeout(0.05)
        self.port = self.sock.getsockname()[1]
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._serve, daemon=True)

    def start(self):
        self._thread.start()

    def stop(self):
        self._stop.set()
        self._thread.join(timeout=1.0)
        self.sock.close()

    def _serve(self):
        while not self._stop.is_set():
            try:
                data, addr = self.sock.recvfrom(512)
            except socket.timeout:
                continue
            except OSError:
                break
            if len(data) != PKT_SIZE:
                continue
            magic, opcode, seq, token, client_ms = struct.unpack(PKT_FMT, data)
            if magic != UDP_MAGIC or opcode != OP_UDP_PING:
                continue
            if self.loss_rate > 0.0 and random.random() < self.loss_rate:
                continue
            wait_ms = self.delay_ms
            if self.jitter_ms > 0.0:
                wait_ms += random.uniform(-self.jitter_ms, self.jitter_ms)
            if wait_ms > 0.0:
                time.sleep(wait_ms / 1000.0)
            resp = struct.pack(PKT_FMT, UDP_MAGIC, OP_UDP_PONG, seq, token, client_ms)
            self.sock.sendto(resp, addr)


def run_probe(host, port, count, interval_ms, timeout_ms, token):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(timeout_ms / 1000.0)

    rtts = []
    lost = 0
    jitter_diffs = []
    prev_rtt = None

    try:
        for i in range(count):
            seq = i & 0xFFFF
            send_ms_int = time.monotonic_ns() // 1_000_000
            t0 = time.perf_counter()
            pkt = struct.pack(PKT_FMT, UDP_MAGIC, OP_UDP_PING, seq, token, send_ms_int)
            sock.sendto(pkt, (host, port))

            matched = False
            deadline = t0 + timeout_ms / 1000.0
            while time.perf_counter() < deadline:
                remain = max(0.001, deadline - time.perf_counter())
                sock.settimeout(remain)
                try:
                    data, _ = sock.recvfrom(512)
                except socket.timeout:
                    break
                if len(data) != PKT_SIZE:
                    continue
                magic, opcode, r_seq, _r_tok, r_send_ms = struct.unpack(PKT_FMT, data)
                if magic == UDP_MAGIC and opcode == OP_UDP_PONG and r_seq == seq and r_send_ms == send_ms_int:
                    rtt_ms = (time.perf_counter() - t0) * 1000.0
                    rtts.append(rtt_ms)
                    if prev_rtt is not None:
                        jitter_diffs.append(abs(rtt_ms - prev_rtt))
                    prev_rtt = rtt_ms
                    matched = True
                    break

            if not matched:
                lost += 1

            if i + 1 < count and interval_ms > 0:
                time.sleep(interval_ms / 1000.0)
    finally:
        sock.close()

    return rtts, lost, jitter_diffs


def main():
    parser = argparse.ArgumentParser(description="Measure UDP RTT / P95 / P99 for BKPvP Arena")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=5501)
    parser.add_argument("--token", type=lambda x: int(x, 0), default=0)
    parser.add_argument("--count", type=int, default=100)
    parser.add_argument("--interval-ms", type=float, default=10.0)
    parser.add_argument("--timeout-ms", type=float, default=500.0)
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--sim-delay-ms", type=float, default=5.0)
    parser.add_argument("--sim-jitter-ms", type=float, default=3.0)
    parser.add_argument("--sim-loss", type=float, default=0.0)
    args = parser.parse_args()

    mock = None
    host = args.host
    port = args.port
    if args.self_test:
        mock = MockPongServer(args.sim_delay_ms, args.sim_jitter_ms, args.sim_loss)
        mock.start()
        host = "127.0.0.1"
        port = mock.port
        print(
            f"[SELF-TEST] Mock UDP PONG on {host}:{port} "
            f"(delay={args.sim_delay_ms}ms, jitter=+/-{args.sim_jitter_ms}ms, loss={args.sim_loss * 100:.1f}%)"
        )

    try:
        rtts, lost, jitter_diffs = run_probe(
            host, port, args.count, args.interval_ms, args.timeout_ms, args.token
        )
    finally:
        if mock is not None:
            mock.stop()

    received = len(rtts)
    loss_pct = (lost / args.count * 100.0) if args.count > 0 else 0.0
    print(f"=== UDP RTT REPORT ({host}:{port}) ===")
    print(f"Sent: {args.count} | Received: {received} | Lost: {lost} ({loss_pct:.2f}%)")
    if received == 0:
        print("No PONG responses received.")
        return 1

    s = sorted(rtts)
    avg = sum(s) / received
    jitter = (sum(jitter_diffs) / len(jitter_diffs)) if jitter_diffs else 0.0
    print(f"Min:    {s[0]:.3f} ms")
    print(f"Avg:    {avg:.3f} ms")
    print(f"P50:    {percentile(s, 50):.3f} ms")
    print(f"P95:    {percentile(s, 95):.3f} ms")
    print(f"P99:    {percentile(s, 99):.3f} ms")
    print(f"Max:    {s[-1]:.3f} ms")
    print(f"Jitter: {jitter:.3f} ms")
    return 0


if __name__ == "__main__":
    sys.exit(main())
