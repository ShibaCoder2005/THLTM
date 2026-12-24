#!/usr/bin/env bash
set -e
cd "$(dirname "$0")"
if [ ! -d bin ]; then
    ./build.sh
fi
java -cp "bin:res" main.Main
