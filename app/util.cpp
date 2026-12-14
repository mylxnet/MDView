// app/util.cpp
// 职责：读文件、识别编码、取文件名。
// 作者：by Mr lin · 最后修改：2026-12-10

#include "util.h"

#include <windows.h>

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

}  // namespace

bool ReadTextFile(const std::wstring& path, std::wstring* out, std::wstring* error) {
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
        return true;
    }
    if (ConvertMultiByte(CP_ACP, 0, data.data(), static_cast<int>(n), out)) {
        return true;
    }
    if (error) {
        *error = L"无法识别文件编码";
    }
    return false;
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

std::wstring FileNameFromPath(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) {
        return path;
    }
    return path.substr(pos + 1);
}

}  // namespace mdv
