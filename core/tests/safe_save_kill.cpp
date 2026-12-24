// WP-FIX-23 ctest safe_save.kill: a program that saves again and again is ended at random moments; after every end the save is whole, the last one it
// finished or the one it was writing, byte for byte.
//   safe_save_kill <save.sfs> <work dir> [kills] [--in-place]     the test; --in-place saves as KSP does, over the file (shows that the test can fail)
//   safe_save_kill --child <file> <log> [--in-place]              the program that is ended: saves `file` with a counter, appends each finished one
//   safe_save_kill --bench <save.sfs> <work dir> [times] [pause]  milliseconds of one save: serialisation, a write over the file, the safe write
// The parent ends only the process it has just started, by its handle (Windows) or process id.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "ksp/config/config_node.hpp"
#include "ksp/dotnet/safe_file.hpp"
#include "ksp/dotnet/text.hpp"
#include "ksp/save/game_persistence.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace ksp;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

double Ms(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); }

bool InPlaceWrite(const std::string& path, const std::string& bytes) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const size_t n = std::fwrite(bytes.data(), 1, bytes.size(), f);
    return std::fclose(f) == 0 && n == bytes.size();
}

// generation g of the save
std::string Generation(ConfigNode& base, long g) {
    base.SetValue("kspfix23_generation", std::to_string(g), true);
    return base.SaveToString(std::nullopt);
}

int Child(const std::string& file, const std::string& log, bool inPlace) {
    const ConfigNode::NodePtr base = ConfigNode::Load(file);
    if (!base) return 2;
    long g = std::atol(base->GetValue("kspfix23_generation").value_or("0").c_str());
    FILE* done = std::fopen(log.c_str(), "ab");
    if (!done) return 2;
    for (;;) {
        ++g;
        const std::string bytes = Generation(*base, g);
        if (!(inPlace ? InPlaceWrite(file, bytes) : dotnet::WriteFileSafe(file, bytes))) return 3;
        std::fprintf(done, "%ld\n", g);
        std::fflush(done);
    }
}

