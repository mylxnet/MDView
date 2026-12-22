# MDView 开发技术文档

> 版本 v0.2.0 · by Mr lin · 最后修改：2026-12-17 · 文档对应代码分支：main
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
| `menu.cpp` | 自绘弹出菜单（菜单栏与右键标签菜单共用）：布局、绘制（含勾选列）、命中、键鼠、模态循环 | 颜色由调用方按主题传入 |
| `edit.cpp` | 加载 `Msftedit.dll`、创建 RichEdit 子窗口、主题与字体、文本读写、布局、编辑命令（撤销/剪切/复制/粘贴/全选） | 不管解析与保存 |
| `scrollbar.cpp` | 轨道与滑块绘制、拖动映射、滚轮步长换算 | 不管内容 |
| `util.cpp` | 读文件（编码嗅探并返回原编码）、按原编码原子写盘（临时文件 + `ReplaceFileW`）、文件时间戳、剪贴板、路径 | 不管界面与对话框 |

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
4. 文本块：创建 `IDWriteTextLayout`；代码块启用 `DWRITE_WORD_WRAPPING_EMERGENCY_BREAK` 自动折行（长 URL 等无空格片段也按字符断行），并让出右上角复制按钮的宽度，`GetMetrics()` 取高度。
5. 表格：
   - 每列宽度先算「无折行时该列最长单元格宽度」（`GetMetrics().widthIncludingTrailingWhitespace`，限制在 60–400 px）。
   - 总宽超 `W` 则二分缩放系数等比压缩，每列不低于最低列宽（列数过多时最低列宽降为 `W / 列数`），保证表格总宽不超过正文栏。
   - 每个单元格按列宽建 `IDWriteTextLayout` 并启用 `DWRITE_WORD_WRAPPING_EMERGENCY_BREAK`（长单词、URL、行内代码按字符断行），行高取该行最大高度 + 上下内边距 14 px。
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
| 加速键表 | 消息循环里 `TranslateAccelerator`：`Ctrl+N` 新建、`Ctrl+O` 打开、`Ctrl+S` 保存、`Ctrl+Shift+S` 另存为、`Ctrl+E` 切换编辑/预览；RichEdit 有焦点时也生效，统一转成 `WM_COMMAND` |
| `WM_COMMAND` | 加速键命令；RichEdit 的 `EN_CHANGE`（ID 101）：取回文本、置未保存标记、刷新字数 |
| `WM_KEYDOWN` + Ctrl（预览） | `A` 全选、`C` 复制、`0` 还原缩放；`VK_APPS` / `Shift+F10` 弹标签菜单；编辑模式下主窗口不处理（按键交 RichEdit） |
| `WM_SYSKEYDOWN` | `Alt+F / E / T / H` 打开顶部菜单栏对应菜单；RichEdit 有焦点时由子类化转发 |
| `WM_CONTEXTMENU` | 预览：右键标签菜单（加粗 / 斜体 / 删除线 / 行内代码 / 链接… / 图片… / 标题 1–3 / 无序 / 有序 / 任务列表 / 引用 / 代码块 / 分割线，菜单栏与状态栏不响应）；编辑（子类化转来）：同一份标签菜单 |
| `WM_LBUTTONDOWN` | 顶部菜单栏命中（`MenuBarHit` → `OpenMenuBarMenu`）、代码块复制按钮、滚动条、正文光标 / 选区；菜单栏下方才进入正文逻辑 |
| `WM_MOUSEMOVE` / `WM_LBUTTONDOWN` | 代码块复制按钮的悬停与点击（`CodeCopyHit`） |
| `WM_TIMER` | 复制成功后 1.2 秒清除对勾提示 |
| `WM_CHAR` | 渲染视图编辑：可打印字符与 Tab 插入光标处；控制字符忽略（退格 / 回车走 `WM_KEYDOWN`） |
| `WM_KEYDOWN` 无 Ctrl（渲染视图编辑） | `Backspace` / `Delete` 删除、`Return` 回车分段、`←` / `→` 移光标；光标未激活或编辑模式下不处理 |
| `WM_KEYDOWN` 无 Ctrl（其余） | PageUp/PageDown 翻屏、Home/End 首尾、上下方向键 40 px |
| `WM_TIMER`（光标） | 530 ms 切换 `caretShown` 重绘，实现光标闪烁 |
| `WM_SETFOCUS` / `WM_KILLFOCUS` | 获得焦点重置光标闪烁；失去焦点停定时器并隐藏光标 |
| `WM_LBUTTONDOWN` | 命中测试取 (block, offset)，开始选区；在滚动条区域则开始拖动 |
| `WM_MOUSEMOVE` | 拖动选区扩展 / 拖动滚动条 / 链接悬停 |
| `WM_LBUTTONUP` | 结束拖动 |
| `WM_DROPFILES` | 取第一个路径，加载 |
| `WM_COPYDATA` | 单实例转发来的路径，加载 |
| `WM_SETCURSOR` | 链接用 `IDC_HAND`，选区内用 `IDC_IBEAM` |
| `WM_CLOSE` | 有未保存改动先问「是 / 否 / 取消」；取消则不关；否则销毁窗口 |

