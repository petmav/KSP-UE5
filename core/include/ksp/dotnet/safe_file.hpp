#pragma once
// WP-FIX-23: files of the user are replaced as a whole, so that a power cut or a killed process leaves the old file or the new one. KSP writes over the old
// file (ConfigNode.cs:1137, File.Open(FileMode.Create); GamePersistence.cs:84 File.Copy): a deliberate deviation, the bytes written are the same.
// A write goes to "~kspsave-<pid>-<n>.tmp" in the target's folder, is flushed to the disk and then renamed over the target. No list of saves or crafts
// matches ".tmp"; a file a dead process left is removed by the next write (or load) in its folder.
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace ksp::dotnet {

// The new contents of `path`, or false with the reason in `error` (and in the log) and the old file as it was.
bool WriteFileSafe(const std::string& path, std::string_view bytes, std::string* error = nullptr);
// File.Copy(from, to, overwrite: true); the copy keeps the source's time of the last write where the system does (Windows, as File.Copy)
bool CopyFileSafe(const std::string& from, const std::string& to, std::string* error = nullptr);
// The rename of `from` onto `to` in one step, replacing `to` (same volume)
bool ReplaceFileSafe(const std::string& from, const std::string& to, std::string* error = nullptr);
// Removes the temporary files that dead processes left in `folder`
void RemoveLeftoverTemps(const std::string& folder);
// PathFromUtf8 for the file calls: on Windows a path near or above MAX_PATH gets the "\\?\" form
std::filesystem::path LongPathFromUtf8(std::string_view utf8);

// Test seam. Called before every attempt of a step; a value other than 0 makes that attempt fail with that system error (Windows: GetLastError codes,
// elsewhere errno). A failing Write leaves half of the bytes in the temporary file, as a full disk does.
enum class SafeWriteStep { Open, Write, Flush, Replace };
extern std::function<int(SafeWriteStep)> SafeWriteFault;

}  // namespace ksp::dotnet
