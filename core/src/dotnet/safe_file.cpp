// WP-FIX-23: see include/ksp/dotnet/safe_file.hpp.
#include "ksp/dotnet/safe_file.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <set>
#include <system_error>
#include <thread>
#include <vector>

#include "ksp/core/log.hpp"
#include "ksp/dotnet/text.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ksp::dotnet {

namespace fs = std::filesystem;

std::function<int(SafeWriteStep)> SafeWriteFault;

std::filesystem::path LongPathFromUtf8(std::string_view utf8) {
#ifdef _WIN32
    const std::wstring wide = Utf8ToWide(utf8);
    if (wide.empty() || wide.rfind(L"\\\\?\\", 0) == 0) return fs::path(wide);
    const DWORD need = GetFullPathNameW(wide.c_str(), 0, nullptr, nullptr);
    // 248: the limit for a folder; below it nothing changes
    if (need == 0 || need <= 248) return fs::path(wide);
    std::wstring full(need, L'\0');
    const DWORD n = GetFullPathNameW(wide.c_str(), need, full.data(), nullptr);
    if (n == 0 || n >= need) return fs::path(wide);
    full.resize(n);
    if (full.rfind(L"\\\\", 0) == 0) return fs::path(L"\\\\?\\UNC\\" + full.substr(2));
    return fs::path(L"\\\\?\\" + full);
#else
    return PathFromUtf8(utf8);
#endif
}

namespace {

constexpr const char* kTempPrefix = "~kspsave-";
constexpr const char* kTempSuffix = ".tmp";
// a file that an indexer or a virus scanner holds is free again within moments: 5 more attempts, 315 ms in all
constexpr int kRetryDelaysMs[] = {5, 10, 20, 40, 80, 160};

std::mutex g_mutex;
std::set<std::string> g_inFlight;  // names of this process's temporary files that are being written
std::atomic<unsigned> g_sequence{0};

#ifdef _WIN32
unsigned long CurrentPid() { return GetCurrentProcessId(); }
bool ProcessAlive(unsigned long pid) {
    const HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (h == nullptr) return GetLastError() == ERROR_ACCESS_DENIED;
    const bool alive = WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
    CloseHandle(h);
    return alive;
}
int LastError() { return static_cast<int>(GetLastError()); }
bool Transient(int e) {
    return e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION || e == ERROR_ACCESS_DENIED || e == ERROR_USER_MAPPED_FILE;
}
#else
unsigned long CurrentPid() { return static_cast<unsigned long>(getpid()); }
bool ProcessAlive(unsigned long pid) { return kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM; }
int LastError() { return errno; }
bool Transient(int e) { return e == EINTR || e == EBUSY || e == EAGAIN || e == ETXTBSY; }
#endif

int Fault(SafeWriteStep step) { return SafeWriteFault ? SafeWriteFault(step) : 0; }

std::string ErrorText(int code) { return std::system_category().message(code) + " (" + std::to_string(code) + ")"; }

bool Report(std::string* error, const std::string& path, const char* step, int code) {
    const std::string text = std::string("could not ") + step + " '" + path + "': " + ErrorText(code);
    log::Error("[SafeWrite]: " + text + "; the file is as it was");
    if (error != nullptr) *error = text;
    return false;
}

// `attempt` returns 0 or a system error
template <class F>
int Retried(F&& attempt) {
    int code = attempt();
    for (const int delay : kRetryDelaysMs) {
        if (code == 0 || !Transient(code)) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(delay));
        code = attempt();
    }
    return code;
}

std::string FolderOf(const std::string& path) {
    const size_t sep = path.find_last_of("/\\");
    if (sep == std::string::npos) return ".";
    return path.substr(0, sep + 1);
}

std::string NewTempPath(const std::string& target) {
    std::string folder = FolderOf(target);
    if (folder == ".") folder = "./";
    const std::string name = kTempPrefix + std::to_string(CurrentPid()) + "-" + std::to_string(g_sequence++) + kTempSuffix;
    const std::lock_guard<std::mutex> lock(g_mutex);
    g_inFlight.insert(name);
    return folder + name;
}

struct TempFile {
    std::string path;
    bool keep = false;
    explicit TempFile(const std::string& target) : path(NewTempPath(target)) {}
    ~TempFile() {
        if (!keep) {
            std::error_code ec;
            fs::remove(LongPathFromUtf8(path), ec);
        }
        const std::lock_guard<std::mutex> lock(g_mutex);
        g_inFlight.erase(path.substr(path.find_last_of("/\\") + 1));
    }
};

