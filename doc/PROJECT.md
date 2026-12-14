# MDView 开发技术文档

> 版本 v0.1.0 · by Mr lin · 文档对应代码分支：main
> 配套：[DESIGN.md](DESIGN.md)（设计方案）· [PROJECT_STATE.md](PROJECT_STATE.md)（状态与交接）

---

## 一、构建环境

### 1.1 环境形态

**Windows 上不装任何工具链**。编译全部在 WSL 的 Docker 容器内完成：

```
Windows 项目目录 E:\app\md
   ↕ 绑定挂载 /mnt/e/app/md
WSL2 Ubuntu 22.04 → docker（引擎 29.8.1）
   ↕
debian:12 容器：g++-mingw-w64-x86-64 (GCC 12) + cmake + ninja
```

约束（实测得出，不可改）：

1. 容器必须用 `--network host`。默认桥接网络下 apt 只有约 86 kB/s，加 host 网络后 3.5 MB/s。
2. apt 源改 `mirrors.ustc.edu.cn`（容器内 DNS 解析正常，阿里云亦可）。
3. 容器每次用 `--rm` 启动，镜像 `mdview-build:latest` 本地保留，删掉可重建（约 2 分钟）。

### 1.2 镜像

`scripts/Dockerfile`：

```dockerfile
FROM debian:12
RUN sed -i 's@deb.debian.org@mirrors.ustc.edu.cn@g; s@security.debian.org@mirrors.ustc.edu.cn@g' \
      /etc/apt/sources.list.d/debian.sources \
 && apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      g++-mingw-w64-x86-64 cmake ninja-build zip \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /src
```

构建镜像：

```bash
wsl -e sh -c 'docker build -t mdview-build:latest -f /mnt/e/app/md/scripts/Dockerfile /mnt/e/app/md/scripts'
```

### 1.3 编译

`scripts/build.sh`：

```bash
#!/bin/sh
set -e
docker run --rm --network host \
  -v /mnt/e/app/md:/src -w /src mdview-build:latest \
  sh -c 'cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=scripts/mingw-x64.cmake -DCMAKE_BUILD_TYPE=Release && cmake --build build && cp build/MDView.exe dist/MDView.exe && x86_64-w64-mingw32-strip dist/MDView.exe'
ls -l dist/MDView.exe
```

`build/` 目录留在容器可写的挂载点内，收尾时删除；`dist/` 只放最终 exe。

### 1.4 关键编译参数

| 参数 | 作用 |
|---|---|
| `-mwindows` | GUI 子系统，不弹控制台 |
| `-static -static-libgcc -static-libstdc++` | 静态链接 C++ 运行库与 pthread，单 exe 免依赖 |
| `-municode` | 宽字符入口 `wWinMain` |
| `-O2 -DNDEBUG` | Release |
| `-DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00` | 目标 Windows 10 |
| `windres` | 编译 `res/app.rc`（图标 + manifest + 版本信息） |
| `-ld2d1 -ldwrite -lwindowscodecs -lcomctl32 -lshell32 -lole32 -luuid` | 系统库 |

---

## 二、源码职责

| 文件 | 职责 | 不做什么 |
|---|---|---|
| `main.cpp` | `wWinMain`、命令行解析、单实例互斥体、转发 `WM_COPYDATA` | 不画界面 |
| `win_main.cpp` | 注册窗口类、创建窗口、消息循环、拖放 `DragAcceptFiles`、快捷键、`WM_PAINT` 调度 | 不含排版细节 |
| `gfx.cpp` | `ID2D1Factory`、`IDWriteFactory`、格式（正文/粗体/斜体/代码/标题 × 6）、设备丢失重建 | 不含业务绘制 |
| `doc_model.h` | `Block`、`InlineSpan`、`Document` 定义 | 不含逻辑 |
| `md_parser.cpp` | `ParseDocument(const std::wstring&) -> Document` | 不碰 Win32 GUI |
| `layout.cpp` | `LayoutDocument(Document&, float columnWidth, float zoom)`、块高度、表格列宽、总高度 | 不画 |
| `render.cpp` | `RenderDocument(ID2D1RenderTarget*, ...)`、裁剪、背景、选区高亮 | 不改模型 |
| `selection.cpp` | 命中测试、选区区间、取选区文字 | 不管滚动条 |
| `menu.cpp` | 自绘右键菜单：布局、绘制、命中、键鼠、模态循环 | 颜色由调用方按主题传入 |
| `scrollbar.cpp` | 轨道与滑块绘制、拖动映射、滚轮步长换算 | 不管内容 |
| `util.cpp` | 读文件（编码嗅探）、字数统计、路径、错误文案 | — |

