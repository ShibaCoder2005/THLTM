#!/usr/bin/env bash
set -e
cd "$(dirname "$0")"
# Java cần locale UTF-8 mới mở được thư mục có tên tiếng Việt
[ "$(locale charmap)" = UTF-8 ] || export LC_ALL=C.UTF-8
if [ ! -f bin/main/Main.class ]; then
    ./build.sh
fi
java -cp "bin:res" main.Main
