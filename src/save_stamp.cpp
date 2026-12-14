#include "game.hpp"

#include <cwchar>

namespace together::mhw {
SaveStamp saveStampAtRoot(const wchar_t* root, Id me) noexcept;
// Observe file metadata only. Never open the save, lock it, or read its content.
SaveStamp saveStamp(Id me) noexcept {
    if (!me) return {};
    // Steam's user data is under the client installation, even for other libraries.
    static wchar_t root[MAX_PATH]{};
    if (!root[0]) {
        wchar_t path[MAX_PATH]{};
        DWORD len = sizeof(path);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath",
                         RRF_RT_REG_SZ, nullptr, path, &len) != ERROR_SUCCESS || !path[0]) {
            const auto client = GetModuleHandleW(L"steamclient64.dll");
            if (!client) return {};
            const auto n = GetModuleFileNameW(client, path, MAX_PATH);
            if (!n || n >= MAX_PATH) return {};
            auto last = std::wcsrchr(path, L'\\');
            if (!last) return {};
            *last = 0;
        }
        for (auto& c : path) if (c == L'/') c = L'\\';
        if (!path[0] || path[1] != L':' || path[2] != L'\\') return {};
        std::wmemcpy(root, path, MAX_PATH);
    }
    return saveStampAtRoot(root, me);
}

SaveStamp saveStampAtRoot(const wchar_t* root, Id me) noexcept {
    wchar_t file[MAX_PATH + 80]{};
    if (!root || !root[0] || !me || std::wcslen(root) >= MAX_PATH) return {};
    if (swprintf_s(file, L"%ls\\userdata\\%u\\582010\\remote\\SAVEDATA1000", root,
                   static_cast<unsigned>(me)) < 0) return {};
    WIN32_FILE_ATTRIBUTE_DATA attr{};
    if (!GetFileAttributesExW(file, GetFileExInfoStandard, &attr) ||
        (attr.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return {};
    return {(Id{attr.ftLastWriteTime.dwHighDateTime} << 32) | attr.ftLastWriteTime.dwLowDateTime,
            (Id{attr.nFileSizeHigh} << 32) | attr.nFileSizeLow};
}
} // namespace together::mhw
