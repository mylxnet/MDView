// app/util.h
// 职责：文件读写与编码识别、原子写盘、文件时间戳、路径小工具。
// 作者：by Mr lin · 最后修改：2026-12-17

#pragma once

#include <cstdint>
#include <string>

namespace mdv {

// 文本文件编码。读文件时识别，保存时按原编码写回。
enum class FileEncoding {
    Utf8,     // UTF-8 无 BOM
    Utf8Bom,  // UTF-8 带 BOM
    Utf16LE,  // UTF-16 LE 带 BOM
    Utf16BE,  // UTF-16 BE 带 BOM
    Ansi,     // 系统 ANSI 代码页（中文系统为 GBK）
};

// 磁盘文件的修改时间与大小，用来发现“文件被别的程序改过”。
struct FileStamp {
    bool exists = false;
    uint64_t writeTime = 0;
    uint64_t size = 0;
};

// 读文本文件。支持 UTF-8（含 BOM）、UTF-16 LE/BE、系统 ANSI 回退。
// encoding 可为空；非空时写回识别到的编码。失败时 error 写明原因。
bool ReadTextFile(const std::wstring& path, std::wstring* out, std::wstring* error,
                  FileEncoding* encoding = nullptr);

// 按 encoding 写文本文件（安全写盘）：先写同目录临时文件并刷盘，再整体替换原文件。
// 只读文件、编码失败、磁盘错误时返回 false 并在 error 写明原因，原文件不动。
bool WriteTextFile(const std::wstring& path, const std::wstring& text, FileEncoding encoding,
                   std::wstring* error);

// 取文件时间戳与大小；文件不存在时 exists = false
bool GetFileStamp(const std::wstring& path, FileStamp* stamp);

// 两个时间戳是否表示同一个文件状态（都存在且时间、大小相同）
bool SameFileStamp(const FileStamp& a, const FileStamp& b);

// 取文件名（不含目录）
std::wstring FileNameFromPath(const std::wstring& path);

// 复制文字到剪贴板
bool CopyTextToClipboard(const std::wstring& text);

// 从剪贴板读文字（无文本时返回 false）
bool ReadTextFromClipboard(std::wstring* text);

}  // namespace mdv
