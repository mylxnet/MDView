#!/bin/sh
# 在容器内交叉编译，产物输出到 dist/MDView.exe
# 作者：by Mr lin · 最后修改：2026-12-10
# 用法：wsl -e sh -c 'sh /mnt/e/app/md/scripts/build.sh'

set -e

IMAGE="${MDVIEW_IMAGE:-mdview-build:latest}"
SRC=/mnt/e/app/md

docker run --rm --network host \
  -v "$SRC":/src -w /src "$IMAGE" \
  sh -c 'set -e
    V=$(cat VERSION)
    RC_V=$(grep -o "FILEVERSION [0-9,]*" res/app.rc | head -1 | tr -d "FILEVERSION " | tr "," "." | sed "s/\.0$//")
    if [ "$V" != "$RC_V" ]; then echo "version mismatch: VERSION=$V rc=$RC_V"; exit 1; fi
    cmake -S . -B build -G Ninja \
          -DCMAKE_TOOLCHAIN_FILE=scripts/mingw-x64.cmake \
          -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    mkdir -p dist
    cp build/MDView.exe dist/MDView.exe
    x86_64-w64-mingw32-strip dist/MDView.exe
    x86_64-w64-mingw32-objdump -p dist/MDView.exe | grep -E "Subsystem|DLL Name" | sort -u
    ls -l dist/MDView.exe'
