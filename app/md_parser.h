// app/md_parser.h
// 职责：Markdown（CommonMark 子集 + GFM 表格/任务列表）解析接口。纯逻辑，不依赖 Win32。
// 作者：by Mr lin · 最后修改：2026-12-10

#pragma once

#include "doc_model.h"

#include <string>

namespace mdv {

// 解析整篇文档。输入为已解码的宽字符串（\r\n 会统一成 \n）。
Document ParseMarkdown(const std::wstring& source);

// 统计非空白字符数。
size_t CountNonSpaceChars(const std::wstring& source);

// ---- 行标签扫描（v0.2.5：解析器与标签命令共用）----

enum class LineTagKind {
    None,
    Heading,
    Unordered,
    Ordered,
    Task,
    Quote,
    Fence,
    Rule,
};

struct LinePrefix {
    size_t lineStart = 0;      // 行首（含缩进）
    size_t indentEnd = 0;      // 前导空格结束
    size_t quoteEnd = 0;       // 引用前缀结束（含所有 "> "）；无引用时等于 indentEnd
    size_t tagBegin = 0;       // 块标签起点（引用前缀之后）
    size_t tagEnd = 0;         // 块标签终点（含标签后的空格；None 时等于 tagBegin）
    LineTagKind kind = LineTagKind::None;
    int level = 0;             // 标题 1..6；有序列表序号
    int listLevel = 0;         // 列表解析出的缩进层（0/1）
    wchar_t orderedDelim = L'.';
};

// lineStart 处一行的标签信息（偏移为源码绝对偏移）
LinePrefix ScanLinePrefix(const std::wstring& source, size_t lineStart);

struct SourceRange {
    size_t begin = 0;
    size_t end = 0;
};

// pos 所在（或紧邻空白时取前一块 / 后一块）的顶层块源码范围：首行行首到末行行尾
bool FindSourceBlockSpan(const std::wstring& source, size_t pos, SourceRange* out);

}  // namespace mdv
