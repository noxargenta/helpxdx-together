#include <Windows.h>
#include <filesystem>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <iterator>

// Exercise the real release DLL in this small offline process. It has none
// of the game's hook sites, Steam interfaces, save files or other plugins.
int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 1;
    namespace fs = std::filesystem;
    const fs::path dir = fs::current_path() / "loader_fixture";
    fs::create_directories(dir);
    const auto lib = dir / "fixture-plugin.dll";
    const auto log = dir / "fixture-plugin.log";
    fs::copy_file(argv[1], lib, fs::copy_options::overwrite_existing);
    if (!std::ofstream(log, std::ios::trunc)) return 2;
    const auto mod = LoadLibraryW(lib.c_str());
    if (!mod) return 3;
    using Start = bool (*)();
    const auto proc = GetProcAddress(mod, "Load");
    Start start{};
    static_assert(sizeof(start) == sizeof(proc));
    std::memcpy(&start, &proc, sizeof(proc));
    if (!start || !start() || !start()) return 4;
    const auto limit = GetTickCount64() + 10000;
    while (GetTickCount64() < limit) {
        Sleep(50);
        std::ifstream file(log);
        std::string text((std::istreambuf_iterator<char>(file)), {});
        if (text.find("loaded - log only") == std::string::npos) continue;
        std::puts(text.c_str());
        if (text.find("helpxdx-together " TOGETHER_VERSION " - loaded") == std::string::npos ||
            text.find("capabilities host=0 follow=0 commands=0") == std::string::npos ||
            text.find("disabled") != std::string::npos) return 5;
        unsigned attempts{};
        for (std::size_t pos = 0; (pos = text.find("hook unavailable at RVA", pos)) != std::string::npos; ++pos)
            ++attempts;
        if (attempts != 8) return 6;
        if (!FreeLibrary(mod) || GetModuleHandleW(lib.c_str()) != mod || !start()) return 7;
        return 0;
    }
    return 8;
}
