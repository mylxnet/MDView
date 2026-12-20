# MDView 视图编辑「MD 标签」开发技术文档（v0.2.5 – v0.2.7）

> 基线 v0.2.4 · 规划版本 v0.2.5 – v0.2.7 · by Mr lin · 2026-12-20 · **状态：v0.2.5 已实现并打包（2026-12-20）**
> 配套：[EDITING_DESIGN.md](EDITING_DESIGN.md)（设计方案）· [PROJECT.md](PROJECT.md)（环境、构建、保存、打包）· [PROJECT_STATE.md](PROJECT_STATE.md)（状态与交接）

本文只写「怎么改代码」：在 v0.2.4 现有源码上，按 v0.2.5 / v0.2.6 / v0.2.7 三个批次实现设计文档中的功能。需求与行为以 `EDITING_DESIGN.md` 为准，本文不重复规则，只给代码落点、函数设计、数据结构和实施顺序。

---

## 一、现状基线与代码地图

### 1.1 数据流（v0.2.4）

```
editSrc（规范化 LF 源码，唯一数据）
   │  CommitEdit / ApplySrcReplace
   ▼
ParseMarkdown(editSrc) → doc（Block 树；标题/段落/列表/引用子块/代码块带源码映射）
   │
   ▼
RebuildLayout：BuildLayout → AddPendingLineBlock（空行占位）→ 滚动钳制 → UpdateScrollbar
   │
   ▼
DrawFrame：RenderDocument（正文、选区、光标、复制按钮、滚动条）+ RenderStatusBar
```

- 渲染视图编辑全部通过 `CommitEdit(hwnd, eraseFrom, eraseTo, ins)` 提交；它压撤销栈 `RenderedEditStep{from, removed, inserted, caretBefore, caretAfter}`，再调 `ApplySrcReplace` 更新 `editSrc` / `text` / `doc` / 字数 / 未保存标记、清选区、重排、重置光标闪烁、保证光标可见。`UndoRendered` / `RedoRendered` 反向调用 `ApplySrcReplace`。
- 光标以源码偏移 `g_app.caretSrc` 为准；`CaretFromSrc` 把源码偏移换成 `{block, offset}` 绘制；`BoundaryToSrc` 把块内偏移换回源码偏移。
- 可编辑块（标题、段落、列表项、引用子块、非空围栏代码块）在解析时去掉标记，只输出渲染纯文本，用 `plainToSrc`（边界表）、`plainSrcBegin/End`（逐字符起止）把渲染偏移映射回源码。v0.2.5 继续沿用这套映射；v0.2.6 改为原文一一对应。
- 行标签继承（v0.2.4）：`LineLabel` / `RawLineLabel` / `BuildLineLabel` / `HardEnterInsert` / `SoftEnterInsert` 在 `main.cpp` 前半段，全部依赖 `LayoutBlock` 的 `srcBegin`、`plainSrcBegin` 与 `editSrc`。
- 选区 `g_app.sel{anchor, focus}` 是 `{block, offset}`；`SelectionSrcRange` 转成源码区间；`SelectedText` 取文字；选区在 `ApplySrcReplace` 中清空。
- 源码模式：`g_app.edit`（RichEdit 子窗口，ID 101）用 `EditSubclassProc` 子类化；`EnterEditMode` / `LeaveEditMode` 用 `SyncEditFromApp` / `PullTextFromEdit` 同步；`LayoutEditControl(edit, parent, dpi, statusHeight)` 负责把控件铺到状态栏上方。

### 1.2 文件与关键符号

| 文件 | 现有职责与关键符号（实现前先对照） |
|---|---|
| `app/main.cpp` | `App g_app`（`caretSrc`、`caretOn`、`sel`、`editSrc`、`undoStack/redoStack`、`editMode`、`edit`、`gfx`、`bar`、`scrollY`、`needLayout` 等）；`ContentHeightDip`、`ClampScroll`、`ScrollTo/By`、`RebuildLayout`、`AddPendingLineBlock`、`ApplyCursor`；`BoundaryToSrc`、`CaretFromSrc`、`SelectionSrcRange`、`EditableBlockAtSrc`；`ApplySrcReplace`、`CommitEdit`、`UndoRendered`、`RedoRendered`、`InsertRenderedText`、`EnterRendered`、`SoftBreakRendered`、`BackspaceRendered`、`DeleteRendered`、`MoveRenderedCaret`；`CodeCopyHit`、`CopyCodeBlock`、`LinkAt`、`OpenLink`；`ShowContextMenu`（含 `kMenu*` 常量）、`HandleMouseMove`、`DrawFrame`、`ToggleTheme`、`SystemDarkTheme`、`EnterEditMode`、`LeaveEditMode`、`ToggleEditMode`、`LoadPath`、`NewDoc`、`Save/SaveTo/SaveAsDialog`、`CopySelection`、`SelectAll`；`WndProc`；`EditSubclassProc`；`wWinMain`（加速键表） |
| `app/menu.h/.cpp` | `MenuEntry{text, shortcut, id, enabled, separator}`；`ShowAppMenu(owner, dark, entries, screenPt)`：自绘弹窗、模态消息循环、返回选中 id（0 = 取消）。调色板 `Palette` 按主题取色。不依赖 `App` |
| `app/doc_model.h` | `BlockType`、`InlineStyle`、`InlineSpan`、`TableCell`、`Block`（`text`、`spans`、`srcBegin/srcEnd`、`plainToSrc`、`plainSrcBegin/End`、`children`）、`Document` |
| `app/md_parser.cpp` | `ParseMarkdown`、`ParseBlocks`、`ParseInline` / `ParseInlineInto`、`TryParseLink`、`FindClosingRun`、`HeadingLevel`、`HeadingContentRange`、`IsRule`、`ParseFenceOpen` / `IsFenceClose`、`ParseListMark`、`IsQuoteLine`、`StartsNewBlock`、`BuildBoundaryMap`、`ContigCs`、`InlineResult`（`EmitRange/EmitChar/EmitMarkers`） |
| `app/layout.h/.cpp` | `LayoutBlock`（`layout`、`marker` 列表圆点 / 序号布局、`markerWidth`、`checkboxSize`、`links`、`codeSpans`、`text`、`textX/textTop`、`indent`、`dim`、源码映射）；`BuildLayout`、`LayoutHeading/Paragraph/ListItem/Code/Table`、`ApplySpans`、`BlockSpacing`、`LayoutBlockList`（处理 Quote 容器与竖线 `bars`） |
| `app/render.h/.cpp` | `RenderDocument`（裁剪、引用竖线、选区、逐块绘制、光标、滚动条）；`DrawCodeRuns`（行内代码圆角底）、`DrawCodeBlock`、`DrawCopyIcon`、`DrawTaskBox`、`DrawTable`、`DrawCaret`、`CodeCopyRect`、`ContentOriginX`；`RenderStatusBar`、`StatusSignatureHit`、`RenderEmptyState` |
| `app/selection.h/.cpp` | `TextPos`、`Selection`、`HitTestText`、`DrawSelection`（`FillRunRects` 用 DWrite `HitTestTextRange`）、`SelectedText` |
| `app/gfx.h/.cpp` | `metrics`（`kBodySize 16`、`kCodeSize 13.5`、`kH1..kH6`、`kPageTop 36`、`kColumnWidth 860`、`kStatusHeight 26` 等）；`Gfx` 笔刷（`bText/bDim/bLink/bCodeBg/bCodeChipBg/bRule/bStatusBg/...`）与文字格式（`body/code/cell/h[6]`）；`CreateDeviceResources`（笔刷随主题重建）、`CreateTextFormats(zoom)`、`BodySize/CodeSize/HeadingSize/HeadingFormat/BaselineOf` |
| `app/scrollbar.h/.cpp` | `Scrollbar`；`UpdateScrollbar`、`ScrollbarHitTest`（只判 x）、`ScrollYFromThumb`、`ScrollbarDraw(rt, bar, gfx, clientWidth, clientHeight)`（从 y=0 画到 `clientHeight`） |
| `app/edit.h/.cpp` | RichEdit 加载、创建、主题、`GetEditText/SetEditText/ResetEditUndo`、`LayoutEditControl`、`EditCanUndo/EditHasSelection/EditUndo/EditCut/EditCopy/EditPaste/EditSelectAll` |
| `test/test_parser.cpp`、`scripts/test.sh` | 解析器单测（当前 24 项，纯 C++，容器内 g++ 编译运行） |
| `app/scrollbar.h`、`layout.h`、`render.h`、`selection.h` | 接口声明，改签名时同步所有调用点 |

### 1.3 构建、测试与版本流程

```bash
# 构建前先结束正在运行的 MDView（PowerShell）
powershell.exe -NoProfile -Command 'Get-Process MDView -ErrorAction SilentlyContinue | Stop-Process -Force'
# 构建（零警告）
WSL_UTF8=1 wsl.exe -e sh -c 'sh /mnt/e/app/md/scripts/build.sh'
# 解析器单测
WSL_UTF8=1 wsl.exe -e sh -c 'sh /mnt/e/app/md/scripts/test.sh'
# 打包（版本号先改 VERSION 三处）
WSL_UTF8=1 wsl.exe -e sh -c 'sh /mnt/e/app/md/scripts/package.sh'
```

升版（以 0.2.4 → 0.2.5 为例，按实际版本替换数字）：

```bash
perl -pi -e 's/0\.2\.4\.0/0.2.5.0/g; s/0\.2\.4/0.2.5/g; s/0,2,4,0/0,2,5,0/g' VERSION res/app.rc res/app.manifest
```

每个版本收尾：三处版本号同号 → 构建零警告 → 单测全过 → 实机验证 → 更新 README / CHANGELOG / DESIGN / PROJECT / PROJECT_STATE（及本文件的版本行）→ 打包 zip → 删除临时文件与临时脚本。

---

## 二、公共基础设施（三个版本共用，随 v0.2.5 先落地）

### 2.1 常量与新增命令号

`app/main.cpp` 顶部命令区新增：

```cpp
constexpr float kMenuBarHeight = 28.0f;        // 顶部菜单栏高度（DIP，不随缩放变化）
// 标签命令号（与 kCmd* 1001–1005、原 kMenu* 1–16 不冲突）
constexpr UINT kTagBold = 2001;
constexpr UINT kTagItalic = 2002;
constexpr UINT kTagStrike = 2003;
constexpr UINT kTagInlineCode = 2004;
constexpr UINT kTagLink = 2005;
constexpr UINT kTagImage = 2006;
constexpr UINT kTagH1 = 2011;
constexpr UINT kTagH2 = 2012;
constexpr UINT kTagH3 = 2013;
constexpr UINT kTagUnordered = 2014;
constexpr UINT kTagOrdered = 2015;
constexpr UINT kTagTask = 2016;
constexpr UINT kTagQuote = 2017;
constexpr UINT kTagCodeBlock = 2018;
constexpr UINT kTagRule = 2019;
// 菜单栏按钮 / 菜单项号段
constexpr UINT kMenuBarFile = 2201, kMenuBarEdit = 2202, kMenuBarTheme = 2203, kMenuBarHelp = 2204;
constexpr UINT kThemeLight = 2211, kThemeDark = 2212;
constexpr UINT kHelpUsage = 2221, kHelpAbout = 2222;
```

