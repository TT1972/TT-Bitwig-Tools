#!/bin/sh
# Linux host with g++ and g++-mingw-w64-x86-64
set -e
cd "$(dirname "$0")"
mkdir -p build
F="-std=c++17 -O2 -msse2 -ffp-contract=off -Wall -Wextra -fvisibility=hidden -Iclap-include -shared src/plugin.cpp"
g++ $F -fPIC -static-libstdc++ -static-libgcc -o build/LazerStick-linux.clap
[ "$1" = linux ] || x86_64-w64-mingw32-g++-posix $F -static -s -o build/LazerStick.clap -lgdiplus -lgdi32 -luser32 -lole32 -luuid
