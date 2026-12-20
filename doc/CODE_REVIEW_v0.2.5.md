# 代码审查与测试报告 — MDView v0.2.5

> 审查对象：`E:\app\md`（MDView v0.2.5，C++17 / Win32 / Direct2D / DirectWrite，mingw-w64 交叉编译）
> 审查日期：2026-12-20　审查方式：全量静态审查 + 构建验证 + 单测 / 模糊测试 / 对抗性输入探测 + 发布 exe 实机冒烟
> 约束：**未修改任何源码**；所有临时测试文件均写在系统临时目录并在结束后清理。

---

## 一、审查概览

| 项目 | 内容 |
|---|---|
| 审查范围 | `app/`（11 个 cpp / 11 个头文件，约 8,070 行）、`test/`、`scripts/`、`CMakeLists.txt`、`res/`、`README.md`、`CHANGELOG.md`、`doc/*.md` |
| 审查基线 | 工作区当前内容（`VERSION` = 0.2.5，未提交，见第八节） |
| 总体评分 | **6.0 / 10** |
| 合并/发布建议 | **⚠️ 修改后可合并（修复 C-1 为发布前置条件，建议同批处理 M-1～M-4）** |

**做得好的地方（先肯定）**

- 模块边界干净：`md_parser`（纯逻辑、无 Win32 依赖、可独立编译单测）/ `layout` / `render` / `gfx` / `selection` / `edit` / `menu` / `util` 职责分明，依赖方向单向。
- 解析器数值映射（`plainToSrc` / `plainSrcBegin` / `plainSrcEnd`）经 20,000 例带 ASan+UBSan 的随机模糊测试，未发现越界或长度不一致。
- 写盘采用「同目录临时文件 + 刷盘 + ReplaceFile/MoveFileEx」，保留原编码、原 BOM、原换行风格，只读文件拒绝写入，并校验磁盘文件时间戳/大小防外部覆盖——对本地工具而言设计到位。
- 链接打开做了 scheme 白名单（仅 `http/https/mailto`），不联网、不写注册表、无第三方依赖。
- 容器交叉编译 12/12 步零告警；单测 26/26 通过；发布 exe 实测可正常打开（工作集约 38 MB）。

---

## 二、风险摘要

最优先要处理的是**解析器对不可信输入的健壮性**：`ParseListMark` 用 `std::stoi` 解析有序列表序号，遇到 10 位以上数字会抛出未捕获异常，发布版 `MDView.exe` 实测直接 `abort`（退出码 `0x00000003`）——打开一个带超长编号的普通 .md（甚至只是从网页复制的编号行）就会崩溃，若当时有未保存改动会一并丢失。其次，行内强调的配对扫描是 O(N²)，192 KB 的特殊文本就需要 5.7 秒，而每次按键都会全量重新解析，足以把界面卡死。此外：文档承诺的「>2 MB 截断 20000 块」保护根本没有实现；点击块与块之间的空白会跳到文末；右键菜单里标着 `Ctrl+V` 但渲染视图并未绑定该快捷键。其余为边界处理、文档漂移与可维护性问题，不阻塞发布，但建议排期清理。

---

## 三、关键问题（Critical / Major）

### [C-1] 超长有序列表序号触发未捕获异常，进程直接崩溃 — 🔴 Critical

- 位置：`app/md_parser.cpp:551`（`ParseListMark`），相关：`app/main.cpp:341-345`（`BuildLineLabel` 的同型累加）
- 问题：
  - `m.number = std::stoi(line.substr(j, k - j));` 对任意长度的数字串调用 `std::stoi`。当数字超过 `INT_MAX`（10 位及以上）时抛 `std::out_of_range`（某些实现为 `std::invalid_argument`），全工程没有任何 `try/catch`，MinGW 静态运行时下触发 `std::terminate` → `abort()`。
  - **实测（不依赖推测）**：
    1. 独立探针：`ParseMarkdown(L"99999999999999999999. x\n")` → `num EXCEPTION: stoi`，退出码 42；
    2. 发布版 `dist\MDView.exe` 打开内容为 `99999999999999999999. 崩溃测试` 的临时 .md → 3 秒内进程退出，**ExitCode = 0x00000003**（`abort()`）。
  - 触发面不限于恶意文件：以电话号码、订单号、日期串开头并跟 `. ` 或 `) ` 的行都会被当成有序列表标记。用户在「先确认保存/放弃 → 打开新文件」之后崩溃，未保存内容无法找回。
  - `app/main.cpp:341-345` 的 `num = num * 10 + (p[q] - L'0')` 同样有无符号溢出（UB），修复 `stoi` 后 10 位以上编号虽不会再进这里，但同源逻辑应一并加固。
- 根因：把「解析器绝不抛异常」的隐含约束建立在 `std::stoi` 之上；且没有按 CommonMark 对有序列表标记的位数限制（规范明确为 **1–9 位数字**，超过即不是列表标记）。
- 正确方案（按规范限位 + 手工累加，不抛异常、不溢出）：

```cpp
// app/md_parser.cpp  ParseListMark 内，替换第 544-555 行
} else if (j < line.size() && std::iswdigit(line[j])) {
    size_t k = j;
    while (k < line.size() && std::iswdigit(line[k])) {
        ++k;
    }
    // CommonMark：有序列表标记为 1-9 位数字；超过 9 位不是列表，按普通段落
    if (k - j > 9 || k >= line.size() || (line[k] != L'.' && line[k] != L')')) {
        return m;
    }
    int num = 0;
    for (size_t d = j; d < k; ++d) {
        num = num * 10 + static_cast<int>(line[d] - L'0');   // ≤ 9 位，最大 999,999,999，不溢出
    }
    m.ordered = true;
    m.number = num;
    j = k + 1;
} else {
    return m;
}
```

为什么正确：不再有任何可抛异常的标准库调用；9 位上限保证 `int` 不溢出，与 CommonMark 行为一致；正常编号（1–9 位）解析结果完全不变。`main.cpp:341-345` 建议同样限制位数或改用饱和累加（`if (num > (INT_MAX - digit) / 10) { num = INT_MAX; break; }`）。