`metrics::kMenuBarHeight` 也放进 `app/gfx.h`（值 28.0f），因为 `layout.cpp` 需要它而 `layout.cpp` 只包含 `gfx.h`；`main.cpp` 统一用 `mdv::metrics::kMenuBarHeight`，不再定义重复常量。

`enum class TagCmd { Bold, Italic, Strike, InlineCode, Link, Image, H1, H2, H3, Unordered, Ordered, Task, Quote, CodeBlock, Rule };` 放在 `main.cpp`（供 `RunTagCommand` / `RunTagCommandSource` 共用）。

### 2.2 菜单栏与布局偏移（v0.2.5 首先完成，后续版本共享）

所有正文坐标统一从菜单栏下方开始，做法是「排版起点加菜单栏高度 + 渲染裁剪与命中扣除菜单栏」：

1. **`app/layout.cpp`**：`BuildLayout` 里 `Ctx c{...}` 的初始 y 改为
   `(metrics::kPageTop + metrics::kMenuBarHeight) * gfx.zoom`（菜单栏本身不随 zoom 缩放；`kPageTop * zoom + kMenuBarHeight` 亦可，二选一后全文统一，推荐前者使顶部留白随缩放一致，菜单栏高固定 28 逻辑像素）。
   这样所有 `lb.y`、`bars`、`totalHeight` 都自然落在菜单栏下方，`DrawSelection`、`DrawCaret`、`DrawCodeRuns`、`CodeCopyHit`、`EnsureCaretVisible` 等内部逻辑不用逐个加偏移。
2. **`app/main.cpp`**：
   - `ContentHeightDip(hwnd)` 改为 `std::max(1.0f, h - mdv::metrics::kMenuBarHeight - mdv::metrics::kStatusHeight)`。
   - 新增 `float ContentTopDip() { return mdv::metrics::kMenuBarHeight; }`。
   - 所有鼠标坐标参与正文判断的地方先用 `y < ContentTopDip()` 拦截（菜单栏区域），再把 `y` 传给正文逻辑：`WM_LBUTTONDOWN`、`HandleMouseMove`（拖动选区、链接悬停）、`Scrollbar` 拖动/命中、`CodeCopyHit`、`LinkAt`、右键 `ShowTagMenu`。
   - 滚轮在菜单栏上也允许滚动（不拦截 `WM_MOUSEWHEEL`）；状态栏判断保持不变（`y >= ContentHeightDip(hwnd) + kMenuBarHeight` 的等价写法：`y >= h - kStatusHeight`——直接沿用 `ContentHeightDip` 时注意加回菜单栏高度，建议新增 `bool InStatusBar(hwnd, y)` 统一判断）。
3. **`app/selection.cpp`**：`HitTestText` 增加参数 `float contentTop`，内部 `const float y = py - contentTop + scrollY;`；所有调用点（`WM_LBUTTONDOWN`、`HandleMouseMove` 拖动选区）传 `ContentTopDip()`。`HitTable` 内部坐标随之正确。
4. **`app/render.h/.cpp`**：
   - `RenderDocument`：`viewportH = clientHeight - metrics::kMenuBarHeight - metrics::kStatusHeight`；裁剪矩形改为 `D2D1::RectF(0, metrics::kMenuBarHeight, viewportW, clientHeight - metrics::kStatusHeight)`；引用竖线 / 块绘制仍用既有坐标（已含排版起点偏移）。
   - `ScrollbarDraw` 增加 `float top = 0.0f, float height = 0.0f` 或直接改签名 `ScrollbarDraw(rt, bar, gfx, clientWidth, top, height)`：轨道从 `top` 画到 `top + height`（`top = kMenuBarHeight`，`height = viewportH`）；滑块坐标 `top + bar.thumbTop`。
   - `RenderEmptyState` 增加顶部偏移（文字 y 改为 `kMenuBarHeight + (size.height - kMenuBarHeight) * 0.4f`）。
   - 新增 `RenderMenuBar(rt, gfx, clientWidth, hoverButton, openButton)` 与 `MenuBarHit(x, y)`：高度 28；底色 `bStatusBg`、底边线 `bRule`、按钮文字 13 DIP 雅黑 `bText`（打开 / 悬停时底色 `bCodeChipBg`）；按钮文字依次「文件、编辑、主题、帮助」，左右内边距 16 DIP。`MenuBarHit` 返回按钮序号或 -1，供 `App` 保存 `menuHover` / `menuOpen`。
5. **`app/edit.cpp/.h`**：`LayoutEditControl` 签名改为 `LayoutEditControl(HWND edit, HWND parent, UINT dpi, float topHeight, float statusHeight)`：`MoveWindow(edit, 0, topHeight * scale, rc.right, max(1, rc.bottom - (topHeight + statusHeight) * scale), TRUE)`。调用点：`WM_SIZE`、`WM_DPICHANGED`、`EnterEditMode`（传入 `metrics::kMenuBarHeight`）。
6. **`DrawFrame`**：正文绘制后（或之前）调用 `RenderMenuBar`；菜单栏始终显示（源码模式也显示）；状态栏保持在最底部。
7. **菜单栏交互**（`App` 新增 `int menuHover = -1; int menuOpen = -1;`）：
   - `WM_MOUSEMOVE`：菜单栏内更新 `menuHover` 并重绘；移出清 -1。
   - `WM_LBUTTONDOWN`：`MenuBarHit` 命中则调用 `OpenMenuBarMenu(hwnd, index)` 并返回，不进入正文逻辑。
   - `OpenMenuBarMenu`：取对应按钮矩形左下角转屏幕坐标，`ShowAppMenu(hwnd, g_app.gfx.dark, entries, pt)`；`menuOpen` 在调用期间置为 index 并重绘；返回命令后执行对应动作并复位。
   - `WM_KEYDOWN` / `WM_SYSKEYDOWN`：`Alt+F/E/T/H` 打开对应菜单（检查 `GetKeyState(VK_MENU) & 0x8000`；`WM_SYSKEYDOWN` 会随 Alt 组合到达，两个消息都处理并 `return 0` 防止系统菜单音）。打开位置取对应按钮矩形。
   - 菜单打开时焦点在自绘菜单窗口；关闭后按现有做法 `SetFocus` 回主窗口或 `g_app.edit`（源码模式）。
8. **自绘菜单勾选**（`app/menu.h/.cpp`）：
   - `MenuEntry` 末尾加 `bool checked = false;`（追加在最后并给默认值，现有 5 字段聚合初始化仍可编译）。
   - `MenuState` 加 `bool hasCheck = false; int checkCol = 0;`；`LayoutMenu` 先扫一遍 `entries`，若有 `checked` 则 `hasCheck = true; checkCol = Scaled(20);`，所有非分隔项文字宽度加 `checkCol`，`itemRects` 不变。
   - `PaintMenu`：`hasCheck` 时在每项左侧 `padX + Scaled(2)` 位置画勾：`MoveToEx/LineTo` 画两段折线（线宽 `Scaled(2)`，颜色 `palette.text`，禁用项用 `palette.disabled`），不依赖字体字符 `✓`。
   - `ShowAppMenu` 不清 `entries`；调用方负责条目生命周期。

### 2.3 帮助与关于信息框

`app/main.cpp` 新增两个函数（`MessageBoxW`，静态文字，不联网）：

```cpp
void ShowHelpDialog(HWND hwnd);   // 标题「使用帮助」，MB_OK | MB_ICONINFORMATION
void ShowAboutDialog(HWND hwnd);  // 标题「关于 MDView」，含 WIDEN(MDVIEW_VERSION) 与仓库地址
```

- 使用帮助文字覆盖：打开 / 保存、渲染视图直接编辑与标签写法（标题、列表、引用、代码块、分割线、加粗、斜体、删除线、行内代码、链接、图片）、右键标签菜单、常用快捷键（`Ctrl+N/O/S/Shift+S/E/Z/Y/A/C/0`）、源码模式、主题切换。
- 关于文字：`MDView`、`版本 v<MDVIEW_VERSION>`、`by Mr lin`、`https://github.com/mylxnet/MDView`、版权行。

### 2.4 四类菜单的条目组装与执行

`app/main.cpp` 用四个函数各自返回 `std::vector<mdv::MenuEntry>`，都由现有状态决定启用 / 置灰：

```cpp
std::vector<mdv::MenuEntry> BuildFileMenuEntries();   // 新建/打开/保存/另存为（沿用 kCmd* 号，直接走既有函数）
std::vector<mdv::MenuEntry> BuildEditMenuEntries();   // 源码切换；撤销/重做；剪切/复制/粘贴/全选（渲染/源码两套）
std::vector<mdv::MenuEntry> BuildThemeMenuEntries();  // 浅色/深色，当前项 checked=true
std::vector<mdv::MenuEntry> BuildHelpMenuEntries();   // 使用帮助/关于
```

- 执行函数 `RunMenuCommand(hwnd, id)` 统一分发：`kCmd*/kMenuBar*` 沿用现有动作（`NewDoc`、`OpenDialog`、`Save`、`SaveAsDialog`、`ToggleEditMode`、`UndoRendered/RedoRendered`、`CopySelection/SelectAll`、源码模式 `mdv::Edit*`、`EditCanUndo`、`EditHasSelection`、`IsClipboardFormatAvailable(CF_UNICODETEXT)`）；主题菜单直接设 `g_app.gfx.dark = (id == kThemeDark)` 后复用 `ToggleTheme` 的资源重建 / 标题栏 / 重绘逻辑（抽一个 `ApplyTheme(hwnd, bool dark)`，`ToggleTheme` 调它取反）；帮助调 `ShowHelpDialog/ShowAboutDialog`。
- 删除旧 `ShowContextMenu` 与 `kMenuOpen..kMenuRenderRedo` 常量，以及 `WndProc` 的 `WM_CONTEXTMENU` 旧实现（改为标签菜单，见 3.4）。
- 原有加速键表不动；`WM_COMMAND` 的 `kCmd*` 分支不动。

### 2.5 源码编辑区的标签命令辅助（`app/edit.cpp/.h`）

新增（都通过 `SendMessageW` 实现，每次替换只用一次 `EM_REPLACESEL`，保持 RichEdit 自己的一步撤销）：

