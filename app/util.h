// app/util.h
// 职责：文件读取与编码识别、路径小工具。
// 作者：by Mr lin · 最后修改：2026-12-10

#pragma once

#include <string>

namespace mdv {

// 读文本文件。支持 UTF-8（含 BOM）、UTF-16 LE/BE、系统 ANSI 回退。失败时 error 写明原因。
bool ReadTextFile(const std::wstring& path, std::wstring* out, std::wstring* error);

// 取文件名（不含目录）
std::wstring FileNameFromPath(const std::wstring& path);

// 复制文字到剪贴板
bool CopyTextToClipboard(const std::wstring& text);

}  // namespace mdv
