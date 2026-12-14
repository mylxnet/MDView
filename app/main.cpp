// app/main.cpp
// 职责：程序入口、窗口、文件加载、滚动、缩放、选中复制、拖放、单实例。
// 作者：by Mr lin · 最后修改：2026-12-10

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <vector>
#include <string>

#include "com_ptr.h"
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

enum class CursorKind { Arrow, IBeam, Hand };

struct App {
    mdv::Gfx gfx;
    mdv::ComPtr<ID2D1HwndRenderTarget> rt;
    mdv::Document doc;
    mdv::LayoutDoc lay;
    mdv::Selection sel;
    mdv::Scrollbar bar;
    std::wstring path;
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

// 正文可视区高度（扣掉底部状态栏）
float ContentHeightDip(HWND hwnd) {
    float w = 0.0f;
    float h = 0.0f;
    ClientSizeDip(hwnd, &w, &h);
    return std::max(1.0f, h - mdv::metrics::kStatusHeight);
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

void ClampScroll(HWND hwnd) {
    float maxScroll = std::max(0.0f, g_app.lay.totalHeight - ContentHeightDip(hwnd));
    g_app.scrollY = std::min(maxScroll, std::max(0.0f, g_app.scrollY));
}

void ScrollTo(HWND hwnd, float y) {
    g_app.scrollY = y;
    ClampScroll(hwnd);
    mdv::UpdateScrollbar(&g_app.bar, ContentHeightDip(hwnd), g_app.lay.totalHeight,
                         g_app.scrollY);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void ScrollBy(HWND hwnd, float dy) {
    g_app.scrollY += dy;
    ClampScroll(hwnd);
    mdv::UpdateScrollbar(&g_app.bar, ContentHeightDip(hwnd), g_app.lay.totalHeight,
                         g_app.scrollY);
    InvalidateRect(hwnd, nullptr, FALSE);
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
    if (g_app.lay.totalHeight > contentH + 0.5f) {
        // 需要滚动条，重排以让出 13 px
        col = std::min(mdv::metrics::kColumnWidth,
                       std::max(320.0f, w - 48.0f - mdv::Scrollbar::kWidth));
        mdv::BuildLayout(g_app.doc, g_app.gfx, col, &g_app.lay);
    }
    ClampScroll(hwnd);
    mdv::UpdateScrollbar(&g_app.bar, contentH, g_app.lay.totalHeight, g_app.scrollY);
}

void UpdateTitle(HWND hwnd) {
    // 标题栏只显示应用名，文件名放在状态栏
    SetWindowTextW(hwnd, L"MDView");
}

bool LoadPath(HWND hwnd, const std::wstring& path) {
    std::wstring text;
    std::wstring err;
    if (!mdv::ReadTextFile(path, &text, &err)) {
        g_app.error = L"打开失败：" + err;
        InvalidateRect(hwnd, nullptr, FALSE);
        return false;
    }
    g_app.doc = mdv::ParseMarkdown(text);
    g_app.path = path;
    g_app.error.clear();
    g_app.scrollY = 0.0f;
    g_app.sel.Clear();
    g_app.needLayout = true;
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

void ToggleTheme(HWND hwnd);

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

// 右键菜单：打开 / 复制 / 全选
constexpr UINT kMenuOpen = 1;
constexpr UINT kMenuCopy = 2;
constexpr UINT kMenuSelectAll = 3;
constexpr UINT kMenuToggleTheme = 4;

void ShowContextMenu(HWND hwnd, int screenX, int screenY) {
    POINT pt{screenX, screenY};
    if (screenX == -1 && screenY == -1) {   // 键盘（Shift+F10 / 菜单键）触发
        RECT rc{};
        GetClientRect(hwnd, &rc);
        pt.x = (rc.left + rc.right) / 2;
        pt.y = (rc.top + rc.bottom) / 3;
        ClientToScreen(hwnd, &pt);
    }

    POINT client = pt;
    ScreenToClient(hwnd, &client);
    float scale = 96.0f / static_cast<float>(g_app.dpi);
    if (static_cast<float>(client.y) * scale >= ContentHeightDip(hwnd)) {
        return;   // 状态栏区域不弹菜单
    }

    // 自绘菜单：颜色跟应用主题走，不跟系统菜单样式
    const bool hasSel = g_app.sel.HasText();
    std::vector<mdv::MenuEntry> entries;
    entries.push_back({L"打开…", L"Ctrl+O", kMenuOpen, true, false});
    entries.push_back({L"", L"", 0, true, true});
    entries.push_back({L"复制", L"Ctrl+C", kMenuCopy, hasSel, false});
    entries.push_back({L"全选", L"Ctrl+A", kMenuSelectAll, true, false});
    entries.push_back({L"", L"", 0, true, true});
    entries.push_back({g_app.gfx.dark ? L"切换主题（浅色）" : L"切换主题（深色）", L"",
                       kMenuToggleTheme, true, false});

    SetForegroundWindow(hwnd);
    int cmd = mdv::ShowAppMenu(hwnd, g_app.gfx.dark, entries, pt);

    if (cmd == static_cast<int>(kMenuOpen)) {
        OpenDialog(hwnd);
    } else if (cmd == static_cast<int>(kMenuCopy)) {
        CopySelection(hwnd);
    } else if (cmd == static_cast<int>(kMenuSelectAll)) {
        SelectAll(hwnd);
    } else if (cmd == static_cast<int>(kMenuToggleTheme)) {
        ToggleTheme(hwnd);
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
        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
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
    if (g_app.lay.valid) {
        mdv::RenderDocument(rt, g_app.lay, g_app.gfx, g_app.sel, g_app.bar, g_app.scrollY,
                            size.width, size.height, g_app.hoverCode, g_app.copiedCode);
    } else {
        mdv::RenderEmptyState(rt, g_app.gfx, L"把 .md 文件拖进窗口",
                              L"或按 Ctrl+O 选择文件", g_app.error);
    }
    mdv::RenderStatusBar(rt, g_app.gfx, g_app.path, g_app.doc.charCount, g_app.lay.valid,
                         static_cast<int>(g_app.gfx.zoom * 100.0f + 0.5f),
                         WIDEN(MDVIEW_VERSION), size.width, size.height, g_app.statusHover);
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

// 切换主题：只切换自身，不写系统设置
void ToggleTheme(HWND hwnd) {
    g_app.gfx.dark = !g_app.gfx.dark;
    g_app.gfx.DiscardDeviceResources();   // 笔刷颜色随主题重建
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

    // 状态栏署名：可点，悬停变手型并加下划线
    const bool overSignature = mdv::StatusSignatureHit(g_app.gfx, w, h, x, y);
    if (overSignature != g_app.statusHover) {
        g_app.statusHover = overSignature;
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    if (g_app.bar.dragging) {
        float top = y - g_app.bar.dragGrab;
        g_app.scrollY = mdv::ScrollYFromThumb(g_app.bar, top, contentH, g_app.lay.totalHeight);
        ClampScroll(hwnd);
        mdv::UpdateScrollbar(&g_app.bar, contentH, g_app.lay.totalHeight, g_app.scrollY);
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

    int copyIdx = CodeCopyHit(hwnd, x, y);

    bool overBar = mdv::ScrollbarHitTest(g_app.bar, x, w);
    bool wasHover = g_app.bar.hover;
    g_app.bar.hover = overBar && y >= g_app.bar.thumbTop &&
                      y <= g_app.bar.thumbTop + g_app.bar.thumbHeight;

    std::wstring url;
    bool overLink = !overBar && g_app.lay.valid && LinkAt(hwnd, x, y, &url);

    CursorKind kind = CursorKind::Arrow;
    if (overSignature) {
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
        g_app.needLayout = true;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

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

        if (y >= contentH) {
            // 状态栏：只有「by Mr lin」可点，打开仓库
            if (h > contentH && mdv::StatusSignatureHit(g_app.gfx, w, h, x, y)) {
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
            if (y >= g_app.bar.thumbTop && y <= g_app.bar.thumbTop + g_app.bar.thumbHeight) {
                g_app.bar.dragging = true;
                g_app.bar.dragGrab = y - g_app.bar.thumbTop;
                SetCapture(hwnd);
            } else {
                float dir = (y < g_app.bar.thumbTop) ? -1.0f : 1.0f;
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
            if (!g_app.sel.HasText()) {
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
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;

    case WM_TIMER:
        if (wp == kCopyFeedbackTimer) {
            KillTimer(hwnd, kCopyFeedbackTimer);
            g_app.copiedCode = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        break;

    case WM_CONTEXTMENU:
        ShowContextMenu(hwnd, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;

    case WM_KEYDOWN: {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (ctrl) {
            switch (wp) {
            case 'O': OpenDialog(hwnd); return 0;
            case 'A': SelectAll(hwnd); return 0;
            case 'C': CopySelection(hwnd); return 0;
            case '0': SetZoom(hwnd, 1.0f); return 0;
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
        if (cds && cds->dwData == 1 && cds->lpData && cds->cbData >= sizeof(wchar_t)) {
            size_t maxChars = cds->cbData / sizeof(wchar_t);
            std::wstring path(static_cast<const wchar_t*>(cds->lpData), maxChars);
            size_t nul = path.find(L'\0');
            if (nul != std::wstring::npos) {
                path.resize(nul);
            }
            if (!path.empty()) {
                LoadPath(hwnd, path);
            }
        }
        if (IsIconic(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        }
        SetForegroundWindow(hwnd);
        return TRUE;
    }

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

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return static_cast<int>(msg.wParam);
}
