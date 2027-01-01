#!/usr/bin/env bash
# Sinh chứng chỉ TLS tự ký (RSA 2048, SAN localhost/127.0.0.1) để chạy demo --tls (B4)
set -e
DIR="$(cd "$(dirname "$0")" && pwd)/certs"
mkdir -p "$DIR"
openssl req -x509 -newkey rsa:2048 -nodes \
    -keyout "$DIR/server.key" \
    -out "$DIR/server.crt" \
    -days 365 \
    -subj "/CN=bkpvp-arena" \
    -addext "subjectAltName=DNS:localhost,IP:127.0.0.1"
echo "Generated $DIR/server.crt and $DIR/server.key"
