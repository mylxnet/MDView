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

}  // namespace mdv
