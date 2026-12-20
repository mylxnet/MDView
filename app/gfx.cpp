// app/gfx.cpp
// 职责：Direct2D / DirectWrite 资源创建与释放。
// 作者：by Mr lin · 最后修改：2026-12-10

#include "gfx.h"

namespace mdv {
namespace {

const wchar_t* kFontUi = L"Microsoft YaHei";
const wchar_t* kFontCode = L"Consolas";

HRESULT CreateFormat(IDWriteFactory* dw, const wchar_t* family, DWRITE_FONT_WEIGHT weight,
                     float size, float lineSpacing, IDWriteTextFormat** out) {
    HRESULT hr = dw->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                      DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", out);
    if (SUCCEEDED(hr) && (*out)) {
        // 用 UNIFORM：行高与基线都显式给出。基线写 0 会把字形推到版面框外被裁掉。
        const float lineHeight = size * lineSpacing;
        const float baseline = size * 0.88f;
        (*out)->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, lineHeight, baseline);
    }
    return hr;
}

// 取字体的上伸 / 下伸，换算成 DIP
HRESULT FontVerticalDip(IDWriteFactory* dw, const wchar_t* family, DWRITE_FONT_WEIGHT weight,
                        float size, float* ascent, float* descent) {
    ComPtr<IDWriteFontCollection> coll;
    HRESULT hr = dw->GetSystemFontCollection(coll.Put(), FALSE);
    if (FAILED(hr)) {
        return hr;
    }
    UINT32 index = 0;
    BOOL exists = FALSE;
    hr = coll->FindFamilyName(family, &index, &exists);
    if (FAILED(hr) || !exists) {
        return E_FAIL;
    }
    ComPtr<IDWriteFontFamily> fam;
    hr = coll->GetFontFamily(index, fam.Put());
    if (FAILED(hr)) {
        return hr;
    }
    ComPtr<IDWriteFont> font;
    hr = fam->GetFirstMatchingFont(weight, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                   font.Put());
    if (FAILED(hr)) {
        return hr;
    }
    DWRITE_FONT_METRICS fm{};
    font->GetMetrics(&fm);
    const float scale = size / static_cast<float>(fm.designUnitsPerEm);
    *ascent = fm.ascent * scale;
    *descent = fm.descent * scale;
    return S_OK;
}

}  // namespace

HRESULT CreateFactories(Gfx* gfx) {
    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, gfx->d2d.Put());
    if (FAILED(hr)) {
        return hr;
    }
    return DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                               reinterpret_cast<IUnknown**>(gfx->dwrite.Put()));
}

HRESULT Gfx::CreateTextFormats(float zoomValue) {
    const float z = zoomValue;
    IDWriteFactory* dw = dwrite.Get();
    if (!dw) {
        return E_FAIL;
    }

    HRESULT hr = CreateFormat(dw, kFontUi, DWRITE_FONT_WEIGHT_NORMAL, metrics::kBodySize * z,
                              2.2f, body.Put());
    if (SUCCEEDED(hr)) {
        hr = CreateFormat(dw, kFontCode, DWRITE_FONT_WEIGHT_NORMAL, metrics::kCodeSize * z,
                          1.7f, code.Put());
    }
    if (SUCCEEDED(hr)) {
        hr = CreateFormat(dw, kFontUi, DWRITE_FONT_WEIGHT_NORMAL, metrics::kCellSize * z,
                          1.55f, cell.Put());
    }

    // 行内代码底色需要真实字形高度，行高会把底色撑得过厚
    codeAscent = 0.0f;
    codeDescent = 0.0f;
    if (SUCCEEDED(FontVerticalDip(dw, kFontCode, DWRITE_FONT_WEIGHT_NORMAL,
                                  metrics::kCodeSize * z, &codeAscent, &codeDescent))) {
        // 正常情况
    } else {
        codeAscent = metrics::kCodeSize * z * 0.80f;
        codeDescent = metrics::kCodeSize * z * 0.22f;
    }

        // 界面字体的上伸 / 下伸：选中高亮按字形高度画，不按整行高
    {
        float asc = 0.0f;
        float desc = 0.0f;
        const float bodyDip = metrics::kBodySize * z;
        if (SUCCEEDED(FontVerticalDip(dw, kFontUi, DWRITE_FONT_WEIGHT_NORMAL, bodyDip, &asc,
                                      &desc))) {
            uiAscentPerEm = asc / bodyDip;
            uiDescentPerEm = desc / bodyDip;
        }
    }

    const float sizes[6] = {metrics::kH1, metrics::kH2, metrics::kH3,
                            metrics::kH4, metrics::kH5, metrics::kH6};

    for (int i = 0; i < 6 && SUCCEEDED(hr); ++i) {
        hr = CreateFormat(dw, kFontUi, DWRITE_FONT_WEIGHT_BOLD, sizes[i] * z, 1.35f,
                          h[i].Put());
    }
    if (SUCCEEDED(hr)) {
        zoom = z;
    }
    return hr;
}