```cpp
bool EditGetSelection(HWND edit, LONG* cpMin, LONG* cpMax);            // EM_EXGETSEL
std::wstring EditGetSelText(HWND edit);                               // 取选区文字（CRLF 原样）
void EditReplaceSel(HWND edit, const std::wstring& text, LONG selMin = -1, LONG selMax = -1);
                                                                       // EM_REPLACESEL(TRUE) 后按需 EM_SETSEL（选区为字符偏移）
// 当前行：行首字符偏移 + 行文字（去掉行尾 \r\n）
bool EditCurrentLine(HWND edit, LONG* lineStart, std::wstring* lineText, LONG* caretInLine);
void EditReplaceRange(HWND edit, LONG from, LONG to, const std::wstring& text, LONG selMin, LONG selMax);
```

- 行定位：`EM_LINEFROMCHAR(caret)` 得行号 → `EM_LINEINDEX(line)` 得行首 → `EM_GETLINE` 取该行（注意 RichEdit 的 `EM_GETLINE` 需先给缓冲区首 WORD 填容量；拿到的长度可能不含 `\r\n`，按实际返回长度截断，再去掉尾随 `\r`）。
- 选区偏移按 RichEdit 文本的 UTF-16 索引计算，与 `editSrc` 无关；命令执行后由现有 `EN_CHANGE` → `PullTextFromEdit` 更新 `editSrc`、未保存标记、字数。
- 标签命令解析复用同一套 `ScanLinePrefix` 与行内判断函数（输入是行/选区文字，不改 CRLF 之外的东西）。

---

## 三、v0.2.5：菜单重构 + 标签命令（隐藏标记版）

目标：顶部四类菜单可用、右键为标签菜单、15 个标签命令全部可用（此时预览仍按 v0.2.4 的隐藏标记渲染，但命令改源码后预览立即变化）；源码模式右键也可用；链接改为 `Ctrl+点击`。**版本号 0.2.5**。

### 3.1 实施顺序

1. `app/menu.h/.cpp`：勾选支持（2.2-8）。
2. `app/gfx.h`：`metrics::kMenuBarHeight`。
3. `app/main.cpp`：常量与 `App` 字段；`ContentHeightDip`、`ContentTopDip`、状态栏判断；`HitTestText` 调用加 `contentTop`；`ScrollbarDraw` 调用改签名；`LayoutEditControl` 调用加顶部高度。
4. `app/layout.cpp`：`BuildLayout` 初始 y 加菜单栏高度。
5. `app/render.h/.cpp`：`RenderDocument` 裁剪与 `viewportH`、`ScrollbarDraw` 偏移、`RenderEmptyState` 偏移、`RenderMenuBar`。
6. `app/edit.h/.cpp`：`LayoutEditControl` 新参数；2.5 的辅助函数。
7. `app/main.cpp`：菜单栏绘制 / 命中 / 键盘；四类菜单条目与执行；删除旧右键菜单；`ShowHelpDialog/ShowAboutDialog`；`Ctrl+点击` 链接。
8. 标签命令引擎（3.2–3.4）；右键标签菜单；`Shift+F10` / `VK_APPS`。
9. 测试与收尾（3.5）。

### 3.2 解析器新增共享辅助（`app/md_parser.h/.cpp`，纯逻辑，可单测）

```cpp
// 行标签扫描：解析器与标签命令共用，保证“菜单判定 == 解析结果”
enum class LineTagKind { None, Heading, Unordered, Ordered, Task, Quote, Fence, Rule };
struct LinePrefix {
    size_t lineStart = 0;      // 行首（含缩进）
    size_t indentEnd = 0;      // 前导空格结束
    size_t quoteEnd = 0;       // 引用前缀结束（含所有 "> "）；无引用时等于 indentEnd
    size_t tagBegin = 0;       // 块标签起点（引用前缀之后）
    size_t tagEnd = 0;         // 块标签终点（含标签后的空格；None 时等于 tagBegin）
    LineTagKind kind = LineTagKind::None;
    int level = 0;             // 标题 1..6；有序列表序号
    wchar_t orderedDelim = L'.';   // '.' 或 ')'
};
LinePrefix ScanLinePrefix(const std::wstring& src, size_t lineStart);

// pos 所在（或紧邻）的顶层块源码范围：首行行首到末行行尾（不含行尾换行）
struct SourceRange { size_t begin = 0; size_t end = 0; };
bool FindSourceBlockSpan(const std::wstring& src, size_t pos, SourceRange* out);
```

- `ScanLinePrefix` 规则与现有解析一致：先读行首空格（不超过 3 个才算块标签；4 个以上按缩进代码块，返回 `None`）；再循环吃掉 `>` 及其后一个空格（引用前缀，最多现有 `kMaxQuoteDepth` 层），记录 `quoteEnd`；接着判定块标签：
  - 标题：`#{1,6}` 后跟空格 / Tab（`HeadingContentRange` 同规则）；
  - 分割线：整行 `IsRule` 且不是列表（`- ` 需要空格，`---` 不会认成列表）；
  - 围栏：`ParseFenceOpen`；
  - 任务列表：`[-*+]` + 空格 + `[ ]` / `[x]` / `[X]` + 可选空格，`tagEnd` 含任务标记与其后空格；
  - 无序 / 有序列表：`[-*+]` 或数字 + `.`/`)` + 空格 / Tab（与 `ParseListMark` 相同，记录 `ParseListMark` 的 `indentLevel` 供其他逻辑用，`LinePrefix` 里可加 `int listLevel`）；
  - 无标签：`kind = None`，`tagBegin = tagEnd = quoteEnd`。
- `FindSourceBlockSpan`：把 `src` 按行切开（复用 `SplitLines`），按 `ParseBlocks` 的顶层分支顺序做一次轻量扫描，返回包含 `pos`（若 `pos` 落在块间空行，则取相邻的上一个块或该空行所在段落行）的块首行行首到末行行尾；编码时可直接复用 `StartsNewBlock`、`ParseFenceOpen`、`IsFenceClose`、`ParseListMark`、`IsRule`、`HeadingLevel`、`IsQuoteLine` 等已有函数，避免两套规则漂移。

单测（v0.2.5 新增）：`ScanLinePrefix` 对 `# a`、`  - a`、`1) a`、`- [x] a`、`> > - a`、`---`、```` ```c ````、`4 空格缩进`、普通段落、`#无空格` 的 `kind/quoteEnd/tagBegin/tagEnd/level`；`FindSourceBlockSpan` 对围栏、多行段落、列表连续项、引用、表格、空行的范围。

### 3.3 提交函数扩展（`app/main.cpp`）

1. `RenderedEditStep` 扩展（v0.2.5 先加选择字段，v0.2.6 使用可选选区）：

```cpp
struct RenderedEditStep {
    size_t from = 0;
    std::wstring removed, inserted;
    size_t caretBefore = 0, caretAfter = 0;
    bool selBefore = false, selAfter = false;
    size_t selFromBefore = 0, selToBefore = 0, selFromAfter = 0, selToAfter = 0;
};
```

2. `ApplySrcReplace(hwnd, from, to, ins, caret)` 拆成核心 `ApplySrcReplaceSel(hwnd, from, to, ins, caret, bool hasSel, selFrom, selTo)`：替换、更新 `editSrc/text/doc/字数/脏标记`、清选区、重排、恢复选区（先重排与 `AddPendingLineBlock`，再用 `PosFromSrc` 把源码区间换成 `TextPos`，若失败则折叠到光标）、重置光标闪烁、保证可见、重绘。原 `ApplySrcReplace` 调用它并传无选区。
3. 新增通用换算：

```cpp
bool PosFromSrc(const mdv::LayoutDoc& lay, size_t src, mdv::TextPos* out);  // 类似 CaretFromSrc，但含全部可编辑/普通块
size_t SrcFromPos(const mdv::LayoutBlock& lb, size_t offset);              // BoundaryToSrc 的别名
```

v0.2.5 仍基于 `plainToSrc`；v0.2.6 改成 `lb.srcBegin + offset`（对 `tagEditable` 块）。
4. 新增提交入口（均压一条 `RenderedEditStep`，一步撤销）：

```cpp
void CommitEditCaret(HWND hwnd, size_t eraseFrom, size_t eraseTo, const std::wstring& ins,
                     size_t caretAfter);   // 光标自定义，选区无
void CommitEditSel(HWND hwnd, size_t eraseFrom, size_t eraseTo, const std::wstring& ins,
                   size_t selFromAfter, size_t selToAfter);   // 替换后选中 [selFromAfter, selToAfter)
```

- 实现：记录当前选区源码区间到 `step.selBefore/selFromBefore/selToBefore`（若有选区），设置 `step.caretBefore/caretAfter` 与 `selAfter` 字段，压栈、清重做栈，调用 `ApplySrcReplaceSel`。
- `UndoRendered` / `RedoRendered` 改用 `ApplySrcReplaceSel` 并按 `step.selBefore`（撤销）/ `step.selAfter`（重做）恢复选区。
- 原 `CommitEdit(hwnd, from, to, ins)` 等价于 `CommitEditCaret(..., from + ins.size())`，保持被 `InsertRenderedText` 等调用；`EnterRendered` 里手工改 `undoStack.back().caretAfter` 的写法继续兼容。

### 3.4 标签命令引擎（渲染视图）

统一入口：

```cpp
void RunTagCommand(HWND hwnd, TagCmd cmd);    // 渲染视图：按 3.4.1 / 3.4.2 修改源码
```

调用前若 `g_app.editMode` 为假、`!g_app.hasDoc` 则直接返回。命令完成后 `CommitEdit*` 已负责重解析 / 重排 / 置脏 / 重绘。

#### 3.4.1 行内命令

涉及函数：`RunInlineTag(hwnd, InlineStyle style)`、`RunLinkOrImage(hwnd, bool image)`。

- 取作用范围：
  - 有选区：`SelectionSrcRange(&from, &to)`；必须两端在同一可编辑块（选区跨块 → 菜单已置灰，`Run` 时再判一次直接返回）。`T = editSrc.substr(from, to - from)`。
  - 无选区：要求 `g_app.caretOn`；`from = to = caretSrc`；找光标所在可编辑块 `EditableBlockAtSrc(caretSrc)`（找不到直接返回）。光标若在行内代码 / 链接区间内按下面规则处理。
