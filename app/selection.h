// app/selection.h
// 职责：文字命中测试、选区模型、选区高亮、取选区文字。
// 作者：by Mr lin · 最后修改：2026-12-10

#pragma once

#include "gfx.h"
#include "layout.h"

#include <cstddef>
#include <string>

namespace mdv {

struct TextPos {
    size_t block = 0;
    size_t offset = 0;
};

inline bool operator==(const TextPos& a, const TextPos& b) {
    return a.block == b.block && a.offset == b.offset;
}
inline bool operator!=(const TextPos& a, const TextPos& b) { return !(a == b); }
inline bool operator<(const TextPos& a, const TextPos& b) {
    return a.block != b.block ? a.block < b.block : a.offset < b.offset;
}

struct Selection {
    bool active = false;
    TextPos anchor;
    TextPos focus;

    void Clear() { active = false; }
    bool HasText() const { return active && anchor != focus; }
    void Normalized(TextPos* from, TextPos* to) const;
};

// 屏幕坐标命中到文字位置（布局坐标已含顶部菜单栏偏移，py 直接用客户区 DIP）
bool HitTestText(const LayoutDoc& lay, float contentX, float scrollY, float px, float py,
                 TextPos* out);

void DrawSelection(ID2D1HwndRenderTarget* rt, const LayoutDoc& lay, Gfx& gfx,
                   const Selection& sel, float contentX, float scrollY);

std::wstring SelectedText(const LayoutDoc& lay, const Selection& sel);

}  // namespace mdv
