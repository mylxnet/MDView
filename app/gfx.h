// app/gfx.h
// 职责：Direct2D / DirectWrite 资源：工厂、设备相关资源、文字格式、颜色笔刷。
// 作者：by Mr lin · 最后修改：2026-12-10

#pragma once

#include "com_ptr.h"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

namespace mdv {

// 界面尺寸（96 DPI 基准，乘 zoom 得到实际 DIP）
namespace metrics {
constexpr float kBodySize = 16.0f;
constexpr float kCodeSize = 13.5f;
constexpr float kCellSize = 14.5f;
constexpr float kH1 = 30.0f;
constexpr float kH2 = 24.0f;
constexpr float kH3 = 19.0f;
constexpr float kH4 = 16.0f;
constexpr float kH5 = 16.0f;
constexpr float kH6 = 16.0f;
constexpr float kColumnWidth = 860.0f;
constexpr float kPageTop = 36.0f;
constexpr float kPageBottom = 40.0f;
constexpr float kStatusHeight = 26.0f;
constexpr float kMenuBarHeight = 28.0f;   // 顶部菜单栏高度（DIP，不随缩放变化）
}  // namespace metrics

struct Gfx {
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;

    ComPtr<ID2D1SolidColorBrush> bText;
    ComPtr<ID2D1SolidColorBrush> bDim;
    ComPtr<ID2D1SolidColorBrush> bLink;
    ComPtr<ID2D1SolidColorBrush> bCodeBg;
    ComPtr<ID2D1SolidColorBrush> bCodeBorder;
    ComPtr<ID2D1SolidColorBrush> bTableBorder;
    ComPtr<ID2D1SolidColorBrush> bTableHead;
    ComPtr<ID2D1SolidColorBrush> bQuoteBar;
    ComPtr<ID2D1SolidColorBrush> bRule;
    ComPtr<ID2D1SolidColorBrush> bCheck;
    ComPtr<ID2D1SolidColorBrush> bSelection;
    ComPtr<ID2D1SolidColorBrush> bScrollTrack;
    ComPtr<ID2D1SolidColorBrush> bScrollThumb;
    ComPtr<ID2D1SolidColorBrush> bScrollThumbHot;
    ComPtr<ID2D1SolidColorBrush> bStatusBg;
    ComPtr<ID2D1SolidColorBrush> bCodeChipBg;   // 行内代码底色，比代码块深一档

    ComPtr<IDWriteTextFormat> body;
    ComPtr<IDWriteTextFormat> code;
    ComPtr<IDWriteTextFormat> cell;
    ComPtr<IDWriteTextFormat> h[6];

    float zoom = 1.0f;
    UINT dpi = 96;
    bool dark = false;   // 深色主题（笔刷颜色随之切换）

    // Consolas 在当前缩放下的上伸 / 下伸（DIP），用于行内代码底色高度
    float codeAscent = 0.0f;
    float codeDescent = 0.0f;
    float CodeAscent() const { return codeAscent; }
    float CodeDescent() const { return codeDescent; }
    // 某个字号的行内基线（距行顶，DIP）
    float BaselineOf(float size) const { return size * 0.88f; }

    // 界面字体（微软雅黑）的上伸 / 下伸，按字号换算
    float uiAscentPerEm = 0.80f;
    float uiDescentPerEm = 0.22f;
    float UiAscent(float size) const { return uiAscentPerEm * size; }
    float UiDescent(float size) const { return uiDescentPerEm * size; }

    // 设备相关资源重建（窗口初始化、设备丢失、缩放变化后调用）
    HRESULT CreateDeviceResources(ID2D1HwndRenderTarget* target);
    void DiscardDeviceResources();

    // 文字格式随缩放重建
    HRESULT CreateTextFormats(float zoomValue);
    float BodySize() const { return metrics::kBodySize * zoom; }
    float CodeSize() const { return metrics::kCodeSize * zoom; }
    float CellSize() const { return metrics::kCellSize * zoom; }
    IDWriteTextFormat* HeadingFormat(int level) const;
    float HeadingSize(int level) const;
};

HRESULT CreateFactories(Gfx* gfx);

}  // namespace mdv