- 判断「已有同格式」：
  - 用 `g_app.doc` 当前解析结果找光标 / 选区所在块（按源码范围匹配的 `Block`），遍历 `spans` 求样式区间对应的源码范围：`spanSrcBegin = plainSrcBegin[sp.begin]`，`spanSrcEnd = plainSrcEnd[sp.end - 1]`。
  - 选区被该样式区间**恰好覆盖**（`spanSrcBegin == from && spanSrcEnd == to`）或光标落在该区间内（无选区，`spanSrcBegin <= caretSrc <= spanSrcEnd`）→ 视为已有该格式（取消）。
  - 取消时，在内容源码区间 `[cb, ce)` 左右紧邻定位标记串：加粗找左 `**` 或 `__`、右 `**` 或 `__`；斜体左 `*`/`_`、右 `*`/`_`（注意与 `**` 区分：取紧邻的 1 个；若内容是 `***T***` 的粗斜体，解析器给出加粗区间与斜体区间都覆盖 T，按 `n` 判断：取消加粗删两字符、取消斜体删一字符）；删除线 `~~`；行内代码同样长反引号。核对外侧字符后，把 `[cb - n, ce + n)` 替换为 `T`（或空选区时保留光标位置），用 `CommitEditSel` 让选区仍覆盖 T（无选区时光标按删除标记长度平移到原文字位置）。若找不到外侧标记（区间与文本不一致），按「无已有标签」处理。
  - 行内代码内限制：光标 / 选区位于 `InlineStyle::Code` 区间内时，加粗 / 斜体 / 删除线 / 链接 / 图片直接返回（菜单置灰）；行内代码命令走上面的取消分支。
- 增加：
  - 有选区：`ins = open + T + close`；替换 `[from, to)`，`CommitEditSel(hwnd, from, to, ins, from + open.size(), from + open.size() + T.size())`；选区保持覆盖 T。
  - 无选区：`CommitEditCaret(hwnd, from, to, open + close, from + open.size())`；`open/close`：加粗 `**`/`**`、斜体 `*`/`*`、删除线 `~~`/`~~`、行内代码 `` ` ``/`` ` ``。光标居中（加粗 4 个星中间、斜体 2 个星中间）。
- 链接 / 图片：
  - 选区或光标已在 `InlineStyle::Link` / `InlineStyle::Image` 区间内：由该区间源码范围向左右找 `]` 与 `(`、`)`（链接找 `[` 对应、图片找 `![`），定位括号内地址文字 `[urlFrom, urlTo)`，执行 `g_app.sel` 选中地址（通过 `PosFromSrc`，不修改源码，一步都不算撤销）；找不到则按新增处理。
  - 有选区：`ins = (image ? L"![" : L"[") + T + L"](地址)"`；`地址` 占位两字；`CommitEditSel` 选中 `地址` 所在源码偏移。
  - 无选区：`ins = (image ? L"![图片描述](地址)" : L"[链接文字](地址)")`；`CommitEditSel` 选中 `链接文字` 或 `图片描述`。
- `T` 只作用于源码，占位文字是普通文字。

#### 3.4.2 块级命令

前提：光标 `caretSrc`（有选区取选区起点 `from`）；找当前行 `ls = LineStartAt(editSrc, pos)`；`LinePrefix p = ScanLinePrefix(editSrc, ls)`。当前块是否可编辑：用 `EditableBlockAtSrc(pos)` 或 `FindSourceBlockSpan(editSrc, pos, &span)`；表格 / 缩进代码块内（不在 `tagEditable` 或 `p.kind` 落在不可编辑结构）直接返回。引用内子块：`p.quoteEnd` 之后的 `tagBegin..tagEnd` 才是块标签，所有替换只动 `[tagBegin, tagEnd)`，保留引用前缀。

1. **标题 N / 无序 / 有序 / 任务**（`ApplyLineTag(hwnd, kind, level, delimiter)`）：
   - 目标标签串：`#`×N + `" "`；`"- "`；`"1. "`；`"- [ ] "`。
   - 判断是否已是同一标签：标题看 `p.kind == Heading && p.level == level`；列表看 `p.kind == Unordered/Ordered/Task`（无序不区分 `-`/`*`/`+`，一律视为同类）。
   - 已是同一标签 → `newTag = ""`（删除）；否则 `newTag = 目标串`（替换 / 修改）。
   - 用 `oldLen = p.tagEnd - p.tagBegin`、`newLen = newTag.size()`；`newCaret`：光标在 `tagEnd` 之后 → `caretSrc - oldLen + newLen`；光标在标签区间内 → `p.tagBegin + newLen`；有选区时选区两端同样按差值平移后传 `CommitEditSel`。
   - `CommitEditCaret(hwnd, p.tagBegin, p.tagEnd, newTag, newCaret)`；`newCaret == caretSrc` 且替换为空（本来无标签并选「删除」不会发生）以外的无变化直接返回。
   - 保留行首缩进与引用前缀（`tagBegin` 之前不动）。
2. **引用**（`ToggleQuoteOnLine`）：
   - 若 `p.quoteEnd > p.indentEnd`（已有引用前缀）：在 `[p.indentEnd, p.quoteEnd)` 找**最内层**的一个 `> `（或 `>` 为行尾）删除：从 `quoteEnd` 向前找最后一个 `>`，删除该 `>` 与紧跟其后的一个空格（若有），记 `delFrom/delTo`；若该层前面还有引用层（如 `> > ` 删最后一个 `> `）则保留外层。
   - 否则在 `ls` 处插入 `"> "`（缩进之前）。
   - 光标 / 选区随长度差平移，`CommitEdit*` 一步提交。
3. **代码块**（`ToggleCodeFence`）：
   - 若当前块是顶层围栏代码块（用 `FindSourceBlockSpan` 得 `[b, e)`，首行 `ParseFenceOpen` 成立）：拆掉围栏——首行行尾（含换行）与末行围栏行（含其前一个换行）删除；如果块内为空（开闭围栏相邻），结果为删除整块（替换为 `""`，该位置留下空段落占位）；保留代码行；光标按删除长度移到原代码文字位置。结果用一次 `CommitEditCaret`：把 `[b, e)` 替换为代码正文行（`openFenceLine + "\n"` 与 `\n` + `closeFenceLine` 去掉后的中间部分；实现：读首行行尾 `firstLineEnd`（到 `\n`）、末行行首 `lastLineStart`，`newText = editSrc.substr(firstLineEnd + 1, lastLineStart - (firstLineEnd + 1))`，注意空代码时该区间为空；替换范围 `[b, e)`，光标调整按删除的前后段长度）。
   - 否则包裹：范围 `[from, to)` 若为选区则扩到起点所在行行首与终点所在行行尾（`lineStart(from)` 到 `lineEnd(to)`）；无选区取当前块 `FindSourceBlockSpan` 的 `[b, e)`；空行 / 占位（`b == e` 或全空白）→ 插入 ```` ```\n\n``` ````，光标放中间空行行首；否则 `newText = "```\n" + 原范围文字 + "\n```"`，替换 `[b, e)`，光标与选区按插入长度平移（前插 4 字符：`"```\n"` 长度 4）。
   - 不指定语言；剥离与包裹都只用 ``` 反引号 3 个。
4. **分割线**（`InsertOrRemoveRule`）：
   - 当前行是规则（`p.kind == Rule` 或整行 `IsRule`）：把 `[ls, lineEnd)` 替换为 `""`，`CommitEditCaret` 光标放到 `ls`，该行成为空段落占位。
   - 当前行（去掉行首缩进与引用前缀后）为空：把空行区间 `[ls, lineEnd)` 替换为 `"---"`，光标放 `ls + 3`。
   - 否则：在 `ls` 前插入 `"---\n\n"`，原光标位置加 5，`CommitEditCaret(hwnd, ls, ls, L"---\n\n", caret + 5)`。
   - 行尾 `lineEnd` 取行内最后一个非 `\r\n` 位置（`lineEndOf(src, ls)` 小工具：`src.find('\n', ls)`，没找到取 `src.size()`）。

#### 3.4.3 右键标签菜单

- 删除 `ShowContextMenu`；新增：

```cpp
void ShowTagMenu(HWND hwnd, int screenX, int screenY);   // 渲染视图：先处理光标位置，再弹菜单
std::vector<mdv::MenuEntry> BuildTagMenuEntries(HWND hwnd);   // 15 项 + 两条分隔线，按状态 enabled
```

- 渲染视图右键（`WM_CONTEXTMENU`）：
  1. 屏幕点 `(-1,-1)`（键盘）→ 用当前光标位置（`CaretFromSrc` 得块与偏移，按该块 `y - scrollY + kMenuBarHeight`、`x = contentX + indent + textX` 估算屏幕点；无光标退到窗口中部）。
  2. 转客户区 DIP：若 `y < kMenuBarHeight` 直接返回（菜单栏不弹标签菜单）；若在状态栏（`y >= h - kStatusHeight`）返回。
  3. 若点在当前选区之外：`HitTestText` 得 `TextPos`，放入 `sel`（折叠），按现有 `WM_LBUTTONDOWN` 的逻辑设 `caretOn/caretSrc`（可编辑块才有光标），`RebuildLayout` 并重绘；若不可编辑块（表格 / 缩进代码块）则 `caretOn=false`，标签菜单块级项全部置灰。若点在选区内保留选区不动。
  4. 组装条目并 `ShowAppMenu`（屏幕坐标，主题色）。返回 `id` 属于 `kTag*` 时转 `RunTagCommand(hwnd, TagCmd)`。
- 源码模式右键（`EditSubclassProc` 的 `WM_CONTEXTMENU`）：直接弹同一份标签菜单条目（启用条件改为 `g_app.edit != nullptr`）；返回 `kTag*` 时调 `RunTagCommandSource(hwnd, cmd)`（3.5）。
- 禁用条件：无文档全部置灰；选区跨多个可编辑块时 6 个行内项置灰；光标所在块为表格 / 缩进代码块时块级项置灰（「代码块」项也置灰）；光标在行内代码内时加粗 / 斜体 / 删除线 / 链接 / 图片置灰；无光标且无选区时块级与行内项都置灰（渲染视图）。`Shift+F10` / `VK_APPS` 在 `WM_KEYDOWN` 中调用 `ShowTagMenu(hwnd, -1, -1)`。
- 菜单关闭后 `SetFocus` 回 `g_app.edit`（源码模式）或主窗口。

### 3.5 源码模式的标签命令

```cpp
void RunTagCommandSource(HWND hwnd, TagCmd cmd);
```

- 若 `g_app.editMode && g_app.edit`：读选区 `mdv::EditGetSelection`；有选区取文字 `T`，无选区 `T` 为空。
- 行内：
  - 取消判定：检查选区两侧紧邻字符是否就是标记（`**`/`__` 等）或光标所在词被标记包裹（向左右扫描同一行，找最近的成对标记）；命中则删除标记并保持选区覆盖原文字。
  - 链接 / 图片：若选区在已有 `[…]（…）` 结构内，定位地址并选中；否则按 3.4.1 的占位文字替换并 `EditReplaceSel(..., selMin, selMax)` 选中占位。
  - 加粗 / 斜体 / 删除线 / 行内代码：无选区在光标处插入成对标记并把光标放中间（`EM_SETSEL`）；有选区包裹并保持文字选中。
- 块级：`EditCurrentLine` 取当前行起点与文字；对该行文字调 `ScanLinePrefix`（`lineStart` 用 0，返回偏移相对行）；按 3.4.2 的替换计算生成新行文字与行内新光标，`EditReplaceRange` 替换整行（行号起点到行尾，不含换行符）。代码块包裹：有选区取选区覆盖的整行范围替换；无选区取当前行前后相邻的围栏行范围（用与 `FindSourceBlockSpan` 相同的轻量扫描在 RichEdit 全文上做，或取 `GetEditText` 转 LF 后调用同一个 `FindSourceBlockSpan` 再映射回 CRLF 偏移——推荐后者，逻辑只写一份；注意 CRLF 与 LF 偏移换算：每行多 1 个 `\r`）。
- 所有替换一次 `EM_REPLACESEL`；RichEdit 的 `WM_CONTEXTMENU` 不再转发给旧菜单。

### 3.6 鼠标：链接改为 `Ctrl+点击`

- `WM_LBUTTONUP` 中原来的「无选区且命中链接 → `OpenLink`」增加条件 `(GetKeyState(VK_CONTROL) & 0x8000)`。
- `HandleMouseMove` 的 `overLink` 继续用于手型指针（保留）；普通点击链接只放光标（现有 `WM_LBUTTONDOWN` 已会放光标）。
- 状态栏署名点击逻辑不变。

### 3.7 v0.2.5 验收点

- `scripts/test.sh` 旧 24 项通过 + `ScanLinePrefix` / `FindSourceBlockSpan` 新用例通过。
- 实机（脚本或手动）：四类菜单逐项执行；`Alt+F/E/T/H`；勾选标记绘制；帮助 / 关于弹框；菜单栏下正文 / RichEdit 不重叠，点击落点正确；右键标签菜单 15 项在标题 / 段落 / 列表 / 代码 / 表格 / 无文档下的启用状态；行内包裹 / 取消、链接 / 图片占位选中、块标签增改删、引用、代码块包裹剥离、分割线插入删除；各命令一步撤销 / 重做；源码模式右键命令；`Ctrl+点击` 链接打开、普通点击放光标。

---

## 四、v0.2.6：标签可见可编辑（一）——基础块与行内标签

目标：标题、段落、列表（无序 / 有序 / 任务）、引用子块显示源码原文与标签样式；行内加粗 / 斜体 / 删除线 / 行内代码显示标记；光标、选区、复制、回车、退格按源码文本工作；实时预览。代码块围栏、分割线、链接 / 图片 / 自动链接 / 转义标签放到 v0.2.7。**版本号 0.2.6**。

### 4.1 数据模型（`app/doc_model.h`）

```cpp
enum class MarkerKind {
    BlockPrefix, HeadingMark, ListMark, TaskMark, QuoteMark,
    FenceLine, CodeLang, RuleLine,
    Emph, Strike, CodeTick, LinkMark, ImageMark, AutoLink, Escape,
};
struct MarkerSpan { size_t begin = 0, end = 0; MarkerKind kind = MarkerKind::Emph; };
```

`Block` 增加：

```cpp
std::vector<MarkerSpan> markers;   // 偏移基于 text（与源码一致）
bool tagEditable = false;          // true = text 为源码原文、可显示/编辑标签
```

约定（v0.2.6 覆盖的块）：

- 标题 / 段落 / 列表项（含续行）/ 引用内子块：`tagEditable = editable = true`；`text` = 该块源码原文（含行首标签、行内标签、行间 `\n`）：
  - 标题：从行首（含前导空格）到行尾（去掉尾随空白规则沿用 `HeadingContentRange` 的 `e`，但 `text` 需包含 `#` 与内容；行首缩进与 `#`+空格进 `markers`，`text` 直接取 `line` 原文；`srcBegin = starts[i]`，`srcEnd = starts[i] + rawLineLen`）。
  - 段落：多行软换行段落整段连续源码（`srcBegin = 首行行首`，`srcEnd = 末行行尾`，`text = src.substr(srcBegin, srcEnd - srcBegin)`）。
  - 列表项：`srcBegin = 首行行首`（含缩进），`srcEnd = 末行行尾`；续行保持原样（不再 trim 续行首尾空白，由显示与语法决定；解析判定续行仍用旧规则，但 `text` 取原文）。
  - 引用内子块：`srcBegin` / `srcEnd` 覆盖各自原始行（含每行的 `> ` 前缀），`text` 取原始源码切片；`markers` 里每一行前缀 `> `（含缩进与所有层）为 `QuoteMark`。
  - `markers` 的块前缀：前导空格 → `BlockPrefix`；`#`×N 与后随空格 → `HeadingMark`；列表符号 / 数字与后随空格 → `ListMark`；`- [ ] ` / `- [x] ` 中 `[ ]` / `[x]` 与后随空格 → `TaskMark`（`- ` 仍是 `ListMark`）；引用每行 `> ` → `QuoteMark`。
