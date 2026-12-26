#!/usr/bin/env bash
# Build rồi chạy server trong WSL, in ra địa chỉ cần nhập ở ô "Server IP" của client.
#
#   Client (Windows hoặc WSL) ──TCP 5500 / UDP 5501──▶ server (WSL)
#
# Dùng: ./run.sh [--tcp-port N] [--udp-port N] [--db PATH] [--countdown S]
set -e
cd "$(dirname "$0")"
make

# WSL2 mạng NAT (mặc định): 127.0.0.1 từ Windows có thể không chuyển được UDP,
# nên dùng IP riêng của WSL. Mạng mirrored hoặc Linux thường: dùng 127.0.0.1.
ip=127.0.0.1
if grep -qi microsoft /proc/version && [ "$(wslinfo --networking-mode 2>/dev/null)" != mirrored ]; then
    ip=$(hostname -I | awk '{print $1}')
fi
echo "==> Trong client, nhập Server IP: $ip"
exec ./server "$@"
