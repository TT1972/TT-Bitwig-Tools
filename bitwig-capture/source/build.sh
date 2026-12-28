#!/bin/sh
# Linux host with g++ and g++-mingw-w64-x86-64; "build.sh linux" skips the Windows build
set -e
cd "$(dirname "$0")"
mkdir -p build
F="-std=c++17 -O2 -Wall -Wextra -fvisibility=hidden -Iclap-include -shared src/plugin.cpp"
g++ $F -fPIC -pthread -static-libstdc++ -static-libgcc -o build/Capture-linux.clap
[ "$1" = linux ] || x86_64-w64-mingw32-g++-posix $F -static -s -o build/Capture.clap -lws2_32