---

## 三、核心数据结构

```cpp
struct Document {
    std::wstring path;
    std::wstring raw;                 // 全文（宽字符）
    std::vector<Block> blocks;
    size_t charCount = 0;             // 非空白字符数
    bool truncated = false;           // 是否因超限被截断
};

struct LayoutBlock {
    float y = 0;                      // 相对文档顶部的偏移（DIP）
    float height = 0;
    float indent = 0;                 // 列表/引用缩进
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;   // 非表格块
    std::vector<std::vector<Microsoft::WRL::ComPtr<IDWriteTextLayout>>> cells; // 表格
    std::vector<float> colWidths;
    std::vector<float> rowHeights;
};

struct LayoutDoc {
    float contentWidth = 0;           // 栏宽
    float totalHeight = 0;
    std::vector<LayoutBlock> blocks;
};

struct Selection {
    bool active = false;
    size_t anchorBlock = 0, anchorOffset = 0;
    size_t focusBlock = 0,  focusOffset = 0;   // 规范化后 anchor <= focus
};
```

`ComPtr` 用 `Microsoft::WRL::ComPtr`，GCC 下需包含 `<wrl/client.h>`；若该头文件在 MinGW 中不可用，退化为自写 30 行 `ComPtr<T>`（探针阶段确认，二选一）。

---

## 四、解析器

### 4.1 预处理

1. 统一换行：`\r\n`、`\r` → `\n`。
2. 去掉 UTF-8 BOM（`EF BB BF`）与 UTF-16 BOM。
3. 行切分保留行号，供错误提示使用。

### 4.2 块级主循环

```
i = 0
while i < lines.size():
    若 围栏开始 → 收集到配对围栏（未配对则到文末），生成 CodeBlock
    否则若 ATX 标题 → Heading(level, 行内解析(标题文本))
    否则若 分隔线 → Rule
    否则若 表格头 + 对齐行 → 解析表头/分隔/数据行 → Table
    否则若 引用 → 去掉 "> " 后递归解析一层，合并为 Quote 内的块（v0.1 只支持单层）
    否则若 列表标记 → 收集同缩进连续项，每项一个 ListItem
    否则若 4 空格缩进 → 收集连续缩进行 → CodeBlock
    否则若 HTML 块 → 收集连续行 → Paragraph（纯文本）
    否则 → 段落：收集到空行/其它块开始为止，行内解析
```

### 4.3 行内解析

扫描字符，维护「待定分隔符栈」`pending`。遇到：