- 表格、缩进代码块：`tagEditable = false`，保持旧模型（去标记纯文本、`plainToSrc` 跳过标记）。
- 围栏代码块、分割线：v0.2.6 暂保持旧模型（不可显示标签），v0.2.7 切到 `tagEditable = true`。

### 4.2 解析器改造（`app/md_parser.cpp`）

1. **行内保留原文**：新增 `InlineRaw ParseInlineRaw(const std::wstring& raw, size_t contentBegin)`（`contentBegin` 为 `raw` 中正文起点，之前是已识别的块前缀；只解析 `[contentBegin, raw.size())`，返回的 `spans` / `markers` 偏移都加上 `contentBegin`）：

```cpp
struct InlineRaw { std::vector<InlineSpan> spans; std::vector<MarkerSpan> markers; };
```

实现直接以现有 `ParseInlineInto` 为蓝本，改为「原文字符全部保留」：

| 识别 | spans（内容区间） | markers（标记区间） |
|---|---|---|
| `**T**` / `__T__` | T：Bold（内部递归） | 开 `**`、闭 `**`：`Emph` |
| `*T*` / `_T_` | T：Italic | 开、闭：`Emph` |
| `***T***` | T：BoldItalic | 开、闭 3 字符：`Emph` |
| `~~T~~` | T：Strike | 开、闭：`Strike` |
| `` `T` ``（n 个反引号） | T：Code | 开、闭 n 个反引号：`CodeTick` |
| `[T](url)` | T 内部递归 + 整段 T：Link(url) | `[`、`](`（即 `]` 与 `(`）、`)`、URL 字符：`LinkMark` |
| `![T](url)` | T：Image(url) | `![`、`](`、`)`、URL 字符：`ImageMark` |
| `<url>`（http/https/mailto） | url：Link | `<`、`>`：`AutoLink` |
| `\` + 标点 | 该标点：Plain | `\`：`Escape` |
- 未配对 / 不合法的标记字符按普通字符输出，不加 marker（保证 `markers` 只标出解析器真正认出的语法）。
- 现有 `ParseInline`（去标记版）保留，供表格、缩进代码块及旧代码路径使用；v0.2.6 起可编辑块统一走 `ParseInlineRaw`。
- 链接 / 图片的括号内 URL 按现有 `TryParseLink` 的 `Trim` 规则取 `url`，但 marker 覆盖 `(` 后到 `)` 前的原始区间（含空白），不改变 `url` 字段。

2. **块构建改造**：

- `ParseBlocks` 签名改为带每行的「解析文本」与「原始区间」：

```cpp
struct SrcLineInfo { std::wstring parse; size_t rawBegin; size_t rawEnd; size_t contentBegin; };
std::vector<Block> ParseBlocks(const std::vector<SrcLineInfo>& lines, int depth);
```

  - 顶层：`parse = 原始行`，`rawBegin = 行首`，`rawEnd = 行尾（不含换行）`，`contentBegin = rawBegin`。
  - 引用：外层仍由 `IsQuoteLine` 识别并收集连续引用行；内层每行去掉一层 `> `（`parse` 为去掉后的文字），`rawBegin = 原行首`，`rawEnd = 原行尾`，`contentBegin = 去掉该层前缀后的位置`。内层再嵌套引用时递归同样处理。这样引用子块的 `rawBegin/rawEnd` 始终指向原始源码。
  - 块文本：`text = src.substr(first.rawBegin, last.rawEnd - first.rawBegin)`（跨行时包含中间行的原始源码，包括各自引用前缀）。
  - `markers` 收集顺序：先按行收集引用前缀 `[line.rawBegin, line.contentBegin)` → `QuoteMark`；再对首行（块标签所在行）从 `contentBegin` 起用 `ScanLinePrefix` 判定块标签并加 `BlockPrefix/HeadingMark/ListMark/TaskMark`；再用 `ParseInlineRaw(text, contentBegin - first.rawBegin)` 得到行内 spans/markers（注意：多行块只在首行 `contentBegin` 之后开始行内解析，续行里的引用前缀字符（`> `）按普通字符处理且已被 `QuoteMark` 覆盖；若续行是引用内列表，`parse` 已剥离 `> ` 但 `text` 原文含 `> `，行内解析不会误判 `>` 语法，`\` 等按原文识别，多行文本的 inline 解析范围一直延伸到块尾，偏移以块首为基准）。
  - 引用前缀识别与 `layouts`：每行 `[rawBegin, contentBegin)` 必定是空白 + `>` 与空格的组合，按现有引用前缀规则（`>` 后最多一个空格）计算。
  - 列表续行：原实现会 trim 续行首尾空白并 `StartsNewBlock` 截止；新实现保留判定逻辑，但在拼接 `text` 时取原始行片段（首行行首到末行行尾），`markers` 只记录首行标签与各行引用前缀。多行列表项 `srcBegin/srcEnd` 为整段范围。
  - 标题：`srcBegin = 行首`，`srcEnd = 行尾`（原 `HeadingContentRange` 的 `he` 只用于旧模型；新模型整行可编辑），`markers` 记 `#` 串与后随空格（含前导空格 `BlockPrefix`），内容 span 区间由 `ParseInlineRaw` 产生。
  - 段落：整段 `rawBegin..rawEnd`，标记同上（行首通常无块标签；段内行间 `\n` 保留）。
  - `plainToSrc` 对 `tagEditable` 块设为恒等：`plainToSrc[i] = srcBegin + i`（`i = 0..text.size()`），`plainSrcBegin[k] = srcBegin + k`，`plainSrcEnd[k] = srcBegin + k + 1`。这样 v0.2.4 的所有基于映射的代码（`BoundaryToSrc`、`CaretFromSrc`、`SelectionSrcRange`、撤销、占位）不改也能工作。
  - 分割线、围栏代码块、表格、缩进代码块此版本保持旧分支与旧字段。
