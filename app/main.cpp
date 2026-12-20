// app/main.cpp
// 职责：程序入口、窗口、文件加载、滚动、缩放、选中复制、拖放、单实例。
// 作者：by Mr lin · 最后修改：2026-12-18

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdlib>
#include <climits>
#include <cwctype>
#include <iterator>
#include <vector>
#include <string>

#include "com_ptr.h"
#include "edit.h"
#include "gfx.h"
#include "layout.h"
#include "md_parser.h"
#include "menu.h"
#include "render.h"
#include "scrollbar.h"
#include "selection.h"
#include "util.h"

#ifndef MDVIEW_VERSION
#define MDVIEW_VERSION "0.0.0"
#endif

#define WIDEN2(x) L##x
#define WIDEN(x) WIDEN2(x)

namespace {

const wchar_t* kClassName = L"MDViewMainWindow";
const wchar_t* kRepoUrl = L"https://github.com/mylxnet/MDView";
const wchar_t* kMutexName = L"Local\\MDView.SingleInstance.v1";
constexpr float kZoomMin = 0.5f;
constexpr float kZoomMax = 3.0f;
constexpr float kZoomStep = 0.1f;
constexpr int kEditControlId = 101;    // RichEdit 子窗口 ID（EN_CHANGE 靠它识别）

// 加速键 / WM_COMMAND 命令号（与自绘菜单的返回值号段错开）
constexpr UINT kCmdNew = 1001;
constexpr UINT kCmdOpen = 1002;
constexpr UINT kCmdSave = 1003;
constexpr UINT kCmdSaveAs = 1004;
constexpr UINT kCmdToggleEdit = 1005;
constexpr UINT_PTR kCaretTimer = 2;      // 渲染视图编辑光标闪烁定时器
constexpr UINT kCaretBlinkMs = 530;
constexpr size_t kMaxUndoSteps = 200;    // 渲染视图撤销栈上限

// 标签命令号（v0.2.5：右键标签菜单）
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
// 菜单栏菜单项号段
constexpr UINT kThemeLight = 2211;
constexpr UINT kThemeDark = 2212;
constexpr UINT kThemeSystem = 2213;
constexpr UINT kHelpUsage = 2221;
constexpr UINT kHelpAbout = 2222;

enum class CursorKind { Arrow, IBeam, Hand };
enum class NewlineStyle { Crlf, Lf, Cr };

// 渲染视图的一次编辑：把 [from, from+removed.size()) 换成 inserted
struct RenderedEditStep {
    size_t from = 0;
    std::wstring removed;
    std::wstring inserted;
    size_t caretBefore = 0;
    size_t caretAfter = 0;
    bool selBefore = false;
    bool selAfter = false;
    size_t selFromBefore = 0;
    size_t selToBefore = 0;
    size_t selFromAfter = 0;
    size_t selToAfter = 0;
};

enum class TagCmd {
    Bold,
    Italic,
    Strike,
    InlineCode,
    Link,
    Image,
    H1,
    H2,
    H3,
    Unordered,
    Ordered,
    Task,
    Quote,
    CodeBlock,
    Rule,
};

struct App {
    mdv::Gfx gfx;
    mdv::ComPtr<ID2D1HwndRenderTarget> rt;
    mdv::Document doc;
    mdv::LayoutDoc lay;
    mdv::Selection sel;
    mdv::Scrollbar bar;
    std::wstring path;         // 当前文件路径；新建未保存时为空
    std::wstring text;         // 当前文档原文（保存时按原编码逐字写回）
    mdv::FileEncoding enc = mdv::FileEncoding::Utf8;   // 原文件编码
    mdv::FileStamp stamp;      // 磁盘文件状态（时间 + 大小），用来发现外部改动
    bool hasDoc = false;       // 有文档（已打开文件或新建）
    bool dirty = false;        // 有未保存改动
    std::wstring error;
    float scrollY = 0.0f;
    UINT dpi = 96;
    bool needLayout = true;
    bool draggingSelection = false;
    CursorKind cursor = CursorKind::Arrow;
    int hoverCode = -1;     // 鼠标所在的代码块（复制按钮）
    int copiedCode = -1;    // 刚复制过的代码块（显示对勾）
    bool trackingLeave = false;
    bool statusHover = false;   // 鼠标在状态栏署名上
    int menuHover = -1;         // 顶部菜单栏悬停按钮
    int menuOpen = -1;          // 顶部菜单栏当前打开的菜单
    HWND edit = nullptr;        // RichEdit 源码编辑区（预览模式下隐藏）
    bool editMode = false;      // 当前在编辑模式
    bool syncingEdit = false;   // 程序正在填充编辑区，忽略 EN_CHANGE
    NewlineStyle newline = NewlineStyle::Crlf;   // 原文件换行风格
    size_t charCount = 0;       // 状态栏字数（编辑模式下按当前文本算）
    std::wstring editSrc;       // 规范化 LF 的源码：所见即所得编辑与源码位置映射都用它
    bool caretOn = false;       // 渲染视图有编辑光标
    bool caretShown = false;    // 光标闪烁状态（显示中 / 隐藏中）
    size_t caretSrc = 0;        // 光标在 editSrc 中的偏移
    std::vector<RenderedEditStep> undoStack;   // 渲染视图编辑撤销栈
    std::vector<RenderedEditStep> redoStack;   // 渲染视图编辑重做栈
    std::wstring savedSrc;      // 上次打开 / 保存时的 editSrc，用来判断未保存标记
    bool themeFollow = true;    // 主题跟随系统（启动默认；选浅色 / 深色后关闭）
};

App g_app;

UINT GetWindowDpi(HWND hwnd) {
    typedef UINT(WINAPI * PFN_GetDpiForWindow)(HWND);
    static PFN_GetDpiForWindow pfn = []() {
        FARPROC raw = GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
        PFN_GetDpiForWindow fn = nullptr;
        if (raw) {
            memcpy(&fn, &raw, sizeof(raw));
        }
        return fn;
    }();
    if (pfn) {
        return pfn(hwnd);
    }
    HDC hdc = GetDC(hwnd);
    UINT dpi = hdc ? static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSX)) : 96;
    if (hdc) {
        ReleaseDC(hwnd, hdc);
    }
    return dpi ? dpi : 96;
}

void ClientSizeDip(HWND hwnd, float* w, float* h) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    float scale = 96.0f / static_cast<float>(g_app.dpi);
    *w = static_cast<float>(rc.right) * scale;
    *h = static_cast<float>(rc.bottom) * scale;
}

// 正文可视区高度（扣掉顶部菜单栏与底部状态栏）
float ContentHeightDip(HWND hwnd) {
    float w = 0.0f;
    float h = 0.0f;
    ClientSizeDip(hwnd, &w, &h);
    return std::max(1.0f, h - mdv::metrics::kMenuBarHeight - mdv::metrics::kStatusHeight);
}

void MouseToDip(HWND hwnd, LPARAM lp, float* x, float* y) {
    (void)hwnd;
    float scale = 96.0f / static_cast<float>(g_app.dpi);
    *x = static_cast<float>(GET_X_LPARAM(lp)) * scale;
    *y = static_cast<float>(GET_Y_LPARAM(lp)) * scale;
}

void ApplyCursor() {
    LPCWSTR name = IDC_ARROW;
    if (g_app.cursor == CursorKind::IBeam) {
        name = IDC_IBEAM;
    } else if (g_app.cursor == CursorKind::Hand) {
        name = IDC_HAND;
    }
    SetCursor(LoadCursorW(nullptr, name));
}

// 排版坐标含菜单栏高度，滚动内容的有效高度要减去它
float ScrollContentHeight() {
    return std::max(0.0f, g_app.lay.totalHeight - mdv::metrics::kMenuBarHeight);
}

void ClampScroll(HWND hwnd) {
    float maxScroll = std::max(0.0f, ScrollContentHeight() - ContentHeightDip(hwnd));
    g_app.scrollY = std::min(maxScroll, std::max(0.0f, g_app.scrollY));
}

void ScrollTo(HWND hwnd, float y) {
    g_app.scrollY = y;
    ClampScroll(hwnd);
    mdv::UpdateScrollbar(&g_app.bar, ContentHeightDip(hwnd), ScrollContentHeight(),
                         g_app.scrollY);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void ScrollBy(HWND hwnd, float dy) {
    g_app.scrollY += dy;
    ClampScroll(hwnd);
    mdv::UpdateScrollbar(&g_app.bar, ContentHeightDip(hwnd), ScrollContentHeight(),
                         g_app.scrollY);
    InvalidateRect(hwnd, nullptr, FALSE);
}

// 与 layout.cpp 的标题块前后间距一致
float HeadingSpacingTop(int level) {
    switch (level) {
    case 1: return 8.0f;
    case 2: return 30.0f;
    case 3: return 24.0f;
    default: return 18.0f;
    }
}

float HeadingSpacingBottom(int level) {
    switch (level) {
    case 1: return 18.0f;
    case 2: return 12.0f;
    case 3: return 10.0f;
    default: return 8.0f;
    }
}

// 与 layout.cpp 的块后间距一致（用于新行占位与位置计算）
float GapSpacingBottom(const mdv::LayoutBlock& lb) {
    switch (lb.type) {
    case mdv::BlockType::Heading: return HeadingSpacingBottom(lb.level);
    case mdv::BlockType::Paragraph: return 14.0f;
    case mdv::BlockType::ListItem: return 4.0f;
    default: return 14.0f;
    }
}

// ---- 行标签（v0.2.4）：硬回车继承当前行标签，软回车用默认标签 ----

struct LineLabel {
    mdv::BlockType type = mdv::BlockType::Paragraph;
    std::wstring prefix;   // 新行继承的行首前缀（已规范化）
    std::wstring quote;    // 引用前缀（如 "> "）；不在引用里为空
    std::wstring blank;    // 引用内另起一段的空引用行（如 ">"）
    bool inQuote = false;
    bool ordered = false;
    int level = 0;
};

// 源码 pos 所在行的行首
size_t LineStartAt(const std::wstring& src, size_t pos) {
    pos = std::min(pos, src.size());
    if (pos == 0) {
        return 0;
    }
    const size_t nl = src.rfind(L'\n', pos - 1);
    return nl == std::wstring::npos ? 0 : nl + 1;
}

std::wstring TrimRightSpaces(const std::wstring& s) {
    size_t e = s.size();
    while (e > 0 && s[e - 1] == L' ') {
        --e;
    }
    return s.substr(0, e);
}

// 块首行的行标签：行首到正文起点（如 "## "、"- "、"1. "、"> - "）
std::wstring RawLineLabel(const mdv::LayoutBlock& lb) {
    const std::wstring& src = g_app.editSrc;
    const size_t ls = LineStartAt(src, lb.srcBegin);
    size_t cs = lb.plainSrcBegin.empty() ? lb.srcBegin : lb.plainSrcBegin.front();
    cs = std::min(cs, src.size());
    if (cs < ls) {
        cs = std::min(lb.srcBegin, src.size());
    }
    if (cs < ls) {
        cs = ls;
    }
    return src.substr(ls, cs - ls);
}

// 由当前块算出新行标签：标题级别、列表符号/编号+1/任务重置、引用前缀
LineLabel BuildLineLabel(const mdv::LayoutBlock& lb) {
    LineLabel out;
    out.type = lb.type;
    out.inQuote = lb.dim;
    out.level = lb.level;
    out.ordered = lb.ordered;
    const std::wstring raw = RawLineLabel(lb);
    if (lb.type == mdv::BlockType::Heading) {
        const size_t hash = raw.find(L'#');
        const std::wstring q = (hash == std::wstring::npos) ? std::wstring() : raw.substr(0, hash);
        out.quote = q;
        out.blank = TrimRightSpaces(q);
        out.prefix = q + std::wstring(static_cast<size_t>(std::max(lb.level, 1)), L'#') + L" ";
        return out;
    }
    if (lb.type == mdv::BlockType::ListItem) {
        std::wstring p = raw;
        if (lb.ordered) {
            size_t i = 0;
            while (i < p.size() && !std::iswdigit(p[i])) {
                ++i;
            }
            size_t d = i;
            while (d < p.size() && std::iswdigit(p[d])) {
                ++d;
            }
            if (d > i) {
                int num = 0;
                for (size_t q = i; q < d; ++q) {
                    if (num > (INT_MAX - (p[q] - L'0')) / 10) {
                        num = INT_MAX;
                        break;
                    }
                    num = num * 10 + (p[q] - L'0');
                }
                p = p.substr(0, i) + std::to_wstring(num + 1) + p.substr(d);
            }
        } else if (lb.task) {
            const size_t b = p.find(L'[');
            if (b != std::wstring::npos && b + 2 < p.size() && p[b + 2] == L']') {
                p[b + 1] = L' ';   // 新任务项不继承勾选
            }
        }
        out.prefix = p;
        if (lb.dim) {
            size_t cut = std::wstring::npos;
            for (size_t i = 0; i < p.size(); ++i) {
                const wchar_t c = p[i];
                if (c == L'-' || c == L'*' || c == L'+' || std::iswdigit(c)) {
                    cut = i;
                    break;
                }
            }
            const std::wstring q = (cut == std::wstring::npos) ? std::wstring() : p.substr(0, cut);
            out.quote = q;
            out.blank = TrimRightSpaces(q);
        }
        return out;
    }
    // 段落（含引用里的段落）
    out.prefix = raw;
    out.quote = raw;
    out.blank = TrimRightSpaces(raw);
    return out;
}

// 硬回车插入串：新行继承当前行标签
std::wstring HardEnterInsert(const LineLabel& lab) {
    if (lab.type == mdv::BlockType::Paragraph && !lab.inQuote) {
        return L"\n\n";
    }
    if (lab.type == mdv::BlockType::ListItem) {
        return L"\n" + lab.prefix;
    }
    // 标题 / 引用里的段落
    if (lab.inQuote) {
        if (lab.type == mdv::BlockType::Paragraph) {
            return L"\n" + lab.blank + L"\n" + lab.prefix;
        }
        return L"\n" + lab.prefix;
    }
    return L"\n\n" + lab.prefix;
}

// 软回车插入串：新行用默认标签（引用里保留引用前缀，不出引用）
std::wstring SoftEnterInsert(const LineLabel& lab) {
    if (lab.type == mdv::BlockType::Heading) {
        if (lab.inQuote) {
            return L"\n" + lab.blank + L"\n" + lab.quote;
        }
        return L"\n\n";
    }
    if (lab.inQuote) {
        return L"\n" + lab.quote;
    }
    return L"\n";
}

// 光标在源码空隙里（新空行还没有字）或空标签行没有真实块时，
// 在版面里插一条空行占位块，让新空行真正占位（后续内容下移），光标画在这条空行上。
// 占位块的缩进、行高、间距按新行行标签（标题 / 列表 / 引用 / 普通段落）决定。
void AddPendingLineBlock() {
    if (!g_app.caretOn || g_app.editMode || !g_app.lay.valid) {
        return;
    }
    mdv::LayoutDoc& lay = g_app.lay;
    const size_t kNoIdx = static_cast<size_t>(-1);
    const size_t n = g_app.editSrc.size();
    const size_t caret = std::min(g_app.caretSrc, n);
    size_t prevIdx = kNoIdx;
    size_t firstIdx = kNoIdx;
    bool realEmpty = false;
    for (size_t i = 0; i < lay.blocks.size(); ++i) {
        const mdv::LayoutBlock& lb = lay.blocks[i];
        if (!lb.editable || lb.plainToSrc.empty()) {
            continue;
        }
        if (caret >= lb.srcBegin && caret <= lb.srcEnd) {
            if (!lb.plainSrcBegin.empty()) {
                return;   // 光标在正文块内，不需要占位
            }
            realEmpty = true;   // 空标签块（如 "- "）由布局自己占位
            break;
        }
        if (lb.srcEnd < caret) {
            prevIdx = i;
        } else if (firstIdx == kNoIdx && lb.srcBegin > caret) {
            firstIdx = i;
        }
    }
    if (realEmpty) {
        return;
    }
    if (prevIdx == kNoIdx && firstIdx == kNoIdx) {
        return;
    }
    const mdv::LayoutBlock* pb = (prevIdx != kNoIdx) ? &lay.blocks[prevIdx] : nullptr;
    const mdv::LayoutBlock* fb = (prevIdx == kNoIdx) ? &lay.blocks[firstIdx] : nullptr;
    const float zoom = g_app.gfx.zoom;
    const float bodyH = mdv::metrics::kBodySize * 2.2f * zoom;   // 与正文行高一致
    size_t newlines = 0;
    if (pb) {
        for (size_t k = pb->srcEnd; k < caret; ++k) {
            if (g_app.editSrc[k] == L'\n') {
                ++newlines;
            }
        }
    }
    const size_t ls = LineStartAt(g_app.editSrc, caret);
    const std::wstring linePrefix = g_app.editSrc.substr(ls, caret - ls);
    mdv::LayoutBlock nb;
    nb.type = mdv::BlockType::Paragraph;
    nb.editable = true;
    nb.srcBegin = caret;
    nb.srcEnd = caret;
    nb.plainToSrc.push_back(caret);
    nb.baseline = g_app.gfx.BaselineOf(mdv::metrics::kBodySize * zoom);
    float shift = bodyH;
    if (pb && newlines <= 1 && pb->type != mdv::BlockType::Heading) {
        // 段内 / 列表项续行：属于上一块，对齐块内文字
        nb.indent = pb->indent;
        nb.textX = pb->textX;
        nb.y = pb->y + pb->height;
        nb.height = bodyH;
        shift = bodyH;
    } else {
        // 新块：按新行标签决定缩进、行高与上下间距
        const mdv::LayoutBlock* ref = pb ? pb : fb;
        size_t lead = 0;
        while (lead < linePrefix.size() && linePrefix[lead] == L' ') {
            ++lead;
        }
        const wchar_t c0 = lead < linePrefix.size() ? linePrefix[lead] : 0;
        float lineH = bodyH;
        float top = 0.0f;
        float bottom = 14.0f;
        if (c0 == L'#') {
            int level = 0;
            while (lead < linePrefix.size() && linePrefix[lead] == L'#') {
                ++level;
                ++lead;
            }
            level = std::min(std::max(level, 1), 6);
            nb.type = mdv::BlockType::Heading;
            nb.level = level;
            nb.indent = ref->indent;
            nb.textX = 0.0f;
            lineH = g_app.gfx.HeadingSize(level) * 1.35f * zoom;
            top = HeadingSpacingTop(level) * zoom;
            bottom = HeadingSpacingBottom(level) * zoom;
            nb.baseline = g_app.gfx.BaselineOf(g_app.gfx.HeadingSize(level));
        } else if (c0 == L'-' || c0 == L'*' || c0 == L'+' || (c0 >= L'0' && c0 <= L'9')) {
            nb.type = mdv::BlockType::ListItem;
            nb.indent = ref->indent;
            nb.textX = ref->textX;
            bottom = 4.0f * zoom;
        } else if (c0 == L'>') {
            nb.indent = ref->indent;
            nb.textX = ref->textX;
        } else {
            nb.indent = 0.0f;
            nb.textX = 0.0f;
        }
        nb.height = lineH;
        if (pb) {
            nb.y = pb->y + pb->height + GapSpacingBottom(*pb) * zoom + top;
            shift = top + lineH + bottom;
        } else {
            nb.y = fb->y;
            shift = lineH + bottom;   // 顶部新空行：后面的块整体下移
        }
    }
    if (!pb) {
        for (size_t i = firstIdx; i < lay.blocks.size(); ++i) {
            lay.blocks[i].y += shift;
        }
        lay.totalHeight += shift;
        lay.blocks.insert(lay.blocks.begin() + static_cast<std::ptrdiff_t>(firstIdx),
                          std::move(nb));
    } else {
        for (size_t i = prevIdx + 1; i < lay.blocks.size(); ++i) {
            lay.blocks[i].y += shift;
        }
        lay.totalHeight += shift;
        lay.blocks.insert(lay.blocks.begin() + static_cast<std::ptrdiff_t>(prevIdx + 1),
                          std::move(nb));
    }
}

void RebuildLayout(HWND hwnd) {
    float w = 0.0f;
    float h = 0.0f;
    ClientSizeDip(hwnd, &w, &h);
    const float contentH = ContentHeightDip(hwnd);
    if (g_app.doc.blocks.empty()) {
        g_app.lay = mdv::LayoutDoc();
        g_app.bar.visible = false;
        return;
    }
    float col = std::min(mdv::metrics::kColumnWidth, std::max(320.0f, w - 48.0f));
    mdv::BuildLayout(g_app.doc, g_app.gfx, col, &g_app.lay);
    AddPendingLineBlock();
    if (g_app.lay.totalHeight > contentH + 0.5f) {
        // 需要滚动条，重排以让出 13 px
        col = std::min(mdv::metrics::kColumnWidth,
                       std::max(320.0f, w - 48.0f - mdv::Scrollbar::kWidth));
        mdv::BuildLayout(g_app.doc, g_app.gfx, col, &g_app.lay);
        AddPendingLineBlock();
    }
    ClampScroll(hwnd);
    mdv::UpdateScrollbar(&g_app.bar, contentH, ScrollContentHeight(), g_app.scrollY);
}

void UpdateTitle(HWND hwnd) {
    // 标题栏只显示应用名，文件名放在状态栏；有未保存改动时加星号
    SetWindowTextW(hwnd, g_app.dirty ? L"MDView *" : L"MDView");
}

std::wstring DisplayName() {
    return g_app.path.empty() ? std::wstring(L"未命名") : mdv::FileNameFromPath(g_app.path);
}

bool SamePath(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

// ---- 编辑区与预览之间的文本同步 ----

NewlineStyle DetectNewline(const std::wstring& text) {
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') {
                return NewlineStyle::Crlf;
            }
            return NewlineStyle::Cr;
        }
        if (text[i] == L'\n') {
            return NewlineStyle::Lf;
        }
    }
    return NewlineStyle::Crlf;   // 没有换行的文件，新增内容按 CRLF
}