IDWriteTextFormat* Gfx::HeadingFormat(int level) const {
    int idx = level - 1;
    if (idx < 0) {
        idx = 0;
    }
    if (idx > 5) {
        idx = 5;
    }
    return h[idx].Get();
}

float Gfx::HeadingSize(int level) const {
    const float sizes[6] = {metrics::kH1, metrics::kH2, metrics::kH3,
                            metrics::kH4, metrics::kH5, metrics::kH6};
    int idx = level - 1;
    if (idx < 0) {
        idx = 0;
    }
    if (idx > 5) {
        idx = 5;
    }
    return sizes[idx] * zoom;
}

HRESULT Gfx::CreateDeviceResources(ID2D1HwndRenderTarget* target) {
    // 只创建设备相关笔刷，渲染目标由调用方持有
    ID2D1HwndRenderTarget* t = target;

    struct BrushSpec {
        D2D1_COLOR_F color;
        ComPtr<ID2D1SolidColorBrush>* out;
    };
    const bool dk = dark;
    const D2D1_COLOR_F text = D2D1::ColorF(dk ? 0xE6EDF3 : 0x1F2328);
    const D2D1_COLOR_F dim = D2D1::ColorF(dk ? 0x8B949E : 0x6E7781);
    const D2D1_COLOR_F link = D2D1::ColorF(dk ? 0x2F81F7 : 0x0969DA);
    const D2D1_COLOR_F codeBg = D2D1::ColorF(dk ? 0x161B22 : 0xF6F8FA);
    const D2D1_COLOR_F codeBorder = D2D1::ColorF(dk ? 0x30363D : 0xEAEEF2);
    const D2D1_COLOR_F tableBorder = D2D1::ColorF(dk ? 0x30363D : 0xD0D7DE);
    const D2D1_COLOR_F tableHead = D2D1::ColorF(dk ? 0x161B22 : 0xF3F5F7);
    const D2D1_COLOR_F quoteBar = D2D1::ColorF(dk ? 0x3D444D : 0xD0D7DE);
    const D2D1_COLOR_F rule = D2D1::ColorF(dk ? 0x30363D : 0xD0D7DE);
    const D2D1_COLOR_F check = D2D1::ColorF(dk ? 0x2F81F7 : 0x0969DA);
    const D2D1_COLOR_F selection = D2D1::ColorF(dk ? 0x1F4B7A : 0xB6DCFF);
    const D2D1_COLOR_F scrollTrack = D2D1::ColorF(dk ? 0x161B22 : 0xF7F7F7);
    const D2D1_COLOR_F scrollThumb = D2D1::ColorF(dk ? 0x3D444D : 0xC4C4C4);
    const D2D1_COLOR_F scrollThumbHot = D2D1::ColorF(dk ? 0x545D68 : 0xA8A8A8);
    const D2D1_COLOR_F statusBg = D2D1::ColorF(dk ? 0x161B22 : 0xF6F8FA);
    const D2D1_COLOR_F codeChipBg = D2D1::ColorF(dk ? 0x21262D : 0xE6EBF1);

    BrushSpec specs[16] = {
        {text, &bText},         {dim, &bDim},           {link, &bLink},
        {codeBg, &bCodeBg},     {codeBorder, &bCodeBorder}, {tableBorder, &bTableBorder},
        {tableHead, &bTableHead}, {quoteBar, &bQuoteBar}, {rule, &bRule},
        {check, &bCheck},       {selection, &bSelection},
        {scrollTrack, &bScrollTrack}, {scrollThumb, &bScrollThumb},
        {scrollThumbHot, &bScrollThumbHot}, {statusBg, &bStatusBg},
        {codeChipBg, &bCodeChipBg},
    };

    for (auto& spec : specs) {
        spec.out->Reset();
        HRESULT hr = t->CreateSolidColorBrush(spec.color, spec.out->Put());
        if (FAILED(hr)) {
            return hr;
        }
    }
    return S_OK;
}

void Gfx::DiscardDeviceResources() {
    bText.Reset();
    bDim.Reset();
    bLink.Reset();
    bCodeBg.Reset();
    bCodeBorder.Reset();
    bTableBorder.Reset();
    bTableHead.Reset();
    bQuoteBar.Reset();
    bRule.Reset();
    bCheck.Reset();
    bSelection.Reset();
    bScrollTrack.Reset();
    bScrollThumb.Reset();
    bScrollThumbHot.Reset();
    bStatusBg.Reset();
    bCodeChipBg.Reset();
}

}  // namespace mdv