| 输入 | 处理 |
|---|---|
| `**`、`***`、`*`、`_`、`~~` | 入栈（记录起点与类型） |
| `` ` `` | 找下一个相同长度反引号，区间内不解析，生成 Code span |
| `[` | 记忆起点，找到 `](` 后取 URL，生成 Link span |
| `<http...>` | 直接生成 Link span，URL = 尖括号内容 |
| `!` 后接 `[` | 生成 Image span（渲染为占位框） |
| `\` + 标点 | 输出该标点原文 |
| 其它 | 追加到文本 |

收尾时未闭合的标记按普通字符输出，不报错。

### 4.4 表格

- 列数 = 表头单元格数；数据行不足补空单元格，多余丢弃。
- 对齐：`---` 左、`:--:` 中、`---:` 右。
- 转义：单元格内 `\|` 视为竖线。

### 4.5 测试

`test/test_parser.cpp` 是纯 C++，不依赖 Win32，用宿主机（容器内 g++）直接编译运行：

```bash
docker run --rm -v /mnt/e/app/md:/src -w /src mdview-build:latest \
  sh -c 'g++ -std=c++17 -O1 -o /tmp/t test/test_parser.cpp app/md_parser.cpp && /tmp/t'
```

用例清单见 `doc/PROJECT_STATE.md` 第五节。

---

## 五、布局

1. 输入：`Document`、栏宽 `W`、缩放 `z`（0.5–3.0）。
2. 所有 DIP 尺寸先按基准字号 16 计算，再整体乘 `z`；字体大小因此取 `16 * z`。
3. 每个块的可用宽度 = `W − indent`。
4. 文本块：创建 `IDWriteTextLayout`（`DWRITE_WORD_WRAPPING_WRAP`，代码块用 `NO_WRAP`），`GetMetrics()` 取高度。
5. 表格：
   - 每列宽度先算「无折行时该列最长单元格宽度」（`GetMetrics().widthIncludingTrailingWhitespace`，限制在 60–400 px）。
   - 总宽超 `W` 则等比压缩，最低 60 px。
   - 每个单元格按列宽建 `IDWriteTextLayout`，行高取该行最大高度 + 上下内边距 14 px。
6. 块间距：段落 14，标题上 30/下 12，列表项 4，引用 16，分隔线 26，代码块 16（均乘 `z`）。
7. 累加得 `y` 与 `totalHeight`。

宽度变化（`WM_SIZE`）、缩放变化、DPI 变化 → 释放全部 `IDWriteTextLayout`，重新布局。文档 2 MB 以内可接受。

---

## 六、绘制

```
WM_PAINT:
  BeginDraw
  Clear(#FFFFFF)
  计算可视区 [scrollY, scrollY + clientH]
  二分找首个 y+h >= scrollY 的块
  逐块绘制直到 y > scrollY + clientH:
     选区高亮（先画 #B6DCFF 矩形）
     DrawTextLayout(原点 x = margin + indent, y = blockY - scrollY)
    表格画边框线、表头底色
    代码块画圆角矩形底 + 边框，再 DrawTextLayout
    分隔线画 1 px
  EndDraw
  若返回 D2DERR_RECREATE_TARGET → 重建设备资源并 InvalidateRect
```

- 文本抗锯齿：`SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE)`，要求 target 为不透明。
- 选区高亮在文字下方绘制，不改变文字颜色。
- 光标形状：悬停在链接上时 `IDC_HAND`。

---

## 七、窗口消息与交互

| 消息 | 处理 |
|---|---|
| `WM_CREATE` | 初始化 gfx、创建滚动条参数、读命令行文件 |
| `WM_SIZE` | 更新渲染目标尺寸、重算布局 |
| `WM_DPICHANGED` | `SetDpi` 重建格式、`SetWindowPos` 采纳建议矩形、重排 |
| `WM_MOUSEWHEEL` | `scrollY -= delta/120 * 3 * lineHeight`，钳制后重绘 |
| `WM_KEYDOWN` + Ctrl | `O` 打开、`A` 全选、`C` 复制、`0` 还原缩放 |
| `WM_CONTEXTMENU` | 正文右键菜单：打开… / 复制 / 全选（状态栏区域不响应） |
| `WM_MOUSEMOVE` / `WM_LBUTTONDOWN` | 代码块复制按钮的悬停与点击（`CodeCopyHit`） |
| `WM_TIMER` | 复制成功后 1.2 秒清除对勾提示 |
| `WM_KEYDOWN` 无 Ctrl | PageUp/PageDown 翻屏、Home/End 首尾、方向键 40 px |
| `WM_LBUTTONDOWN` | 命中测试取 (block, offset)，开始选区；在滚动条区域则开始拖动 |
| `WM_MOUSEMOVE` | 拖动选区扩展 / 拖动滚动条 / 链接悬停 |
| `WM_LBUTTONUP` | 结束拖动 |
| `WM_DROPFILES` | 取第一个路径，加载 |
| `WM_COPYDATA` | 单实例转发来的路径，加载 |
| `WM_SETCURSOR` | 链接用 `IDC_HAND`，选区内用 `IDC_IBEAM` |
| `WM_CLOSE` | 销毁窗口，释放资源 |

缩放档位：50%、75%、100%、125%、150%、200%、250%、300%；Ctrl+滚轮按 10% 步进并就近吸附。

---

## 八、文件读取与编码

1. 打开用 `CreateFileW(... FILE_SHARE_READ)`，读全部到 `std::vector<char>`。
2. 嗅探顺序：UTF-8 BOM → UTF-16 LE BOM → UTF-16 BE BOM → 无 BOM 但内容为合法 UTF-8 → 否则 `MultiByteToWideChar(CP_ACP)`。
3. 含 NUL 字节且非 UTF-16 → 判定为非文本，拒绝。
4. 上限 32 MB；超过提示后返回。
5. 失败信息用 `FormatMessageW` 取系统文案，拼上路径显示在状态栏。

字数统计：非空白字符数（中文按字计，`iswspace` 过滤）。

---

## 九、选中与复制

- 命中测试：`IDWriteTextLayout::HitTestPoint` → `textPosition`；表格先定位行列单元格，再在单元格布局内命中。
- 选区规范化：`(anchor, focus)` 排序，得到 `[from, to)`。
- 高亮：`HitTestTextRange(from, len, 0, 0, rects, ...)` 得每行矩形，按块裁剪绘制。
- 复制：按块遍历，取 `from/to` 之间的子串；块之间补 `\n`，表格行补 `\t`。写入剪贴板用 `CF_UNICODETEXT`。
- 链接点击：`WM_LBUTTONUP` 时若命中 Link span 且选区未激活 → `ShellExecuteW(L"open", url)`，仅允许 `http/https/mailto`。

---

## 十、单实例与命令行

1. `CreateMutexW(nullptr, TRUE, L"Local\\MDView.SingleInstance")`，`ERROR_ALREADY_EXISTS` 则走转发。
2. 找窗口：`FindWindowW(L"MDViewMainWindow", nullptr)`。
3. 转发：`WM_COPYDATA`，`cbData = (len + 1) * sizeof(wchar_t)`；接收方按 `cbData` 校验后取串。
4. 转发后退出，退出码 0。
5. 命令行只认第一个参数；`--version` 弹 MessageBox 显示版本与署名。

---

## 十一、版本号

三处同号，改版本要同时改：

| 位置 | 文件 |
|---|---|
| 唯一来源 | `VERSION`（内容 `0.1.0`） |
| 编译期定义 | `CMakeLists.txt` 读 `VERSION` → `-DMDVIEW_VERSION="0.1.0"` |
| 资源版本 | `res/app.rc` 的 `FILEVERSION` / `PRODUCTVERSION` / 字符串表（由 `build.sh` 用 sed 从 `VERSION` 写入） |
| 界面显示 | 状态栏右侧 `v0.1.0 · by Mr lin`，来自 `MDVIEW_VERSION` |

---

## 十二、错误处理

| 场景 | 处理 |
|---|---|
| D2D/DWrite 创建失败 | 弹 MessageBox 说明缺少系统组件并退出（不静默） |
| 设备丢失 | 释放全部设备相关资源，重建后重绘 |
| 解析器异常输入 | 不抛异常；解析器只返回模型，空模型显示空态 |
| 渲染目标尺寸 0 | 跳过绘制（最小化时） |
| 磁盘文件被删/改 | 不监控，重开即可（v0.1 不做热重载） |

编码约定：不用异常做流程控制；不用 `new`，用 `std::vector` / `std::wstring`；COM 用 `ComPtr`。

---

## 十三、测试

| 层 | 方式 | 何时跑 |
|---|---|---|
| 解析器 | `test/test_parser.cpp` 断言用例，容器内 g++ 直接跑 | 每次改解析器 |
| 渲染/交互 | 你在 Windows 双击 `dist\MDView.exe`，用 `test/samples/` 的样例逐项目视检查 | 每次出 exe |
| 编码 | 样例含 UTF-8、UTF-8 BOM、UTF-16 LE、GBK 四种 | 同上 |
| 回归 | 每次发版前跑一遍样例清单 | 发版前 |

---

## 十四、打包

`scripts/package.sh`：

```bash
#!/bin/sh
set -e
V=$(cat VERSION)
NAME="MDView-v${V}-win-x64"
rm -rf "dist/$NAME" && mkdir -p "dist/$NAME"
cp dist/MDView.exe "dist/$NAME/"
printf 'MDView v%s (by Mr lin)\n\n双击 MDView.exe，把 .md 文件拖进窗口即可查看。\n' "$V" > "dist/$NAME/README.txt"
cd dist && zip -r "$NAME.zip" "$NAME" && rm -rf "$NAME"
```

产物：`dist\MDView-v0.1.0-win-x64.zip`，作为 Release 附件（ASCII 文件名）。

---

## 十五、编码规范

- 4 空格缩进，UTF-8 源文件，函数命名 `PascalCase`，成员变量 `m_camel`，常量 `kCamel`。
- 每个文件顶部 3 行注释：职责、作者、最后修改日期。
- 注释写「为什么」，不写「做了什么」。
- 单函数不超过 80 行；单文件不超过 800 行。
- 不用 `using namespace std;` 于头文件。
