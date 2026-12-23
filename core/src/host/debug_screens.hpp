// WP-58b: the Alt+F12 screens beyond the cheats (KSP/UI/Screens/DebugToolbar/Screens: Contract, GamePlay, Physics, Database) as console
// commands and as rows a debug window can show. Used by debug_host.cpp.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace ksp::host {

struct DebugOut {
    std::function<void(const std::string&)> log;
    std::function<void(int, const std::string&)> fail;  // KSPCORE_CONSOLE_* and the text
};

// one physics global of the screens: a switch (0 / 1) or a number
struct DebugPhysicsGlobal {
    const char* name;
    bool isSwitch;
    double (*get)();
    void (*set)(double);
};
const std::vector<DebugPhysicsGlobal>& DebugPhysicsGlobals();

// the globals this host changed, with the values they had: "reset" and the host's end put them back (they are the process's)
class DebugPhysics {
public:
    bool Set(const std::string& name, double value);  // false: no such global (or no PhysicsGlobals)
    double Original(const DebugPhysicsGlobal& g) const;
    void Reset();

private:
    std::map<std::string, double> originals_;
};

struct DebugContractRow {
    int32_t index = 0, finished = 0, state = 0, prestige = 0, canDecline = 0, canCancel = 0;
    std::string type, title;
};
struct DebugKerbalRow {
    std::string name, trait;
    int32_t type = 0, status = 0, gender = 0, level = 0, badass = 0, veteran = 0;
    double experience = 0.0, courage = 0.0, stupidity = 0.0;
};
std::vector<DebugContractRow> DebugContracts();
std::vector<DebugKerbalRow> DebugKerbals();

void ContractsList(const DebugOut& out, const std::string& arg);
void ContractCommand(const DebugOut& out, const std::string& arg);
void KerbalsList(const DebugOut& out, const std::string& arg);
void KerbalCommand(const DebugOut& out, const std::string& arg);
void PhysicsCommand(const DebugOut& out, DebugPhysics& physics, const std::string& arg);
void DatabaseOverview(const DebugOut& out, const std::string& arg);

}  // namespace ksp::host
