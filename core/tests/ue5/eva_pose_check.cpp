// The animation and skinning of the kerbals (ue5/Source/KspShell/KspEvaPose.cpp, WP-UE-32) against the poses that
// ue5/Tools/eva_pose_reference.py computed from the same prefabs with code of its own.
//     eva_pose_check <folder with parts/, clips.json, clips.bin, pose_reference.json>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "KspEvaPose.h"
#include "nlohmann/json.hpp"

using nlohmann::json;
using namespace KspEva;

namespace
{
constexpr double kPlaceTolerance = 1e-3;   // centimetres: single precision along a chain of a dozen objects
constexpr double kTurnTolerance = 2e-5;    // of the matrix's linear part

json ReadJson(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "cannot read %s\n", path.c_str());
        std::exit(2);
    }
    return json::parse(in);
}

template <class T>
std::vector<T> ReadArray(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<T> out(bytes.size() / sizeof(T));
    if (!out.empty()) {
        std::memcpy(out.data(), bytes.data(), out.size() * sizeof(T));
    }
    return out;
}

FVec Vec(const json& j) { return {j[0].get<float>(), j[1].get<float>(), j[2].get<float>()}; }

FClips LoadClips(const std::string& dir)
{
    const json j = ReadJson(dir + "/clips.json");
    FClips out;
    out.Paths = j["paths"].get<std::vector<std::string>>();
    const std::vector<std::uint32_t> table = ReadArray<std::uint32_t>(dir + "/clips.bin");
    out.Keys = ReadArray<float>(dir + "/clips.bin");
    for (const json& c : j["clips"]) {
        FClip clip;
        clip.Name = c["name"].get<std::string>();
        clip.Length = c["length"].get<float>();
        clip.WrapMode = c["wrapMode"].get<int>();
        const std::size_t row = c["tableOffset"].get<std::size_t>() / 4;
        const int keys = c["keysOffset"].get<int>() / 4;
        for (std::size_t i = 0; i < c["curveCount"].get<std::size_t>(); ++i) {
            const std::uint32_t* r = &table[row + 4 * i];
            clip.Curves.push_back({static_cast<int>(r[0]), static_cast<int>(r[1]), keys + static_cast<int>(r[2]), static_cast<int>(r[3])});
        }
        out.Clips.push_back(std::move(clip));
    }
    return out;
}

struct Kerbal
{
    FRig rig;
    std::vector<FState> chutes;   // of the parachutes' own Animation components
    int lost = 0;
};

Kerbal LoadPart(const json& j, const FClips& clips)
{
    Kerbal out;
    for (const json& n : j["nodes"]) {
        FNode node;
        node.Name = n["name"].get<std::string>();
        node.Parent = n["parent"].get<int>();
        node.bActive = n["active"].get<bool>();
        node.Rest.Position = Vec(n["position"]);
        const json& q = n["rotation"];
        node.Rest.Rotation = {q[0].get<float>(), q[1].get<float>(), q[2].get<float>(), q[3].get<float>()};
        node.Rest.Scale = Vec(n["scale"]);
        out.rig.Nodes.push_back(node);
    }
    for (const json& t : j["tracks"]) {
        FTrack track;
        track.Node = t["node"].get<int>();
        track.Target = t["target"].get<int>();
        track.bKeepInitialOffset = t["keepInitialOffset"].get<bool>();
        out.rig.Tracks.push_back(track);
    }
    out.rig.Build();
    const auto state = [&](const std::string& name, int clip) {
        FState s;
        s.Name = name;
        s.Clip = clip;
        return s;
    };
    for (const auto& [name, clip] : j["clips"].items()) {
        FState s = state(name, clip.get<int>());
        for (const json& a : j["states"]) {   // KerbalAnimationManager.setupAnimation; a later field of the same clip adds to the earlier
            const std::string base = a["animationName"].get<std::string>();
            if (name != base && !(a["hasJpVariant"].get<bool>() && name == "jp_" + base)) {
                continue;
            }
            s.Layer = a["layer"].get<int>();
            s.WrapMode = a["wrapMode"].get<int>();
            s.bAdditive = a["blendMode"].get<int>() == 1;
            for (const json& m : a["mixing"]) {
                s.AddMixing(out.rig.Nodes, m["node"].get<int>(), m["recursive"].get<bool>());
            }
        }
        out.rig.States.push_back(s);
    }
    for (const json& c : j["chutes"]) {
        for (const auto& [name, clip] : c["clips"].items()) {
            FState s = state(name, clip.get<int>());
            s.Root = c["node"].get<int>();
            out.chutes.push_back(s);
        }
    }
    for (FState& s : out.rig.States) {
        out.lost += out.rig.Bind(s, clips);
    }
    for (FState& s : out.chutes) {
        out.lost += out.rig.Bind(s, clips);
    }
    return out;
}

