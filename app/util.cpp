// app/util.cpp
// 职责：读文件、识别编码、按原编码写回（安全写盘）、取文件名。
// 作者：by Mr lin · 最后修改：2026-12-17

#include "util.h"

#include <windows.h>

#include <algorithm>
#include <vector>

namespace mdv {
namespace {

constexpr size_t kMaxFileBytes = 32u * 1024u * 1024u;

bool ConvertMultiByte(UINT codePage, DWORD flags, const char* data, int len, std::wstring* out) {
    if (len <= 0) {
        out->clear();
        return true;
    }
    int need = MultiByteToWideChar(codePage, flags, data, len, nullptr, 0);
    if (need <= 0) {
        return false;
    }
    std::wstring result(static_cast<size_t>(need), L'\0');
    int got = MultiByteToWideChar(codePage, flags, data, len, &result[0], need);
    if (got <= 0) {
        return false;
    }
    result.resize(static_cast<size_t>(got));
    *out = result;
    return true;
}

std::wstring SystemMessage(DWORD code) {
    wchar_t* buffer = nullptr;
    DWORD len = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                   FORMAT_MESSAGE_IGNORE_INSERTS,
                               nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                               reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::wstring msg;
    if (len > 0 && buffer) {
        msg.assign(buffer, len);
        while (!msg.empty() && (msg.back() == L'\r' || msg.back() == L'\n' || msg.back() == L' ')) {
            msg.pop_back();
        }
    }
    LocalFree(buffer);
    return msg;
}

void AppendUtf16(std::vector<unsigned char>* out, const std::wstring& text, bool bigEndian) {
    out->push_back(bigEndian ? 0xFE : 0xFF);
    out->push_back(bigEndian ? 0xFF : 0xFE);
    for (wchar_t ch : text) {
        const unsigned int v = static_cast<unsigned int>(static_cast<uint16_t>(ch));
        if (bigEndian) {
            out->push_back(static_cast<unsigned char>(v >> 8));
            out->push_back(static_cast<unsigned char>(v & 0xFF));
        } else {
            out->push_back(static_cast<unsigned char>(v & 0xFF));
            out->push_back(static_cast<unsigned char>(v >> 8));
        }
    }
}

// 把文字按指定编码变成字节流（含 BOM）。转换失败给出中文原因。
bool EncodeText(const std::wstring& text, FileEncoding encoding,
                std::vector<unsigned char>* out, std::wstring* error) {
    out->clear();
    const int len = static_cast<int>(text.size());

    if (encoding == FileEncoding::Utf16LE) {
        AppendUtf16(out, text, false);
        return true;
    }
    if (encoding == FileEncoding::Utf16BE) {
        AppendUtf16(out, text, true);
        return true;
    }

    const bool utf8 = (encoding == FileEncoding::Utf8 || encoding == FileEncoding::Utf8Bom);
    if (encoding == FileEncoding::Utf8Bom) {
        out->push_back(0xEF);
        out->push_back(0xBB);
        out->push_back(0xBF);
    }
    if (len == 0) {
        return true;
    }

    const UINT codePage = utf8 ? CP_UTF8 : CP_ACP;
    const DWORD flags = utf8 ? 0 : WC_NO_BEST_FIT_CHARS;
    BOOL usedDefault = FALSE;
    // 先量出需要的字节数，再真正转换
    const int needBytes = WideCharToMultiByte(codePage, flags, text.data(), len, nullptr, 0, nullptr,
                                              utf8 ? nullptr : &usedDefault);
    if (needBytes <= 0) {
        if (error) {
            *error = utf8 ? L"UTF-8 编码失败" : L"无法按系统编码（ANSI）保存";
        }
        return false;
    }
    if (!utf8 && usedDefault) {
        if (error) {
            *error = L"文本含有系统编码（ANSI/GBK）无法保存的字符";
        }
        return false;
    }
    const size_t offset = out->size();
    out->resize(offset + static_cast<size_t>(needBytes));
    const int got = WideCharToMultiByte(codePage, flags, text.data(), len,
                                        reinterpret_cast<char*>(out->data() + offset), needBytes,
                                        nullptr, utf8 ? nullptr : &usedDefault);
    if (got <= 0 || (!utf8 && usedDefault)) {
        if (error) {
            *error = utf8 ? L"UTF-8 编码失败" : L"文本含有系统编码（ANSI/GBK）无法保存的字符";
        }
        out->resize(offset);
        return false;
    }
    out->resize(offset + static_cast<size_t>(got));
    return true;
}

}  // namespace

bool ReadTextFile(const std::wstring& path, std::wstring* out, std::wstring* error,
                  FileEncoding* encoding) {
    if (out) {
        out->clear();
    }
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error) {
            *error = SystemMessage(GetLastError());
        }
        return false;
    }

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size)) {
        if (error) {
            *error = SystemMessage(GetLastError());
        }
        CloseHandle(file);
        return false;
    }
    if (size.QuadPart > static_cast<LONGLONG>(kMaxFileBytes)) {
        if (error) {
            *error = L"文件超过 32 MB，暂不支持";
        }
        CloseHandle(file);
        return false;
    }

    std::vector<char> data(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    bool ok = true;
    if (!data.empty()) {
        ok = ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &read, nullptr) != 0;
    }
    CloseHandle(file);
    if (!ok) {
        if (error) {
            *error = SystemMessage(GetLastError());
        }
        return false;
    }
    data.resize(read);

    const size_t n = data.size();
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data.data());

    // BOM 优先
    if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) {
        if (!ConvertMultiByte(CP_UTF8, 0, data.data() + 3, static_cast<int>(n - 3), out)) {
            if (error) {
                *error = L"UTF-8 解码失败";
            }
            return false;
        }
        if (encoding) {
            *encoding = FileEncoding::Utf8Bom;
        }
        return true;
    }
    if (n >= 2 && p[0] == 0xFF && p[1] == 0xFE) {
        size_t count = (n - 2) / 2;
        std::wstring result(count, L'\0');
        if (count) {
            memcpy(&result[0], data.data() + 2, count * 2);
        }
        if (out) {
            *out = result;
        }
        if (encoding) {
            *encoding = FileEncoding::Utf16LE;
        }
        return true;
    }
    if (n >= 2 && p[0] == 0xFE && p[1] == 0xFF) {
        size_t count = (n - 2) / 2;
        std::wstring result(count, L'\0');
        for (size_t i = 0; i < count; ++i) {
            unsigned char hi = p[2 + i * 2];
            unsigned char lo = p[3 + i * 2];
            result[i] = static_cast<wchar_t>((hi << 8) | lo);
        }
        if (out) {
            *out = result;
        }
        if (encoding) {
            *encoding = FileEncoding::Utf16BE;
        }
        return true;
    }

    // 含 NUL 字节按非文本处理
    bool hasNul = false;
    for (size_t i = 0; i < n; ++i) {
        if (data[i] == '\0') {
            hasNul = true;
            break;
        }
    }
    if (hasNul) {
        if (error) {
            *error = L"不是文本文件";
        }
        return false;
    }

    // UTF-8 合法就用 UTF-8，否则回退系统 ANSI 代码页
    if (ConvertMultiByte(CP_UTF8, MB_ERR_INVALID_CHARS, data.data(), static_cast<int>(n), out)) {
        if (encoding) {
            *encoding = FileEncoding::Utf8;
        }
        return true;
    }
    if (ConvertMultiByte(CP_ACP, 0, data.data(), static_cast<int>(n), out)) {
        if (encoding) {
            *encoding = FileEncoding::Ansi;
        }
        return true;
    }
    if (error) {
        *error = L"无法识别文件编码";
    }
    return false;
}

