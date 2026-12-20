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
3. 滚轮滚动，Ctrl+滚轮缩放，Ctrl+0 还原，选中文字后 Ctrl+C 复制，Ctrl+A 全选
4. 顶部菜单栏：文件 / 编辑 / 主题 / 帮助（也可用 Alt+F / E / T / H 打开）
   「主题」菜单可切换浅色 / 深色（当前项带勾），不保存设置，启动时跟随系统
5. Ctrl+N 新建，Ctrl+S 保存（按文件原编码写回），Ctrl+Shift+S 另存为
6. 预览里直接点文字就能编辑：打字、退格、删除、回车分段，改完按 Ctrl+S 保存
   （代码块和表格请按 Ctrl+E 到源码编辑区改）
7. 在正文或源码编辑区点右键，弹出标签菜单：加粗、斜体、删除线、行内代码、
   链接、图片、标题 1/2/3、无序 / 有序 / 任务列表、引用、代码块、分割线；
   再点一次同一项可取消；Ctrl+Z 撤销，Ctrl+Y 重做
8. 链接改为 Ctrl+点击 用系统浏览器打开，普通点击只放光标
9. Ctrl+E 在渲染预览与源码编辑之间切换；编辑完再按 Ctrl+E 看效果

系统要求：Windows 10 / 11 x64
EOF
    cd dist
    rm -f "$NAME.zip"
    zip -r -q "$NAME.zip" "$NAME"
    rm -rf "$NAME"
    ls -l "$NAME.zip"'