#ifdef _WIN32
using Process = HANDLE;
Process Start(const std::string& self, const std::string& file, const std::string& log, bool inPlace) {
    std::wstring line = L"\"" + dotnet::Utf8ToWide(self) + L"\" --child \"" + dotnet::Utf8ToWide(file) + L"\" \"" + dotnet::Utf8ToWide(log) + L"\"" +
                        (inPlace ? L" --in-place" : L"");
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(dotnet::Utf8ToWide(self).c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return nullptr;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}
bool Ended(Process p) { return WaitForSingleObject(p, 0) != WAIT_TIMEOUT; }
void Kill(Process p) {
    TerminateProcess(p, 9);
    WaitForSingleObject(p, INFINITE);
    CloseHandle(p);
}
#else
using Process = pid_t;
Process Start(const std::string& self, const std::string& file, const std::string& log, bool inPlace) {
    const pid_t pid = fork();
    if (pid == 0) {
        execl(self.c_str(), self.c_str(), "--child", file.c_str(), log.c_str(), inPlace ? "--in-place" : nullptr, static_cast<char*>(nullptr));
        _exit(127);
    }
    return pid < 0 ? 0 : pid;
}
bool Ended(Process p) {
    siginfo_t info{};
    return waitid(P_PID, static_cast<id_t>(p), &info, WEXITED | WNOHANG | WNOWAIT) == 0 && info.si_pid != 0;
}
void Kill(Process p) {
    kill(p, SIGKILL);
    waitpid(p, nullptr, 0);
}
#endif

long LastFinished(const std::string& log) {
    const std::string text = dotnet::ReadAllBytes(log).value_or("");
    const size_t end = text.find_last_of('\n');
    if (end == std::string::npos) return 0;
    const size_t start = end == 0 ? std::string::npos : text.find_last_of('\n', end - 1);
    return std::atol(text.c_str() + (start == std::string::npos ? 0 : start + 1));
}

int Temps(const fs::path& dir) {
    int n = 0;
    for (const auto& e : fs::directory_iterator(dir))
        if (e.path().extension() == ".tmp") ++n;
    return n;
}

int Test(const std::string& self, const std::string& save, const fs::path& work, int kills, bool inPlace) {
    fs::remove_all(work);
    fs::create_directories(work);
    const std::string file = (work / "persistent.sfs").generic_string(), log = (work / "finished.log").generic_string();
    const ConfigNode::NodePtr base = ConfigNode::Load(save);
    if (!base || !dotnet::WriteFileSafe(file, Generation(*base, 0))) return 2;
    const unsigned seed = std::random_device{}();
    std::mt19937 random(seed);
    int broken = 0, midWrite = 0;
    double loop = 20.0;  // the child's time per save, measured below: the ends are spread over two of them
    long last = 0;
    for (int i = 0; i < kills; ++i) {
        fs::remove(log);
        const Process child = Start(self, file, log, inPlace);
        if (!child) return 2;
        const Clock::time_point limit = Clock::now() + std::chrono::seconds(60);
        while (LastFinished(log) == 0 && !Ended(child) && Clock::now() < limit) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        const long first = LastFinished(log);
        if (first == 0 && !(inPlace && broken > 0)) {
            std::printf("FAIL: the program did not save (kill %d)\n", i);
            Kill(child);
            return 1;
        }
        const Clock::time_point from = Clock::now();
        std::this_thread::sleep_for(std::chrono::microseconds(std::uniform_int_distribution<int>(0, static_cast<int>(2000.0 * loop))(random)));
        Kill(child);
        const long finished = LastFinished(log);
        if (finished > first) loop = std::clamp(Ms(from, Clock::now()) / static_cast<double>(finished - first), 2.0, 200.0);
        if (Temps(work) > 0) ++midWrite;
        const std::string bytes = dotnet::ReadAllBytes(file).value_or("");
        bool whole = false;
        for (const long g : {finished, finished + 1})
            if (!whole && finished > 0 && bytes == Generation(*base, g)) whole = true, last = g;
        if (!whole) {
            ++broken;
            std::printf("kill %d: neither save %ld nor %ld (%zu bytes)\n", i, finished, finished + 1, bytes.size());
            if (!dotnet::WriteFileSafe(file, Generation(*base, ++last))) return 2;
        }
    }
    // the next save removes what the ended programs left
    if (!dotnet::WriteFileSafe(file, Generation(*base, last + 1))) return 2;
    const int left = Temps(work);
    std::printf("seed %u: %d kills, %ld saves, %zu bytes each, %d ended with a temporary file in the folder, %d broken, %d temporary files left\n", seed,
                kills, last, dotnet::ReadAllBytes(file).value_or("").size(), midWrite, broken, left);
    return broken == 0 && left == 0 ? 0 : 1;
}

int Bench(const std::string& save, const fs::path& work, int times, int pauseMs) {
    fs::create_directories(work);
    const std::string file = (work / "bench.sfs").generic_string();
    const ConfigNode::NodePtr node = ConfigNode::Load(save);
    if (!node) return 2;
    std::vector<double> serialise, plain, safe, copy, safeCopy, check;
    const std::string backup = (work / "bench.copy.sfs").generic_string();
    std::string bytes;
    for (int i = 0; i < times; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(pauseMs));  // a game saves minutes apart, not back to back
        const auto a = Clock::now();
        bytes = node->SaveToString(std::nullopt);
        const auto b = Clock::now();
        if (!InPlaceWrite(file, bytes)) return 3;
        const auto c = Clock::now();
        if (!dotnet::WriteFileSafe(file, bytes)) return 3;
        const auto d = Clock::now();
        // the backup of BACKUP mode (GamePersistence.cs:84) and the check of a loaded save
        fs::copy_file(file, backup, fs::copy_options::overwrite_existing);
        const auto e = Clock::now();
        if (!dotnet::CopyFileSafe(file, backup)) return 3;
        const auto f = Clock::now();
        if (!GamePersistence::DamageOfSaveText(bytes).empty()) return 3;
        const auto g = Clock::now();
        copy.push_back(Ms(d, e));
        safeCopy.push_back(Ms(e, f));
        check.push_back(Ms(f, g));
        serialise.push_back(Ms(a, b));
        plain.push_back(Ms(b, c));
        safe.push_back(Ms(c, d));
    }
    const auto print = [](const char* name, std::vector<double>& v) {
        std::sort(v.begin(), v.end());
        std::printf("  %-16s median %7.2f ms, 95 %% %7.2f ms, worst %7.2f ms\n", name, v[v.size() / 2], v[v.size() * 95 / 100], v.back());
    };
    std::printf("%s: %zu bytes, %d times, %d ms apart\n", save.c_str(), bytes.size(), times, pauseMs);
    print("serialise", serialise);
    print("write in place", plain);
    print("safe write", safe);
    print("backup copy", copy);
    print("safe backup copy", safeCopy);
    print("damage check", check);
    fs::remove(backup);
    fs::remove(file);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 4 && std::strcmp(argv[1], "--child") == 0) return Child(argv[2], argv[3], argc > 4 && std::strcmp(argv[4], "--in-place") == 0);
    if (argc >= 4 && std::strcmp(argv[1], "--bench") == 0) return Bench(argv[2], fs::path(argv[3]), argc > 4 ? std::atoi(argv[4]) : 50, argc > 5 ? std::atoi(argv[5]) : 0);
    if (argc < 3) {
        std::printf("usage: safe_save_kill save.sfs work_dir [kills] [--in-place]\n");
        return 2;
    }
    const bool inPlace = std::strcmp(argv[argc - 1], "--in-place") == 0;
    const int kills = argc > 3 && std::strcmp(argv[3], "--in-place") != 0 ? std::atoi(argv[3]) : 250;
    return Test(fs::absolute(argv[0]).generic_string(), argv[1], fs::path(argv[2]), kills, inPlace);
}
