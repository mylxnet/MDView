// app/edit.h
// 职责：系统 RichEdit 源码编辑区（Msftedit.dll）的加载、创建、主题、文本读写与布局。
// 作者：by Mr lin · 最后修改：2026-12-17

#pragma once

#include <windows.h>

#include <string>

namespace mdv {

// 加载 Msftedit.dll；系统缺少该组件时返回 false
bool LoadRichEditModule();

// 创建编辑控件（子窗口，初始隐藏）；失败返回 nullptr
HWND CreateEditControl(HWND parent, HINSTANCE inst, int id);

// 按主题设置背景色与文字色（Consolas 12pt，中文走系统回退）
void ApplyEditTheme(HWND edit, bool dark);

// 读/写编辑区全文（行尾为 CRLF）
std::wstring GetEditText(HWND edit);
void SetEditText(HWND edit, const std::wstring& text);

// 清空撤销记录并清除「已修改」标志（程序填充文本后调用）
void ResetEditUndo(HWND edit);

// 把编辑区铺到客户区（顶部让出菜单栏，底部扣掉状态栏），左右留页边距
void LayoutEditControl(HWND edit, HWND parent, UINT dpi, float topHeight, float statusHeight);

// 编辑命令（右键菜单用）
bool EditCanUndo(HWND edit);
bool EditHasSelection(HWND edit);
void EditUndo(HWND edit);
void EditRedo(HWND edit);
void EditCut(HWND edit);
void EditCopy(HWND edit);
void EditPaste(HWND edit);
void EditSelectAll(HWND edit);

// ---- 标签命令辅助（v0.2.5）----
// 当前选区字符偏移 [from, to)
void EditGetSelection(HWND edit, LONG* from, LONG* to);
// 当前选区文字
// 用 text 替换当前选区（或光标）；selMin >= 0 时把选区设为 [selMin, selMax)
void EditReplaceSel(HWND edit, const std::wstring& text, LONG selMin = -1, LONG selMax = -1);
// 光标所在行：行首字符偏移、行文字（不含行尾换行）、光标在行内偏移
// 用 text 替换 [from, to)；selMin >= 0 时把选区设为 [selMin, selMax)
void EditReplaceRange(HWND edit, LONG from, LONG to, const std::wstring& text, LONG selMin,
                      LONG selMax);
// 只设选区（不改文字）
void EditSelectRange(HWND edit, LONG from, LONG to);

}  // namespace mdv
