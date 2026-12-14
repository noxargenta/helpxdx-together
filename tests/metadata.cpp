#include "game.hpp"

#include <filesystem>
#include <fstream>
#include <cstdio>

namespace together::mhw {
SaveStamp saveStampAtRoot(const wchar_t* root, Id me) noexcept;
}

int main() {
    namespace fs = std::filesystem;
    using namespace together::mhw;
    // A fresh tree in the test build directory, never the Steam library.
    const auto root = fs::current_path() / (L"模拟 Steam " + std::to_wstring(GetCurrentProcessId()));
    if (!fs::create_directory(root)) return 1;
    const auto dir = root / L"userdata" / L"1234" / L"582010" / L"remote";
    fs::create_directories(dir);
    const auto file = dir / L"SAVEDATA1000";
    constexpr together::Id me = 0x0110000100000000ULL + 1234;
    auto read = [&] { return saveStampAtRoot(root.c_str(), me); };
    if (read() != SaveStamp{}) return 2;
    { std::ofstream(file, std::ios::binary) << "fixture"; }
    const auto first = read();
    if (first.size != 7 || !first.modified || read() != first) return 3;
    if (saveStampAtRoot(root.c_str(), me + 1) != SaveStamp{}) return 4;
    fs::last_write_time(file, fs::last_write_time(file) - std::chrono::seconds(5));
    if (first.modified == read().modified || read().size != 7) return 5;
    { std::ofstream(file, std::ios::binary | std::ios::app) << "2"; }
    if (read().size != 8) return 6;
    fs::remove(file);
    if (read() != SaveStamp{}) return 7;
    for (auto p = dir; p != root; p = p.parent_path()) fs::remove(p);
    fs::remove(root);
    std::puts("Observed metadata transitions on synthetic local data");
}
