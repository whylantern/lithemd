#include "platform/win32/file_atomic.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cstdio>

namespace lithemd::platform {
namespace {

std::wstring LastErrorText(DWORD code) {
    wchar_t* buffer = nullptr;
    DWORD len = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                   FORMAT_MESSAGE_IGNORE_INSERTS,
                               nullptr, code, 0, reinterpret_cast<wchar_t*>(&buffer), 0,
                               nullptr);
    std::wstring text;
    if (len && buffer) {
        text.assign(buffer, len);
        while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' ||
                                 text.back() == L' '))
            text.pop_back();
    }
    if (buffer) LocalFree(buffer);
    if (text.empty()) text = L"error " + std::to_wstring(code);
    return text;
}

bool WriteAll(HANDLE file, const std::vector<uint8_t>& bytes) {
    size_t offset = 0;
    while (offset < bytes.size()) {
        DWORD chunk = static_cast<DWORD>(
            std::min<size_t>(bytes.size() - offset, 1u << 20));
        DWORD written = 0;
        if (!WriteFile(file, bytes.data() + offset, chunk, &written, nullptr) ||
            written != chunk) {
            return false;
        }
        offset += written;
    }
    return true;
}

}  // namespace

uint64_t FileWriteTimeUtc(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
    return (static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) |
           data.ftLastWriteTime.dwLowDateTime;
}

bool IsFileWritable(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return false;
    if (attrs & FILE_ATTRIBUTE_READONLY) return false;
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) return false;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    CloseHandle(file);
    return true;
}

bool SaveFileAtomic(const std::wstring& path, const std::vector<uint8_t>& bytes,
                    std::wstring* error, bool overwrite) {
    if (error) error->clear();
    if (path.empty()) {
        if (error) *error = L"empty path";
        return false;
    }

    static std::atomic<unsigned> tempSequence{0};
    std::wstring temp;
    HANDLE file = INVALID_HANDLE_VALUE;
    DWORD createError = ERROR_SUCCESS;
    for (int attempt = 0; attempt < 32; attempt++) {
        unsigned sequence = ++tempSequence;
        wchar_t suffix[48];
        swprintf(suffix, 48, L".lmd%lx-%x", static_cast<unsigned long>(GetCurrentProcessId()),
                 sequence);
        temp = path + suffix;
        file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) break;
        createError = GetLastError();
        if (createError != ERROR_FILE_EXISTS && createError != ERROR_ALREADY_EXISTS) break;
    }
    if (file == INVALID_HANDLE_VALUE) {
        if (error) *error = LastErrorText(createError);
        return false;
    }

    bool ok = WriteAll(file, bytes);
    if (ok) ok = FlushFileBuffers(file) != FALSE;
    DWORD writeError = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(temp.c_str());
        if (error) *error = LastErrorText(writeError);
        return false;
    }

    if (!overwrite) {
        if (MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
        DWORD moveError = GetLastError();
        DeleteFileW(temp.c_str());
        if (error) *error = LastErrorText(moveError);
        return false;
    }
    if (ReplaceFileW(path.c_str(), temp.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS,
                     nullptr, nullptr)) {
        return true;
    }
    DWORD replaceError = GetLastError();
    if (replaceError == ERROR_FILE_NOT_FOUND || replaceError == ERROR_PATH_NOT_FOUND) {
        if (MoveFileExW(temp.c_str(), path.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        replaceError = GetLastError();
    }
    DeleteFileW(temp.c_str());
    if (error) *error = LastErrorText(replaceError);
    return false;
}

}  // namespace lithemd::platform
