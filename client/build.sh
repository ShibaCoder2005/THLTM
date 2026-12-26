#!/usr/bin/env bash
set -e
cd "$(dirname "$0")"
# Java cần locale UTF-8 mới mở được thư mục có tên tiếng Việt
[ "$(locale charmap)" = UTF-8 ] || export LC_ALL=C.UTF-8
mkdir -p bin
find src -name "*.java" > bin/sources.txt
javac -encoding UTF-8 -d bin -sourcepath src @bin/sources.txt
echo "Client build succeeded -> client/bin"