3. **解析器单测**（`test/test_parser.cpp`）：
   - 旧用例中检查 `text` / `srcBegin` 的断言按新原文语义更新（至少 P03、P05、P06、P07、P08、P09 以及标题 / 段落 / 列表 / 引用 / 行内样式相关用例；保留 `spans` 内容断言改为按新偏移核对，或对旧去标记字段不再断言）。
   - 新增用例：标题 `## T` 的 `text/srcBegin/markers`；段落多行；无序 / 有序 / 任务 / 缩进列表的 `markers`；引用内段落每行 `QuoteMark`、嵌套引用 `> > `；行内 `**b**`、`*i*`、`***bi***`、`~~s~~`、`` `c` `` 的 spans 与 markers；未闭合标记不入 markers；转义字符保持原文。

### 4.3 布局改造（`app/layout.h/.cpp`）

1. `LayoutBlock` 增加 `std::vector<mdv::MarkerSpan> markers;`（`LayoutBlockList` 从 `b.markers` 拷贝）；`tagEditable` 需要时透传。
2. 新增 `ApplyMarkers(const Block& b, IDWriteTextLayout* tl, Gfx& g)`，在 `ApplySpans` 之后调用（标签样式覆盖内容格式）：

```cpp
for (const auto& m : b.markers) {
    if (m.end <= m.begin || m.begin >= b.text.size()) continue;
    DWRITE_TEXT_RANGE r{ (UINT32)m.begin, (UINT32)(std::min(m.end, b.text.size()) - m.begin) };
    tl->SetFontFamilyName(L"Microsoft YaHei", r);
    tl->SetFontSize(g.BodySize() * 0.8f, r);
    tl->SetFontWeight(DWRITE_FONT_WEIGHT_NORMAL, r);
    tl->SetFontStyle(DWRITE_FONT_STYLE_NORMAL, r);
    tl->SetUnderline(FALSE, r);
    tl->SetStrikethrough(FALSE, r);
    if (g.bDim) tl->SetDrawingEffect(g.bDim.Get(), r);
}
```

  - 同一字符只应属于一个 marker（解析器保证不重叠）；若与 span 重叠（不应发生），marker 后应用覆盖。
  - 行内代码底色绘制靠 `codeSpans`（`ApplySpans` 之前由 `LayoutBlockList` 从 `b.spans` 收集，`sp.begin/sp.end` 已是原文偏移，`DrawCodeRuns` 自动跟随）。
3. **各块布局**：
   - `LayoutHeading`：文本改用整行原文（含 `# `）；字号格式仍用 `g.HeadingFormat(level)`，`# ` 由 `ApplyMarkers` 改小改色；空内容判断改为 `b.text.empty()`（正常只有标签时也有布局；空文本才走行高守卫），`ApplySpans` + `ApplyMarkers` 后取 metrics。
   - `LayoutParagraph`：同现有，但 `ApplySpans` 后调 `ApplyMarkers`。
   - `LayoutListItem`：v0.2.6 起不再创建 `lb.marker` 圆点 / 序号布局：`lb.markerWidth = 0`、`lb.textX = 0`、`lb.checkboxSize = 0`；文本用整行原文（含缩进、`- ` / `1. ` / `- [ ] `）；`ApplySpans` + `ApplyMarkers`；空内容时保留行高守卫（`BodySize()*2.2`）。嵌套列表 `blockIndent` 仍按 `b.level > 0 ? +kListIndent : 0`（与旧版一致）。
   - `LayoutBlockList`：`lb.markers = b.markers`；`lb.text = b.text`。引用容器不变（子块已是原文行，`indent` 仍加 `kQuoteGap`）。
   - `Rule` / `CodeBlock` 本版本保持旧布局（v0.2.7 改）。
   - 基线：`lb.baseline` 计算不变（标题取标题字号，其余正文字号）；标签小号字行会以内容行高为准（混排由 DWrite 度量决定）。

### 4.4 绘制改造（`app/render.cpp`）

- 标题 / 段落分支：不变（先 `DrawCodeRuns` 再 `DrawTextLayout`）；`textBrush` 仍按 `lb.dim ? bDim : bText`（引用内标签与内容都会偏次要色；标签自身用 `bDim` 效果已设，引用内看起来一致，可接受）。
- 列表项分支：删除 `lb.task` 的 `DrawTaskBox` 分支与普通列表的 `lb.marker` 绘制；统一改成与段落相同：

```cpp
DrawCodeRuns(rt, lb.layout.Get(), lb.codeSpans, x + lb.textX, top + lb.textTop, lb.baseline, gfx);
DrawTextLayout(rt, lb.layout.Get(), x, top, textBrush);
```

  `x = contentX + lb.indent`，`textX = 0`。
- `DrawTaskBox` 函数可删除（或保留不用，删掉避免警告）；`DrawCodeBlock` 不改。
- 光标 / 选区：`DrawCaret` 用 `HitTestTextPosition(offset)` 已按原文偏移工作，不需改；`DrawSelection` 的 `FillRunRects` 已按原文偏移工作。注意 `DrawSelection` 对列表项 / 标题 / 段落使用的 `size`（`lb.type == Heading ? HeadingSize(level) : BodySize()`）与原基线，混合小号标签时选区高度略高，可接受；v0.2.6 验证时确认不遮挡。
- 任务标签点击 / 链接点击的悬停与坐标见 4.6。

### 4.5 选区与命中（`app/selection.cpp`、`app/main.cpp`）

- `HitTestText`（已在 v0.2.5 加 `contentTop`）：对可编辑块用 `lb.layout` 的命中偏移（已是原文偏移）；表格走 `HitTable`；不可编辑块只建立选区不启用光标（沿用 `WM_LBUTTONDOWN` 判断）。
- `BoundaryToSrc`：`tagEditable` 块因为 `plainToSrc` 是恒等映射，现有实现返回 `srcBegin + offset`，无需修改；`CaretFromSrc` / `PosFromSrc` 同。
- `SelectedText`：现在直接返回块原文子串（含标签），跨块补 `\n`，无需修改。
- `CopySelection`：沿用 `SelectedText`，自然复制源码（含标签）；`SelectAll` 沿用（首块 `srcBegin` 到末块 `srcEnd`，全选即整篇源码；首尾块若有前导空白之外的内容都已含在内）。
- 点击优先级（`WM_LBUTTONDOWN`）：顺序为菜单栏 → 状态栏 → 代码复制按钮 → 滚动条 → 正文；正文命中后放入 `sel` 与光标（现有逻辑），之后 `RebuildLayout`。

### 4.6 编辑逻辑重写（`app/main.cpp`）

v0.2.6 起可编辑块 `text` 是源码原文，编辑函数按源码字符直接工作：

1. **`InsertRenderedText`**：不变（调用 `CommitEdit`）。
2. **`EnterRendered` / `SoftBreakRendered`**：
   - 保留 v0.2.4 的标签继承规则表与 `LineLabel` 结构；`RawLineLabel(lb)` 改为：`ls = LineStartAt(editSrc, lb.srcBegin)`，`p = ScanLinePrefix(editSrc, ls)`，取 `editSrc.substr(ls, p.tagEnd? 或 contentBegin)`——具体：新行前缀 = `[ls, firstContentBegin)`（引用前缀 + 块标签）；对标题取 `HeadingMark` 区间；列表取 `ListMark` + `TaskMark`；段落取引用前缀；直接复用现有 `buildLineLabel` 的字段（`type/prefix/quote/blank/inQuote/ordered/level`），值从 `ScanLinePrefix` + `lb.type/lb.level/lb.ordered/lb.task` 计算，不再依赖 `plainSrcBegin`。
   - `atBlockStart` 条件改为 `from == lb.srcBegin`（块首即行首，含标签之前；与旧版 `plainToSrc.front()` 对应）。
   - 块首回车插入逻辑（新空行插在上方，光标停在标签后）保持不变，使用新的标签串；代码块内回车沿用 `CommitEdit(hwnd, from, to, L"\n")`。
   - 光标在行标签内部按 Enter：按当前行标签规则拆分后，光标两侧内容由解析器重判；实现上直接使用 `lineStart` 对应 `LinePrefix` 即可（光标在 `tagBegin..tagEnd` 内时用该行的标签类型生成插入串）。
3. **`BackspaceRendered` / `DeleteRendered`** 按设计 3.5 重写：
   - 有选区 → `CommitEdit(hwnd, from, to, L"")`（删除选区，一步撤销；光标在 `from`）。
   - `caretOn` 且无选区：
     - 找包含光标的可编辑块（`tagEditable` 或旧版可编辑块，范围 `srcBegin <= caret <= srcEnd`，且 `lb.layout` 或允许占位）：
       - `caret > lb.srcBegin`：Backspace 删 `[caret - 1, caret)`（一个 UTF-16 字符，保持现有按 wchar 删除的粒度）→ `CommitEditCaret(hwnd, caret - 1, caret, L"", caret - 1)`；Delete 若 `caret < lb.srcEnd` 删 `[caret, caret + 1)` → `CommitEditCaret(hwnd, caret, caret + 1, L"", caret)`。
       - Backspace 且 `caret == lb.srcBegin`：找版面中位于本块之前、满足 `pb.srcEnd <= lb.srcBegin` 的最近可编辑块 `pb`（跳过不可编辑块也可，取最近有源码的块）；若存在，删除分隔 `[pb.srcEnd, lb.srcBegin)` → `CommitEditCaret(hwnd, pb.srcEnd, lb.srcBegin, L"", pb.srcEnd)`；不存在（文档首块）无动作。
       - Delete 且 `caret == lb.srcEnd`：找版面中位于本块之后、满足 `nb.srcBegin >= lb.srcEnd` 的最近块；删除 `[lb.srcEnd, nb.srcBegin)` → `CommitEditCaret(hwnd, lb.srcEnd, nb.srcBegin, L"", caret)`（光标不动）；不存在无动作。
     - 光标不在任何块内（块间空行占位）：找所有 `srcEnd <= caret` 的最大 `srcEnd` 对应块 `pb`；Backspace 删除 `[pb.srcEnd, caret)`，光标到 `pb.srcEnd`；Delete 找 `srcBegin >= caret` 的最小块删除 `[caret, nb.srcBegin)`，光标不动。
     - 删除原 v0.2.4「代码块不跨块删」与「空标签块 break 后删到上一块」特殊分支（新模型下标签字符就是普通字符：空标签块如 `# ` 有真实文本，光标在 `# ` 后属于块内，退格删字符；占位块走块间逻辑）。
   - 删除后光标随 `CommitEditCaret` 设置；`RebuildLayout` 在 `ApplySrcReplaceSel` 内完成，空段落占位由 `AddPendingLineBlock` 自动补。