#ifdef _WIN32

// the temporary file with all its bytes on the disk; 0 or the error, with `step` naming what failed
int WriteTemp(const std::string& temp, std::string_view bytes, const char*& step) {
    const std::wstring w = LongPathFromUtf8(temp).wstring();
    HANDLE h = INVALID_HANDLE_VALUE;
    step = "create a temporary file for";
    int code = Retried([&]() -> int {
        if (const int f = Fault(SafeWriteStep::Open)) return f;
        h = CreateFileW(w.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        return h == INVALID_HANDLE_VALUE ? LastError() : 0;
    });
    if (code != 0) return code;
    step = "write";
    const int fault = Fault(SafeWriteStep::Write);
    const size_t length = fault != 0 ? bytes.size() / 2 : bytes.size();
    for (size_t at = 0; at < length && code == 0;) {
        DWORD written = 0;
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(length - at, 1u << 24));
        if (!WriteFile(h, bytes.data() + at, chunk, &written, nullptr)) code = LastError();
        else if (written == 0) code = ERROR_DISK_FULL;
        at += written;
    }
    if (code == 0) code = fault;
    if (code == 0) {
        step = "flush";
        code = Fault(SafeWriteStep::Flush);
        if (code == 0 && !FlushFileBuffers(h)) code = LastError();
    }
    if (!CloseHandle(h) && code == 0) code = LastError();
    return code;
}