bool WriteTextFile(const std::wstring& path, const std::wstring& text, FileEncoding encoding,
                   std::wstring* error) {
    // 只读文件直接拒绝，原文件不动
    DWORD attr = GetFileAttributesW(path.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_READONLY)) {
        if (error) {
            *error = L"文件是只读的";
        }
        return false;
    }

    std::vector<unsigned char> bytes;
    if (!EncodeText(text, encoding, &bytes, error)) {
        return false;
    }

    // 1. 写同目录临时文件（与目标同盘，替换才是原子的）
    std::wstring tmp = path + L".mdview." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error) {
            *error = SystemMessage(GetLastError());
        }
        return false;
    }

    bool ok = true;
    DWORD writeError = 0;
    size_t offset = 0;
    while (offset < bytes.size()) {
        const DWORD chunk =
            static_cast<DWORD>(std::min<size_t>(bytes.size() - offset, 16u * 1024u * 1024u));
        DWORD written = 0;
        if (!WriteFile(file, bytes.data() + offset, chunk, &written, nullptr) || written == 0) {
            ok = false;
            writeError = GetLastError();
            break;
        }
        offset += written;
    }
    if (ok && !FlushFileBuffers(file)) {
        ok = false;
        writeError = GetLastError();
    }
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(tmp.c_str());
        if (error) {
            *error = (writeError != 0) ? SystemMessage(writeError) : L"写入失败";
        }
        return false;
    }

    // 2. 整体替换原文件。ReplaceFileW 保留原文件的 ACL 等属性；目标不存在时直接改名。
    bool replaced = false;
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        replaced = ReplaceFileW(path.c_str(), tmp.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS,
                                nullptr, nullptr) != 0;
    }
    if (!replaced) {
        replaced = MoveFileExW(tmp.c_str(), path.c_str(),
                               MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    }
    if (!replaced) {
        const DWORD e = GetLastError();
        DeleteFileW(tmp.c_str());
        if (error) {
            *error = SystemMessage(e);
        }
        return false;
    }
    return true;
}

bool GetFileStamp(const std::wstring& path, FileStamp* stamp) {
    if (!stamp) {
        return false;
    }
    *stamp = FileStamp{};
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
        return false;
    }
    stamp->exists = true;
    stamp->writeTime = (static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) |
                       static_cast<uint64_t>(data.ftLastWriteTime.dwLowDateTime);
    stamp->size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) |
                  static_cast<uint64_t>(data.nFileSizeLow);
    return true;
}

bool SameFileStamp(const FileStamp& a, const FileStamp& b) {
    return a.exists && b.exists && a.writeTime == b.writeTime && a.size == b.size;
}

bool CopyTextToClipboard(const std::wstring& text) {
    if (text.empty()) {
        return false;
    }
    if (!OpenClipboard(nullptr)) {
        return false;
    }
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!mem) {
        CloseClipboard();
        return false;
    }
    void* dst = GlobalLock(mem);
    if (!dst) {
        GlobalFree(mem);
        CloseClipboard();
        return false;
    }
    memcpy(dst, text.c_str(), bytes);
    GlobalUnlock(mem);
    if (!SetClipboardData(CF_UNICODETEXT, mem)) {
        GlobalFree(mem);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

bool ReadTextFromClipboard(std::wstring* text) {
    if (!text || !IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        return false;
    }
    if (!OpenClipboard(nullptr)) {
        return false;
    }
    bool ok = false;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (data) {
        const wchar_t* src = static_cast<const wchar_t*>(GlobalLock(data));
        if (src) {
            *text = src;
            GlobalUnlock(data);
            ok = true;
        }
    }
    CloseClipboard();
    return ok;
}

std::wstring FileNameFromPath(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) {
        return path;
    }
    return path.substr(pos + 1);
}

}  // namespace mdv
