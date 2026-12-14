#!/bin/sh
# 生成便携 zip：dist/MDView-v{版本}-win-x64.zip
# 作者：by Mr lin · 最后修改：2026-12-10
# 用法：wsl -e sh -c 'sh /mnt/e/app/md/scripts/package.sh'

set -e

IMAGE="${MDVIEW_IMAGE:-mdview-build:latest}"

docker run --rm --network host \
  -v /mnt/e/app/md:/src -w /src "$IMAGE" \
  sh -c 'set -e
    V=$(cat VERSION)
    NAME="MDView-v${V}-win-x64"
    test -f dist/MDView.exe || { echo "缺少 dist/MDView.exe，请先运行 build.sh"; exit 1; }
    rm -rf "dist/$NAME"
    mkdir -p "dist/$NAME"
    cp dist/MDView.exe "dist/$NAME/"
    cat > "dist/$NAME/README.txt" <<EOF
MDView v${V} (by Mr lin)

免安装的 Markdown 查看器，单文件，无第三方依赖。

用法：
1. 双击 MDView.exe
2. 把 .md 文件拖进窗口，或按 Ctrl+O 选择文件
3. 滚轮滚动，Ctrl+滚轮缩放，Ctrl+0 还原，选中文字后 Ctrl+C 复制
   也可以在正文上点右键，选「复制」或「全选」

系统要求：Windows 10 / 11 x64
EOF
    cd dist
    rm -f "$NAME.zip"
    zip -r -q "$NAME.zip" "$NAME"
    rm -rf "$NAME"
    ls -l "$NAME.zip"'