---

### [M-1] 行内强调配对扫描最坏 O(N²)，单个文件即可长时间卡死界面 — 🟠 Major

- 位置：`app/md_parser.cpp:170-187`（`FindClosingRun`）、`:288-317`（强调分支调用点）、`:235-251`（行内代码调用点）
- 问题：
  - 每个 `*` / `_` / `~` / `` ` `` 标记串都会从头向右扫描寻找「长度恰好相等」的闭合串；当文中存在大量长度不匹配的连续标记（如重复 `****a `）时，每次都扫到文末仍找不到，退化为 O(N²)。
  - **实测（`-O2`，纯解析耗时，不含布局/绘制）**：

    | 输入（`"****a "` 重复 n 次） | 字符数 | 耗时 |
    |---|---|---|
    | n=2,000 | 12,000 | 72 ms |
    | n=4,000 | 24,000 | 102 ms |
    | n=8,000 | 48,000 | 360 ms |
    | n=16,000 | 96,000 | 1,413 ms |
    | n=32,000 | 192,000 | **5,669 ms** |

    每翻倍耗时约 ×4，线性回归确认平方级。192 KB 已经 5.7 秒；读取上限是 32 MB，且所见即所得每敲一个字符都调用 `ParseMarkdown` 全量重解析（`main.cpp:866`）并重建全部 DirectWrite 文本版面（`RebuildLayout`）。一个几百 KB、含大量 `*`/`~`（例如分隔线、数学符号、ASCII 艺术字）的文档就能让打字完全卡死。
- 根因：闭合标记查找没有索引/记忆化，且解析预算没有上限。
- 正确方案（一次性建「标记串 → 位置列表」索引，查询二分，整体 O(N log N)，语义与原函数等价）：

```cpp
// app/md_parser.cpp：新增索引结构（放在 FindClosingRun 之前）
struct RunIndex {
    std::vector<size_t> runs[4][4];   // [标记槽][长度 1..3]

    static int Slot(wchar_t c) {
        switch (c) {
        case L'*': return 0;
        case L'_': return 1;
        case L'~': return 2;
        case L'`': return 3;
        default: return -1;
        }
    }

    void Build(const std::wstring& s) {
        size_t i = 0;
        while (i < s.size()) {
            const wchar_t c = s[i];
            size_t j = i + 1;
            while (j < s.size() && s[j] == c) {
                ++j;
            }
            const int slot = Slot(c);
            const size_t len = j - i;
            if (slot >= 0 && len <= 3) {          // 长度 >3 的串原逻辑也永远匹配不上
                runs[slot][len].push_back(i);
            }
            i = j;
        }
    }

    // 等价于原 FindClosingRun(s, pos, to, marker, n)：返回 [pos, to) 内第一个恰好 n 个 marker 的串起点
    size_t Find(wchar_t marker, size_t n, size_t pos, size_t to) const {
        const int slot = Slot(marker);
        if (slot < 0 || n == 0 || n > 3) {
            return kNoPos;
        }
        const std::vector<size_t>& v = runs[slot][n];
        auto it = std::lower_bound(v.begin(), v.end(), pos);
        if (it != v.end() && *it + n <= to) {
            return *it;
        }
        return kNoPos;
    }
};

// 把 ParseInlineInto 签名改为共享同一个索引（递归时传 const RunIndex& idx）：
void ParseInlineInto(const std::wstring& s, size_t from, size_t to, int depth,
                     const RunIndex& idx, InlineResult& out);

// 调用处：
//   行内代码：size_t close = idx.Find(L'`', n, i + n, to);
//   强调    ：size_t close = idx.Find(marker, n, i + n, to);

// ParseInline 内：
//   std::vector<size_t> identity; ...
//   RunIndex idx;
//   idx.Build(s);
//   r.cs = cs; r.track = track;
//   ParseInlineInto(s, 0, s.size(), 0, idx, r);
```

为什么正确：原 `FindClosingRun` 的 `to` 在所有调用点都落在标记串边界或串尾（链接文字止于 `]`，强调递归止于闭合串起点，顶层为 `s.size()`），所以「整串长度 ≤3 且起点 ≥ pos、`起点 + n ≤ to`」与逐字符扫描的结果一致；索引只在 `ParseInline` 入口构建一次，递归共用，单次解析 O(N log N)，彻底消除平方级退化。另建议给单块行内解析加一个步数/长度预算（例如 >1 MB 的单块直接按纯文本渲染），以防其它病理输入。

---

### [M-2] 点击块与块之间的空白会落到文末（错误选区 / 光标跳转） — 🟠 Major

- 位置：`app/selection.cpp:116-150`（`HitTestText` 末尾的「落在段落之外」兜底）
- 问题：
  - 循环只匹配 `[lb.y, lb.y + lb.height)` 的块体；而块与块之间存在间距（段落底 14 DIP、标题底 30/12/10/8 DIP、列表项底 4 DIP、代码块底 16 DIP 等，均乘缩放），点击/拖动落在这些空隙时循环全部 `continue` 退出。
  - 兜底分支只区分「在第一块上方」与「其他」；其他一律 `block = size-1, offset = 最后一块末尾`。结果：
    - 普通单击空隙 → 编辑光标跳到**文档末尾**（`WM_LBUTTONDOWN` 随后用该位置设 `caretSrc`）；
    - 从正文向下拖动选区经过空隙 → `focus` 瞬间变成文末，意外选中从拖起点到文末的全部内容，紧接着按退格/打字会批量删除；
    - 右键点在空隙 → 光标同样跳文末，标签命令作用到错误位置。
  - 这段逻辑同时被 `HandleMouseMove`（拖选）、`ShowTagMenu`（右键定位）、`LinkAt`（链接命中）复用，影响面覆盖三个核心交互。
- 根因：把「不在任何块带内」一律当成「超出文档首尾」，没有区分块间空隙。
- 正确方案（空隙吸附到上下相邻块中更近的一端）：

```cpp
// app/selection.cpp HitTestText 末尾，替换第 142-150 行
    if (lay.blocks.empty()) {
        return false;
    }
    // 首块上方
    if (y < lay.blocks.front().y) {
        out->block = 0;
        out->offset = 0;
        return true;
    }
    // 末块下方
    if (y >= lay.blocks.back().y + lay.blocks.back().height) {
        out->block = lay.blocks.size() - 1;
        out->offset = lay.blocks.back().text.size();
        return true;
    }
    // 块间空隙：吸附到「上一块末尾」或「下一块开头」中距点击位置更近的一侧
    for (size_t i = 0; i < lay.blocks.size(); ++i) {
        const LayoutBlock& lb = lay.blocks[i];
        if (y < lb.y) {
            const LayoutBlock& prev = lay.blocks[i - 1];
            const float gapTop = prev.y + prev.height;
            if (y - gapTop <= lb.y - y) {
                out->block = i - 1;
                out->offset = prev.text.size();
            } else {
                out->block = i;
                out->offset = 0;
            }
            return true;
        }
    }
    return false;
