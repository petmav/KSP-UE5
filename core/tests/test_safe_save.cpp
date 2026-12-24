// WP-FIX-23: files of the user are replaced as a whole (ksp/dotnet/safe_file.hpp), and a damaged save is refused. tests/safe_save_kill.cpp kills a
// program in the middle of saving.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "doctest/doctest.h"
#include "ksp/config/config_node.hpp"
#include "ksp/dotnet/safe_file.hpp"
#include "ksp/dotnet/text.hpp"
#include "ksp/save/game.hpp"
#include "ksp/save/game_persistence.hpp"
#include "ksp/save/save_environment.hpp"
#include "ksp/util/ksp_util.hpp"
#include "test_scratch.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <unistd.h>
#endif

using namespace ksp;
namespace fs = std::filesystem;
using dotnet::SafeWriteStep;

namespace {

#ifdef _WIN32
constexpr int kDiskFull = ERROR_DISK_FULL, kBusy = ERROR_SHARING_VIOLATION;
#else
constexpr int kDiskFull = ENOSPC, kBusy = EBUSY;
#endif

std::string Utf8(const fs::path& p) {
    const auto u = p.generic_u8string();
    return std::string(u.begin(), u.end());
}

fs::path Folder(const std::string& name) {
    const fs::path dir = kspcore_tests::ProcessScratch() / "safe_save" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::vector<std::string> Names(const std::string& folder) {
    std::vector<std::string> out;
    for (const auto& e : fs::directory_iterator(dotnet::LongPathFromUtf8(folder))) out.push_back(Utf8(e.path().filename()));
    std::sort(out.begin(), out.end());
    return out;
}

struct FaultGuard {
    explicit FaultGuard(std::function<int(SafeWriteStep)> f) { dotnet::SafeWriteFault = std::move(f); }
    ~FaultGuard() { dotnet::SafeWriteFault = nullptr; }
};

std::string Read(const std::string& path) { return dotnet::ReadAllBytes(path).value_or("<no file>"); }

// a save in the shape of KSP's, `n` marking which one
std::string SaveText(int n) {
    ConfigNode root;
    ConfigNode* game = root.AddNode("GAME");
    game->AddValue("version", "1.12.5");
    game->AddValue("n", std::to_string(n));
    ConfigNode* state = game->AddNode("FLIGHTSTATE");
    state->AddValue("UT", "17.5");
    return root.SaveToString(std::nullopt);
}

struct Saves {
    fs::path root;
    std::string dir;
    explicit Saves(const std::string& name) : root(Folder(name)) {
        fs::create_directories(root / "data");
        fs::create_directories(root / "saves" / "g");
        KSPUtil::ApplicationDataPath = Utf8(root / "data");
        dir = Utf8(root / "saves" / "g") + "/";
    }
};

}  // namespace

TEST_CASE("safe save: every step fails once and the old file stays") {
    const fs::path dir = Folder("faults");
    const std::string path = Utf8(dir / "persistent.sfs"), source = Utf8(dir / "source.sfs");
    const std::string oldBytes = SaveText(1), newBytes = SaveText(2);
    REQUIRE(dotnet::WriteFileSafe(path, oldBytes));
    REQUIRE(dotnet::WriteFileSafe(source, newBytes));

    for (const SafeWriteStep step : {SafeWriteStep::Open, SafeWriteStep::Write, SafeWriteStep::Flush, SafeWriteStep::Replace}) {
        for (const bool copy : {false, true}) {
            CAPTURE(static_cast<int>(step));
            CAPTURE(copy);
            int calls = 0;
            const FaultGuard guard([&](SafeWriteStep s) { return s == step ? (++calls, kDiskFull) : 0; });
            std::string error;
            const bool written = copy ? dotnet::CopyFileSafe(source, path, &error) : dotnet::WriteFileSafe(path, newBytes, &error);
            CHECK_FALSE(written);
            CHECK(calls == 1);  // a full disk is not tried again
            CHECK_FALSE(error.empty());
            CHECK(Read(path) == oldBytes);
            CHECK(Names(Utf8(dir)) == std::vector<std::string>{"persistent.sfs", "source.sfs"});
        }
    }
    // ConfigNode.Save reports it, as kspcore_confignode_save and SaveGame do
    {
        const FaultGuard guard([](SafeWriteStep s) { return s == SafeWriteStep::Flush ? kDiskFull : 0; });
        const ConfigNode::NodePtr node = ConfigNode::Load(source);
        REQUIRE(node);
        CHECK_FALSE(node->Save(path));
        CHECK(Read(path) == oldBytes);
    }
    // a file another program holds for a moment: tried again
    for (const SafeWriteStep step : {SafeWriteStep::Open, SafeWriteStep::Replace}) {
        int calls = 0;
        const FaultGuard guard([&](SafeWriteStep s) { return s == step && ++calls <= 3 ? kBusy : 0; });
        CHECK(dotnet::WriteFileSafe(path, newBytes));
        CHECK(Read(path) == newBytes);
    }
    // held for good: 6 attempts, then the old file is what it was
    {
        REQUIRE(dotnet::WriteFileSafe(path, oldBytes));
        int calls = 0;
        const FaultGuard guard([&](SafeWriteStep s) { return s == SafeWriteStep::Replace ? (++calls, kBusy) : 0; });
        CHECK_FALSE(dotnet::WriteFileSafe(path, newBytes));
        CHECK(calls == 7);
        CHECK(Read(path) == oldBytes);
        CHECK(Names(Utf8(dir)) == std::vector<std::string>{"persistent.sfs", "source.sfs"});
    }
    // a folder that is not there, and a target that is a folder
    CHECK_FALSE(dotnet::WriteFileSafe(Utf8(dir / "none" / "a.sfs"), newBytes));
    fs::create_directories(dir / "folder.sfs");
    CHECK_FALSE(dotnet::WriteFileSafe(Utf8(dir / "folder.sfs"), newBytes));
}

TEST_CASE("safe save: a file without the right to write, and a file another handle holds") {
    const fs::path dir = Folder("held");
    const std::string path = Utf8(dir / "persistent.sfs");
    REQUIRE(dotnet::WriteFileSafe(path, "old"));
#ifndef _WIN32
    if (geteuid() == 0) return;  // root may write whatever the mode says
#endif
    fs::permissions(dir / "persistent.sfs", fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
    CHECK_FALSE(dotnet::WriteFileSafe(path, "new"));
    CHECK(Read(path) == "old");
    CHECK(Names(Utf8(dir)).size() == 1);
    fs::permissions(dir / "persistent.sfs", fs::perms::owner_write, fs::perm_options::add);
#ifdef _WIN32
    const auto hold = [&] {
        return CreateFileW((dir / "persistent.sfs").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    };
    HANDLE h = hold();  // without FILE_SHARE_DELETE, as a scanner may
    REQUIRE(h != INVALID_HANDLE_VALUE);
    CHECK_FALSE(dotnet::WriteFileSafe(path, "new"));
    CloseHandle(h);
    CHECK(Read(path) == "old");
    h = hold();
    std::thread release([h] {
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        CloseHandle(h);
    });
    CHECK(dotnet::WriteFileSafe(path, "new"));
    release.join();
    CHECK(Read(path) == "new");
#endif
}

TEST_CASE("safe save: names with non-ASCII letters and long paths") {
    const fs::path dir = Folder("names");
    const std::string plain = Utf8(dir) + "/Jeb\xC3\xA9 \xD0\x9A\xD0\xBE\xD1\x80\xD0\xB0\xD0\xB1\xD0\xBB\xD1\x8C \xE5\xAE\x87\xE5\xAE\x99 \xF0\x9F\x9A\x80.craft";
    REQUIRE(dotnet::WriteFileSafe(plain, "one"));
    REQUIRE(dotnet::WriteFileSafe(plain, "two"));
    CHECK(Read(plain) == "two");
    CHECK(Names(Utf8(dir)).size() == 1);

    std::string deep = Utf8(dir);
    while (deep.size() < 300) deep += "/a_folder_with_a_long_name_0123456789_" + std::to_string(deep.size());
    REQUIRE(fs::create_directories(dotnet::LongPathFromUtf8(deep)));
    const std::string path = deep + "/persistent.sfs";
    REQUIRE(dotnet::WriteFileSafe(path, "one"));
    REQUIRE(dotnet::WriteFileSafe(path, "two"));
    CHECK(Read(path) == "two");
    REQUIRE(dotnet::CopyFileSafe(path, deep + "/copy.sfs"));
    CHECK(Read(deep + "/copy.sfs") == "two");
    CHECK(Names(deep) == std::vector<std::string>{"copy.sfs", "persistent.sfs"});
    // a name of 250 characters, near the file system's 255: the temporary name does not grow with it
    const std::string longName = Utf8(dir) + "/" + std::string(246, 'n') + ".sfs";
    REQUIRE(dotnet::WriteFileSafe(longName, "one"));
    CHECK(Read(longName) == "one");
}

TEST_CASE("safe save: the bytes are those of the serialisation, twice in a frame and read back at once") {
    Saves s("bytes");
    const ConfigNode::NodePtr big = ConfigNode::Load(std::string(KSPCORE_TESTDATA_DIR) + "/saves/physprofile/persistent.sfs");
    REQUIRE(big);
    const std::string expected = big->SaveToString(std::nullopt);
    REQUIRE(big->Save(s.dir + "persistent.sfs"));
    CHECK(Read(s.dir + "persistent.sfs") == expected);
    CHECK(GamePersistence::DamageOfSaveText(expected).empty());

    ConfigNode::NodePtr first = ConfigNode::Load(s.dir + "persistent.sfs");
    REQUIRE(first);
    first->GetNode("GAME")->AddValue("kspfix23", "1");
    REQUIRE(first->Save(s.dir + "persistent.sfs"));
    first->GetNode("GAME")->SetValue("kspfix23", "2");
    REQUIRE(first->Save(s.dir + "persistent.sfs"));
    const ConfigNode::NodePtr read = GamePersistence::LoadSFSFile("persistent", "g");
    REQUIRE(read);
    CHECK(read->GetNode("GAME")->GetValue("kspfix23") == std::optional<std::string>("2"));
    CHECK(read->SaveToString(std::nullopt) == ConfigNode::Load(s.dir + "persistent.sfs")->SaveToString(std::nullopt));
    CHECK(Names(s.dir) == std::vector<std::string>{"persistent.sfs"});
}

TEST_CASE("safe save: leftovers of a dead process go, those of a live one stay, and no list shows them") {
    Saves s("leftovers");
    REQUIRE(dotnet::WriteFileSafe(s.dir + "persistent.sfs", SaveText(1)));
    const std::string dead = s.dir + "~kspsave-999999999-0.tmp";
#ifdef _WIN32
    const std::string alive = s.dir + "~kspsave-4-0.tmp";  // the System process
#else
    const std::string alive = s.dir + "~kspsave-1-0.tmp";
#endif
    const auto plant = [](const std::string& path) {
        FILE* f = std::fopen(path.c_str(), "wb");
        REQUIRE(f);
        std::fputs("half a sa", f);
        std::fclose(f);
    };
    plant(dead);
    plant(alive);
    CHECK(fs::path(dead).extension() == ".tmp");  // the lists take ".sfs" and ".craft" only
    REQUIRE(GamePersistence::LoadSFSFile("persistent", "g"));
    CHECK_FALSE(fs::exists(dead));
    CHECK(fs::exists(alive));
    plant(dead);
    REQUIRE(dotnet::WriteFileSafe(s.dir + "persistent.sfs", SaveText(2)));
    CHECK_FALSE(fs::exists(dead));
    CHECK(fs::exists(alive));
}

TEST_CASE("safe save: an empty, zeroed or cut-off save is not a whole one") {
    const std::optional<std::string> real = dotnet::ReadAllBytes(std::string(KSPCORE_TESTDATA_DIR) + "/saves/physprofile/persistent.sfs");
    REQUIRE(real);
    const std::string& text = *real;
    CHECK(GamePersistence::DamageOfSaveText(text).empty());
    CHECK(GamePersistence::DamageOfSaveText("// header\r\n\r\n" + SaveText(1)).empty());
    CHECK(GamePersistence::DamageOfSaveText("GAME\r\n{\r\n\tname = a { brace\r\n}\r\n").empty());
    CHECK(GamePersistence::DamageOfSaveText("") == "is empty");
    CHECK(GamePersistence::DamageOfSaveText(std::string(4096, '\0')) == "holds zero bytes");
    std::string tail = text;
    tail.replace(tail.size() - 512, 512, 512, '\0');
    CHECK(GamePersistence::DamageOfSaveText(tail) == "holds zero bytes");
    CHECK(GamePersistence::DamageOfSaveText("GA") == "is cut off");
    // every cut before the last closing brace: all of the first 4096 bytes and of the last 4096, then every 997th
    int accepted = 0, cuts = 0;
    const size_t end = text.find_last_of('}');
    for (size_t at = 1; at <= end; at += (at < 4096 || at + 4096 > end) ? 1 : 997) {
        ++cuts;
        if (GamePersistence::DamageOfSaveText(text.substr(0, at)).empty()) ++accepted;
    }
    CHECK(cuts > 8000);
    CHECK(accepted == 0);
}

TEST_CASE("safe save: a damaged save is refused with the newest intact backup, and is not backed up itself") {
    Saves s("damaged");
    fs::create_directories(s.root / "saves" / "g" / "Backup");
    const std::string backups = s.dir + "Backup/";
    const auto put = [](const std::string& path, const std::string& bytes, int hoursAgo) {
        REQUIRE(dotnet::WriteFileSafe(path, bytes));
        fs::last_write_time(dotnet::LongPathFromUtf8(path), fs::file_time_type::clock::now() - std::chrono::hours(hoursAgo));
    };
    put(s.dir + "persistent.sfs", std::string(2000, '\0'), 0);
    CHECK(GamePersistence::DamageReport("persistent", "g").find("There is no intact backup") != std::string::npos);
    CHECK_FALSE(GamePersistence::LoadSFSFile("persistent", "g"));
    CHECK_FALSE(GamePersistence::LoadGame("persistent", "g", true, true));

    put(backups + "persistent (2026_01_01_00_00_00).sfs", SaveText(1), 3);
    put(backups + "persistent (2026_01_02_00_00_00).sfs", SaveText(2), 2);
    put(backups + "persistent (2026_01_03_00_00_00).sfs", SaveText(3).substr(0, 20), 1);  // the newest is cut off
    put(backups + "quicksave (2026_01_04_00_00_00).sfs", SaveText(4), 0);                 // another file's: only without one of its own
    CHECK(GamePersistence::NewestIntactBackup("persistent", "g") == "Backup/persistent (2026_01_02_00_00_00)");
    const std::string report = GamePersistence::DamageReport("persistent", "g");
    CHECK(report.find("g/persistent.sfs holds zero bytes and was not loaded") != std::string::npos);
    CHECK(report.find("\"Backup/persistent (2026_01_02_00_00_00)\"") != std::string::npos);
    // the name the message gives loads
    CHECK(GamePersistence::LoadSFSFile(GamePersistence::NewestIntactBackup("persistent", "g"), "g"));
    CHECK(GamePersistence::DamageReport("missing", "g").empty());

    // BACKUP mode over a damaged file: nothing new in Backup and nothing pushed out, the new save is written
    const std::vector<std::string> before = Names(backups);
    SaveEnvironment::Reset();
    SaveEnvironment::Current().tickCount = [] { return 0; };
    GameParameters::GetDefaultParameters(Game_Modes::CAREER, GameParameters::Preset::Normal);  // MainMenu.Start sorts the parameter types
    SaveEnvironment::Current().SAVE_BACKUPS = 2;
    const ConfigNode::NodePtr node = ConfigNode::Load(std::string(KSPCORE_TESTDATA_DIR) + "/saves/physprofile/persistent.sfs");
    REQUIRE(node);
    Game loaded(node.get());
    GameBackup game(loaded);
    CHECK(GamePersistence::SaveGame(game, "persistent", "g", SaveMode::BACKUP) == "persistent");
    CHECK(Names(backups) == before);
    CHECK(GamePersistence::DamageReport("persistent", "g").empty());

    // a backup that cannot be written stops the save, as the exception of File.Copy does (GamePersistence.cs:84)
    const std::string kept = Read(s.dir + "persistent.sfs");
    {
        const FaultGuard guard([](SafeWriteStep step) { return step == SafeWriteStep::Flush ? kDiskFull : 0; });
        CHECK(GamePersistence::SaveGame(game, "persistent", "g", SaveMode::BACKUP).empty());
    }
    CHECK(Read(s.dir + "persistent.sfs") == kept);
    CHECK(Names(backups) == before);
    SaveEnvironment::Reset();
}