缩放档位：50%、75%、100%、125%、150%、200%、250%、300%；Ctrl+滚轮按 10% 步进并就近吸附。

---

## 八、文件读取与编码

1. 打开用 `CreateFileW(... FILE_SHARE_READ)`，读全部到 `std::vector<char>`。
2. 嗅探顺序：UTF-8 BOM → UTF-16 LE BOM → UTF-16 BE BOM → 无 BOM 但内容为合法 UTF-8 → 否则 `MultiByteToWideChar(CP_ACP)`。
3. 含 NUL 字节且非 UTF-16 → 判定为非文本，拒绝。
4. 上限 32 MB；超过提示后返回。
5. 失败信息用 `FormatMessageW` 取系统文案，拼上路径显示在状态栏。

字数统计：非空白字符数（中文按字计，`iswspace` 过滤）。

### 8.1 写回（v0.1.18）

1. 读文件时把识别到的编码写入 `FileEncoding`（`Utf8` / `Utf8Bom` / `Utf16LE` / `Utf16BE` / `Ansi`），存进 `App`。
2. 保存时按原编码重新编码（UTF-8/UTF-16 带 BOM；ANSI 用 `CP_ACP` 且 `WC_NO_BEST_FIT_CHARS`，有字符无法表示时拒绝保存）；正文逐字写回，不做换行转换，CRLF / LF 原样保留。
3. 安全写盘：拒绝只读文件 → 写同目录临时文件 `<path>.mdview.<pid>.tmp` → `FlushFileBuffers` → `ReplaceFileW` 整体替换（目标不存在用 `MoveFileExW`）→ 失败删除临时文件并报系统错误。
4. 外部改动检测：打开/保存后记下 `FileStamp{ writeTime, size }`，覆盖原文件前再取一次，不一致就弹确认。
5. 未保存状态：`App::dirty`；标题栏 `MDView *`；新建未保存文档 `path` 为空、状态栏显示「未命名」。

### 8.3 渲染视图直接编辑（v0.2.0，所见即所得第一步）

1. 解析器为标题、段落、列表项记录源码映射：`Block::srcBegin/srcEnd`（可编辑内容范围）、`plainToSrc`（渲染文本每个边界对应的源码偏移，大小 = text.size() + 1）、`plainSrcBegin/plainSrcEnd`（每个渲染字符的源码起止）。行内解析同步记录每个输出字符的源码位置（转义、行内代码、链接、自动链接、强调都包含）；列表续行与引用子块按行内位置换算绝对偏移。
2. `LayoutBlock` 携带同样的映射；`App::editSrc` 始终保存规范化 LF 源码（`ToLf`），写盘前用 `ApplyNewline` 还原原换行风格。非编辑状态下 `g_app.text` 仍为原样全文，不编辑直接保存字节不变。
3. 点击可编辑块：`HitTestText` 得到渲染偏移，经 `BoundaryToSrc` 转成 `caretSrc`（源码偏移，光标以它为准）；`CaretFromSrc` 把源码偏移反算回块与渲染偏移用于绘制，落在块间空隙时退到相邻块边缘。`caretOn` / `caretShown` 控制光标显示，500 ms 定时器闪烁。
4. 编辑函数：`InsertRenderedText`（选区或光标处插入）、`BackspaceRendered` / `DeleteRendered`（选区删除或单字删除，按 `plainSrcBegin/End` 定位）、`EnterRendered`（插入 `\n\n`，块首时保持光标在插入前）、`MoveRenderedCaret`（左右移光标，跨块）。所有改动走 `CommitEdit`：替换 `editSrc` 区间 → 更新 `g_app.text`、重新 `ParseMarkdown`、字数、置未保存标记、`RebuildLayout`、重置光标闪烁并保持光标可见。
5. 键盘：`WM_CHAR` 处理可打印字符与 Tab；`WM_KEYDOWN`（无 Ctrl）处理 `VK_BACK` / `VK_DELETE` / `VK_RETURN` / `VK_LEFT` / `VK_RIGHT`；`Ctrl+E` 由加速键表切到 RichEdit，进入时清光标，回来时重新解析并隐藏光标。
6. 渲染：`RenderDocument` 新增 `showCaret / caretBlock / caretOffset`，用 `IDWriteTextLayout::HitTestTextPosition` 取字符位置画 1.5 px 竖线。