FSkin LoadSkin(const std::string& dir, const json& renderer, std::vector<float>& positions)
{
    FSkin out;
    out.NumVertices = renderer["vertexCount"].get<int>();
    out.Bones = renderer["bones"].get<std::vector<int>>();
    const std::size_t n = static_cast<std::size_t>(out.NumVertices) * 4;
    const std::string path = dir + "/" + renderer["skin"].get<std::string>();
    const std::vector<float> f = ReadArray<float>(path);
    const std::vector<std::uint32_t> u = ReadArray<std::uint32_t>(path);
    out.Weights.assign(f.begin(), f.begin() + static_cast<std::ptrdiff_t>(n));
    out.Numbers.assign(u.begin() + static_cast<std::ptrdiff_t>(n), u.begin() + static_cast<std::ptrdiff_t>(2 * n));
    out.Bind.resize(out.Bones.size());
    for (std::size_t b = 0; b < out.Bind.size(); ++b) {
        std::memcpy(out.Bind[b].M, &f[2 * n + 16 * b], sizeof(out.Bind[b].M));
    }
    const json mesh = ReadJson(dir + "/" + renderer["mesh"].get<std::string>());
    const std::vector<float> all = ReadArray<float>(dir + "/meshes/" + mesh["binary"].get<std::string>());
    const std::size_t at = mesh["arrays"]["position"]["offset"].get<std::size_t>() / 4;
    for (std::size_t v = 0; v < n / 4; ++v) {
        const float* p = &all[at + 3 * v];
        positions.insert(positions.end(), {p[2] * 100.0f, p[0] * 100.0f, p[1] * 100.0f});
    }
    return out;
}
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: eva_pose_check <eva folder>\n");
        return 2;
    }
    const std::string dir = argv[1];
    const FClips clips = LoadClips(dir);
    const json reference = ReadJson(dir + "/pose_reference.json");
    const std::vector<float> values = ReadArray<float>(dir + "/pose_reference.bin");
    int failures = 0;
    for (const auto& [name, part] : reference["parts"].items()) {
        const json doc = ReadJson(dir + "/parts/" + name + ".json");
        const Kerbal kerbal = LoadPart(doc, clips);
        if (kerbal.rig.Nodes.size() != part["nodeCount"].get<std::size_t>()) {
            std::printf("FAILED %s: %zu objects, %d in the reference\n", name.c_str(), kerbal.rig.Nodes.size(), part["nodeCount"].get<int>());
            ++failures;
            continue;
        }
        const std::vector<int> nodes = part["nodes"].get<std::vector<int>>();
        double place = 0.0, turn = 0.0, skinned = 0.0, seconds = 0.0;
        std::size_t vertices = 0;
        std::string worst;
        FPose pose;
        std::vector<FAffine> palette;
        for (const json& c : part["cases"]) {
            std::vector<FPlay> plays;
            std::string label;
            for (const json& p : c["plays"]) {
                const std::string clip = p["clip"].get<std::string>();
                const int on = p["on"].get<int>();
                FPlay play;
                play.Time = p["time"].get<double>();
                play.Weight = p["weight"].get<float>();
                if (on == 0) {
                    play.State = kerbal.rig.Find(clip);
                } else {
                    const auto it = std::find_if(kerbal.chutes.begin(), kerbal.chutes.end(), [&](const FState& s) { return s.Root == on && s.Name == clip; });
                    play.State = it == kerbal.chutes.end() ? nullptr : &*it;
                }
                failures += !play.State;
                plays.push_back(play);
                label += " " + clip + "@" + std::to_string(play.Time) + "*" + std::to_string(play.Weight);
            }
            const auto start = std::chrono::steady_clock::now();
            kerbal.rig.Evaluate(clips, plays.data(), static_cast<int>(plays.size()), pose);
            seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            const float* want = &values[c["matrices"].get<std::size_t>()];
            for (int node : nodes) {
                const FAffine got = ToUnreal(pose.World[node]);
                for (int r = 0; r < 3; ++r) {
                    for (int k = 0; k < 4; ++k, ++want) {
                        const double off = std::fabs(static_cast<double>(got.M[r][k]) - static_cast<double>(*want));
                        double& most = k == 3 ? place : turn;
                        if (!(off <= most)) {
                            most = off;
                            if (!(place <= kPlaceTolerance && turn <= kTurnTolerance) && worst.empty()) {
                                worst = kerbal.rig.Nodes[node].Name + " in" + label;
                            }
                        }
                    }
                }
            }
            for (const json& s : c.value("skins", json::array())) {
                for (const json& renderer : doc["renderers"]) {
                    if (renderer["node"] != s["node"] || !renderer.contains("skin")) {
                        continue;
                    }
                    std::vector<float> in;
                    const FSkin skin = LoadSkin(dir, renderer, in);
                    std::vector<float> out(in.size()), normals(in.size(), 1.0f), turned(in.size());
                    Palette(skin, pose, palette);
                    Deform(skin, palette, 0, skin.NumVertices, in.data(), normals.data(), nullptr, out.data(), turned.data(), nullptr);
                    const float* at = &values[s["values"].get<std::size_t>()];
                    for (const json& v : s["vertices"]) {
                        for (int k = 0; k < 3; ++k, ++at) {
                            skinned = std::max(skinned, std::fabs(static_cast<double>(out[v.get<std::size_t>() * 3 + static_cast<std::size_t>(k)]) - static_cast<double>(*at)));
                        }
                        ++vertices;
                    }
                }
            }
        }
        const bool ok = place <= kPlaceTolerance && turn <= kTurnTolerance && skinned <= kPlaceTolerance && vertices > 0;
        failures += !ok;
        std::printf("%s %s: %zu poses of %zu objects, off by at most %.2g cm and %.2g; %zu skinned vertices, off by at most %.2g cm; %.1f us per pose; %d curves without an object\n",
                    ok ? "ok" : "FAILED", name.c_str(), part["cases"].size(), nodes.size(), place, turn, vertices, skinned, 1e6 * seconds / static_cast<double>(part["cases"].size()), kerbal.lost);
        if (!worst.empty()) {
            std::printf("   first at %s\n", worst.c_str());
        }
    }
    return failures ? 1 : 0;
}
