// app/edit.cpp
// 职责：系统 RichEdit（Msftedit.dll）编辑区的加载、创建、主题、文本读写、布局与编辑命令。
// 作者：by Mr lin · 最后修改：2026-12-17

#include "edit.h"

#include <algorithm>
#include <cwchar>

#include <richedit.h>

// mingw 的 richedit.h 版本较旧，缺的常量在这里补齐
#ifndef MSFTEDIT_CLASS
#define MSFTEDIT_CLASS L"RICHEDIT50W"
#endif
#ifndef EM_SETMODIFY
#define EM_SETMODIFY (WM_USER + 9)
#endif
#ifndef EM_SETMARGINS
#define EM_SETMARGINS 0x00D3
#endif
#ifndef EM_CANUNDO
#define EM_CANUNDO 0x00C6
#endif
#ifndef EM_UNDO
#define EM_UNDO 0x00C7
#endif
#ifndef EM_EMPTYUNDOBUFFER
#define EM_EMPTYUNDOBUFFER 0x00CD
#endif
#ifndef EM_EXGETSEL
#define EM_EXGETSEL (WM_USER + 52)
#endif
#ifndef EM_EXSETSEL
#define EM_EXSETSEL (WM_USER + 55)
#endif
#ifndef SCF_SELECTION
#define SCF_SELECTION 0x0001
#endif
#ifndef EM_SETEVENTMASK
#define EM_SETEVENTMASK (WM_USER + 69)
#endif
#ifndef ENM_CHANGE
#define ENM_CHANGE 0x00000001
#endif
#ifndef EM_LINEFROMCHAR
#define EM_LINEFROMCHAR 0x00C9
#endif
#ifndef EM_LINEINDEX
#define EM_LINEINDEX 0x00BB
#endif
#ifndef EM_LINELENGTH
#define EM_LINELENGTH 0x00C1
#endif
#ifndef EM_GETLINE
#define EM_GETLINE 0x00C4
#endif
#ifndef EM_REPLACESEL
#define EM_REPLACESEL 0x00C2
#endif

namespace mdv {

bool LoadRichEditModule() {
    static bool tried = false;
    static bool loaded = false;
    if (!tried) {
        tried = true;
        loaded = LoadLibraryW(L"Msftedit.dll") != nullptr;
    }
    return loaded;
}

HWND CreateEditControl(HWND parent, HINSTANCE inst, int id) {
    if (!LoadRichEditModule()) {
        return nullptr;
    }
    const DWORD style = WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN |
                        ES_NOHIDESEL;
    HWND edit = CreateWindowExW(0, MSFTEDIT_CLASS, L"", style, 0, 0, 100, 100, parent,
                                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst, nullptr);
    if (edit) {
        // RichEdit 默认不发 EN_CHANGE，要开事件掩码；主窗口靠它把“打字了”变成未保存标记
        SendMessageW(edit, EM_SETEVENTMASK, 0, ENM_CHANGE);
    }
    return edit;
}

void ApplyEditTheme(HWND edit, bool dark) {
    if (!edit) {
        return;
    }
    const COLORREF bg = dark ? RGB(0x0D, 0x11, 0x17) : RGB(0xFF, 0xFF, 0xFF);
    const COLORREF fg = dark ? RGB(0xE6, 0xED, 0xF3) : RGB(0x1F, 0x23, 0x28);
    SendMessageW(edit, EM_SETBKGNDCOLOR, 0, static_cast<LPARAM>(bg));

    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR;
    cf.dwEffects = 0;
    cf.yHeight = 240;   // 12 pt
    cf.crTextColor = fg;
    wcscpy(cf.szFaceName, L"Consolas");
    // SCF_ALL 改已有文字，SCF_SELECTION（无选区时）改插入点格式，后续打字也生效
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&cf));
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&cf));
}

std::wstring GetEditText(HWND edit) {
    if (!edit) {
        return std::wstring();
    }
    const int len = GetWindowTextLengthW(edit);
    if (len <= 0) {
        return std::wstring();
    }
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    const int got = GetWindowTextW(edit, &text[0], len + 1);
    if (got <= 0) {
        return std::wstring();
    }
    text.resize(static_cast<size_t>(got));
    return text;
}