4. **`MoveRenderedCaret`**：保持不变（基于 `plainToSrc` 恒等映射，现在可穿过标签字符逐字移动）。可顺带确认空块 `plainToSrc` 大小为 1 时 `n=0` 不越界（现有 `if (k < n)` 安全）。
5. **`AddPendingLineBlock`**：v0.2.4 逻辑在恒等映射下仍可用（`plainSrcBegin` 非空表示块内有字符）。但空标签块（`# `、`- `）现在 `text` 非空，`plainSrcBegin` 非空，会被判为「光标在正文块内」而不加占位，布局也有真实文字占位，符合预期；只有真正的空段落（`text.empty()`）走入占位逻辑。检查 `nb.srcBegin = caret` 占位块与 `EditableBlockAtSrc` / `CaretFromSrc` 的交互，确保光标在空段落里仍能定位（`CaretFromSrc` 用 `srcBegin <= src <= srcEnd` 命中占位块）。
6. **`RebuildLayout`**：不变。
7. **光标 / 选区恢复**：`ApplySrcReplaceSel` 用 `PosFromSrc` 恢复选区；若选区起点 / 终点在源码上跨越空行（无块），退到最近块边界，与 `CaretFromSrc` 同规则。

### 4.7 任务标签与链接的命中（v0.2.6 只做任务点击）

- 在 `App` 或工具函数中按光标位置找 `TaskMark`：给定 `TextPos{block, offset}`，在该块 `markers` 中找 `kind == TaskMark` 且 `begin <= offset <= end` 的区间，取出 `[ ]` / `[x]` 的 `x`/空格字符源码位置（`begin + 2` 相对于块原文：`TaskMark` 起点是 `- ` 之后的 `[`，则字符 `x` 在 `marker.begin + 2`——实现时用 `block.srcBegin + begin + 2` 或按 marker 内查找 `[` 后的位置，做常量校验 `marker` 长度 ≥ 4）。
- `WM_LBUTTONDOWN` 命中任务区时记录 `pendingTaskToggle`（按下位置）；`WM_LBUTTONUP` 未拖动（`sel` 折叠且未移动）且仍命中同一任务区 → `CommitEditCaret(hwnd, chPos, chPos + 1, newChar, tagEnd)`（`[ ]` ↔ `[x]`，光标放任务标签之后，即 `block.srcBegin + marker.end`），一步撤销；不进入普通光标放置。
- `HandleMouseMove`：悬停在任务区 / 链接区时手型指针（任务区手型在 v0.2.6 加；链接区已有）。
- 链接普通点击不再打开（v0.2.5 已改）；`Ctrl+点击` 在 v0.2.5 已可用（v0.2.7 再按新 marker 校验）。

### 4.8 v0.2.6 验收点

- 解析器单测：原文 `text`、`srcBegin/srcEnd`、`markers`、行内 spans/markers、引用前缀、恒等映射。
- 实机：标题 / 段落 / 列表 / 任务 / 引用逐类显示原文与标签样式（标签次要色小号、内容预览样式正确）；点击标签与内容放光标、拖动选区（含跨标签）；直接增删改标签后预览即时变化（`# `、`- `、`1. `、`> `、`**`、`*`、`~~`、反引号）；临时标签 `1. ` → `2. ` 有序、删 `- ` 退段落；Enter / Shift+Enter 继承规则（v0.2.4 场景按新规则复核）；Backspace / Delete 块内删字符、块首 / 块尾删分隔合并、占位退格；复制含标签源码、全选、保存；任务标签点击切换并可撤销；列表不再画圆点 / 勾选框；v0.2.5 菜单命令在新显示下仍正常。

---

## 五、v0.2.7：标签可见可编辑（二）——围栏代码块、分割线、链接 / 图片 / 转义与收尾

目标：代码块围栏行与语言名、分割线、链接 / 图片 / 自动链接 / 转义标签都可见可编辑；`Ctrl+点击` 链接按新结构校验；代码复制只取代码正文；嵌套引用 / 列表前缀逐行正确；全部回归与文档打包。**版本号 0.2.7**。

### 5.1 围栏代码块（`md_parser.h/.cpp`、`layout.h/.cpp`、`render.cpp`、`main.cpp`）

1. **解析**：顶层围栏代码块（`depth == 0`，含空代码块与未闭合围栏）设为 `tagEditable = editable = true`：
   - 范围：开围栏行行首 `openStart` 到闭围栏行行尾 `closeEnd`；未闭合时到最后一个代码行行尾（若开围栏后无代码行，到开围栏行行尾）。
   - `text = src.substr(openStart, closeEnd - openStart)`（包含开围栏行、代码行、闭围栏行全部原文与行间 `\n`）。
   - `markers`：开围栏行 → `FenceLine`（行首缩进 + 围栏符号 + 尾随空白）；语言名（`ParseFenceOpen` 的 `lang` 去空白后的实际源码区间）→ `CodeLang`；闭围栏行（若存在）→ `FenceLine`。开围栏行若只有围栏符号无语言名，整行 `FenceLine`。
   - `srcBegin = openStart`，`srcEnd = closeEnd`；`plainToSrc` 恒等；`codeLang` 字段保留（仍供外部使用）；`spans` 为空（代码不解析行内标签）。
   - 引用内代码块、缩进代码块：保持旧模型（`tagEditable=false`，不可编辑）——引用内代码块现有布局器递归时会走到 `CodeBlock`，仍按旧逻辑显示纯代码内容；在 5.4 验证其外观不受影响。
2. **代码正文提取**（供复制按钮与去围栏命令共用，放 `main.cpp` 小工具或 `md_parser` 导出）：

```cpp
// 从代码块原文（含围栏行）去掉首行（开围栏行）与尾行（闭围栏行，若为围栏行）
std::wstring CodeTextFromBlockText(const std::wstring& blockText, bool* hasCloseFence = nullptr);
```

  - 规则：按 `\n` 切行；若首行 `ParseFenceOpen` 成立则去掉首行；若末行 `IsFenceClose(末行, 开围栏字符)` 成立则去掉末行；剩余用 `\n` 连接。空代码块返回空串。
3. **布局**：`LayoutCode` 仍用整段 `b.text`（含围栏行）建等宽布局（`NO_WRAP`），再 `ApplyMarkers`（标签样式：代码字体、0.8×代码字号、`bDim`，普通字重字型）；`CodeLang` 同样标签样式；高度按原公式 + 上下内边距；空文本守卫保留（空围栏块也有文本，不触发）。
4. **绘制**：`DrawCodeBlock` 不变（已经绘制整段布局与底色）；复制图标位置不变。`CopyCodeBlock` 改为取 `CodeTextFromBlockText(lb.text)`，空串不复制 / 不显示对勾（沿用现有空判断）。
5. **菜单命令适配**：`ToggleCodeFence` 优先用新模型：若光标在 `tagEditable` 的代码块内，块范围取 `lb.srcBegin..lb.srcEnd`，去围栏 = 用 `CodeTextFromBlockText` 替换整块范围（一次 `CommitEditCaret`，光标移到代码文字原相对位置或块首）；包裹当前块 / 选区逻辑保持 3.4.2（用 `FindSourceBlockSpan`）。
6. **提交规则**：代码块内回车 / 软回车仍插入 `\n`；退格删到围栏字符自然改变类型（删掉开围栏的反引号后整段按段落重新解析）；块首退格合并上一块、块尾 Delete 合并下一块适用于包括围栏行在内的源码字符（与 4.6 相同，不再对 CodeBlock 特判）。

### 5.2 分割线（`md_parser.cpp`、`layout.cpp`、`render.cpp`）

1. **解析**：`BlockType::Rule` 设为 `tagEditable = editable = true`，`text = 整行原文`，`srcBegin = 行首`，`srcEnd = 行尾`，`markers = {RuleLine, 0, text.size()}`，`plainToSrc` 恒等，`spans` 空。
2. **布局**：`LayoutRule`（`LayoutBlockList` 的 `Rule` 分支）：用正文格式为 `b.text` 建文字布局，`textX = 0`，`ApplyMarkers`（整行次要色小号字）；`lb.height = 文字布局高度 + 6 * zoom`（给下方分隔线留位）；`baseline` 按正文。
3. **绘制**：`Rule` 分支先 `DrawTextLayout(rt, lb.layout.Get(), x, top, gfx.bText.Get())`，再在 `top + lb.height - 1.5f` 处画横向分隔线（`bRule`，宽 `lay.contentWidth - lb.indent`）。`BlockSpacing` 仍用 `{20, 20}`。
4. **命中 / 光标**：`Rule` 现在有 `layout`，命中与光标自然工作（可点击 `---` 字符内部放光标、删除、选中）；空文本 `text.empty()` 的 Rule 不会出现（IsRule 至少 3 字符）。
5. **分割线命令**：`InsertOrRemoveRule` 的删除分支把 `[ls, lineEnd)` 替换为 `""`，光标 `ls`（空段落占位）；在规则上输入字符时解析器按情况退回段落（如 `---` 删成 `--`）。

### 5.3 链接、图片、自动链接、转义

1. **解析**：`ParseInlineRaw` 已按 4.2 输出 `LinkMark` / `ImageMark` / `AutoLink` / `Escape`（v0.2.6 的实现如已包含这四类，则此处只验证并补单测；若按批次留到 v0.2.7，则在本版本把对应四个分支加入）。链接 / 图片 / 自动链接内容 `spans` 的 `url` 字段与现有预览一致；转义 `\` + 标点：反斜杠为 `Escape` marker、标点为普通文字（`spans` 不加样式）。
2. **标记字符保留显示**：预览里会出现 `[`、`](`、`)` 与 URL 原文，由 `ApplyMarkers` 设标签样式；链接文字按现有 `Link` 样式（下划线 + `bLink`）。图片的 `![描述](地址)` 整体原文显示：`描述` 按现有 `Image` 样式（`bDim`），其余标记/URL 为标签样式。
3. **命中与点击**：
   - `LinkAt(hwnd, x, y, &url)` 改为基于原文偏移：`HitTestText` 得 `TextPos` → 在块源码区间查 `LinkMark` / `AutoLink` 是否覆盖该偏移，或 `spans` 中 `Link` 区间是否覆盖（`plainToSrc` 恒等：`span.begin/end` 即块内原文偏移）；命中返回 `url`。
   - `Ctrl+点击`（v0.2.5 已有条件）→ `OpenLink`（协议限制不变）；普通点击仅放光标。
   - `HandleMouseMove` 的 `overLink` 继续控制手型指针。
   - 任务区与链接区同时命中时优先级：任务区 > 链接区。
4. **右键菜单启用条件**：光标 / 选区在 `Link` / `Image` 区间内时，「链接…」「图片…」保持可用（点击后选中地址，见 3.4.1）；在行内代码内时这 5 项置灰（3.4.3 已定）。`RunLinkOrImage` 的已有链接检测改用解析器区间（`spans` + `LinkMark`）定位 `](` 与 `)`，不再依赖纯字符串猜测。
5. **复制 / 选区**：链接等标签字符照常可选中复制；`SelectedText` 已是原文。

### 5.4 收尾：嵌套、启用状态、回归与文档

1. **嵌套引用 / 嵌套列表**：`> > text` 每个子块原文含 `> > `（`QuoteMark` 每行覆盖全部层前缀），布局子块 `indent` 每层 + `kQuoteGap`，竖线 `bars` 沿用；注意 v0.2.4 现有 `ParseBlocks` 引用递归会逐层去一层 `> `，子块 `text` 保留的原文前缀层数由行原始前缀决定，验证每行每层只标一次 `QuoteMark`（`rawBegin..contentBegin` 整段为一行一个 marker）。
2. **菜单启用状态复核（明确结论）**：渲染视图中光标在围栏代码块内：行内项可用（按普通代码字符插入标记）；块级项只保留「代码块」（去围栏）可用，其他块级项置灰，避免在代码行行首误加 `# ` 等标签把代码块截断。
3. **回归**（按 `EDITING_DESIGN.md` 第八章测试表逐项）：
   - 解析器：旧 24 项按新原文语义更新后全过；新增代码块围栏 / 分割线 / 链接 / 图片 / 自动链接 / 转义 / 嵌套引用 / 任务标记用例。
   - 实机脚本：菜单栏四类、右键标签、行内 / 块级命令、标签显示与直接编辑、回车 / 退格、鼠标（任务、`Ctrl+点击`、复制按钮）、源码模式、保存 / 编码 / 主题 / 缩放 / 撤销重做。