// 把 RichEdit 输出（CRLF）统一回原文件的换行风格
std::wstring ApplyNewline(const std::wstring& text, NewlineStyle style) {
    const wchar_t* nl = L"\r\n";
    if (style == NewlineStyle::Lf) {
        nl = L"\n";
    } else if (style == NewlineStyle::Cr) {
        nl = L"\r";
    }
    std::wstring out;
    out.reserve(text.size() + 16);
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t c = text[i];
        if (c == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') {
                ++i;
            }
            out += nl;
        } else if (c == L'\n') {
            out += nl;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

// 统一成 LF（所见即所得编辑与解析映射用；写盘时再按原换行风格还原）
std::wstring ToLf(const std::wstring& text) {
    std::wstring out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t c = text[i];
        if (c == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') {
                ++i;
            }
            out.push_back(L'\n');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

size_t CountTextChars(const std::wstring& text) {
    size_t n = 0;
    for (wchar_t c : text) {
        if (!iswspace(c)) {
            ++n;
        }
    }
    return n;
}

void SyncEditFromApp() {
    if (!g_app.edit) {
        return;
    }
    g_app.syncingEdit = true;
    mdv::SetEditText(g_app.edit, g_app.text);
    mdv::ResetEditUndo(g_app.edit);
    g_app.syncingEdit = false;
}

// 按 editSrc 与上次保存内容是否一致更新未保存标记；未命名文档始终算未保存
void RefreshDirty(HWND hwnd) {
    const bool d = g_app.path.empty() ? true : (g_app.editSrc != g_app.savedSrc);
    if (d != g_app.dirty) {
        g_app.dirty = d;
        UpdateTitle(hwnd);
    }
}

void ClearEditHistory() {
    g_app.undoStack.clear();
    g_app.redoStack.clear();
}

// 从编辑区取回文本，按原换行风格归一，存进 g_app.text
void PullTextFromEdit() {
    if (!g_app.edit) {
        return;
    }
    g_app.text = ApplyNewline(mdv::GetEditText(g_app.edit), g_app.newline);
    g_app.editSrc = ToLf(g_app.text);
    g_app.charCount = CountTextChars(g_app.text);
}

void NewDoc(HWND hwnd);

void EnterEditMode(HWND hwnd) {
    if (!g_app.edit) {
        return;
    }
    g_app.caretOn = false;   // 源码编辑时隐藏渲染光标
    g_app.caretShown = false;
    KillTimer(hwnd, kCaretTimer);
    SyncEditFromApp();
    g_app.editMode = true;
    mdv::LayoutEditControl(g_app.edit, hwnd, g_app.dpi, mdv::metrics::kMenuBarHeight,
                           mdv::metrics::kStatusHeight);
    ShowWindow(g_app.edit, SW_SHOW);
    SetFocus(g_app.edit);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void LeaveEditMode(HWND hwnd) {
    if (!g_app.edit) {
        return;
    }
    const std::wstring before = g_app.editSrc;
    PullTextFromEdit();
    if (g_app.editSrc != before) {
        ClearEditHistory();   // 源码区改过，渲染视图的撤销历史作废
        RefreshDirty(hwnd);
    }
    g_app.editMode = false;
    ShowWindow(g_app.edit, SW_HIDE);
    g_app.doc = mdv::ParseMarkdown(g_app.editSrc);
    g_app.charCount = g_app.doc.charCount;
    g_app.caretOn = false;
    g_app.sel.Clear();
    g_app.scrollY = 0.0f;
    g_app.needLayout = true;
    SetFocus(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void ToggleEditMode(HWND hwnd) {
    if (!g_app.edit) {
        MessageBoxW(hwnd, L"系统缺少 RichEdit 组件（Msftedit.dll），无法进入编辑模式。",
                    L"MDView", MB_OK | MB_ICONERROR);
        return;
    }
    if (g_app.editMode) {
        LeaveEditMode(hwnd);
        return;
    }
    if (!g_app.hasDoc) {
        NewDoc(hwnd);   // 没有打开文件时进入编辑：按新建未保存文档处理
        return;
    }
    EnterEditMode(hwnd);
}

// ---- 渲染视图内直接编辑（v0.2.0）：源码偏移 ↔ 渲染文本位置 ----

size_t BoundaryToSrc(const mdv::LayoutBlock& lb, size_t offset) {
    if (lb.plainToSrc.empty()) {
        return lb.srcBegin;
    }
    if (offset >= lb.plainToSrc.size()) {
        offset = lb.plainToSrc.size() - 1;
    }
    return lb.plainToSrc[offset];
}

// 按源码偏移定位到渲染文本位置；落在块间空隙时退到上一个块末尾或下一个块开头
bool CaretFromSrc(const mdv::LayoutDoc& lay, size_t src, mdv::TextPos* out) {
    int prevBlock = -1;
    for (size_t i = 0; i < lay.blocks.size(); ++i) {
        const mdv::LayoutBlock& lb = lay.blocks[i];
        if (!lb.editable || lb.plainToSrc.empty()) {
            continue;
        }
        if (src >= lb.srcBegin && src <= lb.srcEnd) {
            const size_t n = lb.plainToSrc.size() - 1;
            size_t k = 0;
            for (size_t j = 0; j <= n; ++j) {
                if (lb.plainToSrc[j] <= src) {
                    k = j;
                }
            }
            out->block = i;
            out->offset = k;
            return true;
        }
        if (lb.srcBegin > src) {
            if (prevBlock >= 0) {
                out->block = static_cast<size_t>(prevBlock);
                out->offset = lay.blocks[prevBlock].plainToSrc.size() - 1;
            } else {
                out->block = i;
                out->offset = 0;
            }
            return true;
        }
        prevBlock = static_cast<int>(i);
    }
    if (prevBlock >= 0) {
        out->block = static_cast<size_t>(prevBlock);
        out->offset = lay.blocks[prevBlock].plainToSrc.size() - 1;
        return true;
    }
    return false;
}

// 选区（两端都在可编辑块内）对应的源码区间
bool SelectionSrcRange(size_t* from, size_t* to) {
    if (!g_app.sel.HasText() || !g_app.lay.valid) {
        return false;
    }
    mdv::TextPos a;
    mdv::TextPos b;
    g_app.sel.Normalized(&a, &b);
    if (a.block >= g_app.lay.blocks.size() || b.block >= g_app.lay.blocks.size()) {
        return false;
    }
    const mdv::LayoutBlock& fa = g_app.lay.blocks[a.block];
    const mdv::LayoutBlock& fb = g_app.lay.blocks[b.block];
    if (!fa.editable || !fb.editable || fa.plainToSrc.empty() || fb.plainToSrc.empty()) {
        return false;
    }
    *from = BoundaryToSrc(fa, a.offset);
    *to = BoundaryToSrc(fb, b.offset);
    return *to > *from;
}

void ResetCaretBlink(HWND hwnd) {
    g_app.caretShown = true;
    if (g_app.caretOn) {
        SetTimer(hwnd, kCaretTimer, kCaretBlinkMs, nullptr);
    } else {
        KillTimer(hwnd, kCaretTimer);
    }
}

void EnsureCaretVisible(HWND hwnd) {
    mdv::TextPos pos;
    if (!CaretFromSrc(g_app.lay, g_app.caretSrc, &pos)) {
        return;
    }
    const mdv::LayoutBlock& lb = g_app.lay.blocks[pos.block];
    const float viewH = ContentHeightDip(hwnd);
    const float topPad = mdv::metrics::kMenuBarHeight;
    // 只保证光标所在行可见，不把整个块滚进视野（高代码块半截在屏下时不跳动）
    float top = lb.y;
    float bottom = lb.y + lb.height;
    if (lb.layout && lb.type != mdv::BlockType::Table) {
        const size_t offset = std::min(pos.offset, lb.text.size());
        FLOAT cx = 0.0f;
        FLOAT cy = 0.0f;
        DWRITE_HIT_TEST_METRICS m{};
        if (SUCCEEDED(lb.layout->HitTestTextPosition(static_cast<UINT32>(offset), FALSE, &cx,
                                                     &cy, &m))) {
            top = lb.y + lb.textTop + cy;
            bottom = top + std::max(m.height, 4.0f);
        }
    }
    float sy = g_app.scrollY;
    if (top < sy + topPad + 8.0f) {
        sy = top - topPad - 8.0f;
    } else if (bottom > sy + topPad + viewH - 8.0f) {
        sy = bottom - (topPad + viewH) + 8.0f;
    }
    if (sy != g_app.scrollY) {
        g_app.scrollY = sy;
        ClampScroll(hwnd);
        mdv::UpdateScrollbar(&g_app.bar, viewH, ScrollContentHeight(), g_app.scrollY);
    }
}

// 在源码里把 [from, to) 换成 ins：更新正文、重排、设光标（可选恢复选区）、刷新未保存标记
void ApplySrcReplaceSel(HWND hwnd, size_t from, size_t to, const std::wstring& ins,
                        size_t caret, bool hasSel, size_t selFrom, size_t selTo) {
    const size_t n = g_app.editSrc.size();
    from = std::min(from, n);
    to = std::min(std::max(to, from), n);
    g_app.editSrc.erase(from, to - from);
    g_app.editSrc.insert(from, ins);
    g_app.caretSrc = std::min(caret, g_app.editSrc.size());
    g_app.caretOn = true;
    g_app.text = ApplyNewline(g_app.editSrc, g_app.newline);
    g_app.doc = mdv::ParseMarkdown(g_app.editSrc);
    g_app.charCount = g_app.doc.charCount;
    RefreshDirty(hwnd);
    g_app.sel.Clear();
    g_app.needLayout = false;
    RebuildLayout(hwnd);
    if (hasSel && selTo > selFrom) {
        mdv::TextPos a{};
        mdv::TextPos b{};
        if (CaretFromSrc(g_app.lay, selFrom, &a) && CaretFromSrc(g_app.lay, selTo, &b)) {
            g_app.sel.active = true;
            g_app.sel.anchor = a;
            g_app.sel.focus = b;
        }
    }
    ResetCaretBlink(hwnd);
    EnsureCaretVisible(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

// 在源码里把 [eraseFrom, eraseTo) 换成 ins，记进撤销栈并清空重做栈
void CommitEditStep(HWND hwnd, size_t eraseFrom, size_t eraseTo, const std::wstring& ins,
                    size_t caretAfter, bool hasSelAfter, size_t selFromAfter, size_t selToAfter) {
    const size_t n = g_app.editSrc.size();
    eraseFrom = std::min(eraseFrom, n);
    eraseTo = std::min(std::max(eraseTo, eraseFrom), n);
    RenderedEditStep step;
    step.from = eraseFrom;
    step.removed = g_app.editSrc.substr(eraseFrom, eraseTo - eraseFrom);
    step.inserted = ins;
    step.caretAfter = caretAfter;
    size_t sf = 0;
    size_t st = 0;
    if (SelectionSrcRange(&sf, &st)) {
        step.selBefore = true;
        step.selFromBefore = sf;
        step.selToBefore = st;
        step.caretBefore = eraseFrom + step.removed.size();
    } else {
        step.caretBefore = std::min(g_app.caretSrc, n);
    }
    step.selAfter = hasSelAfter && selToAfter > selFromAfter;
    step.selFromAfter = selFromAfter;
    step.selToAfter = selToAfter;
    const bool selAfter = step.selAfter;
    g_app.undoStack.push_back(std::move(step));
    if (g_app.undoStack.size() > kMaxUndoSteps) {
        g_app.undoStack.erase(g_app.undoStack.begin());
    }
    g_app.redoStack.clear();
    ApplySrcReplaceSel(hwnd, eraseFrom, eraseTo, ins, caretAfter, selAfter, selFromAfter,
                       selToAfter);
}

void CommitEdit(HWND hwnd, size_t eraseFrom, size_t eraseTo, const std::wstring& ins) {
    CommitEditStep(hwnd, eraseFrom, eraseTo, ins, eraseFrom + ins.size(), false, 0, 0);
}

void CommitEditCaret(HWND hwnd, size_t eraseFrom, size_t eraseTo, const std::wstring& ins,
                     size_t caretAfter) {
    CommitEditStep(hwnd, eraseFrom, eraseTo, ins, caretAfter, false, 0, 0);
}

void CommitEditSel(HWND hwnd, size_t eraseFrom, size_t eraseTo, const std::wstring& ins,
                   size_t selFromAfter, size_t selToAfter) {
    CommitEditStep(hwnd, eraseFrom, eraseTo, ins, selToAfter, true, selFromAfter, selToAfter);
}

void UndoRendered(HWND hwnd) {
    if (g_app.editMode || !g_app.hasDoc || g_app.undoStack.empty()) {
        return;
    }
    RenderedEditStep step = std::move(g_app.undoStack.back());
    g_app.undoStack.pop_back();
    const size_t from = std::min(step.from, g_app.editSrc.size());
    const size_t to = std::min(from + step.inserted.size(), g_app.editSrc.size());
    ApplySrcReplaceSel(hwnd, from, to, step.removed, step.caretBefore, step.selBefore,
                       step.selFromBefore, step.selToBefore);
    g_app.redoStack.push_back(std::move(step));
}

void RedoRendered(HWND hwnd) {
    if (g_app.editMode || !g_app.hasDoc || g_app.redoStack.empty()) {
        return;
    }
    RenderedEditStep step = std::move(g_app.redoStack.back());
    g_app.redoStack.pop_back();
    const size_t from = std::min(step.from, g_app.editSrc.size());
    const size_t to = std::min(from + step.removed.size(), g_app.editSrc.size());
    ApplySrcReplaceSel(hwnd, from, to, step.inserted, step.caretAfter, step.selAfter,
                       step.selFromAfter, step.selToAfter);
    g_app.undoStack.push_back(std::move(step));
}

void InsertRenderedText(HWND hwnd, const std::wstring& ins) {
    size_t from = 0;
    size_t to = 0;
    if (g_app.sel.HasText()) {
        if (!SelectionSrcRange(&from, &to)) {
            return;
        }
    } else {
        if (!g_app.caretOn) {
            return;
        }
        from = to = std::min(g_app.caretSrc, g_app.editSrc.size());
    }
    CommitEdit(hwnd, from, to, ins);
}

// 渲染视图粘贴：读剪贴板文字，换行统一成 LF，按当前光标 / 选区插入
void PasteRendered(HWND hwnd) {
    std::wstring text;
    if (!mdv::ReadTextFromClipboard(&text) || text.empty()) {
        return;
    }
    std::wstring clean;
    clean.reserve(text.size());
    for (wchar_t ch : text) {
        if (ch == L'\r') {
            continue;
        }
        clean.push_back(ch);
    }
    InsertRenderedText(hwnd, clean);
}

// 渲染视图剪切：复制选区到剪贴板后删除选区（可撤销）
void DeleteRenderedSelection(HWND hwnd);
void CutSelectionRendered(HWND hwnd) {
    if (!g_app.sel.HasText()) {
        return;
    }
    const std::wstring text = mdv::SelectedText(g_app.lay, g_app.sel);
    if (text.empty() || !mdv::CopyTextToClipboard(text)) {
        return;
    }
    DeleteRenderedSelection(hwnd);
}

// 源码偏移所在的可编辑块；不在任何可编辑块里返回 nullptr
const mdv::LayoutBlock* EditableBlockAtSrc(size_t src) {
    if (!g_app.lay.valid) {
        return nullptr;
    }
    for (const auto& lb : g_app.lay.blocks) {
        if (lb.editable && !lb.plainToSrc.empty() && src >= lb.srcBegin && src <= lb.srcEnd) {
            return &lb;
        }
    }
    return nullptr;
}

// 硬回车：继承当前行标签（标题 / 列表 / 任务 / 引用 / 代码）；普通段落插入空行分段。
// 光标在块首时新空行插在上方，光标停在新行标签后，打字成为上一行。
void EnterRendered(HWND hwnd) {
    size_t from = 0;
    size_t to = 0;
    const bool hasSel = g_app.sel.HasText();
    if (hasSel) {
        if (!SelectionSrcRange(&from, &to)) {
            return;
        }
    } else {
        if (!g_app.caretOn) {
            return;
        }
        from = to = std::min(g_app.caretSrc, g_app.editSrc.size());
    }
    const mdv::LayoutBlock* at = EditableBlockAtSrc(from);
    if (at && at->type == mdv::BlockType::CodeBlock) {
        CommitEdit(hwnd, from, to, L"\n");   // 代码块内回车 = 代码换行，继承代码格式
        return;
    }
    if (hasSel || !at) {
        const std::wstring ins = at ? HardEnterInsert(BuildLineLabel(*at)) : std::wstring(L"\n\n");
        CommitEdit(hwnd, from, to, ins);
        return;
    }
    const size_t blockStart = at->plainToSrc.empty() ? at->srcBegin : at->plainToSrc.front();
    bool atBlockStart = false;
    mdv::TextPos pos{};
    if (from == blockStart && g_app.lay.valid && CaretFromSrc(g_app.lay, from, &pos)) {
        const mdv::LayoutBlock& lb = g_app.lay.blocks[pos.block];
        atBlockStart = lb.editable && !lb.plainToSrc.empty() && pos.offset == 0 &&
                       lb.plainToSrc.front() == from;
    }
    if (atBlockStart) {
        const LineLabel lab = BuildLineLabel(*at);
        const size_t ls = LineStartAt(g_app.editSrc, blockStart);
        std::wstring prefix = lab.prefix;
        if (at->type == mdv::BlockType::ListItem && at->ordered) {
            const mdv::LinePrefix p = mdv::ScanLinePrefix(g_app.editSrc, ls);
            if (p.kind == mdv::LineTagKind::Ordered) {
                size_t a = 0;
                while (a < prefix.size() && !std::iswdigit(static_cast<unsigned char>(prefix[a]))) {
                    ++a;
                }
                size_t b = a;
                while (b < prefix.size() && std::iswdigit(static_cast<unsigned char>(prefix[b]))) {
                    ++b;
                }
                if (b > a) {
                    prefix = prefix.substr(0, a) + std::to_wstring(p.level) + prefix.substr(b);
                }
            }
        }
        std::wstring ins;
        bool plainPara = false;
        if (at->type == mdv::BlockType::Paragraph && !lab.inQuote) {
            ins = L"\n\n";
            plainPara = true;
        } else if (at->type == mdv::BlockType::Paragraph) {
            ins = prefix + L"\n" + lab.blank + L"\n";   // 引用内：新段落插在上方
        } else {
            ins = prefix + L"\n";
        }
        CommitEdit(hwnd, ls, ls, ins);
        const size_t caretAfter = plainPara ? ls : std::min(ls + prefix.size(), g_app.editSrc.size());
        g_app.caretSrc = caretAfter;
        if (!g_app.undoStack.empty()) {
            g_app.undoStack.back().caretAfter = caretAfter;   // 重做时也停在新空行标签后
        }
        RebuildLayout(hwnd);   // 按最终光标位置重排占位块
        ResetCaretBlink(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }
    CommitEdit(hwnd, from, to, HardEnterInsert(BuildLineLabel(*at)));
}

// 软回车（Shift+Enter）：新行用默认标签（不带列表 / 标题标签，引用里保留引用前缀，
// 标题变普通段落，代码块内仍是代码换行）。
void SoftBreakRendered(HWND hwnd) {
    size_t from = 0;
    size_t to = 0;
    const bool hasSel = g_app.sel.HasText();
    if (hasSel) {
        if (!SelectionSrcRange(&from, &to)) {
            return;
        }
    } else {
        if (!g_app.caretOn) {
            return;
        }
        from = to = std::min(g_app.caretSrc, g_app.editSrc.size());
    }
    const mdv::LayoutBlock* at = EditableBlockAtSrc(from);
    if (!at) {
        CommitEdit(hwnd, from, to, L"\n");
        return;
    }
    if (at->type == mdv::BlockType::CodeBlock) {
        CommitEdit(hwnd, from, to, L"\n");
        return;
    }
    if (!hasSel) {
        const size_t blockStart = at->plainToSrc.empty() ? at->srcBegin : at->plainToSrc.front();
        if (from == blockStart) {
            return;   // 块首不处理（避免只多出看不见的空行）
        }
    }
    CommitEdit(hwnd, from, to, SoftEnterInsert(BuildLineLabel(*at)));
}

void DeleteRenderedSelection(HWND hwnd) {
    size_t from = 0;
    size_t to = 0;
    if (SelectionSrcRange(&from, &to)) {
        CommitEdit(hwnd, from, to, L"");
    }
}

// 退格：块内删光标前一个字符；块首删与上一块之间的分隔并合并到上一块末尾；
// 新空行占位块 / 空标签行（如 "- "）上删掉光标前的换行与标签，回到上一块末尾。
void BackspaceRendered(HWND hwnd) {
    if (g_app.sel.HasText()) {
        DeleteRenderedSelection(hwnd);
        return;
    }
    if (!g_app.caretOn) {
        return;
    }
    const size_t n = g_app.editSrc.size();
    const size_t caret = std::min(g_app.caretSrc, n);
    const size_t kNoIdx = static_cast<size_t>(-1);
    size_t prevIdx = kNoIdx;
    for (size_t bi = 0; bi < g_app.lay.blocks.size(); ++bi) {
        const mdv::LayoutBlock& lb = g_app.lay.blocks[bi];
        if (!lb.editable || lb.plainToSrc.empty()) {
            continue;
        }
        if (caret >= lb.srcBegin && caret <= lb.srcEnd) {
            if (!lb.plainSrcBegin.empty()) {
                // 块内：删光标前一个字符（含段内换行）
                const size_t cnt = lb.plainToSrc.size() - 1;
                int hit = -1;
                for (size_t k = 0; k < cnt; ++k) {
                    if (lb.plainSrcEnd[k] <= caret) {
                        hit = static_cast<int>(k);
                    }
                }
                if (hit >= 0) {
                    CommitEdit(hwnd, lb.plainSrcBegin[static_cast<size_t>(hit)], caret, L"");
                    return;
                }
                if (lb.type == mdv::BlockType::CodeBlock) {
                    return;   // 代码块首行不跨块删，避免破坏围栏
                }
                // 块首：删掉与上一块之间的分隔，合并到上一块末尾
                if (bi > 0) {
                    const mdv::LayoutBlock& pb = g_app.lay.blocks[bi - 1];
                    if (pb.editable && !pb.plainToSrc.empty() &&
                        pb.type != mdv::BlockType::CodeBlock &&
                        lb.type != mdv::BlockType::CodeBlock &&
                        pb.srcEnd <= lb.srcBegin) {
                        CommitEdit(hwnd, pb.srcEnd, lb.srcBegin, L"");
                    }
                }
                return;
            }
            // 空标签块（如 "- "、"## " 的空行）：删掉这一行的换行和标签
            break;
        }
        if (lb.srcEnd < caret) {
            prevIdx = bi;
        }
    }
    // 光标在块间空隙（新空行占位块）或空标签块里：删掉光标前的换行与标签，回到上一块末尾
    if (prevIdx != kNoIdx) {
        const mdv::LayoutBlock& pb = g_app.lay.blocks[prevIdx];
        if (pb.srcEnd < caret) {
            CommitEdit(hwnd, pb.srcEnd, caret, L"");
        }
    }
}

void DeleteRendered(HWND hwnd) {
    if (g_app.sel.HasText()) {
        DeleteRenderedSelection(hwnd);
        return;
    }
    if (!g_app.caretOn) {
        return;
    }
    for (const auto& lb : g_app.lay.blocks) {
        if (!lb.editable || lb.plainToSrc.empty()) {
            continue;
        }
        if (g_app.caretSrc < lb.srcBegin || g_app.caretSrc > lb.srcEnd) {
            continue;
        }
        const size_t n = lb.plainToSrc.size() - 1;
        int hit = -1;
        for (size_t k = 0; k < n; ++k) {
            if (lb.plainSrcBegin[k] >= g_app.caretSrc) {
                hit = static_cast<int>(k);
                break;
            }
        }
        if (hit >= 0) {
            CommitEdit(hwnd, g_app.caretSrc, lb.plainSrcEnd[static_cast<size_t>(hit)], L"");
        }
        return;   // 块尾不跨块删
    }
}

void MoveRenderedCaret(HWND hwnd, int dir) {
    if (g_app.sel.HasText()) {
        size_t from = 0;
        size_t to = 0;
        if (SelectionSrcRange(&from, &to)) {
            g_app.caretSrc = (dir < 0) ? from : to;
            g_app.caretOn = true;
        }
        g_app.sel.Clear();
    } else if (!g_app.caretOn) {
        return;
    }
    mdv::TextPos pos;
    if (CaretFromSrc(g_app.lay, g_app.caretSrc, &pos)) {
        const mdv::LayoutBlock& lb = g_app.lay.blocks[pos.block];
        const size_t n = lb.plainToSrc.size() - 1;
        const size_t k = std::min(pos.offset, n);
        if (dir > 0) {
            if (k < n) {
                g_app.caretSrc = lb.plainToSrc[k + 1];
            } else {
                for (size_t j = pos.block + 1; j < g_app.lay.blocks.size(); ++j) {
                    const mdv::LayoutBlock& nb = g_app.lay.blocks[j];
                    if (nb.editable && !nb.plainToSrc.empty()) {
                        g_app.caretSrc = nb.plainToSrc[0];
                        break;
                    }
                }
            }
        } else {
            if (k > 0) {
                g_app.caretSrc = lb.plainToSrc[k - 1];
            } else {
                for (size_t j = pos.block; j-- > 0;) {
                    const mdv::LayoutBlock& pb = g_app.lay.blocks[j];
                    if (pb.editable && !pb.plainToSrc.empty()) {
                        g_app.caretSrc = pb.plainToSrc.back();
                        break;
                    }
                }
            }
        }
    }
    RebuildLayout(hwnd);   // 光标进出空隙后更新空行占位块
    ResetCaretBlink(hwnd);
    EnsureCaretVisible(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

// 写到指定路径。覆盖原文件前检查磁盘文件是否被别的程序改过或删掉。
bool SaveTo(HWND hwnd, const std::wstring& path) {
    if (g_app.editMode) {
        PullTextFromEdit();   // 保存的是编辑区里的最新内容
    }
    if (!g_app.path.empty() && SamePath(path, g_app.path)) {
        mdv::FileStamp cur;
        mdv::GetFileStamp(path, &cur);
        if (!mdv::SameFileStamp(cur, g_app.stamp)) {
            if (MessageBoxW(hwnd, L"文件已被其他程序修改或删除。\n仍要覆盖吗？", L"MDView",
                            MB_YESNO | MB_ICONWARNING) != IDYES) {
                return false;
            }
        }
    }
    std::wstring err;
    if (!mdv::WriteTextFile(path, g_app.text, g_app.enc, &err)) {
        MessageBoxW(hwnd, (L"保存失败：" + err).c_str(), L"MDView", MB_OK | MB_ICONERROR);
        return false;
    }
    g_app.path = path;
    g_app.doc.path = path;
    g_app.savedSrc = g_app.editSrc;
    g_app.dirty = false;
    mdv::GetFileStamp(path, &g_app.stamp);
    UpdateTitle(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

bool SaveAsDialog(HWND hwnd) {
    std::wstring init = g_app.path.empty() ? std::wstring(L"未命名.md") : g_app.path;
    wchar_t file[MAX_PATH * 2] = L"";
    if (init.size() >= std::size(file)) {
        init.resize(std::size(file) - 1);
    }
    memcpy(file, init.c_str(), (init.size() + 1) * sizeof(wchar_t));

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"Markdown (*.md)\0*.md\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = static_cast<DWORD>(std::size(file));
    ofn.lpstrDefExt = L"md";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (GetSaveFileNameW(&ofn)) {
        return SaveTo(hwnd, file);
    }
    return false;
}

bool Save(HWND hwnd) {
    if (!g_app.hasDoc) {
        return true;
    }
    if (g_app.path.empty()) {
        return SaveAsDialog(hwnd);
    }
    return SaveTo(hwnd, g_app.path);
}

// 有未保存改动时问「是 / 否 / 取消」。返回 true 表示可以继续（已保存或放弃改动）。
bool ConfirmDiscard(HWND hwnd) {
    if (!g_app.dirty) {
        return true;
    }
    std::wstring msg = L"「" + DisplayName() + L"」有未保存的改动，是否保存？";
    int r = MessageBoxW(hwnd, msg.c_str(), L"MDView", MB_YESNOCANCEL | MB_ICONWARNING);
    if (r == IDYES) {
        return Save(hwnd);
    }
    if (r == IDNO) {
        return true;
    }
    return false;
}

void NewDoc(HWND hwnd) {
    if (!ConfirmDiscard(hwnd)) {
        return;
    }
    g_app.doc = mdv::Document();
    g_app.lay = mdv::LayoutDoc();
    g_app.text.clear();
    g_app.editSrc.clear();
    g_app.savedSrc.clear();
    ClearEditHistory();
    g_app.caretOn = false;
    g_app.caretShown = false;
    KillTimer(hwnd, kCaretTimer);
    g_app.path.clear();
    g_app.hasDoc = true;
    g_app.dirty = true;   // 新文档还没落盘，按未保存处理
    g_app.enc = mdv::FileEncoding::Utf8;
    g_app.stamp = mdv::FileStamp{};
    g_app.error.clear();
    g_app.sel.Clear();
    g_app.bar.visible = false;
    g_app.scrollY = 0.0f;
    g_app.needLayout = true;
    g_app.newline = NewlineStyle::Crlf;
    g_app.charCount = 0;
    UpdateTitle(hwnd);
    if (g_app.edit) {
        EnterEditMode(hwnd);   // 新建直接进编辑区，接着就能打字
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

bool LoadPath(HWND hwnd, const std::wstring& path) {
    if (!ConfirmDiscard(hwnd)) {
        return false;
    }
    std::wstring text;
    std::wstring err;
    mdv::FileEncoding enc = mdv::FileEncoding::Utf8;
    if (!mdv::ReadTextFile(path, &text, &err, &enc)) {
        g_app.error = L"打开失败：" + err;
        MessageBoxW(hwnd, g_app.error.c_str(), L"MDView", MB_OK | MB_ICONWARNING);
        InvalidateRect(hwnd, nullptr, FALSE);
        return false;
    }
    g_app.editSrc = ToLf(text);
    g_app.savedSrc = g_app.editSrc;
    ClearEditHistory();
    g_app.doc = mdv::ParseMarkdown(g_app.editSrc);
    g_app.text = text;
    g_app.enc = enc;
    g_app.newline = DetectNewline(text);
    g_app.charCount = g_app.doc.charCount;
    g_app.caretOn = false;
    g_app.caretShown = false;
    KillTimer(hwnd, kCaretTimer);
    g_app.path = path;
    g_app.doc.path = path;
    g_app.hasDoc = true;
    g_app.dirty = false;
    mdv::GetFileStamp(path, &g_app.stamp);
    g_app.error.clear();
    g_app.scrollY = 0.0f;
    g_app.sel.Clear();
    g_app.needLayout = true;
    if (g_app.edit) {
        SyncEditFromApp();
    }
    UpdateTitle(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

void SetZoom(HWND hwnd, float zoom) {
    zoom = std::min(kZoomMax, std::max(kZoomMin, zoom));
    if (std::abs(zoom - g_app.gfx.zoom) < 0.001f) {
        return;
    }
    if (FAILED(g_app.gfx.CreateTextFormats(zoom))) {
        return;
    }
    g_app.needLayout = true;
    g_app.sel.Clear();
    g_app.caretOn = false;
    KillTimer(hwnd, kCaretTimer);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void OpenDialog(HWND hwnd) {
    wchar_t file[MAX_PATH * 2] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"Markdown (*.md;*.markdown)\0*.md;*.markdown\0文本文件 (*.txt)\0*.txt\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = static_cast<DWORD>(std::size(file));
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&ofn)) {
        LoadPath(hwnd, file);
    }
}

void CopySelection(HWND hwnd) {
    std::wstring text = mdv::SelectedText(g_app.lay, g_app.sel);
    if (!text.empty()) {
        mdv::CopyTextToClipboard(text);
    }
    (void)hwnd;
}

void SelectAll(HWND hwnd) {
    if (g_app.lay.blocks.empty()) {
        return;
    }
    g_app.sel.active = true;
    g_app.sel.anchor.block = 0;
    g_app.sel.anchor.offset = 0;
    g_app.sel.focus.block = g_app.lay.blocks.size() - 1;
    g_app.sel.focus.offset = g_app.lay.blocks.back().text.size();
    InvalidateRect(hwnd, nullptr, FALSE);
}

constexpr UINT_PTR kCopyFeedbackTimer = 1;
constexpr UINT kCopyFeedbackMs = 1200;

// 命中代码块右上角的复制按钮，返回块序号
int CodeCopyHit(HWND hwnd, float x, float y) {
    if (!g_app.lay.valid) {
        return -1;
    }
    float w = 0.0f;
    float h = 0.0f;
    ClientSizeDip(hwnd, &w, &h);
    float contentX = mdv::ContentOriginX(g_app.lay, g_app.bar, w);
    for (size_t i = 0; i < g_app.lay.blocks.size(); ++i) {
        const mdv::LayoutBlock& lb = g_app.lay.blocks[i];
        if (lb.type != mdv::BlockType::CodeBlock) {
            continue;
        }
        float top = lb.y - g_app.scrollY;
        if (top + lb.height < 0.0f || top > h) {
            continue;
        }
        D2D1_RECT_F r = mdv::CodeCopyRect(contentX + lb.indent, top,
                                          g_app.lay.contentWidth - lb.indent, g_app.gfx.zoom);
        const float pad = mdv::kCodeCopyHitPad;
        if (x >= r.left - pad && x <= r.right + pad && y >= r.top - pad && y <= r.bottom + pad) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void CopyCodeBlock(HWND hwnd, int index) {
    if (index < 0 || index >= static_cast<int>(g_app.lay.blocks.size())) {
        return;
    }
    const std::wstring& code = g_app.lay.blocks[static_cast<size_t>(index)].text;
    if (code.empty()) {
        return;
    }
    mdv::CopyTextToClipboard(code);
    g_app.copiedCode = index;
    SetTimer(hwnd, kCopyFeedbackTimer, kCopyFeedbackMs, nullptr);
    InvalidateRect(hwnd, nullptr, FALSE);
}

// ---- 主题（菜单用）----
bool SystemDarkTheme();
void ApplyTheme(HWND hwnd, bool dark);

// ---- 菜单栏 / 标签菜单命令号（v0.2.5）----
constexpr UINT kEditUndo = 3001;
constexpr UINT kEditRedo = 3002;
constexpr UINT kEditCut = 3003;
constexpr UINT kEditCopy = 3004;
constexpr UINT kEditPaste = 3005;
constexpr UINT kEditSelectAll = 3006;

void ShowTagMenu(HWND hwnd, int screenX, int screenY);
void ShowTagMenuEdit(HWND hwnd, int screenX, int screenY);
void RunTagCommand(HWND hwnd, TagCmd cmd);
void RunTagCommandSource(HWND hwnd, TagCmd cmd);
void OpenMenuBarMenu(HWND hwnd, int index);

// ---- 帮助 / 关于 ----

void ShowHelpDialog(HWND hwnd) {
    const wchar_t* text =
        L"【文件】\n"
        L"新建 Ctrl+N，打开 Ctrl+O，保存 Ctrl+S，另存为 Ctrl+Shift+S\n\n"
        L"【渲染视图编辑】\n"
        L"点击文字即可编辑。右键弹出标签菜单，可插入或取消常用 Markdown 标签：\n"
        L"加粗、斜体、删除线、行内代码、链接、图片、标题 1-3、无序 / 有序 / 任务列表、引用、代码块、分割线。\n"
        L"标签写法：标题 #，无序列表 -，有序列表 1.，任务列表 - [ ]，引用 >，代码块 ```，分割线 ---；\n"
        L"加粗 **文字**，斜体 *文字*，删除线 ~~文字~~，行内代码 `文字`，链接 [文字](地址)，图片 ![描述](地址)。\n\n"
        L"【快捷键】\n"
        L"Ctrl+E 在渲染视图与源码编辑之间切换；Ctrl+Z 撤销，Ctrl+Y 重做；Ctrl+A 全选，Ctrl+C 复制；"
        L"Ctrl+0 缩放还原，Ctrl+滚轮缩放；菜单栏可用 Alt+F / E / T / H 打开。\n\n"
        L"【源码编辑】\n"
        L"源码编辑区可直接修改 Markdown；右键同样提供标签菜单。\n\n"
        L"【主题】\n"
        L"顶部「主题」菜单可切换跟随系统 / 浅色 / 深色，不保存设置。";
    MessageBoxW(hwnd, text, L"使用帮助", MB_OK | MB_ICONINFORMATION);
}

void ShowAboutDialog(HWND hwnd) {
    std::wstring msg = L"MDView\n版本 v" WIDEN(MDVIEW_VERSION)
                       L"\n作者：by Mr lin\n仓库：https://github.com/mylxnet/MDView\n\n"
                       L"免安装的 Markdown 查看与编辑工具。";
    MessageBoxW(hwnd, msg.c_str(), L"关于 MDView", MB_OK | MB_ICONINFORMATION);
}

// ---- 四类菜单的条目组装与执行 ----

std::vector<mdv::MenuEntry> BuildFileMenuEntries() {
    std::vector<mdv::MenuEntry> e;
    const bool hasDoc = g_app.hasDoc;
    e.push_back({L"新建", L"Ctrl+N", kCmdNew, true, false});
    e.push_back({L"打开…", L"Ctrl+O", kCmdOpen, true, false});
    e.push_back({L"保存", L"Ctrl+S", kCmdSave, hasDoc, false});
    e.push_back({L"另存为…", L"Ctrl+Shift+S", kCmdSaveAs, hasDoc, false});
    return e;
}

std::vector<mdv::MenuEntry> BuildEditMenuEntries() {
    std::vector<mdv::MenuEntry> e;
    if (g_app.editMode && g_app.edit) {
        const bool hasSel = mdv::EditHasSelection(g_app.edit);
        e.push_back({L"切换到预览", L"Ctrl+E", kCmdToggleEdit, true, false});
        e.push_back({L"", L"", 0, true, true});
        e.push_back({L"撤销", L"Ctrl+Z", kEditUndo, mdv::EditCanUndo(g_app.edit), false});
        e.push_back({L"重做", L"Ctrl+Y", kEditRedo, true, false});
        e.push_back({L"", L"", 0, true, true});
        e.push_back({L"剪切", L"Ctrl+X", kEditCut, hasSel, false});
        e.push_back({L"复制", L"Ctrl+C", kEditCopy, hasSel, false});
        e.push_back({L"粘贴", L"Ctrl+V", kEditPaste,
                     IsClipboardFormatAvailable(CF_UNICODETEXT) != 0, false});
        e.push_back({L"全选", L"Ctrl+A", kEditSelectAll, true, false});
        return e;
    }
    e.push_back({L"编辑源码", L"Ctrl+E", kCmdToggleEdit, g_app.edit != nullptr, false});
    e.push_back({L"", L"", 0, true, true});
    e.push_back({L"撤销", L"Ctrl+Z", kEditUndo, !g_app.undoStack.empty(), false});
    e.push_back({L"重做", L"Ctrl+Y", kEditRedo, !g_app.redoStack.empty(), false});
    e.push_back({L"", L"", 0, true, true});
    e.push_back({L"剪切", L"Ctrl+X", kEditCut, g_app.sel.HasText(), false});
    e.push_back({L"复制", L"Ctrl+C", kEditCopy, g_app.sel.HasText(), false});
    e.push_back({L"粘贴", L"Ctrl+V", kEditPaste,
                 IsClipboardFormatAvailable(CF_UNICODETEXT) != 0 &&
                     (g_app.caretOn || g_app.sel.HasText()),
                 false});
    e.push_back({L"全选", L"Ctrl+A", kEditSelectAll, g_app.hasDoc, false});
    return e;
}

std::vector<mdv::MenuEntry> BuildThemeMenuEntries() {
    std::vector<mdv::MenuEntry> e;
    const bool follow = g_app.themeFollow;
    e.push_back({L"跟随系统", L"", kThemeSystem, true, false, follow});
    e.push_back({L"浅色", L"", kThemeLight, true, false, !follow && !g_app.gfx.dark});
    e.push_back({L"深色", L"", kThemeDark, true, false, !follow && g_app.gfx.dark});
    return e;
}

std::vector<mdv::MenuEntry> BuildHelpMenuEntries() {
    std::vector<mdv::MenuEntry> e;
    e.push_back({L"使用帮助", L"", kHelpUsage, true, false});
    e.push_back({L"关于", L"", kHelpAbout, true, false});
    return e;
}

void RunMenuCommand(HWND hwnd, UINT id) {
    switch (id) {
    case kCmdNew: NewDoc(hwnd); break;
    case kCmdOpen: OpenDialog(hwnd); break;
    case kCmdSave: Save(hwnd); break;
    case kCmdSaveAs: SaveAsDialog(hwnd); break;
    case kCmdToggleEdit: ToggleEditMode(hwnd); break;
    case kEditUndo:
        if (g_app.editMode && g_app.edit) mdv::EditUndo(g_app.edit); else UndoRendered(hwnd);
        break;
    case kEditRedo:
        if (g_app.editMode && g_app.edit) mdv::EditRedo(g_app.edit); else RedoRendered(hwnd);
        break;
    case kEditCut:
        if (g_app.editMode && g_app.edit) mdv::EditCut(g_app.edit); else CutSelectionRendered(hwnd);
        break;
    case kEditCopy:
        if (g_app.editMode && g_app.edit) mdv::EditCopy(g_app.edit); else CopySelection(hwnd);
        break;
    case kEditPaste:
        if (g_app.editMode && g_app.edit) mdv::EditPaste(g_app.edit); else PasteRendered(hwnd);
        break;
    case kEditSelectAll:
        if (g_app.editMode && g_app.edit) mdv::EditSelectAll(g_app.edit); else SelectAll(hwnd);
        break;
    case kThemeLight: g_app.themeFollow = false; ApplyTheme(hwnd, false); break;
    case kThemeDark: g_app.themeFollow = false; ApplyTheme(hwnd, true); break;
    case kThemeSystem:
        g_app.themeFollow = true;
        ApplyTheme(hwnd, SystemDarkTheme());
        break;
    case kHelpUsage: ShowHelpDialog(hwnd); break;
    case kHelpAbout: ShowAboutDialog(hwnd); break;
    default: break;
    }
    if (g_app.editMode && g_app.edit) {
        SetFocus(g_app.edit);
    } else {
        SetFocus(hwnd);
    }
}

void OpenMenuBarMenu(HWND hwnd, int index) {
    if (index < 0 || index > 3) {
        return;
    }
    std::vector<mdv::MenuEntry> entries;
    switch (index) {
    case 0: entries = BuildFileMenuEntries(); break;
    case 1: entries = BuildEditMenuEntries(); break;
    case 2: entries = BuildThemeMenuEntries(); break;
    default: entries = BuildHelpMenuEntries(); break;
    }
    const float scale = static_cast<float>(g_app.dpi) / 96.0f;
    POINT pt{};
    pt.x = static_cast<LONG>(index * mdv::kMenuButtonWidth * scale);
    pt.y = static_cast<LONG>(mdv::metrics::kMenuBarHeight * scale);
    ClientToScreen(hwnd, &pt);
    SetForegroundWindow(hwnd);
    g_app.menuOpen = index;
    InvalidateRect(hwnd, nullptr, FALSE);
    UpdateWindow(hwnd);
    const int cmd = mdv::ShowAppMenu(hwnd, g_app.gfx.dark, entries, pt);
    g_app.menuOpen = -1;
    InvalidateRect(hwnd, nullptr, FALSE);
    if (cmd != 0) {
        RunMenuCommand(hwnd, static_cast<UINT>(cmd));
    } else if (g_app.editMode && g_app.edit) {
        SetFocus(g_app.edit);
    } else {
        SetFocus(hwnd);
    }
}

// ---- 标签命令：公共辅助（v0.2.5，基于源码文本）----

size_t LineEndAt(const std::wstring& src, size_t lineStart) {
    size_t e = lineStart;
    while (e < src.size() && src[e] != L'\n' && src[e] != L'\r') {
        ++e;
    }
    return e;
}

bool CurrentSrcSelectionOrCaret(size_t* from, size_t* to, bool* hasSel) {
    *hasSel = false;
    *from = 0;
    *to = 0;
    if (g_app.sel.HasText()) {
        size_t a = 0;
        size_t b = 0;
        if (!SelectionSrcRange(&a, &b)) {
            return false;
        }
        *from = a;
        *to = b;
        *hasSel = true;
        return true;
    }
    if (!g_app.caretOn) {
        return false;
    }
    *from = *to = std::min(g_app.caretSrc, g_app.editSrc.size());
    return true;
}

const mdv::Block* FindDocBlockIn(const std::vector<mdv::Block>& blocks, size_t src) {
    for (const auto& b : blocks) {
        if (b.type == mdv::BlockType::Quote) {
            const mdv::Block* r = FindDocBlockIn(b.children, src);
            if (r) {
                return r;
            }
            continue;
        }
        if (b.editable && src >= b.srcBegin && src <= b.srcEnd) {
            return &b;
        }
    }
    return nullptr;
}

const mdv::Block* FindDocBlockAt(size_t src) {
    return FindDocBlockIn(g_app.doc.blocks, src);
}

bool LineIsBlankAt(const std::wstring& src, size_t pos) {
    const size_t ls = LineStartAt(src, pos);
    const size_t le = LineEndAt(src, ls);
    for (size_t i = ls; i < le; ++i) {
        if (src[i] != L' ' && src[i] != L'\t') {
            return false;
        }
    }
    return pos >= ls && pos <= le;
}

bool SpanSourceRange(const mdv::Block& b, const mdv::InlineSpan& sp, size_t* sb, size_t* se) {
    if (sp.end <= sp.begin || sp.end > b.plainSrcBegin.size() ||
        sp.end > b.plainSrcEnd.size()) {
        return false;
    }
    *sb = b.plainSrcBegin[sp.begin];
    *se = b.plainSrcEnd[sp.end - 1];
    return *se > *sb;
}

size_t ShiftOffset(size_t o, size_t from, size_t to, size_t newLen) {
    if (from == to) {
        return o >= from ? o + newLen : o;
    }
    if (o <= from) {
        return o;
    }
    if (o >= to) {
        return o - (to - from) + newLen;
    }
    return from + newLen;
}

struct TagOp {
    bool ok = false;
    size_t from = 0;
    size_t to = 0;
    std::wstring ins;
    size_t caretAfter = 0;
    bool hasSelAfter = false;
    size_t selFromAfter = 0;
    size_t selToAfter = 0;
};

void FinishOpSelection(TagOp* op, bool hasSel, size_t selFrom, size_t selTo) {
    if (!hasSel) {
        return;
    }
    const size_t a = ShiftOffset(selFrom, op->from, op->to, op->ins.size());
    const size_t b = ShiftOffset(selTo, op->from, op->to, op->ins.size());
    if (b > a) {
        op->hasSelAfter = true;
        op->selFromAfter = a;
        op->selToAfter = b;
    } else {
        op->hasSelAfter = false;
    }
}

bool ParseFenceText(const std::wstring& s, wchar_t* outCh, int* outCount) {
    size_t i = 0;
    while (i < s.size() && s[i] == L' ') {
        ++i;
    }
    if (i >= s.size()) {
        return false;
    }
    const wchar_t c = s[i];
    if (c != L'`' && c != L'~') {
        return false;
    }
    int n = 0;
    while (i < s.size() && s[i] == c) {
        ++n;
        ++i;
    }
    if (n < 3) {
        return false;
    }
    *outCh = c;
    *outCount = n;
    return true;
}

bool IsCloseFenceText(const std::wstring& s, wchar_t ch) {
    size_t i = 0;
    while (i < s.size() && s[i] == L' ') {
        ++i;
    }
    int n = 0;
    while (i < s.size() && s[i] == ch) {
        ++n;
        ++i;
    }
    if (n < 3) {
        return false;
    }
    while (i < s.size()) {
        if (s[i] != L' ' && s[i] != L'\t') {
            return false;
        }
        ++i;
    }
    return true;
}

TagOp ComputeBlockTag(const std::wstring& src, size_t pos, TagCmd cmd, bool hasSel,
                      size_t selFrom, size_t selTo) {
    TagOp op;
    const size_t ls = LineStartAt(src, pos);
    const mdv::LinePrefix p = mdv::ScanLinePrefix(src, ls);
    mdv::LineTagKind kind = mdv::LineTagKind::None;
    int level = 0;
    switch (cmd) {
    case TagCmd::H1: kind = mdv::LineTagKind::Heading; level = 1; break;
    case TagCmd::H2: kind = mdv::LineTagKind::Heading; level = 2; break;
    case TagCmd::H3: kind = mdv::LineTagKind::Heading; level = 3; break;
    case TagCmd::Unordered: kind = mdv::LineTagKind::Unordered; break;
    case TagCmd::Ordered: kind = mdv::LineTagKind::Ordered; break;
    case TagCmd::Task: kind = mdv::LineTagKind::Task; break;
    default: return op;
    }
    const bool same = (kind == mdv::LineTagKind::Heading)
                          ? (p.kind == mdv::LineTagKind::Heading && p.level == level)
                          : (p.kind == kind);
    std::wstring newTag;
    if (!same) {
        if (kind == mdv::LineTagKind::Heading) {
            newTag = std::wstring(static_cast<size_t>(level), L'#') + L" ";
        } else if (kind == mdv::LineTagKind::Unordered) {
            newTag = L"- ";
        } else if (kind == mdv::LineTagKind::Ordered) {
            newTag = L"1. ";
        } else {
            newTag = L"- [ ] ";
        }
    }
    const std::wstring oldTag = src.substr(p.tagBegin, p.tagEnd - p.tagBegin);
    if (oldTag == newTag) {
        return op;
    }
    op.ok = true;
    op.from = p.tagBegin;
    op.to = p.tagEnd;
    op.ins = newTag;
    op.caretAfter = ShiftOffset(pos, op.from, op.to, newTag.size());
    FinishOpSelection(&op, hasSel, selFrom, selTo);
    if (hasSel && !op.hasSelAfter) {
        op.caretAfter = ShiftOffset(selTo, op.from, op.to, newTag.size());
    }
    return op;
}

TagOp ComputeQuote(const std::wstring& src, size_t pos, bool hasSel, size_t selFrom, size_t selTo) {
    TagOp op;
    const size_t ls = LineStartAt(src, pos);
    const mdv::LinePrefix p = mdv::ScanLinePrefix(src, ls);
    if (p.quoteEnd > p.indentEnd) {
        size_t gt = std::wstring::npos;
        for (size_t i = p.indentEnd; i < p.quoteEnd; ++i) {
            if (src[i] == L'>') {
                gt = i;
            }
        }
        if (gt == std::wstring::npos) {
            return op;
        }
        size_t delTo = gt + 1;
        if (delTo < p.quoteEnd && src[delTo] == L' ') {
            ++delTo;
        }
        op.ok = true;
        op.from = gt;
        op.to = delTo;
        op.ins.clear();
    } else {
        op.ok = true;
        op.from = ls;
        op.to = ls;
        op.ins = L"> ";
    }
    op.caretAfter = ShiftOffset(pos, op.from, op.to, op.ins.size());
    FinishOpSelection(&op, hasSel, selFrom, selTo);
    if (hasSel && !op.hasSelAfter) {
        op.caretAfter = ShiftOffset(selTo, op.from, op.to, op.ins.size());
    }
    return op;
}

TagOp ComputeCodeFence(const std::wstring& src, size_t pos, bool hasSel, size_t selFrom,
                       size_t selTo) {
    TagOp op;
    const size_t ls = LineStartAt(src, pos);
    const size_t le = LineEndAt(src, ls);
    mdv::SourceRange span;
    bool isFenceBlock = false;
    wchar_t fch = 0;
    int fcnt = 0;
    if (mdv::FindSourceBlockSpan(src, pos, &span)) {
        const size_t openEnd = LineEndAt(src, span.begin);
        const std::wstring openLine = src.substr(span.begin, openEnd - span.begin);
        if (ParseFenceText(openLine, &fch, &fcnt)) {
            isFenceBlock = true;
        }
    }
    if (isFenceBlock) {
        const size_t openEnd = LineEndAt(src, span.begin);
        const size_t codeStart =
            (openEnd < src.size() && src[openEnd] == L'\n') ? openEnd + 1 : openEnd;
        size_t lastLineStart = span.begin;
        if (span.end > span.begin) {
            const size_t nl = src.rfind(L'\n', span.end - 1);
            if (nl != std::wstring::npos && nl >= span.begin) {
                lastLineStart = nl + 1;
            }
        }
        bool closeValid = false;
        if (lastLineStart > span.begin && lastLineStart <= span.end) {
            const std::wstring lastLine = src.substr(lastLineStart, span.end - lastLineStart);
            closeValid = IsCloseFenceText(lastLine, fch);
        }
        size_t contentEnd = span.end;
        if (closeValid) {
            contentEnd = lastLineStart > codeStart ? lastLineStart - 1 : codeStart;
        }
        if (contentEnd < codeStart) {
            contentEnd = codeStart;
        }
        const std::wstring newText = src.substr(codeStart, contentEnd - codeStart);
        op.ok = true;
        op.from = span.begin;
        op.to = span.end;
        op.ins = newText;
        auto mapPos = [&](size_t o) -> size_t {
            if (o <= op.from) return o;
            if (o <= codeStart) return op.from;
            if (closeValid && o >= lastLineStart) return op.from + newText.size();
            size_t rel = o - codeStart;
            if (rel > newText.size()) rel = newText.size();
            return op.from + rel;
        };
        op.caretAfter = mapPos(pos);
        if (hasSel) {
            const size_t a = mapPos(selFrom);
            const size_t b = mapPos(selTo);
            if (b > a) {
                op.hasSelAfter = true;
                op.selFromAfter = a;
                op.selToAfter = b;
            }
        }
        return op;
    }
    if (hasSel) {
        const size_t blockFrom = LineStartAt(src, selFrom);
        const size_t endPos = (selTo > selFrom) ? selTo - 1 : selTo;
        const size_t blockTo = LineEndAt(src, LineStartAt(src, endPos));
        const std::wstring inner = src.substr(blockFrom, blockTo - blockFrom);
        op.ok = true;
        op.from = blockFrom;
        op.to = blockTo;
        op.ins = L"```\n" + inner + L"\n```";
        op.hasSelAfter = true;
        op.selFromAfter = selFrom + 4;
        op.selToAfter = selTo + 4;
        op.caretAfter = op.selToAfter;
        return op;
    }
    bool blank = true;
    for (size_t i = ls; i < le; ++i) {
        if (src[i] != L' ' && src[i] != L'\t') {
            blank = false;
            break;
        }
    }
    if (blank) {
        op.ok = true;
        op.from = ls;
        op.to = le;
        op.ins = L"```\n\n```";
        op.caretAfter = ls + 4;
        return op;
    }
    if (!mdv::FindSourceBlockSpan(src, pos, &span)) {
        span.begin = ls;
        span.end = le;
    }
    const std::wstring inner = src.substr(span.begin, span.end - span.begin);
    op.ok = true;
    op.from = span.begin;
    op.to = span.end;
    op.ins = L"```\n" + inner + L"\n```";
    op.caretAfter = std::max(op.from, pos + 4);
    return op;
}

TagOp ComputeRule(const std::wstring& src, size_t pos, bool hasSel, size_t selFrom, size_t selTo) {
    TagOp op;
    const size_t ls = LineStartAt(src, pos);
    const size_t le = LineEndAt(src, ls);
    const mdv::LinePrefix p = mdv::ScanLinePrefix(src, ls);
    if (p.kind == mdv::LineTagKind::Rule) {
        op.ok = true;
        op.from = ls;
        op.to = le;
        op.ins.clear();
        op.caretAfter = ShiftOffset(pos, ls, le, 0);
        FinishOpSelection(&op, hasSel, selFrom, selTo);
        if (hasSel && !op.hasSelAfter) {
            op.caretAfter = ShiftOffset(selTo, ls, le, 0);
        }
        return op;
    }
    bool blank = true;
    for (size_t i = ls; i < le; ++i) {
        if (src[i] != L' ' && src[i] != L'\t') {
            blank = false;
            break;
        }
    }
    if (blank) {
        op.ok = true;
        op.from = ls;
        op.to = le;
        op.ins = L"---";
        op.caretAfter = ls + 3;
        return op;
    }
    op.ok = true;
    op.from = ls;
    op.to = ls;
    const bool needLead = (ls > 0 && src[ls - 1] == L'\n' &&
                           (ls < 2 || src[ls - 2] != L'\n'));
    op.ins = needLead ? L"\n---\n\n" : L"---\n\n";
    op.caretAfter = ShiftOffset(pos, ls, ls, op.ins.size());
    FinishOpSelection(&op, hasSel, selFrom, selTo);
    return op;
}

// ---- 渲染视图标签命令 ----

bool TryCancelInline(HWND hwnd, const mdv::Block& b, TagCmd cmd, size_t from, size_t to,
                     bool hasSel, size_t pos) {
    std::vector<mdv::InlineStyle> want;
    switch (cmd) {
    case TagCmd::Bold:
        want = {mdv::InlineStyle::Bold, mdv::InlineStyle::BoldItalic};
        break;
    case TagCmd::Italic:
        want = {mdv::InlineStyle::Italic, mdv::InlineStyle::BoldItalic};
        break;
    case TagCmd::Strike:
        want = {mdv::InlineStyle::Strike};
        break;
    case TagCmd::InlineCode:
        want = {mdv::InlineStyle::Code};
        break;
    default:
        return false;
    }
    const mdv::InlineSpan* hit = nullptr;
    size_t hb = 0;
    size_t he = 0;
    for (const auto& sp : b.spans) {
        bool okStyle = false;
        for (auto s : want) {
            if (sp.style == s) {
                okStyle = true;
            }
        }
        if (!okStyle) {
            continue;
        }
        size_t sb = 0;
        size_t se = 0;
        if (!SpanSourceRange(b, sp, &sb, &se)) {
            continue;
        }
        const bool match = hasSel ? (sb == from && se == to) : (pos >= sb && pos <= se);
        if (!match) {
            continue;
        }
        if (!hit || (se - sb) <= (he - hb)) {
            hit = &sp;
            hb = sb;
            he = se;
        }
    }
    if (!hit) {
        return false;
    }
    const std::wstring& src = g_app.editSrc;
    const std::wstring content = src.substr(hb, he - hb);
    size_t removeL = 0;
    size_t removeR = 0;
    if (cmd == TagCmd::Bold || cmd == TagCmd::Italic) {
        if (hb == 0 || he >= src.size()) {
            return false;
        }
        const wchar_t ch = src[hb - 1];
        if (ch != L'*' && ch != L'_') {
            return false;
        }
        size_t leftRun = 0;
        for (size_t i = hb; i > 0 && src[i - 1] == ch; --i) {
            ++leftRun;
        }
        size_t rightRun = 0;
        for (size_t i = he; i < src.size() && src[i] == ch; ++i) {
            ++rightRun;
        }
        if (leftRun != rightRun) {
            return false;
        }
        if (cmd == TagCmd::Bold) {
            if (leftRun != 2 && leftRun != 3) {
                return false;
            }
            removeL = removeR = 2;
        } else {
            if (leftRun != 1 && leftRun != 3) {
                return false;
            }
            removeL = removeR = 1;
        }
    } else if (cmd == TagCmd::Strike) {
        if (hb < 2 || he + 2 > src.size()) {
            return false;
        }
        if (src.compare(hb - 2, 2, L"~~") != 0 || src.compare(he, 2, L"~~") != 0) {
            return false;
        }
        removeL = removeR = 2;
    } else if (cmd == TagCmd::InlineCode) {
        if (hb == 0) {
            return false;
        }
        size_t leftRun = 0;
        while (leftRun < hb && src[hb - 1 - leftRun] == L'`') {
            ++leftRun;
        }
        size_t rightRun = 0;
        while (he + rightRun < src.size() && src[he + rightRun] == L'`') {
            ++rightRun;
        }
        if (leftRun == 0 || leftRun != rightRun) {
            return false;
        }
        removeL = removeR = leftRun;
    }
    if ((removeL == 0 && removeR == 0) || hb < removeL || he + removeR > src.size()) {
        return false;
    }
    const size_t rf = hb - removeL;
    const size_t rt = he + removeR;
    if (hasSel) {
        CommitEditSel(hwnd, rf, rt, content, rf, rf + content.size());
    } else {
        size_t c = pos;
        if (c < hb) c = hb;
        if (c > he) c = he;
        CommitEditCaret(hwnd, rf, rt, content, rf + (c - hb));
    }
    return true;
}

void RunInlineTag(HWND hwnd, TagCmd cmd) {
    if (g_app.editMode || !g_app.hasDoc || !g_app.caretOn) {
        return;
    }
    size_t from = 0;
    size_t to = 0;
    bool hasSel = false;
    if (!CurrentSrcSelectionOrCaret(&from, &to, &hasSel)) {
        return;
    }
    const size_t n = g_app.editSrc.size();
    from = std::min(from, n);
    to = std::min(std::max(to, from), n);
    const size_t pos = hasSel ? from : std::min(g_app.caretSrc, n);
    const mdv::Block* b = FindDocBlockAt(pos);
    if (!b) {
        return;
    }
    if (hasSel && FindDocBlockAt(to > from ? to - 1 : to) != b) {
        return;
    }
    bool inCode = false;
    for (const auto& sp : b->spans) {
        if (sp.style != mdv::InlineStyle::Code) {
            continue;
        }
        size_t sb = 0;
        size_t se = 0;
        if (!SpanSourceRange(*b, sp, &sb, &se)) {
            continue;
        }
        if (hasSel ? (from >= sb && to <= se) : (pos >= sb && pos <= se)) {
            inCode = true;
            break;
        }
    }
    if (inCode && cmd != TagCmd::InlineCode) {
        return;
    }
    if (TryCancelInline(hwnd, *b, cmd, from, to, hasSel, pos)) {
        return;
    }
    std::wstring open;
    std::wstring close;
    switch (cmd) {
    case TagCmd::Bold: open = L"**"; close = L"**"; break;
    case TagCmd::Italic: open = L"*"; close = L"*"; break;
    case TagCmd::Strike: open = L"~~"; close = L"~~"; break;
    case TagCmd::InlineCode: open = L"`"; close = L"`"; break;
    default: return;
    }
    if (hasSel) {
        const std::wstring T = g_app.editSrc.substr(from, to - from);
        const std::wstring ins = open + T + close;
        const size_t selFrom = from + open.size();
        const size_t selTo = selFrom + T.size();
        CommitEditSel(hwnd, from, to, ins, selFrom, selTo);
    } else {
        CommitEditCaret(hwnd, from, to, open + close, from + open.size());
    }
}

bool SelectSourceRange(HWND hwnd, size_t from, size_t to) {
    g_app.caretOn = true;
    g_app.caretSrc = to;
    g_app.sel.Clear();
    RebuildLayout(hwnd);
    mdv::TextPos a{};
    mdv::TextPos b{};
    if (!g_app.lay.valid || !CaretFromSrc(g_app.lay, from, &a) || !CaretFromSrc(g_app.lay, to, &b) ||
        a == b) {
        ResetCaretBlink(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return false;
    }
    g_app.sel.active = true;
    g_app.sel.anchor = a;
    g_app.sel.focus = b;
    ResetCaretBlink(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

void RunLinkOrImage(HWND hwnd, bool image) {
    if (g_app.editMode || !g_app.hasDoc || !g_app.caretOn) {
        return;
    }
    size_t from = 0;
    size_t to = 0;
    bool hasSel = false;
    if (!CurrentSrcSelectionOrCaret(&from, &to, &hasSel)) {
        return;
    }
    const size_t n = g_app.editSrc.size();
    from = std::min(from, n);
    to = std::min(std::max(to, from), n);
    const size_t pos = hasSel ? from : std::min(g_app.caretSrc, n);
    const mdv::Block* b = FindDocBlockAt(pos);
    if (!b) {
        return;
    }
    if (hasSel && FindDocBlockAt(to > from ? to - 1 : to) != b) {
        return;
    }
    for (const auto& sp : b->spans) {
        if (sp.style != mdv::InlineStyle::Code) {
            continue;
        }
        size_t sb = 0;
        size_t se = 0;
        if (!SpanSourceRange(*b, sp, &sb, &se)) {
            continue;
        }
        if (hasSel ? (from >= sb && to <= se) : (pos >= sb && pos <= se)) {
            return;
        }
    }
    const mdv::InlineStyle want = image ? mdv::InlineStyle::Image : mdv::InlineStyle::Link;
    for (const auto& sp : b->spans) {
        if (sp.style != want) {
            continue;
        }
        size_t sb = 0;
        size_t se = 0;
        if (!SpanSourceRange(*b, sp, &sb, &se)) {
            continue;
        }
        const bool cover = hasSel ? (sb <= from && to <= se) : (pos >= sb && pos <= se);
        if (!cover) {
            continue;
        }
        const size_t idx = g_app.editSrc.find(L"](", se);
        if (idx == std::wstring::npos) {
            break;
        }
        const size_t urlFrom = idx + 2;
        const size_t urlTo = g_app.editSrc.find(L')', urlFrom);
        if (urlTo == std::wstring::npos) {
            break;
        }
        if (SelectSourceRange(hwnd, urlFrom, urlTo)) {
            return;
        }
        SelectSourceRange(hwnd, sb, se);
        return;
    }
    const std::wstring open = image ? L"![" : L"[";
    if (hasSel) {
        const std::wstring T = g_app.editSrc.substr(from, to - from);
        const std::wstring ins = open + T + L"](地址)";
        const size_t urlFrom = from + open.size() + T.size() + 2;
        const size_t urlTo = urlFrom + 2;
        CommitEditSel(hwnd, from, to, ins, urlFrom, urlTo);
        if (!g_app.sel.HasText()) {
            SelectSourceRange(hwnd, from + open.size(), from + open.size() + T.size());
        }
    } else {
        const std::wstring word = image ? L"图片描述" : L"链接文字";
        const std::wstring ins = open + word + L"](地址)";
        const size_t wordFrom = from + open.size();
        CommitEditSel(hwnd, from, from, ins, wordFrom, wordFrom + word.size());
    }
}

void RunBlockCommand(HWND hwnd, TagCmd cmd) {
    if (g_app.editMode || !g_app.hasDoc) {
        return;
    }
    // 分割线块不可编辑：用点击落下的折叠选区表示“当前行是分割线”
    bool ruleLine = false;
    if (!g_app.caretOn && !g_app.sel.HasText() && g_app.sel.active && g_app.lay.valid &&
        g_app.sel.anchor.block < g_app.lay.blocks.size() &&
        g_app.lay.blocks[g_app.sel.anchor.block].type == mdv::BlockType::Rule) {
        ruleLine = true;
    }
    size_t from = 0;
    size_t to = 0;
    bool hasSel = false;
    if (ruleLine) {
        from = to = g_app.lay.blocks[g_app.sel.anchor.block].srcBegin;
    } else if (!CurrentSrcSelectionOrCaret(&from, &to, &hasSel)) {
        return;
    }
    const size_t n = g_app.editSrc.size();
    from = std::min(from, n);
    to = std::min(std::max(to, from), n);
    const size_t pos = (hasSel || ruleLine) ? from : std::min(g_app.caretSrc, n);
    const mdv::Block* b = FindDocBlockAt(pos);
    if (b) {
        if (b->type == mdv::BlockType::CodeBlock && cmd != TagCmd::CodeBlock) {
            return;
        }
        if (b->type == mdv::BlockType::Table) {
            return;
        }
    } else if (!ruleLine && !LineIsBlankAt(g_app.editSrc, pos)) {
        return;
    }
    TagOp op;
    switch (cmd) {
    case TagCmd::H1:
    case TagCmd::H2:
    case TagCmd::H3:
    case TagCmd::Unordered:
    case TagCmd::Ordered:
    case TagCmd::Task:
        op = ComputeBlockTag(g_app.editSrc, pos, cmd, hasSel, from, to);
        break;
    case TagCmd::Quote:
        op = ComputeQuote(g_app.editSrc, pos, hasSel, from, to);
        break;
    case TagCmd::CodeBlock:
        op = ComputeCodeFence(g_app.editSrc, pos, hasSel, from, to);
        break;
    case TagCmd::Rule:
        op = ComputeRule(g_app.editSrc, pos, hasSel, from, to);
        break;
    default:
        return;
    }
    if (!op.ok) {
        return;
    }
    if (op.hasSelAfter && op.selToAfter > op.selFromAfter) {
        CommitEditSel(hwnd, op.from, op.to, op.ins, op.selFromAfter, op.selToAfter);
    } else {
        CommitEditCaret(hwnd, op.from, op.to, op.ins, op.caretAfter);
    }
}

void RunTagCommand(HWND hwnd, TagCmd cmd) {
    switch (cmd) {
    case TagCmd::Bold:
    case TagCmd::Italic:
    case TagCmd::Strike:
    case TagCmd::InlineCode:
        RunInlineTag(hwnd, cmd);
        break;
    case TagCmd::Link:
        RunLinkOrImage(hwnd, false);
        break;
    case TagCmd::Image:
        RunLinkOrImage(hwnd, true);
        break;
    default:
        RunBlockCommand(hwnd, cmd);
        break;
    }
}

// ---- 源码模式的标签命令 ----

void SourceInlineCommand(TagCmd cmd) {
    HWND edit = g_app.edit;
    if (!edit) {
        return;
    }
    LONG from = 0;
    LONG to = 0;
    mdv::EditGetSelection(edit, &from, &to);
    // RichEdit 的内部字符位置每个换行只算 1 个字符，与 LF 文本一一对应
    const std::wstring all = ToLf(mdv::GetEditText(edit));
    const LONG n = static_cast<LONG>(all.size());
    from = std::max(0L, std::min(from, n));
    to = std::max(from, std::min(to, n));
    const bool hasSel = to > from;
    const std::wstring T = hasSel ? all.substr(static_cast<size_t>(from),
                                              static_cast<size_t>(to - from))
                                  : std::wstring();
    std::wstring open;
    std::wstring close;
    wchar_t markChar = 0;
    size_t markLen = 0;
    switch (cmd) {
    case TagCmd::Bold: open = L"**"; close = L"**"; markChar = L'*'; markLen = 2; break;
    case TagCmd::Italic: open = L"*"; close = L"*"; markChar = L'*'; markLen = 1; break;
    case TagCmd::Strike: open = L"~~"; close = L"~~"; markChar = L'~'; markLen = 2; break;
    case TagCmd::InlineCode: open = L"`"; close = L"`"; markChar = L'`'; markLen = 1; break;
    default: return;
    }
    if (hasSel) {
        bool cancelled = false;
        if (markChar == L'`') {
            size_t lr = 0;
            size_t rr = 0;
            while (from - static_cast<LONG>(lr) - 1 >= 0 &&
                   all[static_cast<size_t>(from - static_cast<LONG>(lr) - 1)] == L'`') {
                ++lr;
            }
            while (static_cast<size_t>(to) + rr < all.size() && all[static_cast<size_t>(to) + rr] == L'`') {
                ++rr;
            }
            if (lr > 0 && lr == rr) {
                const LONG rf = from - static_cast<LONG>(lr);
                const LONG rt = to + static_cast<LONG>(rr);
                mdv::EditReplaceRange(edit, rf, rt, ApplyNewline(T, NewlineStyle::Crlf), rf,
                                      rf + static_cast<LONG>(T.size()));
                cancelled = true;
            }
        } else if (from > 0 && static_cast<size_t>(to) < all.size()) {
            const wchar_t leftCh = all[static_cast<size_t>(from - 1)];
            const wchar_t rightCh = all[static_cast<size_t>(to)];
            if (leftCh == rightCh && leftCh == markChar) {
                size_t lr = 0;
                size_t rr = 0;
                while (from - static_cast<LONG>(lr) - 1 >= 0 &&
                       all[static_cast<size_t>(from - static_cast<LONG>(lr) - 1)] == markChar) {
                    ++lr;
                }
                while (static_cast<size_t>(to) + rr < all.size() &&
                       all[static_cast<size_t>(to) + rr] == markChar) {
                    ++rr;
                }
                const bool lenOk = (lr == rr) &&
                                   ((lr == markLen) || (markChar == L'*' && lr == 3));
                if (lenOk) {
                    const LONG rf = from - static_cast<LONG>(markLen);
                    const LONG rt = to + static_cast<LONG>(markLen);
                    mdv::EditReplaceRange(edit, rf, rt, ApplyNewline(T, NewlineStyle::Crlf), rf,
                                          rf + static_cast<LONG>(T.size()));
                    cancelled = true;
                }
            }
        }
        if (cancelled) {
            return;
        }
        const std::wstring ins = open + T + close;
        const LONG selFrom = from + static_cast<LONG>(open.size());
        mdv::EditReplaceRange(edit, from, to, ApplyNewline(ins, NewlineStyle::Crlf), selFrom,
                              selFrom + static_cast<LONG>(T.size()));
    } else {
        const std::wstring ins = open + close;
        const LONG caret = to + static_cast<LONG>(open.size());
        mdv::EditReplaceSel(edit, ins, caret, caret);
    }
}

void SourceLinkImage(bool image) {
    HWND edit = g_app.edit;
    if (!edit) {
        return;
    }
    LONG from = 0;
    LONG to = 0;
    mdv::EditGetSelection(edit, &from, &to);
    // 与 SourceInlineCommand 相同：选区位置按 LF 字符计数
    const std::wstring all = ToLf(mdv::GetEditText(edit));
    const LONG n = static_cast<LONG>(all.size());
    from = std::max(0L, std::min(from, n));
    to = std::max(from, std::min(to, n));
    const bool hasSel = to > from;
    const std::wstring open = image ? L"![" : L"[";
    if (hasSel) {
        const std::wstring T = all.substr(static_cast<size_t>(from), static_cast<size_t>(to - from));
        const wchar_t first = image ? L'!' : L'[';
        const size_t idx = T.find(L"](");
        if (!T.empty() && T[0] == first && idx != std::wstring::npos) {
            const LONG urlFrom = from + static_cast<LONG>(idx) + 2;
            const size_t rp = all.find(L')', static_cast<size_t>(urlFrom));
            if (rp != std::wstring::npos) {
                mdv::EditSelectRange(edit, urlFrom, static_cast<LONG>(rp));
                return;
            }
        }
        const std::wstring ins = open + T + L"](地址)";
        const LONG urlFrom = from + static_cast<LONG>(open.size() + T.size()) + 2;
        mdv::EditReplaceRange(edit, from, to, ApplyNewline(ins, NewlineStyle::Crlf), urlFrom,
                              urlFrom + 2);
        return;
    }
    const std::wstring word = image ? L"图片描述" : L"链接文字";
    const std::wstring ins = open + word + L"](地址)";
    const LONG wordFrom = to + static_cast<LONG>(open.size());
    mdv::EditReplaceSel(edit, ins, wordFrom, wordFrom + static_cast<LONG>(word.size()));
}

void SourceBlockCommand(TagCmd cmd) {
    HWND edit = g_app.edit;
    if (!edit) {
        return;
    }
    // RichEdit 选区位置按内部字符计，每个换行 1 个字符，直接对应 LF 文本偏移
    const std::wstring lf = ToLf(mdv::GetEditText(edit));
    const LONG n = static_cast<LONG>(lf.size());
    LONG selFrom = 0;
    LONG selTo = 0;
    mdv::EditGetSelection(edit, &selFrom, &selTo);
    selFrom = std::max(0L, std::min(selFrom, n));
    selTo = std::max(selFrom, std::min(selTo, n));
    const bool hasSel = selTo > selFrom;
    const size_t lfFrom = static_cast<size_t>(selFrom);
    const size_t lfTo = static_cast<size_t>(selTo);
    const size_t lfPos = hasSel ? lfFrom : lfTo;
    TagOp op;
    switch (cmd) {
    case TagCmd::H1:
    case TagCmd::H2:
    case TagCmd::H3:
    case TagCmd::Unordered:
    case TagCmd::Ordered:
    case TagCmd::Task:
        op = ComputeBlockTag(lf, lfPos, cmd, hasSel, lfFrom, lfTo);
        break;
    case TagCmd::Quote:
        op = ComputeQuote(lf, lfPos, hasSel, lfFrom, lfTo);
        break;
    case TagCmd::CodeBlock:
        op = ComputeCodeFence(lf, lfPos, hasSel, lfFrom, lfTo);
        break;
    case TagCmd::Rule:
        op = ComputeRule(lf, lfPos, hasSel, lfFrom, lfTo);
        break;
    default:
        return;
    }
    if (!op.ok) {
        return;
    }
    const std::wstring insRc = ApplyNewline(op.ins, NewlineStyle::Crlf);
    LONG selMin = -1;
    LONG selMax = -1;
    if (op.hasSelAfter && op.selToAfter > op.selFromAfter) {
        selMin = static_cast<LONG>(op.selFromAfter);
        selMax = static_cast<LONG>(op.selToAfter);
    } else {
        selMin = selMax = static_cast<LONG>(op.caretAfter);
    }
    mdv::EditReplaceRange(edit, static_cast<LONG>(op.from), static_cast<LONG>(op.to), insRc,
                          selMin, selMax);
}

void RunTagCommandSource(HWND hwnd, TagCmd cmd) {
    (void)hwnd;
    if (!g_app.editMode || !g_app.edit) {
        return;
    }
    switch (cmd) {
    case TagCmd::Bold:
    case TagCmd::Italic:
    case TagCmd::Strike:
    case TagCmd::InlineCode:
        SourceInlineCommand(cmd);
        break;
    case TagCmd::Link:
        SourceLinkImage(false);
        break;
    case TagCmd::Image:
        SourceLinkImage(true);
        break;
    default:
        SourceBlockCommand(cmd);
        break;
    }
}

// ---- 右键标签菜单 ----

bool TagCmdFromId(int id, TagCmd* cmd) {
    switch (id) {
    case kTagBold: *cmd = TagCmd::Bold; return true;
    case kTagItalic: *cmd = TagCmd::Italic; return true;
    case kTagStrike: *cmd = TagCmd::Strike; return true;
    case kTagInlineCode: *cmd = TagCmd::InlineCode; return true;
    case kTagLink: *cmd = TagCmd::Link; return true;
    case kTagImage: *cmd = TagCmd::Image; return true;
    case kTagH1: *cmd = TagCmd::H1; return true;
    case kTagH2: *cmd = TagCmd::H2; return true;
    case kTagH3: *cmd = TagCmd::H3; return true;
    case kTagUnordered: *cmd = TagCmd::Unordered; return true;
    case kTagOrdered: *cmd = TagCmd::Ordered; return true;
    case kTagTask: *cmd = TagCmd::Task; return true;
    case kTagQuote: *cmd = TagCmd::Quote; return true;
    case kTagCodeBlock: *cmd = TagCmd::CodeBlock; return true;
    case kTagRule: *cmd = TagCmd::Rule; return true;
    default: return false;
    }
}

bool SpanCoversRange(const mdv::Block& b, mdv::InlineStyle style, bool hasSel, size_t from,
                     size_t to, size_t pos) {
    for (const auto& sp : b.spans) {
        if (sp.style != style) {
            continue;
        }
        size_t sb = 0;
        size_t se = 0;
        if (!SpanSourceRange(b, sp, &sb, &se)) {
            continue;
        }
        if (hasSel ? (from >= sb && to <= se) : (pos >= sb && pos <= se)) {
            return true;
        }
    }
    return false;
}

std::vector<mdv::MenuEntry> BuildTagMenuEntries(bool sourceMode) {
    std::vector<mdv::MenuEntry> e;
    bool editing = false;
    bool selSingle = true;
    bool inCode = false;
    bool blockOk = false;
    bool codeOk = false;
    bool ruleLine = false;
    if (sourceMode) {
        editing = g_app.edit != nullptr;
        blockOk = editing;
        codeOk = editing;
    } else if (g_app.hasDoc && g_app.lay.valid) {
        size_t from = 0;
        size_t to = 0;
        bool hasSel = false;
        if (!g_app.caretOn && !g_app.sel.HasText() && g_app.sel.active &&
            g_app.sel.anchor.block < g_app.lay.blocks.size() &&
            g_app.lay.blocks[g_app.sel.anchor.block].type == mdv::BlockType::Rule) {
            ruleLine = true;
            from = to = g_app.lay.blocks[g_app.sel.anchor.block].srcBegin;
        }
        if (ruleLine || CurrentSrcSelectionOrCaret(&from, &to, &hasSel)) {
            const size_t n = g_app.editSrc.size();
            from = std::min(from, n);
            to = std::min(std::max(to, from), n);
            const size_t pos = (hasSel || ruleLine) ? from : std::min(g_app.caretSrc, n);
            const mdv::Block* b = FindDocBlockAt(pos);
            if (ruleLine) {
                editing = true;
                blockOk = true;
                codeOk = true;
            } else if (b) {
                editing = true;
                if (hasSel) {
                    const mdv::Block* eb = FindDocBlockAt(to > from ? to - 1 : to);
                    selSingle = (eb == b);
                }
                inCode = SpanCoversRange(*b, mdv::InlineStyle::Code, hasSel, from, to, pos);
                blockOk = (b->type != mdv::BlockType::CodeBlock &&
                           b->type != mdv::BlockType::Table);
                codeOk = true;
            } else if (!hasSel && LineIsBlankAt(g_app.editSrc, pos)) {
                editing = true;
                blockOk = true;
                codeOk = true;
            }
        }
    }
    const bool inlineOk = editing && selSingle && !ruleLine;
    auto add = [&](const wchar_t* text, UINT id, bool en) {
        e.push_back({text, L"", static_cast<int>(id), en, false});
    };
    auto sep = [&]() { e.push_back({L"", L"", 0, true, true}); };
    // 顶部：复制、粘贴，与下面的标签命令用分割线隔开
    const bool hasTextSel = sourceMode ? (g_app.edit && mdv::EditHasSelection(g_app.edit))
                                       : g_app.sel.HasText();
    const bool canPaste = IsClipboardFormatAvailable(CF_UNICODETEXT) != 0 &&
                          (sourceMode ? g_app.edit != nullptr
                                      : (g_app.caretOn || g_app.sel.HasText()));
    e.push_back({L"复制", L"Ctrl+C", static_cast<int>(kEditCopy), hasTextSel, false});
    e.push_back({L"粘贴", L"Ctrl+V", static_cast<int>(kEditPaste), canPaste, false});
    sep();
    add(L"加粗", kTagBold, inlineOk && !inCode);
    add(L"斜体", kTagItalic, inlineOk && !inCode);
    add(L"删除线", kTagStrike, inlineOk && !inCode);
    add(L"行内代码", kTagInlineCode, inlineOk);
    add(L"链接…", kTagLink, inlineOk && !inCode);
    add(L"图片…", kTagImage, inlineOk && !inCode);
    sep();
    add(L"标题 1", kTagH1, editing && blockOk);
    add(L"标题 2", kTagH2, editing && blockOk);
    add(L"标题 3", kTagH3, editing && blockOk);
    add(L"无序列表", kTagUnordered, editing && blockOk);
    add(L"有序列表", kTagOrdered, editing && blockOk);
    add(L"任务列表", kTagTask, editing && blockOk);
    add(L"引用", kTagQuote, editing && blockOk);
    add(L"代码块", kTagCodeBlock, editing && codeOk);
    add(L"分割线", kTagRule, editing && blockOk);
    return e;
}

void ShowTagMenu(HWND hwnd, int screenX, int screenY) {
    POINT pt{screenX, screenY};
    if (screenX == -1 && screenY == -1) {
        float w = 0.0f;
        float h = 0.0f;
        ClientSizeDip(hwnd, &w, &h);
        float dx = w * 0.5f;
        float dy = h * 0.3f;
        mdv::TextPos cpos{};
        if (g_app.caretOn && g_app.lay.valid && CaretFromSrc(g_app.lay, g_app.caretSrc, &cpos)) {
            const mdv::LayoutBlock& lb = g_app.lay.blocks[cpos.block];
            const float contentX = mdv::ContentOriginX(g_app.lay, g_app.bar, w);
            dx = contentX + lb.indent + lb.textX;
            dy = lb.y - g_app.scrollY;
            if (dy < mdv::metrics::kMenuBarHeight) {
                dy = mdv::metrics::kMenuBarHeight;
            }
        }
        const float scale = static_cast<float>(g_app.dpi) / 96.0f;
        pt.x = static_cast<LONG>(dx * scale);
        pt.y = static_cast<LONG>(dy * scale);
        ClientToScreen(hwnd, &pt);
    } else {
        POINT client = pt;
        ScreenToClient(hwnd, &client);
        const float scale = 96.0f / static_cast<float>(g_app.dpi);
        const float cx = static_cast<float>(client.x) * scale;
        const float cy = static_cast<float>(client.y) * scale;
        float w = 0.0f;
        float h = 0.0f;
        ClientSizeDip(hwnd, &w, &h);
        if (cy < mdv::metrics::kMenuBarHeight) {
            return;
        }
        if (cy >= h - mdv::metrics::kStatusHeight) {
            return;
        }
        if (g_app.hasDoc && g_app.lay.valid) {
            const float contentX = mdv::ContentOriginX(g_app.lay, g_app.bar, w);
            mdv::TextPos hit{};
            if (mdv::HitTestText(g_app.lay, contentX, g_app.scrollY, cx, cy, &hit)) {
                bool insideSel = false;
                if (g_app.sel.HasText()) {
                    mdv::TextPos a{};
                    mdv::TextPos b{};
                    g_app.sel.Normalized(&a, &b);
                    insideSel = !(hit < a) && !(b < hit);
                }
                if (!insideSel) {
                    g_app.sel.active = true;
                    g_app.sel.anchor = hit;
                    g_app.sel.focus = hit;
                    const mdv::LayoutBlock& lb = g_app.lay.blocks[hit.block];
                    if (lb.editable && !lb.plainToSrc.empty()) {
                        g_app.caretOn = true;
                        g_app.caretSrc = BoundaryToSrc(lb, hit.offset);
                    } else {
                        g_app.caretOn = false;
                    }
                    RebuildLayout(hwnd);
                    ResetCaretBlink(hwnd);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
        }
    }
    SetForegroundWindow(hwnd);
    const std::vector<mdv::MenuEntry> entries = BuildTagMenuEntries(false);
    const int cmd = mdv::ShowAppMenu(hwnd, g_app.gfx.dark, entries, pt);
    if (cmd != 0) {
        if (cmd == static_cast<int>(kEditCopy) || cmd == static_cast<int>(kEditPaste)) {
            RunMenuCommand(hwnd, static_cast<UINT>(cmd));
        } else {
            TagCmd tc;
            if (TagCmdFromId(cmd, &tc)) {
                RunTagCommand(hwnd, tc);
            }
        }
    }
    SetFocus(hwnd);
}

void ShowTagMenuEdit(HWND hwnd, int screenX, int screenY) {
    if (!g_app.editMode || !g_app.edit) {
        return;
    }
    POINT pt{};
    if (screenX == -1 && screenY == -1) {
        POINT c{};
        GetCaretPos(&c);
        ClientToScreen(g_app.edit, &c);
        pt = c;
    } else {
        pt.x = screenX;
        pt.y = screenY;
    }
    SetForegroundWindow(hwnd);
    const std::vector<mdv::MenuEntry> entries = BuildTagMenuEntries(true);
    const int cmd = mdv::ShowAppMenu(hwnd, g_app.gfx.dark, entries, pt);
    if (cmd != 0) {
        if (cmd == static_cast<int>(kEditCopy) || cmd == static_cast<int>(kEditPaste)) {
            RunMenuCommand(hwnd, static_cast<UINT>(cmd));
        } else {
            TagCmd tc;
            if (TagCmdFromId(cmd, &tc)) {
                RunTagCommandSource(hwnd, tc);
            }
        }
    }
    if (g_app.edit) {
        SetFocus(g_app.edit);
    }
}

// 命中链接，返回 url
bool LinkAt(HWND hwnd, float dipX, float dipY, std::wstring* url) {
    if (!g_app.lay.valid) {
        return false;
    }
    float w = 0.0f;
    float h = 0.0f;
    ClientSizeDip(hwnd, &w, &h);
    mdv::TextPos pos;
    float contentX = mdv::ContentOriginX(g_app.lay, g_app.bar, w);
    if (!mdv::HitTestText(g_app.lay, contentX, g_app.scrollY, dipX, dipY, &pos)) {
        return false;
    }
    if (pos.block >= g_app.lay.blocks.size()) {
        return false;
    }
    const mdv::LayoutBlock& lb = g_app.lay.blocks[pos.block];
    for (const auto& link : lb.links) {
        if (pos.offset >= link.begin && pos.offset <= link.end) {
            *url = link.url;
            return true;
        }
    }
    return false;
}

void OpenLink(const std::wstring& url) {
    if (url.rfind(L"http://", 0) == 0 || url.rfind(L"https://", 0) == 0 ||
        url.rfind(L"mailto:", 0) == 0) {
        bool ok = true;
        for (wchar_t ch : url) {
            if (ch < 0x20 || ch == L'"' || ch == L' ' || ch == L'\t') {
                ok = false;
                break;
            }
        }
        if (ok) {
            ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
    }
}

HRESULT EnsureTarget(HWND hwnd, bool* recreated) {
    *recreated = false;
    float w = 0.0f;
    float h = 0.0f;
    ClientSizeDip(hwnd, &w, &h);
    if (w < 1.0f || h < 1.0f) {
        return E_FAIL;
    }

    RECT rc{};
    GetClientRect(hwnd, &rc);
    UINT pixelW = static_cast<UINT>(rc.right);
    UINT pixelH = static_cast<UINT>(rc.bottom);

    mdv::Gfx& g = g_app.gfx;
    if (!g_app.rt) {
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
        props.pixelFormat =
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
        props.dpiX = static_cast<float>(g_app.dpi);
        props.dpiY = static_cast<float>(g_app.dpi);
        D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps =
            D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(pixelW, pixelH));

        HRESULT hr = g.d2d->CreateHwndRenderTarget(props, hwndProps, g_app.rt.Put());
        if (FAILED(hr)) {
            return hr;
        }
        g_app.rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        hr = g.CreateDeviceResources(g_app.rt.Get());
        if (FAILED(hr)) {
            return hr;
        }
        *recreated = true;
    } else {
        g_app.rt->SetDpi(static_cast<float>(g_app.dpi), static_cast<float>(g_app.dpi));
        g_app.rt->Resize(D2D1::SizeU(pixelW, pixelH));
        if (!g.bText) {   // 主题切换后会丢掉笔刷，需要重建
            HRESULT brushHr = g.CreateDeviceResources(g_app.rt.Get());
            if (FAILED(brushHr)) {
                return brushHr;
            }
        }
    }
    return S_OK;
}

void DrawFrame(HWND hwnd) {
    bool recreated = false;
    HRESULT hr = EnsureTarget(hwnd, &recreated);
    ID2D1HwndRenderTarget* rt = g_app.rt.Get();
    if (FAILED(hr) || !rt) {
        return;
    }
    if (recreated) {
        g_app.needLayout = true;
    }
    if (g_app.needLayout) {
        RebuildLayout(hwnd);
        g_app.needLayout = false;
    }

    D2D1_SIZE_F size = rt->GetSize();
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(g_app.gfx.dark ? 0x0D1117 : 0xFFFFFF));
    if (g_app.editMode) {
        // 编辑模式：正文区由 RichEdit 自己绘制，这里只画背景与状态栏
        g_app.needLayout = true;
    } else if (g_app.lay.valid) {
        bool showCaret = g_app.caretOn && g_app.caretShown && !g_app.sel.HasText() &&
                         GetFocus() == hwnd;
        mdv::TextPos cpos{};
        if (showCaret && !CaretFromSrc(g_app.lay, g_app.caretSrc, &cpos)) {
            showCaret = false;
        }
        mdv::RenderDocument(rt, g_app.lay, g_app.gfx, g_app.sel, g_app.bar, g_app.scrollY,
                            size.width, size.height, g_app.hoverCode, g_app.copiedCode,
                            showCaret, cpos.block, cpos.offset);
    } else if (g_app.hasDoc && g_app.path.empty()) {
        mdv::RenderEmptyState(rt, g_app.gfx, L"新建的空白文档（未保存）",
                              L"按 Ctrl+E 进入编辑，Ctrl+S 另存为文件", g_app.error);
    } else if (g_app.hasDoc) {
        mdv::RenderEmptyState(rt, g_app.gfx, L"这个文档是空的", L"按 Ctrl+O 打开其他文件",
                              g_app.error);
    } else {
        mdv::RenderEmptyState(rt, g_app.gfx, L"把 .md 文件拖进窗口",
                              L"或按 Ctrl+O 选择文件", g_app.error);
    }
    mdv::RenderMenuBar(rt, g_app.gfx, size.width, g_app.menuHover, g_app.menuOpen);
    const std::wstring statusPath =
        (g_app.hasDoc && g_app.path.empty()) ? std::wstring(L"未命名") : g_app.path;
    mdv::RenderStatusBar(rt, g_app.gfx, statusPath, g_app.charCount, g_app.hasDoc,
                         static_cast<int>(g_app.gfx.zoom * 100.0f + 0.5f),
                         WIDEN(MDVIEW_VERSION), size.width, size.height, g_app.statusHover,
                         g_app.doc.truncated);
    hr = rt->EndDraw();
    if (static_cast<unsigned long>(hr) ==
        static_cast<unsigned long>(D2DERR_RECREATE_TARGET)) {
        g_app.rt.Reset();
        g_app.gfx.DiscardDeviceResources();
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

// 系统是否在用深色主题（设置 → 个性化 → 颜色）
bool SystemDarkTheme() {
    DWORD value = 1;
    DWORD size = sizeof(value);
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                      KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
        if (RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, nullptr,
                             reinterpret_cast<BYTE*>(&value), &size) != ERROR_SUCCESS) {
            value = 1;
        }
        RegCloseKey(key);
    }
    return value == 0;
}

// 标题栏跟随主题（Win10 1809+ 的 DWMWA_USE_IMMERSIVE_DARK_MODE）
void ApplyTitleBarTheme(HWND hwnd) {
    typedef HRESULT(WINAPI * PFN_DwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);
    static PFN_DwmSetWindowAttribute pfn = []() {
        HMODULE mod = LoadLibraryW(L"dwmapi.dll");
        if (!mod) {
            return static_cast<PFN_DwmSetWindowAttribute>(nullptr);
        }
        FARPROC raw = GetProcAddress(mod, "DwmSetWindowAttribute");
        PFN_DwmSetWindowAttribute fn = nullptr;
        if (raw) {
            memcpy(&fn, &raw, sizeof(raw));
        }
        return fn;
    }();
    if (!pfn) {
        return;
    }
    BOOL dark = g_app.gfx.dark ? TRUE : FALSE;
    pfn(hwnd, 20, &dark, sizeof(dark));
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
}

// 设置主题：只改自身，不写系统设置
void ApplyTheme(HWND hwnd, bool dark) {
    if (g_app.gfx.dark == dark) {
        return;
    }
    g_app.gfx.dark = dark;
    g_app.gfx.DiscardDeviceResources();   // 笔刷颜色随主题重建
    mdv::ApplyEditTheme(g_app.edit, g_app.gfx.dark);
    ApplyTitleBarTheme(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void HandleMouseMove(HWND hwnd, LPARAM lp) {
    float x = 0.0f;
    float y = 0.0f;
    MouseToDip(hwnd, lp, &x, &y);
    float w = 0.0f;
    float h = 0.0f;
    ClientSizeDip(hwnd, &w, &h);

    const float contentH = ContentHeightDip(hwnd);

    const int mb = mdv::MenuBarHit(x, y);
    if (mb != g_app.menuHover) {
        g_app.menuHover = mb;
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    // 状态栏署名：可点，悬停变手型并加下划线
    const bool overSignature = mdv::StatusSignatureHit(g_app.gfx, w, h, x, y);
    if (overSignature != g_app.statusHover) {
        g_app.statusHover = overSignature;
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    if (g_app.bar.dragging) {
        float top = y - mdv::metrics::kMenuBarHeight - g_app.bar.dragGrab;
        g_app.scrollY = mdv::ScrollYFromThumb(g_app.bar, top, contentH, ScrollContentHeight());
        ClampScroll(hwnd);
        mdv::UpdateScrollbar(&g_app.bar, contentH, ScrollContentHeight(), g_app.scrollY);
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }

    if (g_app.draggingSelection && g_app.lay.valid) {
        float contentX = mdv::ContentOriginX(g_app.lay, g_app.bar, w);
        mdv::TextPos pos;
        if (mdv::HitTestText(g_app.lay, contentX, g_app.scrollY, x, y, &pos)) {
            g_app.sel.focus = pos;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return;
    }

    if (!g_app.trackingLeave) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd;
        if (TrackMouseEvent(&tme)) {
            g_app.trackingLeave = true;
        }
    }

    int copyIdx = mb < 0 ? CodeCopyHit(hwnd, x, y) : -1;

    bool overBar = mdv::ScrollbarHitTest(g_app.bar, x, w);
    bool wasHover = g_app.bar.hover;
    const float ry = y - mdv::metrics::kMenuBarHeight;
    g_app.bar.hover = mb < 0 && overBar && ry >= g_app.bar.thumbTop &&
                      ry <= g_app.bar.thumbTop + g_app.bar.thumbHeight;

    std::wstring url;
    bool overLink = mb < 0 && !overBar && g_app.lay.valid && LinkAt(hwnd, x, y, &url);

    CursorKind kind = CursorKind::Arrow;
    if (mb >= 0) {
        kind = CursorKind::Arrow;
    } else if (overSignature) {
        kind = CursorKind::Hand;
    } else if (overBar || copyIdx >= 0) {
        kind = (copyIdx >= 0) ? CursorKind::Hand : CursorKind::Arrow;
    } else if (overLink) {
        kind = CursorKind::Hand;
    } else if (g_app.lay.valid) {
        kind = CursorKind::IBeam;
    }
    g_app.cursor = kind;
    ApplyCursor();

    bool hoverChanged = wasHover != g_app.bar.hover || copyIdx != g_app.hoverCode;
    g_app.hoverCode = copyIdx;
    if (hoverChanged) {
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

WNDPROC g_editOldProc = nullptr;

// RichEdit 子类化：拖入文件与右键菜单转给主窗口处理
LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(wp);
        wchar_t path[MAX_PATH * 2] = L"";
        const UINT got = DragQueryFileW(drop, 0, path, static_cast<UINT>(std::size(path)));
        DragFinish(drop);
        HWND parent = GetParent(hwnd);
        if (got > 0 && path[0] != L'\0') {
            LoadPath(parent, path);
        }
        SetForegroundWindow(parent);
        return 0;
    }
    case WM_CONTEXTMENU:
        ShowTagMenuEdit(GetParent(hwnd), GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_APPS || (wp == VK_F10 && (GetKeyState(VK_SHIFT) & 0x8000))) {
            ShowTagMenuEdit(GetParent(hwnd), -1, -1);
            return 0;
        }
        break;
    case WM_SYSKEYDOWN: {
        int idx = -1;
        if (wp == 'F') idx = 0;
        else if (wp == 'E') idx = 1;
        else if (wp == 'T') idx = 2;
        else if (wp == 'H') idx = 3;
        if (idx >= 0 && (GetKeyState(VK_MENU) & 0x8000)) {
            PostMessageW(GetParent(hwnd), WM_SYSKEYDOWN, wp, lp);
            return 0;
        }
        break;
    }
    default:
        break;
    }
    return CallWindowProcW(g_editOldProc, hwnd, msg, wp, lp);
}

}  // namespace

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        HRESULT hr = mdv::CreateFactories(&g_app.gfx);
        if (SUCCEEDED(hr)) {
            hr = g_app.gfx.CreateTextFormats(1.0f);
        }
        if (FAILED(hr)) {
            MessageBoxW(hwnd, L"Direct2D / DirectWrite 初始化失败，请确认系统为 Windows 10 或 11。",
                        L"MDView", MB_ICONERROR | MB_OK);
            return -1;
        }
        g_app.dpi = GetWindowDpi(hwnd);
        g_app.gfx.dark = SystemDarkTheme();   // 启动时跟随系统
        ApplyTitleBarTheme(hwnd);
        DragAcceptFiles(hwnd, TRUE);
        g_app.edit = mdv::CreateEditControl(
            hwnd, reinterpret_cast<LPCREATESTRUCTW>(lp)->hInstance, kEditControlId);
        if (g_app.edit) {
            mdv::ApplyEditTheme(g_app.edit, g_app.gfx.dark);
            LONG_PTR oldProc = GetWindowLongPtrW(g_app.edit, GWLP_WNDPROC);
            memcpy(&g_editOldProc, &oldProc, sizeof(oldProc));
            LRESULT(CALLBACK * newProc)(HWND, UINT, WPARAM, LPARAM) = EditSubclassProc;
            LONG_PTR lpProc = 0;
            memcpy(&lpProc, &newProc, sizeof(lpProc));
            SetWindowLongPtrW(g_app.edit, GWLP_WNDPROC, lpProc);
            DragAcceptFiles(g_app.edit, TRUE);
        }
        UpdateTitle(hwnd);
        return 0;
    }

    case WM_SIZE:
        if (g_app.rt) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            g_app.rt->Resize(D2D1::SizeU(static_cast<UINT>(rc.right),
                                         static_cast<UINT>(rc.bottom)));
        }
        if (g_app.edit) {
            mdv::LayoutEditControl(g_app.edit, hwnd, g_app.dpi, mdv::metrics::kMenuBarHeight,
                                   mdv::metrics::kStatusHeight);
        }
        g_app.needLayout = true;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;

    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = reinterpret_cast<MINMAXINFO*>(lp);
        mmi->ptMinTrackSize.x = 640;
        mmi->ptMinTrackSize.y = 480;
        return 0;
    }

    case WM_DPICHANGED: {
        g_app.dpi = HIWORD(wp);
        RECT* suggested = reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        if (g_app.rt) {
            g_app.rt->SetDpi(static_cast<float>(g_app.dpi), static_cast<float>(g_app.dpi));
        }
        if (g_app.edit) {
            mdv::LayoutEditControl(g_app.edit, hwnd, g_app.dpi, mdv::metrics::kMenuBarHeight,
                                   mdv::metrics::kStatusHeight);
        }
        g_app.needLayout = true;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_SETTINGCHANGE:
        if (lp && wcscmp(reinterpret_cast<LPCWSTR>(lp), L"ImmersiveColorSet") == 0 &&
            g_app.themeFollow) {
            ApplyTheme(hwnd, SystemDarkTheme());
        }
        return 0;

    case WM_MOUSEWHEEL: {
        g_app.hoverCode = -1;   // 滚动后位置变了，重新命中
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        if (GetKeyState(VK_CONTROL) & 0x8000) {
            SetZoom(hwnd, g_app.gfx.zoom + (delta > 0 ? kZoomStep : -kZoomStep));
        } else {
            float line = 26.0f * g_app.gfx.zoom * 3.0f;
            ScrollBy(hwnd, -static_cast<float>(delta) / WHEEL_DELTA * line);
        }
        return 0;
    }

    case WM_LBUTTONDOWN: {
        float x = 0.0f;
        float y = 0.0f;
        MouseToDip(hwnd, lp, &x, &y);
        float w = 0.0f;
        float h = 0.0f;
        ClientSizeDip(hwnd, &w, &h);
        const float contentH = ContentHeightDip(hwnd);
        const float topY = mdv::metrics::kMenuBarHeight;

        const int mb = mdv::MenuBarHit(x, y);
        if (mb >= 0) {
            OpenMenuBarMenu(hwnd, mb);
            return 0;
        }
        if (y < topY) {
            return 0;
        }
        if (y >= topY + contentH) {
            // 状态栏：只有「by Mr lin」可点，打开仓库
            if (mdv::StatusSignatureHit(g_app.gfx, w, h, x, y)) {
                OpenLink(kRepoUrl);
            }
            return 0;
        }

        int copyIdx = CodeCopyHit(hwnd, x, y);
        if (copyIdx >= 0) {
            CopyCodeBlock(hwnd, copyIdx);
            return 0;
        }

        if (mdv::ScrollbarHitTest(g_app.bar, x, w)) {
            const float ry = y - topY;
            if (ry >= g_app.bar.thumbTop && ry <= g_app.bar.thumbTop + g_app.bar.thumbHeight) {
                g_app.bar.dragging = true;
                g_app.bar.dragGrab = ry - g_app.bar.thumbTop;
                SetCapture(hwnd);
            } else {
                float dir = (ry < g_app.bar.thumbTop) ? -1.0f : 1.0f;
                ScrollBy(hwnd, dir * contentH * 0.9f);
            }
            return 0;
        }

        if (g_app.lay.valid) {
            float contentX = mdv::ContentOriginX(g_app.lay, g_app.bar, w);
            mdv::TextPos pos;
            if (mdv::HitTestText(g_app.lay, contentX, g_app.scrollY, x, y, &pos)) {
                g_app.sel.active = true;
                g_app.sel.anchor = pos;
                g_app.sel.focus = pos;
                g_app.draggingSelection = true;
                SetCapture(hwnd);
                SetFocus(hwnd);
                // 点到可编辑的块（标题 / 段落 / 列表项 / 代码块）：放下编辑光标；表格只做选区
                const mdv::LayoutBlock& lb = g_app.lay.blocks[pos.block];
                if (lb.editable && !lb.plainToSrc.empty()) {
                    g_app.caretOn = true;
                    g_app.caretSrc = BoundaryToSrc(lb, pos.offset);
                } else {
                    g_app.caretOn = false;
                }
                RebuildLayout(hwnd);   // 光标移动后更新空行占位块
                ResetCaretBlink(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    }

    case WM_MOUSEMOVE:
        HandleMouseMove(hwnd, lp);
        return 0;

    case WM_LBUTTONUP: {
        if (g_app.bar.dragging) {
            g_app.bar.dragging = false;
            ReleaseCapture();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (g_app.draggingSelection) {
            g_app.draggingSelection = false;
            ReleaseCapture();
            float x = 0.0f;
            float y = 0.0f;
            MouseToDip(hwnd, lp, &x, &y);
            if (!g_app.sel.HasText() && (GetKeyState(VK_CONTROL) & 0x8000)) {
                std::wstring url;
                if (LinkAt(hwnd, x, y, &url)) {
                    OpenLink(url);
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            ApplyCursor();
            return TRUE;
        }
        break;

    case WM_MOUSELEAVE:
        g_app.trackingLeave = false;
        g_app.hoverCode = -1;
        g_app.bar.hover = false;
        g_app.statusHover = false;
        g_app.menuHover = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;

    case WM_TIMER:
        if (wp == kCaretTimer) {
            if (!g_app.caretOn) {
                KillTimer(hwnd, kCaretTimer);
                return 0;
            }
            g_app.caretShown = !g_app.caretShown;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (wp == kCopyFeedbackTimer) {
            KillTimer(hwnd, kCopyFeedbackTimer);
            g_app.copiedCode = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        break;

    case WM_COMMAND: {
        const WORD id = LOWORD(wp);
        const WORD code = HIWORD(wp);
        if (id == kEditControlId && code == EN_CHANGE) {
            // 用户在编辑区打字：取回文本、置未保存标记
            if (!g_app.syncingEdit && g_app.editMode) {
                PullTextFromEdit();
                ClearEditHistory();   // 源码区改过，渲染视图撤销历史作废
                RefreshDirty(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        switch (id) {
        case kCmdNew: NewDoc(hwnd); return 0;
        case kCmdOpen: OpenDialog(hwnd); return 0;
        case kCmdSave: Save(hwnd); return 0;
        case kCmdSaveAs: SaveAsDialog(hwnd); return 0;
        case kCmdToggleEdit: ToggleEditMode(hwnd); return 0;
        default: break;
        }
        break;
    }

    case WM_CONTEXTMENU:
        ShowTagMenu(hwnd, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;

    case WM_SYSKEYDOWN: {
        int idx = -1;
        if (wp == 'F') idx = 0;
        else if (wp == 'E') idx = 1;
        else if (wp == 'T') idx = 2;
        else if (wp == 'H') idx = 3;
        if (idx >= 0) {
            OpenMenuBarMenu(hwnd, idx);
            return 0;
        }
        break;
    }

    case WM_KEYDOWN: {
        if (wp == VK_APPS || (wp == VK_F10 && (GetKeyState(VK_SHIFT) & 0x8000))) {
            ShowTagMenu(hwnd, -1, -1);
            return 0;
        }
        if (g_app.editMode) {
            break;   // 编辑模式下正文按键交给 RichEdit，快捷键走加速键表
        }
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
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
        // 渲染视图编辑：退格 / 删除 / 回车分段 / 左右移光标
        if (!ctrl && g_app.caretOn && g_app.hasDoc) {
            switch (wp) {
            case VK_BACK: BackspaceRendered(hwnd); return 0;
            case VK_DELETE: DeleteRendered(hwnd); return 0;
            case VK_RETURN:
                if (GetKeyState(VK_SHIFT) & 0x8000) {
                    SoftBreakRendered(hwnd);   // Shift+Enter：段内换行
                } else {
                    EnterRendered(hwnd);
                }
                return 0;
            case VK_LEFT: MoveRenderedCaret(hwnd, -1); return 0;
            case VK_RIGHT: MoveRenderedCaret(hwnd, 1); return 0;
            default: break;
            }
        }
        float w = 0.0f;
        float h = 0.0f;
        ClientSizeDip(hwnd, &w, &h);
        switch (wp) {
        case VK_NEXT: ScrollBy(hwnd, h * 0.9f); return 0;
        case VK_PRIOR: ScrollBy(hwnd, -h * 0.9f); return 0;
        case VK_HOME: ScrollTo(hwnd, 0.0f); return 0;
        case VK_END: ScrollTo(hwnd, g_app.lay.totalHeight); return 0;
        case VK_DOWN: ScrollBy(hwnd, 40.0f); return 0;
        case VK_UP: ScrollBy(hwnd, -40.0f); return 0;
        default: break;
        }
        break;
    }

    case WM_CHAR: {
        if (g_app.editMode) {
            break;
        }
        if (!g_app.caretOn || !g_app.hasDoc) {
            break;
        }
        const wchar_t ch = static_cast<wchar_t>(wp);
        if (ch == L'\t') {
            InsertRenderedText(hwnd, L"    ");
            return 0;
        }
        if (ch >= 0x20 && ch != 0x7F) {
            InsertRenderedText(hwnd, std::wstring(1, ch));
            return 0;
        }
        break;
    }

    case WM_SETFOCUS:
        if (g_app.caretOn) {
            ResetCaretBlink(hwnd);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;

    case WM_KILLFOCUS:
        if (g_app.caretOn) {
            KillTimer(hwnd, kCaretTimer);
            g_app.caretShown = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(wp);
        UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        if (count > 0) {
            wchar_t path[MAX_PATH * 2] = L"";
            if (DragQueryFileW(drop, 0, path, static_cast<UINT>(std::size(path))) > 0) {
                LoadPath(hwnd, path);
            }
        }
        DragFinish(drop);
        SetForegroundWindow(hwnd);
        return 0;
    }

    case WM_COPYDATA: {
        const COPYDATASTRUCT* cds = reinterpret_cast<const COPYDATASTRUCT*>(lp);
        if (cds && cds->dwData == 1 && cds->lpData && cds->cbData >= sizeof(wchar_t) &&
            cds->cbData <= 32768) {
            size_t maxChars = cds->cbData / sizeof(wchar_t);
            std::wstring path(static_cast<const wchar_t*>(cds->lpData), maxChars);
            size_t nul = path.find(L'\0');
            if (nul != std::wstring::npos) {
                path.resize(nul);
            }
            if (!path.empty() && path.find(L"..") == std::wstring::npos) {
                LoadPath(hwnd, path);
            }
        }
        if (IsIconic(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        }
        SetForegroundWindow(hwnd);
        return TRUE;
    }

    case WM_CLOSE:
        if (!ConfirmDiscard(hwnd)) {
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        DrawFrame(hwnd);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_DESTROY:
        g_app.rt.Reset();
        g_app.gfx.DiscardDeviceResources();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    int argc0 = 0;
    LPWSTR* argv0 = CommandLineToArgvW(GetCommandLineW(), &argc0);
    if (argv0 && argc0 > 1 && wcscmp(argv0[1], L"--version") == 0) {
        std::wstring msg = std::wstring(L"MDView v") + WIDEN(MDVIEW_VERSION) + L"\nby Mr lin";
        MessageBoxW(nullptr, msg.c_str(), L"MDView", MB_OK | MB_ICONINFORMATION);
        LocalFree(argv0);
        return 0;
    }
    if (argv0) {
        LocalFree(argv0);
    }

    // 单实例：已有实例则把文件转发过去并退出
    HANDLE mutex = CreateMutexW(nullptr, TRUE, kMutexName);
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(kClassName, nullptr);
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (existing && argv && argc > 1) {
            COPYDATASTRUCT cds{};
            cds.dwData = 1;
            cds.cbData = static_cast<DWORD>((wcslen(argv[1]) + 1) * sizeof(wchar_t));
            cds.lpData = argv[1];
            SendMessageW(existing, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds));
        } else if (existing) {
            if (IsIconic(existing)) {
                ShowWindow(existing, SW_RESTORE);
            }
            SetForegroundWindow(existing);
        }
        if (argv) {
            LocalFree(argv);
        }
        return 0;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = wc.hIcon;
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) {
        return 1;
    }

    std::wstring title = std::wstring(L"MDView v") + WIDEN(MDVIEW_VERSION);
    HWND hwnd = CreateWindowExW(0, kClassName, title.c_str(), WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, 1200, 790, nullptr, nullptr, inst,
                                nullptr);
    if (!hwnd) {
        return 1;
    }

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        if (argc > 1) {
            LoadPath(hwnd, argv[1]);
        }
        LocalFree(argv);
    }

    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    // 加速键表：新建 / 打开 / 保存 / 另存为 / 切换编辑，编辑区有焦点时也生效
    ACCEL accels[] = {
        {FVIRTKEY | FCONTROL, 'N', kCmdNew},
        {FVIRTKEY | FCONTROL, 'O', kCmdOpen},
        {FVIRTKEY | FCONTROL, 'S', kCmdSave},
        {FVIRTKEY | FCONTROL | FSHIFT, 'S', kCmdSaveAs},
        {FVIRTKEY | FCONTROL, 'E', kCmdToggleEdit},
    };
    HACCEL hAccel = CreateAcceleratorTableW(accels, static_cast<int>(std::size(accels)));

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (hAccel && TranslateAcceleratorW(hwnd, hAccel, &msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (hAccel) {
        DestroyAcceleratorTable(hAccel);
    }
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return static_cast<int>(msg.wParam);
}