void SetEditText(HWND edit, const std::wstring& text) {
    if (!edit) {
        return;
    }
    SetWindowTextW(edit, text.c_str());
}

void ResetEditUndo(HWND edit) {
    if (!edit) {
        return;
    }
    SendMessageW(edit, EM_EMPTYUNDOBUFFER, 0, 0);
    SendMessageW(edit, EM_SETMODIFY, FALSE, 0);
    CHARRANGE cr{0, 0};
    SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&cr));
}

void LayoutEditControl(HWND edit, HWND parent, UINT dpi, float topHeight, float statusHeight) {
    if (!edit || !parent) {
        return;
    }
    RECT rc{};
    GetClientRect(parent, &rc);
    const float scale = static_cast<float>(dpi) / 96.0f;
    const int top = static_cast<int>(topHeight * scale + 0.5f);
    const int contentH =
        static_cast<int>(static_cast<float>(rc.bottom) - (topHeight + statusHeight) * scale);
    MoveWindow(edit, 0, top, rc.right, std::max(1, contentH), TRUE);
    const int margin = static_cast<int>(28.0f * scale);
    SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELONG(margin, margin));
}

bool EditCanUndo(HWND edit) {
    return edit && SendMessageW(edit, EM_CANUNDO, 0, 0) != 0;
}

bool EditHasSelection(HWND edit) {
    if (!edit) {
        return false;
    }
    CHARRANGE cr{};
    SendMessageW(edit, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr));
    return cr.cpMax > cr.cpMin;
}

void EditUndo(HWND edit) {
    if (edit) {
        SendMessageW(edit, EM_UNDO, 0, 0);
    }
}

void EditRedo(HWND edit) {
    if (edit) {
        // RichEdit 4.1 的 EM_REDO = WM_USER + 84
        SendMessageW(edit, WM_USER + 84, 0, 0);
    }
}

void EditCut(HWND edit) {
    if (edit) {
        SendMessageW(edit, WM_CUT, 0, 0);
    }
}

void EditCopy(HWND edit) {
    if (edit) {
        SendMessageW(edit, WM_COPY, 0, 0);
    }
}

void EditPaste(HWND edit) {
    if (edit) {
        SendMessageW(edit, WM_PASTE, 0, 0);
    }
}

void EditSelectAll(HWND edit) {
    if (!edit) {
        return;
    }
    CHARRANGE cr{0, -1};
    SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&cr));
}

namespace {

void SetEditSel(HWND edit, LONG from, LONG to) {
    CHARRANGE cr{from, to};
    SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&cr));
}

}  // namespace

void EditGetSelection(HWND edit, LONG* from, LONG* to) {
    *from = 0;
    *to = 0;
    if (!edit) {
        return;
    }
    CHARRANGE cr{};
    SendMessageW(edit, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr));
    *from = cr.cpMin;
    *to = cr.cpMax;
}

void EditReplaceRange(HWND edit, LONG from, LONG to, const std::wstring& text, LONG selMin,
                      LONG selMax) {
    if (!edit) {
        return;
    }
    const LONG len = static_cast<LONG>(GetWindowTextLengthW(edit));
    from = std::max(0L, std::min(from, len));
    to = std::max(from, std::min(to, len));
    SetEditSel(edit, from, to);
    SendMessageW(edit, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(text.c_str()));
    if (selMin >= 0) {
        SetEditSel(edit, selMin, std::max(selMin, selMax));
    }
}

void EditSelectRange(HWND edit, LONG from, LONG to) {
    if (edit) {
        SetEditSel(edit, from, std::max(from, to));
    }
}

void EditReplaceSel(HWND edit, const std::wstring& text, LONG selMin, LONG selMax) {
    LONG from = 0;
    LONG to = 0;
    EditGetSelection(edit, &from, &to);
    EditReplaceRange(edit, from, to, text, selMin, selMax);
}

}  // namespace mdv