4. **文档与打包**：按 1.3 更新版本三处并构建零警告；README / CHANGELOG / DESIGN / PROJECT / PROJECT_STATE / 本文件头部版本行同步；运行 `scripts/package.sh` 生成 `dist/MDView-v0.2.7-win-x64.zip`（并补 v0.2.5、v0.2.6 对应记录，不补打旧 zip 除非用户要求）；清理 `%TEMP%` 临时脚本与截图。

---

## 六、改动清单（按文件汇总）

| 文件 | v0.2.5 | v0.2.6 | v0.2.7 |
|---|---|---|---|
| `app/gfx.h/.cpp` | `metrics::kMenuBarHeight`；必要时标签画刷（复用 `bDim` 则无新增） | — | — |
| `app/menu.h/.cpp` | `MenuEntry.checked`、勾选列布局与绘制 | — | — |
| `app/doc_model.h` | — | `MarkerKind`、`MarkerSpan`、`Block.markers/tagEditable` | 围栏 / Rule / 链接等 marker 使用（模型已具备） |
| `app/md_parser.h/.cpp` | `ScanLinePrefix`、`FindSourceBlockSpan` 及单测 | 原文 `text`、`ParseInlineRaw`、`markers`、恒等映射、引用前缀原行范围 | 围栏代码块原文可编辑、Rule 可编辑、链接 / 图片 / 自动链接 / 转义 marker、`CodeTextFromBlockText` |
| `app/layout.h/.cpp` | BuildLayout 起始 y 加菜单栏高度 | `LayoutBlock.markers`、`ApplyMarkers`、标题 / 段落 / 列表原文布局、去圆点与勾选框 | 代码块整块布局、Rule 文字布局与高度 |
| `app/render.h/.cpp` | 裁剪与视口扣菜单栏、`ScrollbarDraw` 偏移、`RenderMenuBar`、空态偏移 | 列表绘制统一为文字布局、删除 `DrawTaskBox` 调用 | Rule 文字 + 分隔线、代码块复制新取法（逻辑在主窗口）、链接 hover 新命中调用 |
| `app/selection.cpp` | `HitTestText` 加 `contentTop` | 无（恒等映射直接工作） | 无（表格不变） |
| `app/main.cpp` | 菜单栏（绘制入口 / 命中 / 悬停 / 键盘）、四类菜单、帮助 / 关于、删除旧右键菜单、标签菜单、`RunTagCommand` / `RunTagCommandSource`、`CommitEditCaret/CommitEditSel`、`RenderedEditStep` 选区字段、`Ctrl+点击` 链接、鼠标菜单栏优先级 | `EnterRendered/SoftBreakRendered/BackspaceRendered/DeleteRendered` 按原文重写、`RawLineLabel` 改 `ScanLinePrefix`、任务点击切换、右键菜单置灰条件、`CopySelection` 验证 | 代码块复制正文、`ToggleCodeFence` 用新块范围、`LinkAt` 新命中、菜单启用复核 |
| `app/edit.h/.cpp` | `LayoutEditControl` 顶部偏移、选区读写 / 当前行读写 / `EditReplaceSel` 辅助 | （无改动，随主窗口调用） | 无（如代码块命令需要全文扫描则加 `EditGetAllText` 封装） |
| `app/scrollbar.h/.cpp` | `ScrollbarDraw` 增加顶部与高度参数 | — | — |
| `test/test_parser.cpp` | `ScanLinePrefix`、`FindSourceBlockSpan` 用例 | 原有用例更新 + 原文 / marker 用例 | 围栏 / 分割线 / 链接等用例 |
| 文档 / 版本 / 打包 | 0.2.5 三处版本、全部文档、zip | 同左 | 同左 |

---

## 七、测试方案

### 7.1 解析器单测（容器内，每次改解析器必跑）

`scripts/test.sh` 自动编译 `test/test_parser.cpp` 与 `app/md_parser.cpp`。新增用例建议编号：

| 编号 | 内容 |
|---|---|
| M01 | `ScanLinePrefix`：普通段落 / 标题 / 无序 / 有序 `/` `)` / 任务 / 引用 / 嵌套引用 + 列表 / 分割线 / 围栏 / 缩进 4 空格 / `#无空格` |
| M02 | `FindSourceBlockSpan`：标题、多行段落、列表连续项、围栏（含未闭合）、引用、表格、空行 |
| M03 | 标题、段落、列表、引用的 `tagEditable`、原文 `text`、`srcBegin/srcEnd`、恒等 `plainToSrc` |
| M04 | 块前缀 `markers`：`BlockPrefix`、`HeadingMark`、`ListMark`、`TaskMark`、`QuoteMark`（逐行、嵌套） |
| M05 | 行内原文与 `markers` / `spans`：`**`、`__`、`*`、`_`、`***`、`~~`、反引号、未闭合标记、标点 |
| M06 | 围栏代码块：整块原文、开 / 闭 `FenceLine`、`CodeLang`、空代码块、未闭合围栏、`CodeTextFromBlockText` |
| M07 | 分割线：`Rule` 可编辑、整行 `RuleLine`、`plainToSrc` 恒等 |
| M08 | 链接 / 图片 / 自动链接 / 转义：`LinkMark` / `ImageMark` / `AutoLink` / `Escape` 与 `spans` 内容区间、URL 区间 |
| M09 | 表格、缩进代码块保持旧模型（`tagEditable=false`、旧 `text`） |

### 7.2 实机验证（Windows，`dist/MDView.exe`）

沿用既有脚本要点：客户端宽 1184（`contentX = max(24, (cw-860)/2) = 162`），启动文档后等窗口绘制完成再点击（首次 `lay.valid=false` 会丢点击）；点击用 `SendMessage(WM_LBUTTONDOWN/UP)`；Enter / Backspace 用 `PostMessage(WM_KEYDOWN, 0x0D/0x08, 1)`；字符用 `SendMessage(WM_CHAR)`；`Ctrl+点击` 与 `Shift+F10` 用 `keybd_event` 并在前台检查、必要时重试；保存用 `WM_COMMAND 1003`；运行后结束进程并清理 `%TEMP%` 临时文件。每个版本必测项：

- v0.2.5：四类菜单条目、`Alt+F/E/T/H`、勾选显示、帮助 / 关于、菜单栏下坐标（点击正文第一行、滚动条拖动、状态栏仍可点）、右键标签菜单（标题 / 段落 / 列表 / 代码 / 表格 / 空文档）、15 个命令各一次成功 + 撤销 / 重做、源码模式右键命令、`Ctrl+点击` 链接。
- v0.2.6：每类块标签显示截图确认；标签内点击、跨标签选区、直接改标签后预览变化；Enter / Shift+Enter 各块类型；退格（块内 / 块首合并 / 占位 / 删标签字符）；任务点击切换；复制 / 全选 / 保存往返字节（含标签）；菜单命令回归。
- v0.2.7：围栏代码块复制只含代码正文、改语言名、删围栏字符退段落、空代码块、未闭合围栏；分割线增删改；链接 / 图片 / 自动链接 / 转义标签显示与编辑、`Ctrl+点击` 打开与普通点击放光标；嵌套引用 / 嵌套列表；v0.2.4 既有场景按新规则复核。

### 7.3 已知坑

1. **完整字符串模式**：`CMakeLists.txt` 的 `-Wall -Wextra` 零警告；删 `DrawTaskBox`、`marker` 相关字段后清理未用变量与参数。
2. **自绘菜单与焦点**：`ShowAppMenu` 结束后按模式把焦点还回主窗口或 RichEdit；菜单栏打开期间 `menuOpen` 在调用返回后复位并重绘。
3. **D2D 坐标**：菜单栏是固定 DIP，不乘 zoom；排版起始 y 与命中 `contentTop` 必须用同一个常量；`HitTestText` 全部调用点一起改。
4. **RichEdit 偏移**：源码模式命令在 RichEdit 文本上用 CRLF，与 `editSrc` 的 LF 偏移不同；跨全文扫描用 `GetEditText` 转 LF 调用同一套扫描函数再换算偏移。
5. **解析器双模型并存**：表格 / 缩进代码块走旧去标记模型，可编辑块走原文模型；`ApplySpans` 等必须对两种块都能工作（旧块偏移基于去标记文本，新块偏移基于原文）。v0.2.7 完成后仅剩表格 / 缩进代码块是旧模型。
6. **增量验证**：每个版本独立构建、测试、实机验证后再升下一版本；不要三个版本一次写完再调试。

---

## 八、编码规范（沿用）

- 4 空格缩进、UTF-8 源文件；函数 `PascalCase`；常量 `kCamel`；成员 `camelCase`。
- 每个文件顶部 3 行注释：职责、作者、最后修改日期（改到哪个文件就更新它的日期）。
- 注释写「为什么」；单函数尽量不超过 80 行，过长拆为文件内静态辅助函数（`main.cpp` 已偏大，新增逻辑按「菜单 / 标签命令 / 源码模式命令」分块并优先考虑拆新模块）。
- 不用异常做流程控制；不用裸 `new`；COM 用 `ComPtr`；不引入第三方库。
- 改动前先确认未保存代码状态（当前仓库改动未提交，只在用户要求时提交 / 推送）。
