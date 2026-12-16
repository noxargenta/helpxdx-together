#pragma once

#include <Windows.h>
#include <cstdio>
#include <cstdint>
#include <memory>
#include <new>
#include <string_view>

namespace together::mhw::logfile {
inline constexpr DWORD limit = 10'000'000;
inline constexpr DWORD keep = limit / 2;

inline bool seek(HANDLE file, LONGLONG offset) noexcept {
    LARGE_INTEGER position{};
    position.QuadPart = offset;
    return SetFilePointerEx(file, position, nullptr, FILE_BEGIN) != 0;
}

// Read a bounded suffix, including the byte before the retention boundary.
// Only whole lines survive, even when the cut falls inside a UTF-8 character.
inline bool compact(HANDLE file, LONGLONG size, LONGLONG& end) noexcept {
    const DWORD bytes = size > keep ? keep + 1 : static_cast<DWORD>(size);
    std::unique_ptr<char[]> buffer(new (std::nothrow) char[bytes]);
    DWORD read{};
    if (!buffer || !seek(file, size - bytes) ||
        !ReadFile(file, buffer.get(), bytes, &read, nullptr) || read != bytes) return false;

    std::string_view tail(buffer.get(), bytes);
    if (size > keep) {
        const auto first = tail.find('\n');
        tail.remove_prefix(first == tail.npos ? tail.size() : first + 1);
    }
    const auto last = tail.rfind('\n');
    const DWORD complete = last == tail.npos ? 0 : static_cast<DWORD>(last + 1);
    DWORD written{};
    if (!seek(file, 0) || (complete && (!WriteFile(file, tail.data(), complete, &written, nullptr) ||
                                        written != complete)) || !SetEndOfFile(file)) return false;
    end = complete;
    return true;
}

inline bool writeLine(HANDLE file, const char* line, DWORD length) noexcept {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size)) return false;
    auto end = size.QuadPart;
    bool trim = end > limit - length;
    if (!trim && end > 0) {
        // A previous writer may have stopped in the middle of its last record.
        char last{};
        DWORD read{};
        if (!seek(file, end - 1) || !ReadFile(file, &last, 1, &read, nullptr) || read != 1) return false;
        trim = last != '\n';
    }
    if (trim && !compact(file, size.QuadPart, end)) return false;
    DWORD written{};
    if (WriteFile(file, line, length, &written, nullptr) && written == length) return true;
    // Best effort rollback of a partial append, e.g. when storage is full.
    if (seek(file, end)) SetEndOfFile(file);
    return false;
}

// Callers serialize writers. Never report errors through the logger itself.
inline bool append(const wchar_t* path, const char* event, std::uint32_t code = 0) noexcept {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    char suffix[16]{};
    if (code) std::snprintf(suffix, sizeof(suffix), " (0x%08X)", code);
    char line[1024]{};
    const int length = std::snprintf(line, sizeof(line), "%04u-%02u-%02u %02u:%02u:%02u.%03u %s%s\r\n",
        t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, event, suffix);
    if (length <= 0 || static_cast<std::size_t>(length) >= sizeof(line)) return false;
    const HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                   OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    const bool success = writeLine(file, line, static_cast<DWORD>(length));
    CloseHandle(file);
    return success;
}
} // namespace together::mhw::logfile
