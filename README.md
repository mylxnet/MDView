# MDView

> **MDView** · C++ / Win32 + Direct2D · 小巧、免安装、便携的 Markdown 查看器

![Platform](https://img.shields.io/badge/Platform-Windows%2010%20%7C%2011%20x64-0078D4)
![Backend](https://img.shields.io/badge/Backend-C%2B%2B17%20%2F%20Win32-00599C)
![Rendering](https://img.shields.io/badge/Rendering-Direct2D%20%2B%20DirectWrite-4B8BBE)
![Size](https://img.shields.io/badge/Size-single%20exe%20in%20MB-brightgreen)
![Version](https://img.shields.io/badge/Version-v0.2.10-blue)
![Doc](https://img.shields.io/badge/Doc-DESIGN%20%7C%20PROJECT-lightgrey)

[English](#english) | [中文](#中文)

---

## 中文

### ✨ 这是什么

1. 一个只用来「看」Markdown 文件的小工具，双击就能开，不用装。
2. 只有**一个 exe**，拷到 U 盘或任意文件夹都能用，不写注册表、不联网。
3. 中文排版清晰：标题、段落、列表、引用、代码块、表格、分隔线都正常显示。
4. 占资源小，打开快，不会为了看一个 README 装几百 MB 的编辑器。
5. 现在是 v0.2.10，处于开发阶段，功能按 `doc/DESIGN.md` 与 `doc/EDITING_DESIGN.md` 的清单逐步落地。

### 🎯 核心特性

| 特性 | 描述 |
|---|---|
| 单文件便携 | 单个 `MDView.exe`，静态链接，无第三方 DLL，无运行时依赖 |
| 三种打开方式 | Ctrl+O 选择文件、把 .md 拖进窗口、命令行参数 `MDView.exe 文件.md` |
| Markdown 子集 | 标题 1–6、段落、列表、引用、代码块、GFM 表格、分隔线、任务列表 |
| 行内样式 | 粗体、斜体、删除线、行内代码、链接（`Ctrl+点击` 用系统浏览器打开，普通点击只放光标）、图片占位 |
| 顶部菜单栏 | 四类菜单：文件（新建 / 打开 / 保存 / 另存为）、编辑（源码切换 / 撤销 / 重做 / 剪切 / 复制 / 粘贴 / 全选）、主题（跟随系统 / 浅色 / 深色带 `✓`）、帮助（使用帮助 / 关于）；支持 `Alt+F / E / T / H` |
| 右键标签菜单 | 渲染视图与源码编辑区右键均为标签菜单：顶部复制 / 粘贴（与下方用分割线隔开），下方为加粗、斜体、删除线、行内代码、链接…、图片…、标题 1/2/3、无序 / 有序 / 任务列表、引用、代码块、分割线（共 15 个标签命令）；再点一次取消；`Shift+F10` / 菜单键同样弹出 |
| 阅读交互 | 滚轮滚动、自绘滚动条、50%–300% 缩放、选中文字复制、`Ctrl+A` 全选 |
| 文件操作 | 新建 `Ctrl+N`、保存 `Ctrl+S`（按原编码写回，保留原换行）、另存为 `Ctrl+Shift+S`；未保存时标题栏带 `*`；安全写盘（临时文件 + 替换）；只读文件拒绝保存 |
| 编辑源码 | `Ctrl+E` 切到系统 RichEdit 源码编辑区，改完再按 `Ctrl+E` 回渲染预览；打字即标未保存，保存时保留原编码与原换行 |
| 所见即所得 | 渲染视图里直接点文字出现光标：打字、退格、删除、回车分段，粗体/标题/列表即时重排；右键标签菜单插入 / 取消 15 种常用标签，支持撤销 / 重做；`Ctrl+S` 保留原编码与原换行；代码块和表格用 `Ctrl+E` 到源码区改 |
| 主题 | 启动跟随系统深色 / 浅色；顶部「主题」菜单选跟随系统 / 浅色 / 深色（当前项带 `✓`），不保存设置 |
| 单实例 | 已开窗口时再双击文件，唤醒原窗口并切换文件 |
| 状态栏 | 底部显示文件路径、字数、缩放比例、版本与署名 |
| 高分屏 | Per-Monitor V2 DPI，缩放不糊 |
| 署名 | 界面固定显示 `by Mr lin`，点击打开仓库 https://github.com/mylxnet/MDView |

### 📸 界面

| | |
|---|---|
| ![首屏](doc/images/01-overview.png) | ![代码与表格](doc/images/02-code-table.png) |
| 首屏 | 代码与表格 |
| ![选中复制](doc/images/03-selection.png) | ![空态](doc/images/04-empty.png) |
| 选中复制 | 空态 |

界面外观 demo 见 `prototype/ui-mock.html`（浏览器打开）。

### 🚀 快速开始

**用户（拿到即用）**

1. 下载 `MDView-v0.2.10-win-x64.zip`，解压到任意目录。
2. 双击 `MDView.exe`。
3. 把 .md 文件拖进窗口，或按 `Ctrl+O` 选择文件。

**开发者（从源码构建）**

前提：Windows 10/11 + WSL2（Ubuntu 22.04）+ Docker。Windows 侧不装编译器。

```bash
# 1. 构建镜像（首次约 2 分钟）
wsl -e sh -c 'docker build -t mdview-build:latest -f /mnt/e/app/md/scripts/Dockerfile /mnt/e/app/md/scripts'

# 2. 编译（产物：dist/MDView.exe）
wsl -e sh -c 'sh /mnt/e/app/md/scripts/build.sh'

# 3. 解析器单元测试
wsl -e sh -c 'docker run --rm -v /mnt/e/app/md:/src -w /src mdview-build:latest \
  sh -c "g++ -std=c++17 -O1 -o /tmp/t test/test_parser.cpp app/md_parser.cpp && /tmp/t"'
```

### 🛠️ 技术栈

| 层 | 选型 | 说明 |
|---|---|---|
| 语言 | C++17 | 只用标准库，无第三方依赖 |
| 窗口 | Win32 API | 系统标题栏，Per-Monitor V2 DPI |
| 绘制 | Direct2D 1.1 | 不透明渲染目标，ClearType 文本 |
| 文字 | DirectWrite | 微软雅黑正文 / Consolas 代码 |
| 解析 | 自写 CommonMark 子集解析器 | 约 700 行，纯逻辑，可单测 |
| 构建 | CMake + Ninja + mingw-w64（GCC 12） | 在 Debian 12 容器内交叉编译，静态链接 |

### 🔒 数据与隐私

- 全部在本机处理，**不联网**、不上传任何内容。
- 不写注册表，不生成配置文件；卸载就是删除 exe。
- 不记录打开过的文件历史。
- 链接只在点击时交给系统浏览器打开。

### 📁 项目结构

```
E:\app\md\
├─ CMakeLists.txt            构建脚本
├─ README.md                 使用者文档（本文件）
├─ CHANGELOG.md              变更记录
├─ VERSION                   版本号唯一来源
├─ app\                      主代码：入口、窗口、解析、布局、绘制、选区
├─ res\                      图标、manifest、版本资源
├─ scripts\                  构建与打包素材（Dockerfile / build.sh / package.sh）
├─ test\                     解析器单元测试与样例
├─ prototype\ui-mock.html    界面外观 demo（不参与构建）
├─ doc\                      设计方案、技术文档、状态交接
│   └─ images\               README 实拍截图
└─ dist\                     交付产物（MDView.exe / 发布 zip）
```

### 🖱️ 常用操作

| 想做什么 | 怎么做 |
|---|---|
| 打开文件 | `Ctrl+O`，或把文件拖进窗口，或 `MDView.exe 文件.md` |
| 新建 / 保存 / 另存为 | `Ctrl+N` / `Ctrl+S` / `Ctrl+Shift+S`（保存会按原编码与原换行写回） |
| 编辑 / 预览切换 | `Ctrl+E`：切到源码编辑区（系统 RichEdit，支持撤销、剪切、复制、粘贴）；再按 `Ctrl+E` 回渲染预览；新建文档自动进入编辑 |
| 渲染视图直接编辑 | 在标题、段落、列表项上点击出现光标；直接打字、`Backspace`、`Delete`、回车分段，`←` / `→` 移光标；拖动或 `Ctrl+A` 选中后打字替换或删除；`Ctrl+S` 保存（代码块 / 表格 / 分隔线需 `Ctrl+E` 到源码区改） |
| 放大 / 缩小 | `Ctrl` + 滚轮；`Ctrl+0` 还原 100% |
| 复制文字 | 拖动选中后 `Ctrl+C`；`Ctrl+A` 全选；或用顶部「编辑」菜单的剪切 / 复制 / 粘贴 / 全选 |
| 插入 / 取消标签 | 在正文点右键（或选中文字后右键）打开标签菜单，选加粗、斜体、删除线、行内代码、链接、图片、标题 1–3、无序 / 有序 / 任务列表、引用、代码块、分割线；再点一次同一项取消 |
| 撤销 / 重做 | `Ctrl+Z` / `Ctrl+Y`，或顶部「编辑」菜单 |
| 复制整段代码 | 点代码块右上角的复制图标 |
| 切换主题 | 启动时跟随系统深色 / 浅色；顶部「主题」菜单选跟随系统 / 浅色 / 深色（当前项带 `✓`），不保存设置 |
| 打开菜单 | 点顶部菜单栏，或按 `Alt+F / E / T / H` |
| 翻页 / 跳转 | `PageUp` / `PageDown`，`Home` 到顶，`End` 到底 |
| 打开链接 | `Ctrl+点击` 链接文字（用系统默认浏览器打开）；普通点击只放光标 |
| 关闭 | 点窗口关闭按钮 |

### 🐛 故障排查

| 症状 | 原因 / 修复 |
|---|---|
| 双击没反应 | 确认是 64 位 Windows 10/11；查看是否被安全软件拦截 |
| 中文显示成方框 | 系统缺少「微软雅黑」字体（精简系统常见），安装该字体后重开 |
| 打开文件提示编码错误 | 先试 UTF-8；GBK 文件会自动回退系统代码页，仍失败请另存为 UTF-8 |
| 文件很大打开慢 | 超过 32 MB 拒绝加载；超过 2 MB 只渲染前 20000 块 |
| 再次双击文件没开新窗口 | 这是单实例设计：会唤醒已有窗口并载入该文件 |
| 表格很宽、看不全 | 超宽表格按比例压缩并自动换行（长单词、URL、行内代码也按字符断行），表格宽度不超过正文栏，不做横向滚动 |
| 代码块单行很长、看不全 | 超宽代码行自动折行（长 URL 等无空格片段也按字符断行），代码块高度随折行增加 |

### 📜 更新日志

详见 [CHANGELOG.md](CHANGELOG.md)。

### 📄 许可证

MIT License。

---

## English

### What is this

MDView is a small, portable Markdown viewer for Windows 10/11 x64. It is one static exe: no installer, no registry writes, no network access. It renders headings, paragraphs, lists, quotes, code blocks, GFM tables and task lists with Direct2D and DirectWrite. Version v0.2.10, under development. Click text in the rendered preview to edit it in place: type, Backspace, Delete and Enter work directly. The top menu bar has four menus (File / Edit / Theme / Help, also Alt+F/E/T/H) and the right-click menu is a Markdown tag menu (bold, italic, strikethrough, inline code, link, image, heading 1-3, lists, quote, code block, rule). Open links with Ctrl+click. Press Ctrl+E to edit the Markdown source in a system RichEdit pane and Ctrl+E again to return to the rendered preview. Saving (Ctrl+S / Ctrl+Shift+S) keeps the original encoding and newlines.

### Tech Stack

C++17, Win32, Direct2D 1.1, DirectWrite, self-written Markdown parser, CMake + Ninja with mingw-w64 (GCC 12) cross-compiled in a Debian 12 container.

### Quick Start

1. Unzip `MDView-v0.2.10-win-x64.zip`.
2. Run `MDView.exe`.
3. Drag a `.md` file into the window, or press `Ctrl+O`.

Build from source (Windows + WSL2 + Docker, no compiler on Windows):

```bash
wsl -e sh -c 'docker build -t mdview-build:latest -f /mnt/e/app/md/scripts/Dockerfile /mnt/e/app/md/scripts'
wsl -e sh -c 'sh /mnt/e/app/md/scripts/build.sh'
```

### Data & Privacy

All rendering is local. No network access, no telemetry, no registry, no config files, no file history.

### License

MIT.
