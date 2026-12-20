// app/layout.h
// 职责：把文档模型排成可绘制版面（块坐标、文字布局对象、表格列宽）。
// 作者：by Mr lin · 最后修改：2026-12-10

#pragma once

#include "doc_model.h"
#include "gfx.h"

#include <vector>

namespace mdv {

struct LayoutBlock {
    BlockType type = BlockType::Paragraph;
    int level = 0;
    bool ordered = false;
    bool task = false;
    bool taskDone = false;
    std::vector<int> aligns;

    float y = 0.0f;
    float height = 0.0f;
    float indent = 0.0f;
    bool dim = false;              // 引用内的文字用次要色

    ComPtr<IDWriteTextLayout> layout;    // 文本块
    ComPtr<IDWriteTextLayout> marker;    // 列表标记（• 或 1.）
    float markerWidth = 0.0f;
    float checkboxSize = 0.0f;

    std::vector<InlineSpan> links;      // 本块内的链接区间（供点击）
    std::vector<InlineSpan> codeSpans;  // 本块内的行内代码区间（画底色）
    std::wstring text;                  // 纯文本（复制用；表格为线性拼接）
    float textX = 0.0f;                 // 文字相对块左边界的水平偏移
    float textTop = 0.0f;               // 文字相对块上边界的垂直偏移
    float baseline = 0.0f;              // 行基线（距文字版面顶部，DIP）
    std::vector<std::vector<size_t>> cellOffsets;   // 表格：各单元格在线性文本中的起点
    std::vector<std::vector<size_t>> cellLengths;   // 表格：各单元格文本长度
    std::vector<std::vector<std::vector<InlineSpan>>> cellCodeSpans;  // 表格：单元格内行内代码
    float cellPadX = 0.0f;                          // 表格单元格内边距（已乘缩放）
    float cellPadY = 0.0f;

    std::vector<std::vector<ComPtr<IDWriteTextLayout>>> cells;
    std::vector<float> colWidths;
    std::vector<float> rowHeights;
    float tableWidth = 0.0f;

    // 源码位置映射（标题、段落、列表项、围栏代码块可编辑）
    bool editable = false;
    size_t srcBegin = 0;
    size_t srcEnd = 0;
    std::vector<size_t> plainToSrc;
    std::vector<size_t> plainSrcBegin;
    std::vector<size_t> plainSrcEnd;
};

struct QuoteBar {
    float x = 0.0f;
    float y = 0.0f;
    float height = 0.0f;
};

struct LayoutDoc {
    float contentWidth = 0.0f;
    float totalHeight = 0.0f;
    std::vector<LayoutBlock> blocks;
    std::vector<QuoteBar> bars;
    bool valid = false;
};

HRESULT BuildLayout(const Document& doc, Gfx& gfx, float columnWidth, LayoutDoc* out);

}  // namespace mdv