int Rename(const std::string& from, const std::string& to) {
    const std::wstring f = LongPathFromUtf8(from).wstring(), t = LongPathFromUtf8(to).wstring();
    return Retried([&]() -> int {
        if (const int fault = Fault(SafeWriteStep::Replace)) return fault;
        return MoveFileExW(f.c_str(), t.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : LastError();
    });
}

int CopyToTemp(const std::string& from, const std::string& temp, const char*& step) {
    const std::wstring f = LongPathFromUtf8(from).wstring(), t = LongPathFromUtf8(temp).wstring();
    step = "copy to";
    int code = Retried([&]() -> int {
        if (const int fault = Fault(SafeWriteStep::Open)) return fault;
        return CopyFileExW(f.c_str(), t.c_str(), nullptr, nullptr, nullptr, COPY_FILE_FAIL_IF_EXISTS) ? 0 : LastError();
    });
    if (code != 0) return code;
    if ((code = Fault(SafeWriteStep::Write)) != 0) return code;
    step = "flush";
    if ((code = Fault(SafeWriteStep::Flush)) != 0) return code;
    const DWORD attributes = GetFileAttributesW(t.c_str());  // a read-only source gives a read-only copy, which cannot be opened to flush it
    const bool readOnly = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) != 0;
    if (readOnly) SetFileAttributesW(t.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
    HANDLE h = INVALID_HANDLE_VALUE;
    code = Retried([&]() -> int {
        h = CreateFileW(t.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        return h == INVALID_HANDLE_VALUE ? LastError() : 0;
    });
    if (code == 0) {
        if (!FlushFileBuffers(h)) code = LastError();
        CloseHandle(h);
    }
    if (readOnly) SetFileAttributesW(t.c_str(), attributes);
    return code;
}

std::string ResolveLink(const std::string& path) { return path; }  // MoveFileExW replaces a link itself; links to a save are not made on Windows

#else

int SyncPath(const char* path, int flags) {
    const int fd = open(path, flags);
    if (fd < 0) return errno;
    const int code = fsync(fd) == 0 ? 0 : errno;
    close(fd);
    return code;
}

int WriteTemp(const std::string& temp, std::string_view bytes, const char*& step) {
    const std::string p = PathFromUtf8(temp).string();
    int fd = -1;
    step = "create a temporary file for";
    int code = Retried([&]() -> int {
        if (const int f = Fault(SafeWriteStep::Open)) return f;
        fd = open(p.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
        return fd < 0 ? errno : 0;
    });
    if (code != 0) return code;
    step = "write";
    const int fault = Fault(SafeWriteStep::Write);
    const size_t length = fault != 0 ? bytes.size() / 2 : bytes.size();
    for (size_t at = 0; at < length && code == 0;) {
        const ssize_t n = write(fd, bytes.data() + at, length - at);
        if (n > 0) at += static_cast<size_t>(n);
        else if (errno != EINTR) code = n == 0 ? ENOSPC : errno;
    }
    if (code == 0) code = fault;
    if (code == 0) {
        step = "flush";
        code = Fault(SafeWriteStep::Flush);
        if (code == 0 && fsync(fd) != 0) code = errno;
    }
    if (close(fd) != 0 && code == 0) code = errno;
    return code;
}

int Rename(const std::string& from, const std::string& to) {
    const std::string f = PathFromUtf8(from).string(), t = PathFromUtf8(to).string();
    struct stat old {};
    if (stat(t.c_str(), &old) == 0) {
        // writing in place fails on a file without the right to write; a rename would not
        if (access(t.c_str(), W_OK) != 0) return errno;
        chmod(f.c_str(), old.st_mode & 07777);
    }
    const int code = Retried([&]() -> int {
        if (const int fault = Fault(SafeWriteStep::Replace)) return fault;
        return rename(f.c_str(), t.c_str()) == 0 ? 0 : errno;
    });
    if (code != 0) return code;
    // the folder's entry: the new file is in place whatever this gives
    const size_t sep = t.find_last_of('/');
    if (const int sync = SyncPath(sep == std::string::npos ? "." : t.substr(0, sep + 1).c_str(), O_RDONLY))
        log::Warning("[SafeWrite]: the folder of '" + to + "' was not flushed: " + ErrorText(sync));
    return 0;
}

int CopyToTemp(const std::string& from, const std::string& temp, const char*& step) {
    step = "copy to";
    int code = Fault(SafeWriteStep::Open);
    if (code != 0) return code;
    std::error_code ec;
    fs::copy_file(PathFromUtf8(from), PathFromUtf8(temp), ec);
    if (ec) return ec.value();
    if ((code = Fault(SafeWriteStep::Write)) != 0) return code;
    step = "flush";
    if ((code = Fault(SafeWriteStep::Flush)) != 0) return code;
    return SyncPath(PathFromUtf8(temp).c_str(), O_RDONLY);
}

// a save that is a link stays a link: the file it names is replaced
std::string ResolveLink(const std::string& path) {
    std::error_code ec;
    if (!fs::is_symlink(PathFromUtf8(path), ec)) return path;
    const fs::path real = fs::weakly_canonical(PathFromUtf8(path), ec);
    return ec ? path : real.string();
}

#endif

}  // namespace

void RemoveLeftoverTemps(const std::string& folder) {
    std::error_code ec;
    std::vector<fs::path> dead;
    const std::string prefix = kTempPrefix, suffix = kTempSuffix;
    fs::directory_iterator it(LongPathFromUtf8(folder.empty() ? std::string(".") : folder), ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        const auto u8 = it->path().filename().u8string();
        const std::string name(u8.begin(), u8.end());
        if (name.size() <= prefix.size() + suffix.size() || name.compare(0, prefix.size(), prefix) != 0 ||
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0)
            continue;
        const unsigned long pid = std::strtoul(name.c_str() + prefix.size(), nullptr, 10);
        if (pid == 0) continue;
        if (pid == CurrentPid()) {
            const std::lock_guard<std::mutex> lock(g_mutex);
            if (g_inFlight.count(name) != 0) continue;
        } else if (ProcessAlive(pid)) {
            continue;
        }
        dead.push_back(it->path());
    }
    for (const fs::path& p : dead) fs::remove(p, ec);
}

bool ReplaceFileSafe(const std::string& from, const std::string& to, std::string* error) {
    const int code = Rename(from, to);
    return code == 0 || Report(error, to, "replace", code);
}

bool WriteFileSafe(const std::string& path, std::string_view bytes, std::string* error) {
    const std::string target = ResolveLink(path);
    RemoveLeftoverTemps(FolderOf(target));
    TempFile temp(target);
    const char* step = "";
    if (const int code = WriteTemp(temp.path, bytes, step)) return Report(error, path, step, code);
    if (const int code = Rename(temp.path, target)) return Report(error, path, "replace", code);
    temp.keep = true;
    return true;
}

bool CopyFileSafe(const std::string& from, const std::string& to, std::string* error) {
    const std::string target = ResolveLink(to);
    RemoveLeftoverTemps(FolderOf(target));
    TempFile temp(target);
    const char* step = "";
    if (const int code = CopyToTemp(from, temp.path, step)) return Report(error, to, step, code);
    if (const int code = Rename(temp.path, target)) return Report(error, to, "replace", code);
    temp.keep = true;
    return true;
}

}  // namespace ksp::dotnet
