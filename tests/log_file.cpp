#include "log_file.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;
using together::mhw::logfile::append;
#define REQUIRE(check) do { if (!(check)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #check); return 1; } } while (false)

std::string readFile(const fs::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), {});
}

int main() {
    const auto dir = fs::current_path() / (L"log_fixture_中文_" + std::to_wstring(GetCurrentProcessId()) +
                                           L"_" + std::to_wstring(GetTickCount64()));
    REQUIRE(fs::create_directory(dir));
    const auto file = dir / L"helpxdx-together.log";
    REQUIRE(append(file.c_str(), "首次启动", 0x123));
    REQUIRE(readFile(file).ends_with(" 首次启动 (0x00000123)\r\n"));

    // The retained tail starts in a multibyte character and ends in a partial line.
    const std::string line = "原版任务选择界面已就绪\r\n";
    {
        std::ofstream legacy(file, std::ios::binary | std::ios::trunc);
        legacy << "oldest\r\n";
        for (int i = 0; i < 500000; ++i) legacy << line;
        legacy << "最新记录\r\n" << "\xE4\xB8";
        REQUIRE(legacy.good());
    }
    REQUIRE(fs::file_size(file) > 10000000);
    REQUIRE(append(file.c_str(), "continued"));
    REQUIRE(fs::file_size(file) <= 10000000);
    {
        const std::string data = readFile(file);
        std::string_view rest(data);
        REQUIRE(rest.starts_with(line));
        while (rest.starts_with(line)) rest.remove_prefix(line.size());
        REQUIRE(rest.starts_with("最新记录\r\n"));
        REQUIRE(rest.ends_with(" continued\r\n") && rest.find('\xE4') == std::string_view::npos);
    }

    // Cross the limit repeatedly with real appends. A second history file would
    // violate the single-file budget even if the current file stayed small.
    const auto message = std::string(850, 'x') + "自动跟随";
    auto size = fs::file_size(file);
    unsigned rolls = 0;
    for (int i = 0; i < 15000; ++i) {
        REQUIRE(append(file.c_str(), message.c_str()));
        const auto current = fs::file_size(file);
        REQUIRE(current <= 10000000);
        if (current < size) ++rolls;
        size = current;
    }
    REQUIRE(rolls >= 2);
    REQUIRE(std::distance(fs::directory_iterator(dir), fs::directory_iterator{}) == 1);
    {
        std::ifstream stream(file, std::ios::binary);
        std::string entry;
        unsigned lines = 0;
        while (std::getline(stream, entry)) {
            REQUIRE(entry.size() == message.size() + 25 && entry.substr(24) == message + "\r");
            ++lines;
        }
        REQUIRE(lines > 5000);
    }
    HANDLE lock = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    REQUIRE(lock != INVALID_HANDLE_VALUE);
    REQUIRE(!append(file.c_str(), "blocked"));
    CloseHandle(lock);
    REQUIRE(fs::file_size(file) == size);
    REQUIRE(append(file.c_str(), "恢复"));
    REQUIRE(readFile(file).ends_with(" 恢复\r\n"));
    REQUIRE(fs::remove(file));
    REQUIRE(fs::remove(dir));
    return 0;
}