### 8.2 源码编辑区（v0.1.19）

1. 运行时 `LoadLibraryW(L"Msftedit.dll")`，用 `RICHEDIT50W` 创建子窗口（ID 101），样式 `WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | ES_NOHIDESEL`。
2. 创建后发 `EM_SETEVENTMASK(ENM_CHANGE)`，否则 RichEdit 不发 `EN_CHANGE`；子窗口用 `GWLP_WNDPROC` 子类化，`WM_DROPFILES` 与 `WM_CONTEXTMENU` 转给主窗口。
3. 进入编辑：`SetWindowTextW` 填当前源码（`syncingEdit` 屏蔽 `EN_CHANGE`）、`EM_EMPTYUNDOBUFFER` 清撤销、`ShowWindow` + `SetFocus`。
4. 离开编辑 / 保存前：`GetWindowTextW` 取回（RichEdit 统一 CRLF），`ApplyNewline` 归一到装载时记录的换行风格，更新 `g_app.text` 与字数。
5. 主题：`EM_SETBKGNDCOLOR` + `CHARFORMAT2W`（CFM_FACE/CFM_SIZE/CFM_COLOR，Consolas 12pt，`SCF_ALL` 与 `SCF_SELECTION` 各设一次）。
6. 布局：`WM_SIZE` / `WM_DPICHANGED` / 进入编辑时重排，高 = 客户区高 − 状态栏高，`EM_SETMARGINS` 左右 28 px（按 DPI 缩放）。

---

## 九、选中与复制

- 命中测试：`IDWriteTextLayout::HitTestPoint` → `textPosition`；表格先定位行列单元格，再在单元格布局内命中。
- 选区规范化：`(anchor, focus)` 排序，得到 `[from, to)`。
- 高亮：`HitTestTextRange(from, len, 0, 0, rects, ...)` 得每行矩形，按块裁剪绘制。
- 复制：按块遍历，取 `from/to` 之间的子串；块之间补 `\n`，表格行补 `\t`。写入剪贴板用 `CF_UNICODETEXT`。
- 链接点击：`WM_LBUTTONUP` 时若命中 Link span 且选区未激活 → `ShellExecuteW(L"open", url)`，仅允许 `http/https/mailto`。

---

## 十、单实例与命令行

1. `CreateMutexW(nullptr, TRUE, L"Local\\MDView.SingleInstance.v1")`，`ERROR_ALREADY_EXISTS` 则走转发。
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
| 磁盘文件被删/改 | 不监控；保存覆盖前发现改动或删除时先弹确认；另存为/重开可恢复 |
| 保存失败（只读、权限、占用、编码） | 弹「保存失败：原因」，原文件不动，未保存标记保留 |

编码约定：不用异常做流程控制；不用 `new`，用 `std::vector` / `std::wstring`；COM 用 `ComPtr`。

---

## 十三、测试

| 层 | 方式 | 何时跑 |
|---|---|---|
| 解析器 | `test/test_parser.cpp` 断言用例，容器内 g++ 直接跑 | 每次改解析器 |
| 渲染/交互 | 你在 Windows 双击 `dist\MDView.exe`，用 `test/samples/` 的样例逐项目视检查 | 每次出 exe |
| 编码 | 样例含 UTF-8、UTF-8 BOM、UTF-16 LE、GBK 四种 | 同上 |
| 文件可写（v0.1.18） | 实机脚本：五种编码 Ctrl+S 往返字节不变、另存为、新建→另存为、只读拒绝、外部改动确认、关窗确认 | 每次改保存逻辑 |
| 编辑区（v0.1.19） | 实机脚本：Ctrl+E 往返不改字节、五种编码编辑后保存保持原编码与原换行、打字变脏、新建两行存成 CRLF、编辑后关窗确认 | 每次改编辑逻辑 |
| 所见即所得（v0.2.0） | 实机脚本：点击标题/段落/列表/粗体内部输入、退格、删除、回车分段（首/中/末）、左右移光标、选区删除、Ctrl+E 回源码、UTF-8 LF 与 UTF-8 BOM CRLF 保持 | 每次改渲染视图编辑 |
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
