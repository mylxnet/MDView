// app/menu.cpp
// 职责：自绘弹出菜单的窗口、绘制、命中与模态循环。
// 作者：by Mr lin · 最后修改：2026-12-14

#include "menu.h"

#include <windowsx.h>

#include <algorithm>

namespace mdv {
namespace {

const wchar_t* kMenuClass = L"MDViewPopupMenu";

struct Palette {
    COLORREF bg;
    COLORREF border;
    COLORREF text;
    COLORREF disabled;
    COLORREF hover;
};

struct MenuState {
    const std::vector<MenuEntry>* entries = nullptr;
    Palette palette{};
    int scale100 = 100;   // DPI 百分比，96 DPI 为 100
    int width = 0;
    int height = 0;
    int hovered = -1;
    int result = 0;
    bool done = false;
    bool pressInside = false;   // 本次按键是在菜单显示之后按下的（忽略打开菜单那次点击的抬起）
    bool active = false;        // 菜单已激活过，才在失活时关闭
    bool hasCheck = false;
    int checkCol = 0;
    std::vector<RECT> itemRects;   // 与 entries 一一对应；分隔线为高度为 0 的空矩形
    HFONT font = nullptr;
};

MenuState g_menu;

int Scaled(int v) {
    return (v * g_menu.scale100 + 50) / 100;
}

void LayoutMenu() {
    HDC dc = GetDC(nullptr);
    HGDIOBJ oldFont = SelectObject(dc, g_menu.font);

    const int padX = Scaled(14);
    const int itemH = Scaled(28);
    const int sepH = Scaled(9);
    const int gap = Scaled(28);

    int width = Scaled(150);
    int height = Scaled(6);

    g_menu.hasCheck = false;
    for (const auto& e : *g_menu.entries) {
        if (!e.separator && e.checked) {
            g_menu.hasCheck = true;
            break;
        }
    }
    g_menu.checkCol = g_menu.hasCheck ? Scaled(22) : 0;

    for (const auto& e : *g_menu.entries) {
        if (e.separator) {
            height += sepH;
            continue;
        }
        SIZE ts{};
        GetTextExtentPoint32W(dc, e.text.c_str(), static_cast<int>(e.text.size()), &ts);
        int need = ts.cx + padX * 2 + g_menu.checkCol;
        if (!e.shortcut.empty()) {
            SIZE ss{};
            GetTextExtentPoint32W(dc, e.shortcut.c_str(), static_cast<int>(e.shortcut.size()),
                                  &ss);
            need += std::max(gap, Scaled(24)) + ss.cx;
        }
        width = std::max(width, need);
        height += itemH;
    }
    height += Scaled(6);

    g_menu.width = width;
    g_menu.height = height;

    g_menu.itemRects.clear();
    int y = Scaled(6);
    for (const auto& e : *g_menu.entries) {
        if (e.separator) {
            g_menu.itemRects.push_back(RECT{0, y, 0, y});
            y += sepH;
            continue;
        }
        g_menu.itemRects.push_back(RECT{0, y, width, y + itemH});
        y += itemH;
    }

    SelectObject(dc, oldFont);
    ReleaseDC(nullptr, dc);
}

void PaintMenu(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    HBRUSH bg = CreateSolidBrush(g_menu.palette.bg);
    HPEN pen = CreatePen(PS_SOLID, 1, g_menu.palette.border);
    HGDIOBJ oldBrush = SelectObject(mem, bg);
    HGDIOBJ oldPen = SelectObject(mem, pen);
    const int radius = Scaled(8);
    RoundRect(mem, 0, 0, rc.right, rc.bottom, radius, radius);
    SelectObject(mem, oldBrush);
    SelectObject(mem, oldPen);
    DeleteObject(bg);
    DeleteObject(pen);

    SetBkMode(mem, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(mem, g_menu.font);

    const int padX = Scaled(14);
    for (size_t i = 0; i < g_menu.entries->size() && i < g_menu.itemRects.size(); ++i) {
        const MenuEntry& e = (*g_menu.entries)[i];
        RECT r = g_menu.itemRects[i];

        if (e.separator) {
            HPEN line = CreatePen(PS_SOLID, 1, g_menu.palette.border);
            HGDIOBJ old = SelectObject(mem, line);
            MoveToEx(mem, padX, r.top + Scaled(4), nullptr);
            LineTo(mem, rc.right - padX, r.top + Scaled(4));
            SelectObject(mem, old);
            DeleteObject(line);
            continue;
        }

        RECT item = r;
        item.left += Scaled(4);
        item.right -= Scaled(4);
        if (static_cast<int>(i) == g_menu.hovered && e.enabled) {
            HBRUSH hot = CreateSolidBrush(g_menu.palette.hover);
            HPEN none = CreatePen(PS_NULL, 0, g_menu.palette.hover);
            HGDIOBJ ob = SelectObject(mem, hot);
            HGDIOBJ op = SelectObject(mem, none);
            RoundRect(mem, item.left, item.top, item.right, item.bottom, Scaled(6), Scaled(6));
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(hot);
            DeleteObject(none);
        }

        if (g_menu.hasCheck && e.checked) {
            const int cx0 = item.left + padX;
            const int cy0 = (r.top + r.bottom) / 2;
            HPEN pen = CreatePen(PS_SOLID, std::max(1, Scaled(2)),
                                 e.enabled ? g_menu.palette.text : g_menu.palette.disabled);
            HGDIOBJ oldPen = SelectObject(mem, pen);
            MoveToEx(mem, cx0, cy0, nullptr);
            LineTo(mem, cx0 + Scaled(4), cy0 + Scaled(4));
            LineTo(mem, cx0 + Scaled(11), cy0 - Scaled(5));
            SelectObject(mem, oldPen);
            DeleteObject(pen);
        }

        SetTextColor(mem, e.enabled ? g_menu.palette.text : g_menu.palette.disabled);
        RECT tr = item;
        tr.left += padX - Scaled(4) + g_menu.checkCol;
        DrawTextW(mem, e.text.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (!e.shortcut.empty()) {
            RECT sr = item;
            sr.right -= padX - Scaled(4);
            DrawTextW(mem, e.shortcut.c_str(), -1, &sr,
                      DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
    }

    SelectObject(mem, oldFont);
    BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);

    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

int HitItem(int x, int y) {
    for (size_t i = 0; i < g_menu.itemRects.size(); ++i) {
        const RECT& r = g_menu.itemRects[i];
        if ((*g_menu.entries)[i].separator) {
            continue;
        }
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void MoveHover(int delta) {
    const int n = static_cast<int>(g_menu.entries->size());
    if (n == 0) {
        return;
    }
    int i = g_menu.hovered;
    for (int step = 0; step < n; ++step) {
        i = (i + delta + n) % n;
        const MenuEntry& e = (*g_menu.entries)[i];
        if (!e.separator && e.enabled) {
            g_menu.hovered = i;
            return;
        }
    }
}

void Activate(HWND hwnd, int index) {
    if (index < 0 || index >= static_cast<int>(g_menu.entries->size())) {
        return;
    }
    const MenuEntry& e = (*g_menu.entries)[index];
    if (e.separator || !e.enabled) {
        return;
    }
    g_menu.result = e.id;
    g_menu.done = true;
    (void)hwnd;
}

LRESULT CALLBACK MenuProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        PaintMenu(hwnd);
        return 0;

    case WM_MOUSEMOVE: {
        int idx = HitItem(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (idx != g_menu.hovered) {
            g_menu.hovered = idx;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_LBUTTONDOWN: {
        // 菜单打开后，按键会因捕获送到这里；用它区分真正的点击与打开菜单那次点击的抬起
        g_menu.pressInside = true;
        g_menu.hovered = HitItem(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        InvalidateRect(hwnd, nullptr, FALSE);
        SetCapture(hwnd);
        return 0;
    }

    case WM_LBUTTONUP: {
        if (!g_menu.pressInside) {
            return 0;   // 打开菜单的那次点击松开：保持菜单打开
        }
        g_menu.pressInside = false;
        int idx = HitItem(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (idx >= 0) {
            Activate(hwnd, idx);
        } else {
            g_menu.done = true;
        }
        return 0;
    }

    case WM_RBUTTONDOWN:
        g_menu.pressInside = true;
        return 0;

    case WM_RBUTTONUP:
        if (g_menu.pressInside) {
            g_menu.pressInside = false;
            g_menu.done = true;
        }
        return 0;

    case WM_MOUSEWHEEL:
        g_menu.done = true;
        return 0;

    case WM_KEYDOWN: {
        const int n = static_cast<int>(g_menu.entries->size());
        if (wp == VK_DOWN) {
            MoveHover(1);
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (wp == VK_UP) {
            MoveHover(-1);
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (wp == VK_HOME) {
            g_menu.hovered = -1;
            MoveHover(1);
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (wp == VK_END) {
            g_menu.hovered = -1;
            MoveHover(-1);
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (wp == VK_RETURN) {
            Activate(hwnd, g_menu.hovered);
        } else if (wp == VK_ESCAPE || n == 0) {
            g_menu.done = true;
        }
        return 0;
    }

    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) {
            if (g_menu.active) {
                g_menu.done = true;
            }
            g_menu.active = false;
        } else {
            g_menu.active = true;
        }
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void EnsureClass() {
    static bool registered = false;
    if (registered) {
        return;
    }
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MenuProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kMenuClass;
    RegisterClassExW(&wc);
    registered = true;
}

}  // namespace

int ShowAppMenu(HWND owner, bool dark, const std::vector<MenuEntry>& entries, POINT screenPt) {
    if (entries.empty()) {
        return 0;
    }
    EnsureClass();

    g_menu.entries = &entries;
    g_menu.hovered = -1;
    g_menu.result = 0;
    g_menu.done = false;
    g_menu.pressInside = false;
    g_menu.active = false;

    if (dark) {
        g_menu.palette = Palette{0x161B22, 0x30363D, 0xE6EDF3, 0x6E7681, 0x21262D};
    } else {
        g_menu.palette = Palette{0xFFFFFF, 0xD0D7DE, 0x1F2328, 0x8C959F, 0xE6EBF1};
    }

    HDC dc = GetDC(owner);
    const int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) {
        ReleaseDC(owner, dc);
    }
    g_menu.scale100 = dpi > 0 ? (dpi * 100 + 48) / 96 : 100;

    g_menu.font = CreateFontW(-Scaled(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                              L"Microsoft YaHei");
    LayoutMenu();

    int x = screenPt.x;
    int y = screenPt.y;
    // 不出屏
    HMONITOR mon = MonitorFromPoint(screenPt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        if (x + g_menu.width > mi.rcWork.right) {
            x = mi.rcWork.right - g_menu.width;
        }
        if (y + g_menu.height > mi.rcWork.bottom) {
            y = mi.rcWork.bottom - g_menu.height;
        }
        x = std::max(x, static_cast<int>(mi.rcWork.left));
        y = std::max(y, static_cast<int>(mi.rcWork.top));
    }

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kMenuClass, L"", WS_POPUP, x,
                                y, g_menu.width, g_menu.height, owner, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) {
        DeleteObject(g_menu.font);
        g_menu.font = nullptr;
        return 0;
    }

    HRGN region = CreateRoundRectRgn(0, 0, g_menu.width + 1, g_menu.height + 1, Scaled(10),
                                     Scaled(10));
    if (region) {
        SetWindowRgn(hwnd, region, TRUE);   // 系统接管 region 的释放
    }

    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    SetCapture(hwnd);

    MSG msg;
    BOOL got = 0;
    bool sawQuit = false;
    while (!g_menu.done && (got = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (got == 0) {
        sawQuit = true;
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
}

}  // namespace mdv
