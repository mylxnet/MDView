// app/render.h
// 职责：把版面画到渲染目标，只画可视区内的块；附选区高亮与滚动条。
// 作者：by Mr lin · 最后修改：2026-12-10

#pragma once

#include "gfx.h"
#include "layout.h"
#include "scrollbar.h"
#include "selection.h"

#include <string>

namespace mdv {

void RenderDocument(ID2D1HwndRenderTarget* rt, const LayoutDoc& lay, Gfx& gfx,
                    const Selection& sel, const Scrollbar& bar, float scrollY,
                    float clientWidth, float clientHeight, int hoverCode = -1,
                    int copiedCode = -1, bool showCaret = false, size_t caretBlock = 0,
                    size_t caretOffset = 0);

// 代码块右上角的「复制」按钮矩形（屏幕 DIP，已扣滚动）
D2D1_RECT_F CodeCopyRect(float blockX, float blockTop, float blockWidth, float zoom);
constexpr float kCodeCopyHitPad = 3.0f;   // 点击判定比图标略大，便于点中

void RenderEmptyState(ID2D1HwndRenderTarget* rt, Gfx& gfx, const std::wstring& line1,
                      const std::wstring& line2, const std::wstring& error);

// 底部状态栏：路径 · 字数 · 缩放 · 版本与署名
void RenderStatusBar(ID2D1HwndRenderTarget* rt, Gfx& gfx, const std::wstring& path,
                     size_t charCount, bool hasDoc, int zoomPercent, const std::wstring& version,
                     float clientWidth, float clientHeight, bool signatureHover = false,
                     bool truncated = false);

// 状态栏「by Mr lin」的区域（客户端 DIP）；鼠标落在这里就去掉大；返回 false 表示不可点
bool StatusSignatureHit(Gfx& gfx, float clientWidth, float clientHeight, float x, float y);

// 内容区左边界（居中栏宽）
float ContentOriginX(const LayoutDoc& lay, const Scrollbar& bar, float clientWidth);

// 顶部菜单栏：四个按钮等宽，返回 0..3（文件/编辑/主题/帮助）或 -1
constexpr float kMenuButtonWidth = 64.0f;
int MenuBarHit(float x, float y);
void RenderMenuBar(ID2D1HwndRenderTarget* rt, Gfx& gfx, float clientWidth, int hover, int open);

}  // namespace mdv
