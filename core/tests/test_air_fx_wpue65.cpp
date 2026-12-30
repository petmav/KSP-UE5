// WP-UE-65 golden gate: AerodynamicsFX's drawn values, ModuleSurfaceFX, SurfaceFX and LaunchPadFX against the independent reference
// written from the C# (tools/wpue65/air_fx_reference.py -> tests/data/wpue65_reference.json), every value bit for bit.
#include <cstdint>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "nlohmann/json.hpp"

#include "ksp/fx/air_fx.hpp"

using nlohmann::json;
using namespace ksp;
using namespace ksp::fx_air;

namespace {

const json& Reference() {
    static const json ref = [] {
        std::ifstream f(std::string(KSPCORE_TEST_DATA_DIR) + "/wpue65_reference.json", std::ios::binary);
        REQUIRE(f.good());
        return json::parse(f);
    }();
    return ref;
}

float U(const json& j) {
    const uint32_t u = j.get<uint32_t>();
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
uint32_t B(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
Vector3f V(const json& j) { return {U(j[0]), U(j[1]), U(j[2])}; }

int bad = 0;
std::string firstBad;
void Same(float got, const json& want, const char* what, size_t a, size_t b) {
    if (B(got) == want.get<uint32_t>()) return;
    if (bad++ == 0) firstBad = std::string(what) + " at " + std::to_string(a) + "/" + std::to_string(b) + " got " + std::to_string(got) +
                              " want " + std::to_string(U(want));
}
void Same3(const Vector3f& got, const json& want, const char* what, size_t a, size_t b) {
    Same(got.x, want[0], what, a, b);
    Same(got.y, want[1], what, a, b);
    Same(got.z, want[2], what, a, b);
}

}  // namespace

TEST_CASE("wpue65: AerodynamicsFX's drawn values bit for bit") {
    bad = 0;
    firstBad.clear();
    size_t n = 0, flames = 0;
    for (const json& c : Reference()["aero"]) {
        const json& i = c["in"];
        AeroFxInput in;
        in.FxScalar = U(i["FxScalar"]);
        in.state = U(i["state"]);
        in.velocity = V(i["velocity"]);
        in.detailLevel = i["detail"].get<int>();
        in.mapEnabled = i["map"].get<bool>();
        in.thermalColorsDebug = i["debug"].get<bool>();
        in.ambienceVolume = U(i["ambience"]);
        AeroFxState out;
        UpdateAeroFx(in, out);
        const json& o = c["out"];
        CHECK(out.flames == o["flames"].get<bool>());
        CHECK(out.light == o["light"].get<bool>());
        CHECK(out.noise == o["noise"].get<bool>());
        if (out.flames) {
            ++flames;
            Same(out.length, o["length"], "length", n, 0);
            Same(out.edgeFade, o["edgeFade"], "edgeFade", n, 0);
            Same(out.falloff1, o["falloff1"], "falloff1", n, 0);
            Same(out.falloff2, o["falloff2"], "falloff2", n, 0);
            Same(out.falloff3, o["falloff3"], "falloff3", n, 0);
            Same(out.intensity, o["intensity"], "intensity", n, 0);
            Same(out.wobble, o["wobble"], "wobble", n, 0);
            for (int k = 0; k < 4; ++k) Same(out.color[k], o["color"][static_cast<size_t>(k)], "color", n, static_cast<size_t>(k));
            Same3(out.effectDirection, o["direction"], "direction", n, 0);
            CHECK(out.shaderLOD == o["shaderLOD"].get<int>());
            Same(out.shaderIntensity, o["shaderIntensity"], "shaderIntensity", n, 0);
        }
        if (out.light) {
            for (int k = 0; k < 4; ++k) Same(out.lightColor[k], o["lightColor"][static_cast<size_t>(k)], "lightColor", n, static_cast<size_t>(k));
            Same(out.lightIntensity, o["lightIntensity"], "lightIntensity", n, 0);
            Same(out.volume, o["volume"], "volume", n, 0);
            Same(out.pitch, o["pitch"], "pitch", n, 0);
        }
        ++n;
    }
    MESSAGE(n, " cases, ", flames, " with flames; first difference: ", firstBad);
    CHECK(n > 0);
    CHECK(flames > 0);
    CHECK(bad == 0);
}

TEST_CASE("wpue65: ModuleSurfaceFX, SurfaceFX and LaunchPadFX bit for bit") {
    bad = 0;
    firstBad.clear();
    size_t checked = 0, scen = 0;
    for (const json& s : Reference()["surface"]) {
        SurfaceFxSystem system;
        std::vector<std::unique_ptr<SurfaceModule>> modules;
        for (int k = 0; k < s["modules"].get<int>(); ++k) modules.push_back(std::make_unique<SurfaceModule>());
        size_t frame = 0;
        for (const json& fr : s["frames"]) {
            for (const json& call : fr["calls"]) {
                SurfaceModule& m = *modules[call["module"].get<size_t>()];
                if (call.value("destroy", false)) {
                    system.Destroy(m);
                    continue;
                }
                const json& i = call["in"];
                SurfaceInput in;
                in.fxMax = U(i["fxMax"]);
                in.maxDistance = U(i["maxDistance"]);
                in.falloff = U(i["falloff"]);
                in.hasEngine = i["engine"].get<bool>();
                in.currentThrust = U(i["thrust"]);
                in.maxThrust = U(i["maxThrust"]);
                in.position = V(i["position"]);
                in.forward = V(i["forward"]);
                in.ocean = i["ocean"].get<bool>();
                in.upAxis = Vector3d(0.0, 1.0, 0.0);
                in.bodyPosition = Vector3d(0.0, -600000.0, 0.0);
                in.bodyRadius = 600000.0;
                const json& ray = call["ray"];
                in.raycast = [&ray](const Vector3f&, const Vector3f&, float, SurfaceRayHit& h) {
                    if (ray.is_null()) return false;
                    h.point = V(ray["point"]);
                    h.normal = V(ray["normal"]);
                    h.distance = U(ray["distance"]);
                    h.padReceiver = ray["pad"].get<int64_t>();
                    h.launchpadFxTag = h.padReceiver >= 0;
                    h.wheelPistonTag = ray["piston"].get<bool>();
                    return true;
                };
                system.Update(m, in);
                const json& o = call["out"];
                CHECK(static_cast<int>(m.hit) == std::vector<int>{0, 1, 3, 2}[o["hit"].get<size_t>()]);
                Same(m.ScaledFX, o["ScaledFX"], "ScaledFX", scen, frame);
                Same3(m.Vsrf, o["Vsrf"], "Vsrf", scen, frame);
                ++checked;
            }
            const bool atmosphere = fr["atmosphere"].get<bool>();
            system.LateUpdate(fr["now"].get<double>(), Vector3d(0.0, 1.0, 0.0), [atmosphere](const SurfaceModule&) { return atmosphere; });
            const json& after = fr["after"];
            REQUIRE(system.Instances().size() == after["fx"].size());
            for (size_t k = 0; k < system.Instances().size(); ++k) {
                const SurfaceFxInstance& f = *system.Instances()[k];
                const json& w = after["fx"][k];
                CHECK(f.id == w["id"].get<uint32_t>());
                CHECK(f.playing == w["playing"].get<bool>());
                CHECK(f.emitting == w["emitting"].get<bool>());
                CHECK(f.atmosphere == w["atmosphere"].get<bool>());
                Same(f.fxScale, w["fxScale"], "fxScale", scen, frame);
                Same(f.startAlpha, w["alpha"], "alpha", scen, frame);
                Same3(f.position, w["position"], "position", scen, frame);
                Same3(f.forward, w["forward"], "forward", scen, frame);
                Same3(f.up, w["up"], "up", scen, frame);
                Same3(f.Vsrf, w["Vsrf"], "push", scen, frame);
            }
            REQUIRE(system.Pads().size() == after["pads"].size());
            for (size_t k = 0; k < system.Pads().size(); ++k) {
                const SurfaceFxSystem::Pad& p = system.Pads()[k];
                const json& w = after["pads"][k];
                CHECK(p.receiver == w["id"].get<int64_t>());
                CHECK(p.playing == w["playing"].get<bool>());
                CHECK(p.emitting == w["emitting"].get<bool>());
                Same(p.shownScale, w["shown"], "padShown", scen, frame);
                Same(p.startAlpha, w["alpha"], "padAlpha", scen, frame);
            }
            ++frame;
        }
        ++scen;
    }
    MESSAGE(scen, " scenarios, ", checked, " module frames; first difference: ", firstBad);
    CHECK(checked > 0);
    CHECK(bad == 0);
}