```

为什么正确：块按 y 单调递增排列（引用子块展平后依然有序），空隙必然落在相邻两块之间；按距上下边界就近吸附，符合常见编辑器的「吸附到最近行」行为，且不会再产生跨全文的意外选区。

---

### [M-3] 渲染视图的 `Ctrl+V`（以及剪切 / 粘贴菜单项）未接上，与界面提示和 README 不一致 — 🟠 Major

- 位置：`app/main.cpp:3465-3513`（`WM_KEYDOWN`）、`:1554-1578`（`BuildEditMenuEntries` 非编辑分支）、`:2741-2745`（标签菜单显示 `粘贴 Ctrl+V`）、`:977-991`（`PasteRendered` 已实现但只被菜单调用）
- 问题：
  - v0.2.5 新增了渲染视图粘贴（`PasteRendered`，右键标签菜单顶部「粘贴 Ctrl+V」、顶部「编辑」菜单应含剪切/复制/粘贴/全选，README 第 34 行明确列了「剪切 / 复制 / 粘贴 / 全选」），但：
    - `WM_KEYDOWN` 的 Ctrl 分支只处理 `A` / `C` / `Z` / `Y` / `0`，**没有 `V`（也没有 `X`）**；主窗口不是编辑控件，未处理的键直接进 `DefWindowProc`，什么都不会发生；
    - 非编辑模式下「编辑」菜单只有：编辑源码、撤销、重做、复制、全选——没有剪切 / 粘贴；
    - 标签菜单却显示「粘贴 Ctrl+V」，给用户的快捷键提示实际无效。用户复制一段文字后点进渲染视图按 `Ctrl+V` 毫无反应，只能靠发现右键菜单才能粘贴；`Ctrl+X` 同样无效。
- 根因：新增 `PasteRendered` 时只补了菜单命令的 `RunMenuCommand` 分支和右键菜单，漏掉了键盘分发与顶部菜单条目。
- 正确方案：

```cpp
// app/main.cpp：在 DeleteRenderedSelection 之后新增
void CutSelectionRendered(HWND hwnd) {
    if (!g_app.sel.HasText()) {
        return;
    }
    const std::wstring text = mdv::SelectedText(g_app.lay, g_app.sel);
    if (text.empty() || !mdv::CopyTextToClipboard(text)) {
        return;
    }
    DeleteRenderedSelection(hwnd);   // 内部走 CommitEdit，可撤销
}

// WM_KEYDOWN 的 ctrl 分支（第 3474-3483 行）
        if (ctrl) {
            switch (wp) {
            case 'A': SelectAll(hwnd); return 0;
            case 'C': CopySelection(hwnd); return 0;
            case 'V': PasteRendered(hwnd); return 0;
            case 'X': CutSelectionRendered(hwnd); return 0;
            case 'Z': UndoRendered(hwnd); return 0;
            case 'Y': RedoRendered(hwnd); return 0;
            case '0': SetZoom(hwnd, 1.0f); return 0;
            default: break;
            }
        }

// BuildEditMenuEntries 非编辑分支（第 1570-1577 行）在「复制」前补
    e.push_back({L"剪切", L"Ctrl+X", kEditCut,
                 g_app.sel.HasText(), false});
    e.push_back({L"复制", L"Ctrl+C", kEditCopy, g_app.sel.HasText(), false});
    e.push_back({L"粘贴", L"Ctrl+V", kEditPaste,
                 IsClipboardFormatAvailable(CF_UNICODETEXT) != 0 &&
                     (g_app.caretOn || g_app.sel.HasText()),
                 false});
    e.push_back({L"全选", L"Ctrl+A", kEditSelectAll, g_app.hasDoc, false});

// RunMenuCommand 的 kEditCut（第 1609-1611 行）
    case kEditCut:
        if (g_app.editMode && g_app.edit) {
            mdv::EditCut(g_app.edit);
        } else {
            CutSelectionRendered(hwnd);
        }
        break;
```

为什么正确：复用已实现的 `PasteRendered` / `SelectedText` / `DeleteRenderedSelection`，剪贴板写入失败时不删除选区（避免「剪切」丢数据）；菜单可用状态与右键标签菜单的 `canPaste` 判定保持一致。

---

### [M-4] 文档声明的大文件保护（>2 MB 截断 20000 块并提示）未实现 — 🟠 Major

- 位置：`app/doc_model.h:75`（`Document::truncated` 仅定义、全工程无读写）、`app/util.cpp:151-157`（只有 32 MB 拒绝）、`app/main.cpp:539-561`（`RebuildLayout` 对全部块建 DirectWrite 版面，且出现滚动条时整篇重排第二次）、`README.md:143`、`doc/DESIGN.md:285,306`、`doc/PROJECT_STATE.md:274`
- 问题：
  - README 与设计文档三处承诺「超过 2 MB 只渲染前 20000 块并在状态栏提示」，代码里既没有 2 MB 分支，也没有 20000 块上限，`truncated` 永远是 `false`。
  - 后果：在 32 MB 上限以内的一切文件都会进入全量解析 + 全量 `IDWriteTextLayout` 创建 + 绘制；若碰上 M-1 的病理语法，打开即长时间无响应；即便是正常的大文档，初始化也会一次性为每块创建文本布局、并因滚动条出现重排两遍。既无提示也无降级路径。
- 根因：功能只写进了文档和字段声明，解析器与界面都没有接上。
- 正确方案（解析层截断 + 状态栏提示）：

```cpp
// app/md_parser.cpp
constexpr size_t kMaxBlocks = 20000;

