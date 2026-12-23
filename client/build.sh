#!/usr/bin/env bash
set -e
cd "$(dirname "$0")"
mkdir -p bin
find src -name "*.java" > bin/sources.txt
javac -encoding UTF-8 -d bin -sourcepath src @bin/sources.txt
echo "Client build succeeded -> client/bin"
