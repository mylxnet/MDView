// app/menu.h
// 职责：自绘右键菜单（颜色跟随应用主题，不用系统菜单）。
// 作者：by Mr lin · 最后修改：2026-12-14

#pragma once

#include <windows.h>

#include <string>
#include <vector>

namespace mdv {

struct MenuEntry {
    std::wstring text;
    std::wstring shortcut;
    int id = 0;
    bool enabled = true;
    bool separator = false;
    bool checked = false;
};

// 在屏幕坐标 screenPt 弹出菜单，返回选中的 id；未选中返回 0
int ShowAppMenu(HWND owner, bool dark, const std::vector<MenuEntry>& entries, POINT screenPt);

}  // namespace mdv
