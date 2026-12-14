#!/bin/sh
# 解析器单元测试：容器内用 g++ 直接编译运行（不依赖 Win32）
# 作者：by Mr lin · 最后修改：2026-12-10
# 用法：wsl -e sh -c 'sh /mnt/e/app/md/scripts/test.sh'

set -e

IMAGE="${MDVIEW_IMAGE:-mdview-build:latest}"

docker run --rm \
  -v /mnt/e/app/md:/src -w /src "$IMAGE" \
  sh -c 'set -e
    g++ -std=c++17 -O1 -Wall -Wextra -Wno-unused-parameter \
        -o /tmp/test_parser test/test_parser.cpp app/md_parser.cpp
    /tmp/test_parser'