// ParseBlocks 增加 bool* truncated 参数（引用子块递归时传 nullptr，只截顶层）
std::vector<Block> ParseBlocks(const std::vector<std::wstring>& lines,
                               const std::vector<size_t>& starts, int depth,
                               bool* truncated);

// ParseBlocks 主循环 while (i < end) { 之后第一行：
        if (depth == 0 && blocks.size() >= kMaxBlocks) {
            if (truncated) {
                *truncated = true;
            }
            break;
        }

// ParseMarkdown 末尾：
    doc.blocks = ParseBlocks(lines, starts, 0, &doc.truncated);

// app/render.h / render.cpp RenderStatusBar 增加 bool truncated 形参：
void RenderStatusBar(..., bool hasDoc, int zoomPercent, const std::wstring& version,
                     float clientWidth, float clientHeight, bool signatureHover,
                     bool truncated) {
    ...
    // 中：字数
    if (hasDoc && gfx.bDim) {
        std::wstring count = std::to_wstring(charCount) + L" 字";
        if (truncated) {
            count += L"（已截断，另存前请用源码编辑）";
        }
        rt->DrawTextW(count.c_str(), static_cast<UINT32>(count.size()), fmt.Get(),
                      D2D1::RectF(clientWidth * 0.55f, textTop, clientWidth * 0.72f, textBottom),
                      gfx.bDim.Get());
    }
    ...

// app/main.cpp DrawFrame 调用处追加 g_app.doc.truncated
```

为什么正确：截断发生在模型层，布局、绘制、选区、标签命令自然只看前 20000 块，内存与耗时可控；`truncated` 一路传到状态栏，用户能看到降级原因；`depth == 0` 判断保证引用内部的子块不会提前触发截断。若希望更保守，可同时把触发条件写成「文件 > 2 MB 或块数 > 20000」。

---

## 四、一般问题（Minor）

### [m-1] 已有文档时「打开失败」没有任何可见提示 — 🟡 Minor

- 位置：`app/main.cpp:1369-1373`（`LoadPath` 写 `g_app.error`）、`:2991-2999`（只有 `lay.valid == false` 的空态才把 `error` 画出来）
- 问题：打开不存在 / 无权限 / 超过 32 MB / 含 NUL 的二进制文件时，若当前已有文档且非空，`g_app.error` 虽然赋了值，但 `DrawFrame` 走的是 `RenderDocument` 分支，状态栏也不显示错误——用户拖入一个 40 MB 文件后界面毫无反应。另外失败时旧文档仍保留，`error` 却会一直挂到下一次成功加载。
- 正确方案：在 `LoadPath` 失败分支直接弹框或写状态栏，二选一：

```cpp
    if (!mdv::ReadTextFile(path, &text, &err, &enc)) {
        g_app.error = L"打开失败：" + err;
        MessageBoxW(hwnd, g_app.error.c_str(), L"MDView", MB_OK | MB_ICONWARNING);
        InvalidateRect(hwnd, nullptr, FALSE);
        return false;
    }
```

（若不想弹模态框，可给 `RenderStatusBar` 加一个临时提示字符串字段，并在 3 秒后清除。）

### [m-2] 缩进处理自相矛盾：4 空格围栏 / 分隔线被识别，4 空格列表 / 标题按缩进代码块 — 🟡 Minor

- 位置：`app/md_parser.cpp:345-364`（`ParseFenceOpen` 用 `TrimLeftSpaces`，不看缩进）、`:426-445`（`IsRule` 用 `Trim`，不看缩进）、`app/md_parser.cpp:635,698`（块分派）、对比 `:378-381`（`HeadingLevel` 检查 `>3`）、`:531-535`（`ParseListMark` 检查 `>3`）、`:847-865`（缩进代码块）
- 问题（探针实测）：

  | 输入（4 空格缩进） | 实际块类型 | 说明 |
  |---|---|---|
  | `    ---` | Rule（type=6） | 缩进被忽略，应为缩进代码块 / 段落 |
  | `  ``` / code / ``` `（4 空格） | CodeBlock，text=`"    code"` | 围栏被识别，但内容保留了 4 个空格，首尾缩进不对称 |
  | `    # not heading` | CodeBlock，text=`"# not heading"` | 按缩进代码块处理（合理） |
  | `    - item` | 缩进 CodeBlock | 同上（合理） |

  同一篇文档里，`    # ...` 是代码块而 `    ---` 却变成分割线，WYSIWYG 的光标/选区与标签命令（`ScanLinePrefix` 对 `ind>=4` 提前返回 none）也会与解析结果对不上。
- 正确方案：块分派前统一判定缩进（围栏/分隔线与标题、列表采用同一规则），`StartsNewBlock` 同步：

```cpp
// app/md_parser.cpp ParseBlocks 主循环内：
const int lead0 = LeadingSpaces(line);
// 围栏代码块
wchar_t fence = 0;
std::wstring lang;
if (lead0 <= 3 && ParseFenceOpen(line, &fence, &lang)) {
    ...
}
// 分隔线
if (lead0 <= 3 && IsRule(line)) {
    ...
}
```
`StartsNewBlock` 中 `ParseFenceOpen` / `IsRule` 两处同样加 `LeadingSpaces(line) <= 3`。4 空格及以上的行统一落到「缩进代码块」分支（与 CommonMark 的缩进规则一致）。

### [m-3] 行内强调不判断左右侧，词内下划线与空格旁的星号被当成强调 — 🟡 Minor

- 位置：`app/md_parser.cpp:288-317`
- 问题（探针实测）：
  - `foo_bar_baz` → `bar` 被渲染为斜体（CommonMark 中下划线不能词内开合，应原样输出）；
  - `a * b * c` → `" b "` 被渲染为斜体（`*` 后紧跟空白不能开启强调）；
  - `2*3*4` → `3` 被渲染为斜体。
  - 后果：与 GitHub / VSCode 等主流渲染器显示不一致；且这类文本在 MDView 里被标签菜单判定为「已加斜体」，再点一次斜体命令可能去改源码却改不到用户以为的位置。
- 正确方案：在尝试 `FindClosingRun` 之前加左右侧（flanking）判定：

```cpp
bool IsSpaceAt(const std::wstring& s, size_t i) {
    return i >= s.size() || std::iswspace(s[i]);
}

// 能否作为标记串起点（marker 位于 i，共 n 个）
bool CanOpenEmphasis(const std::wstring& s, size_t i, size_t n, wchar_t marker) {
    if (IsSpaceAt(s, i + n)) {
        return false;                       // 后随空白：不能开启
    }
    if (marker == L'_') {
        const wchar_t before = i > 0 ? s[i - 1] : L' ';
        if (std::iswalnum(before)) {
            return false;                   // 下划线：前接字母数字则不能开启（避免 foo_bar_baz）
        }
    }
    return true;
}

// 强调分支内：
if (usable && CanOpenEmphasis(s, i, n, marker)) {
    size_t close = idx.Find(marker, n, i + n, to);
    const bool closeOk = close != kNoPos && close > i + n &&
                         !IsSpaceAt(s, close == 0 ? 0 : close - 1);
    if (closeOk) {
        ... // 原有解析
    }
}
```

（上述为简化的左右侧规则，覆盖 `foo_bar_baz`、`a * b * c`、`2*3*4` 等常见情形；若要与 CommonMark 完全一致可后续引入 delimiter stack。）

### [m-4] 表格单元格里的链接不支持 Ctrl+点击 — 🟡 Minor

- 位置：`app/layout.cpp:392-398`（只从块级 `b.spans` 收集 `lb.links`）、`:281-304`（表格单元格的 span 只用于样式）、`app/main.cpp:2896-2902`（`LinkAt` 只查 `lb.links`）
- 问题：表格内写 `[文字](https://...)` 能正常渲染成链接样式，但 `lb.links` 为空，Ctrl+点击永远命中不到，和正文链接行为不一致。
- 正确方案：在 `LayoutTable` 里补齐单元格链接（使用 `cellOffsets` 把单元格内偏移换算成整块线性偏移）：

```cpp
// app/layout.cpp LayoutTable 中，线性文本循环之后补：
for (size_t r = 0; r < b.rows.size(); ++r) {
    for (size_t j = 0; j < b.rows[r].size() && j < cols; ++j) {
        const size_t base = lb->cellOffsets[r][j];
        for (const auto& sp : b.rows[r][j].spans) {
            if (sp.style == InlineStyle::Link && !sp.url.empty()) {
                InlineSpan ls;
                ls.begin = base + sp.begin;
                ls.end = base + sp.end;
                ls.style = sp.style;
                ls.url = sp.url;
                lb->links.push_back(ls);
            }
        }
    }
}
```

### [m-5] 「分割线」命令紧贴上一行段落插入，外部渲染器会解释成 Setext 标题 — 🟡 Minor

- 位置：`app/main.cpp:2043-2057`（`ComputeRule`），非空行分支第 2051-2055 行在行首原地插入 `---\n\n`
- 问题：光标所在行紧跟在段落末行下方（中间没有空行，属于同一段落的续行）时，执行「分割线」得到 `段落文字\n---\n\n后续行`；MDView 自己的解析器把它当分割线，但按 CommonMark（GitHub、VSCode、Typora）`---` 紧贴段落行是 **Setext H2**，文档在别处打开时语义变了。
- 正确方案：插入时保证与前文有空行：

```cpp
    op.ok = true;
    op.from = ls;
    op.to = ls;
    const bool prevIsParaText =
        ls >= 2 && g_app.editSrc[ls - 1] != L'\n' ? true
                         : (ls >= 1 && g_app.editSrc[ls - 1] == L'\n' &&
                            ls >= 2 && g_app.editSrc[ls - 2] != L'\n');
    const std::wstring lead = prevIsParaText ? L"\n" : L"";
    op.ins = lead + L"---\n\n";
    op.caretAfter = ShiftOffset(pos, ls, ls, static_cast<size_t>(op.ins.size()));
```

（等价效果：`源 -> 段落\n\n---\n\n原行`。若想更简单，可在 `ls == 0 || src[ls-1] != '\n' || (ls >= 2 && src[ls-2] != '\n')` 时前置一个 `\n`。）

### [m-6] 自绘菜单的模态消息循环会吞掉 `WM_QUIT`，并会重入分发主窗口消息 — 🟡 Minor

- 位置：`app/menu.cpp:425-438`
- 问题：`while (!g_menu.done && GetMessageW(&msg, nullptr, 0, 0) > 0)` 只按返回 >0 判断；退出消息 `WM_QUIT` 使 `GetMessageW` 返回 0，循环直接结束并把该消息吃掉了，外层主循环永远收不到 `WM_QUIT`，进程关不掉。循环不过滤窗口，菜单打开期间主窗口的 `WM_CLOSE`、定时器、`WM_PAINT` 都会在这个循环里被 `DispatchMessage` 重入处理（例如菜单开着时点主窗口关闭按钮）。
- 正确方案（最小改动）：

```cpp
    bool sawQuit = false;
    MSG msg;
    BOOL got = 0;
    while (!g_menu.done && (got = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (got == 0) {
        sawQuit = true;   // 收到 WM_QUIT：收尾后重新投递，交给主循环退出
    }

    ReleaseCapture();
    DestroyWindow(hwnd);
    DeleteObject(g_menu.font);
    g_menu.font = nullptr;
    g_menu.entries = nullptr;
    g_menu.itemRects.clear();

    if (sawQuit) {
        PostQuitMessage(static_cast<int>(msg.wParam));
    }
    return g_menu.result;
```

### [m-7] 有序列表首行块首回车，新项编号 +1 出现在原项上方 — 🟡 Minor

- 位置：`app/main.cpp:1040-1054`（`EnterRendered` 块首分支），配合 `:329-346`（`BuildLineLabel` 对有序列表始终 `num + 1`）
- 问题：光标在 `1. 第一项` 的块首按回车时，`lab.prefix` 是 `"2. "`，代码把它插到原行之前，得到 `2. \n1. 第一项`，版面显示为「2.」在上、「1.」在下。块首回车新建的应是当前项之前的同级项（编号应沿用当前项编号或交由用户修改），而不是下一项的编号。
- 正确方案：块首分支对有序列表使用当前项编号而非 +1：

```cpp
        std::wstring prefix = lab.prefix;
        if (at->type == mdv::BlockType::ListItem && at->ordered) {
            const mdv::LinePrefix p = mdv::ScanLinePrefix(g_app.editSrc, ls);
            if (p.kind == mdv::LineTagKind::Ordered) {
                size_t a = 0;
                while (a < prefix.size() && !std::iswdigit(prefix[a])) {
                    ++a;
                }
                size_t b = a;
                while (b < prefix.size() && std::iswdigit(prefix[b])) {
                    ++b;
                }
                if (b > a) {
                    prefix = prefix.substr(0, a) + std::to_wstring(p.level) + prefix.substr(b);
                }
            }
        }
        const std::wstring ins = prefix + L"\n";
        CommitEdit(hwnd, ls, ls, ins);
        const size_t caretAfter = std::min(ls + prefix.size(), g_app.editSrc.size());
```

### [m-8] 渲染视图编辑的每次按键都全量重解析 + 全量重建版面；源码区 `EN_CHANGE` 每次全量拷贝文本 — 🟡 Minor

- 位置：`app/main.cpp:856-884`（`ApplySrcReplaceSel`：改完一个字符就 `ParseMarkdown` 全篇 + `RebuildLayout` 全篇）、`:3427-3436`（`EN_CHANGE` → `PullTextFromEdit` 全篇 `GetEditText`/`ApplyNewline`/`ToLf`）；`:1407`（每次滚轮缩放重建 10 个 `IDWriteTextFormat`）
- 问题：对普通大小的笔记无感，但每次输入的成本是 O(文档大小) + 为所有块重新创建 DirectWrite 版面；大文档（尤其再叠加 M-1/M-4）会明显掉帧。`EditGetSelText` 也是每次复制整篇再截取（当前是死代码）。
- 正确方案（给方向并留出接口）：`ParseMarkdown` 支持只重解析受影响块（或增量重排）；最低成本的做法是在 `RebuildLayout` 中仅对 `lb.y + lb.height` 落在视口 ±1 屏内的块创建版面（虚拟化），或对超过阈值（如 256 KB）的文档在编辑时延迟重排（防抖 100 ms）并在状态栏提示「编辑时预览已暂停」。同时把 `CreateTextFormats` 的缩放重建改为防抖（`Ctrl+滚轮` 停止 80 ms 后再重建）。

### [m-9] 安全加固：URL 直接传给 `ShellExecuteW` 未剔除引号/控制字符；`WM_COPYDATA` 接受任意本地进程路径 — 🟡 Minor

- 位置：`app/main.cpp:2906-2911`（`OpenLink`）、`:3564-3582`（`WM_COPYDATA`）
- 问题：
  - scheme 白名单（仅 http/https/mailto）是正确的，但文档里的 URL 可以包含 `"`、空白、控制字符（例如 `[x](https://a.com/" --flag)`），原样传给 `ShellExecuteW` 会成为浏览器命令行的一部分，属于参数注入面（只影响默认浏览器进程，不是任意命令执行，故列 Minor）。
  - `WM_COPYDATA` 不校验发送者，任何本地进程都可让 MDView 打开任意路径文件（触发 ConfirmDiscard 弹框或加载大文件）。
- 正确方案：`OpenLink` 在打开前做 URL 清洗——拒绝含 `"`、控制字符或空白（非 `%20`）的地址，对用户信息中的危险字符做百分号编码后再打开；`WM_COPYDATA` 用 `GetWindowThreadProcessId`/`ChangeWindowMessageFilterEx` 思路做不到强认证，至少把数据长度限制在合理范围（如 32 KB）并在转发路径含 `..` 或非绝对路径时忽略。

---

## 五、优化建议（Nit）

- **死代码 / 未用字段**：`EditCurrentLine`、`EditGetSelText`（`app/edit.cpp:232,277`，声明在 `edit.h:46,50`）全工程无调用方；`Block::codeLang`（`md_parser.cpp:638`）解析后渲染层从未显示（可在代码块右上角/左上角显示语言名，或删掉）；`Document::truncated` 未使用（见 M-4）。
- **`Gfx::CreateTextFormats` 失败时已把 `gfx.zoom` 改成新值**（`app/gfx.cpp:70-71`），`SetZoom` 失败返回后会留下「zoom 与文字格式不一致」的中间态；建议先建好全部格式再一次性提交 `zoom`。
- **`SetZoom` 每次滚轮 tick 都重建 10 个文字格式**，建议累积到停止滚动后再重建。
- **`RebuildLayout` 出现滚动条时整篇 `BuildLayout` 第二遍**（`main.cpp:550-558`），可先用「可见高度是否大于内容高度」粗算再决定列宽，或先按无滚动条宽度排版后用差值修正。
- **`RebuildLayout` 在 `doc.blocks.empty()` 分支提前 return，未调用 `ClampScroll`**：从有滚动偏移的文档切到空文档时 `scrollY` 残留（当前下次布局会重新 clamp，无可见影响）。
- **重复字符串字面量 / 手抄常量**：`main.cpp:240-266` 的 `HeadingSpacingTop/Bottom`、`GapSpacingBottom` 与 `layout.cpp:100-117` 的 `BlockSpacing`、`layout.cpp:13-23` 与 `render.cpp:41-44` 的 paddings（`kCodePadH` 等）各自保留一份，后续调整间距容易只改一处——建议把 block spacing 抽到 `layout.h` 供两边共用。
- **`main.cpp` 3,698 行**包含窗口过程、文件命令、渲染视图编辑状态机、撤销栈、标签命令、菜单组装、主题、链接等；可把「渲染视图编辑 + 撤销栈」（约 600 行）与「标签命令计算」（纯函数，非常适合单测）拆成独立编译单元。`ComputeBlockTag/ComputeQuote/ComputeCodeFence/ComputeRule` 都是接收 `src` 字符串返回 `TagOp` 的纯逻辑，但目前在匿名命名空间里无法单测，建议对外暴露并补单测。
- **注释与实际行为**：`app/selection.h`、`render.h` 等注释多处写「仅标题、段落、列表项可编辑」，而 v0.2.5 围栏代码块也已可编辑；`doc/PROJECT.md:316` 写的互斥体名 `MDView.SingleInstance` 与代码 `Local\MDView.SingleInstance.v1` 不一致，建议统一。

---

## 六、测试执行结果

> 所有测试均在 WSL / 临时目录执行；被测源码以只读方式使用；测试文件与临时二进制已清理。环境：WSL2 Ubuntu 22.04，g++ 11.4.0，Docker 镜像 `mdview-build:latest`（Debian 12 + GCC 12 mingw-w64）。

| # | 测试项 | 方法 | 结果 |
|---|---|---|---|
| T1 | 解析器单元测试 | `g++ -std=c++17 -O1 -Wall -Wextra -Wno-unused-parameter test/test_parser.cpp app/md_parser.cpp` | **26 通过 / 0 失败**，零编译告警 |
| T2 | 容器交叉构建 | `cmake -G Ninja -DCMAKE_TOOLCHAIN_FILE=scripts/mingw-x64.cmake -DCMAKE_BUILD_TYPE=Release` + `cmake --build`（产物写到容器 `/tmp`，未落工作区） | **12/12 步成功，无警告**，链接成功 |
| T3 | 解析器模糊测试 | 自编 harness，随机拼接 30 种 Markdown 记号（标题/引用/列表/围栏/表格/强调/链接/转义/中文等），20,000 例，`-fsanitize=address,undefined`；每例校验 `plainToSrc/plainSrcBegin/plainSrcEnd` 长度、span 区间不越界、源码范围不越界、`FindSourceBlockSpan` 不崩 | **20,000 例全部通过**，ASan/UBSan 无报告，无越界、无 UB |
| T4 | 对抗性解析探针 | 超长数字序号、4 空格缩进构造、`**a [b](u) c**` 嵌套、`foo_bar_baz` 等 | 见 C-1 / m-2 / m-3；其余（如 50,000 个未配对 `[`、20,000 层嵌套链接、1 MB 单行）可正常返回，不崩（50,000 `[` 约 114 ms） |
| T5 | 解析器性能基准 | 对 `"****a "` 重复 n 次、`"*a "` 重复 n 次等计时 | 见 M-1 表格：`****a ` 呈明显平方级（192 KB → 5.67 s）；单星号序列线性（120 KB → 7 ms） |
| T6 | 发布 exe 冒烟（正常文件） | 启动 `dist\MDView.exe ok.md`（内容为标题 + 段落 + 粗体） | 2.5 s 后进程存活，窗口标题 `MDView`，工作集 **37.9 MB**，无异常；随后主动结束进程 |
| T7 | 发布 exe 崩溃复现 | 启动 `dist\MDView.exe crash.md`（`99999999999999999999. 崩溃测试`） | 3 s 内进程退出，**退出码 `0x00000003`**（abort），确认 C-1 可在发布产物上复现 |
| T8 | 产物一致性 | 解析 `dist/MDView.exe` 与 `build/MDView.exe` PE 头；`VERSION`/`app.rc`/`app.manifest` 比对；`zip` 内容核对 | 两者均为 PE32+ x86-64；dist 为 strip 后（413,184 B）、build 未 strip（955,630 B）；zip 内含同尺寸 exe + README.txt；`VERSION=0.2.5` 与 rc/manifest 一致 |
| T9 | 静态风险扫描 | 技能自带 `analyze.sh`（密钥、SQL 拼接、命令执行、TODO/FIXME） | 无密钥硬编码、无 SQL、无命令执行、无 TODO 标记；超大文件提示：`main.cpp` 3,698 行、`md_parser.cpp` 1,174 行、`render.cpp` 543 行 |
| T10 | 文档与实现核对 | 逐条 grep + 读码 | 见第七节 |

**未覆盖 / 局限**：GUI 交互（拖选、标签菜单、撤销重做、另存为、IME 输入、DPI 切换、深色主题切换）没有可复现的自动化用例，本报告对 UI 行为的结论来自逐行读码 + 少量启动冒烟；建议后续补一个可脚本化的 UI 回归（可参考 `doc/PROJECT_STATE.md` 里记录的 `WM_COMMAND` / `PostMessage` 自动化思路，把用例固化成脚本）。未在 150% DPI 与高分屏实机上验证绘制。

---

## 七、文档与实现一致性核对

| 文档声明 | 出处 | 代码实际 | 结论 |
|---|---|---|---|
| 命令 `--version` 弹框显示版本与署名 | `doc/PROJECT.md:322` | `wWinMain`（`main.cpp:3663-3665`）把 `argv[1]` 一律当路径 `LoadPath`，传 `--version` 会得到「打开失败：系统找不到指定的文件」 | ❌ 未实现（文档过时或功能缺失） |
| 超过 2 MB 只渲染前 20000 块并提示 | `README.md:143`、`doc/DESIGN.md:285,306`、`doc/PROJECT_STATE.md:274` | 只有 32 MB 拒绝；无 2 MB 分支、无 20000 块上限、`truncated` 永不置位 | ❌ 未实现（见 M-4） |
| 编辑菜单含「剪切 / 复制 / 粘贴 / 全选」 | `README.md:34` | 非编辑分支只有 复制 / 全选（`main.cpp:1570-1577`）；标签菜单显示 `Ctrl+V` 但键盘未绑定 | ❌ 部分实现（见 M-3） |
| 渲染视图粘贴（`PasteRendered`） | `CHANGELOG.md` v0.2.5 | 函数存在，可经右键菜单触发；键盘 `Ctrl+V` 无效 | ⚠️ 功能通、入口缺 |
| 单实例互斥体 `MDView.SingleInstance` | `doc/PROJECT.md:316` | 实际为 `Local\MDView.SingleInstance.v1` | ⚠️ 文档小漂移（无害） |
| 渲染视图可编辑范围「仅标题、段落、列表项」 | `doc/PROJECT.md`、头文件注释 | 围栏代码块也已 `editable = true`（`md_parser.cpp:655-666`，CHANGELOG v0.2.5 有说明） | ⚠️ 旧文档未同步 |
| 大文件上限 32 MB | `doc/DESIGN.md:285` | `util.cpp:15,151-157` | ✅ 已实现 |
| 不联网 / 不写注册表 / 不写配置 | `README.md` | 代码中无网络调用；主题只读注册表 `SystemDarkTheme`；无配置写入 | ✅ 已实现（读取系统主题属于预期） |
| 26 项解析器单测 | `CHANGELOG.md` v0.2.5 | `test/test_parser.cpp` 26 个 `Check` 全部通过 | ✅ 一致 |
| 版本号三处一致 + VERSION 唯一来源 | `CHANGELOG.md`；`app.rc` 注释「由 build.sh 校验」 | `VERSION`、`app.rc`、`app.manifest` 均为 0.2.5；但 `scripts/build.sh` **并没有**校验版本一致（只读 `VERSION` 做 cmake 工程版本） | ⚠️ 注释夸大，建议 build.sh 加校验 |

---

## 八、架构与可维护性评估

- **模块边界**：`md_parser`（纯逻辑）→ `doc_model` → `layout` → `render`/`selection` → `main` 的分层清晰，`gfx` 只负责 Direct2D/DirectWrite 资源；`edit`、`menu` 各自封装系统控件。没有发现跨层反向依赖。`ComPtr` 自实现 45 行、无第三方依赖，与「单 exe、零依赖」目标一致。
- **主要架构风险**：`main.cpp` 已成为「上帝文件」——窗口过程、文件状态机、所见即所得编辑状态机（约 800 行：`ApplySrcReplaceSel`/`EnterRendered`/`BackspaceRendered`/`MoveRenderedCaret` 等）、撤销栈、标签命令（约 500 行纯逻辑）、菜单组装全部耦合在同一个匿名命名空间里，**除解析器外没有任何模块有自动化测试**，而这类源码偏移编辑逻辑恰恰是最容易出边界 bug 的地方（本次 M-2、m-3、m-5、m-7 都在这一片）。建议把 `TagOp` 计算与「编辑步骤 → 新 `editSrc`」抽成不依赖 HWND 的函数，用字符串断言即可测试。
- **文档同步**：项目有 DESIGN / PROJECT / PROJECT_STATE / CHANGELOG / README 五套文档，v0.2.5 新增功能后多处未同步（见第七节）。建议把「文档声称的能力」做成发布前检查清单。
- **版本管理**：`git log` 只有 1 次提交（`c7febd6`，v0.1.17），当前工作区 28 个文件、+4,445 行的 v0.2.5 改动全部未提交（`git status` 43 项变更）；发布 zip 是从未提交工作树构建的，无法追溯「v0.2.5 的发布产物对应哪份源码」。建议尽快提交并打 `v0.2.5` tag。

---

## 九、复现附录

```bash
# T1 单元测试（WSL 内，直接 g++）
wsl -e sh -c 'cd /tmp && g++ -std=c++17 -O1 -Wall -Wextra -Wno-unused-parameter \
  -o test_parser /mnt/e/app/md/test/test_parser.cpp /mnt/e/app/md/app/md_parser.cpp && ./test_parser'

# T2 容器交叉构建（产物只写容器 /tmp，不污染工作区）
wsl -e sh -c 'docker run --rm --network host -v /mnt/e/app/md:/src:ro -w /src \
  mdview-build:latest sh -c "cmake -S . -B /tmp/b -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=scripts/mingw-x64.cmake -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/b"'

# C-1 最小复现（发布 exe）
#   把 99999999999999999999. 崩溃测试 存为 crash.md，然后：
#   E:\app\md\dist\MDView.exe crash.md
#   → 进程以 0x00000003 退出

# T4/T5 探针思路：new 一个只 include md_parser.cpp 的小 main，
#   对 "****a " × n 计时 / 对 "99999999999999999999. x\n" 调 ParseMarkdown
```

---

## 十、修复优先级建议

| 优先级 | 条目 | 预估影响面 | 说明 |
|---|---|---|---|
| P0（发布前） | C-1 序号溢出崩溃 | `md_parser.cpp:551` + `main.cpp:341` | 改动小、收益大；建议同批给 `ParseMarkdown` 加一个「顶层异常兜底」日志（可选） |
| P1（下一版） | M-1 强调 O(N²) | `md_parser.cpp` 行内解析 | 索引化即可，语义不变 |
| P1（下一版） | M-2 空隙命中 | `selection.cpp` | 用户高频可感知的选区错乱 |
| P1（下一版） | M-3 Ctrl+V | `main.cpp` 三处 | 代码量小，直接兑现已宣传功能 |
| P1（下一版） | M-4 20000 块 / 2 MB 封顶 | `md_parser.cpp` + `render`/`main` | 与 M-1 配合可彻底封死「大文件卡死」路径 |
| P2（排期） | m-1 ~ m-9 | 分散 | 其中 m-1、m-2、m-4 建议优先 |
| P3（随迭代） | 拆分 `main.cpp`、补标签命令单测、补 `.gitattributes`/发布检查清单 | — | 长期可维护性 |
