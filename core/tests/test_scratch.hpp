#pragma once
// The tests' folder below %TEMP%: one per process, removed at its end. ctest runs the same case in several processes at once (a unit shard
// and the unit.random_order seeds), and two worktrees do too: with a fixed name one process loads or deletes the files of the other.
#include <filesystem>
#include <random>
#include <string>
#include <system_error>

namespace kspcore_tests {

inline const std::filesystem::path& ProcessScratch() {
    struct Dir {
        std::filesystem::path path = std::filesystem::temp_directory_path() / ("kspcore_tests_" + std::to_string(std::random_device{}()));
        Dir() { std::filesystem::create_directories(path); }
        ~Dir() {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }
    };
    static const Dir dir;
    return dir.path;
}

}  // namespace kspcore_tests
