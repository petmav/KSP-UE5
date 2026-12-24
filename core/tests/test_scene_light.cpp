// WP-UE-11e: ksp::host::ComputeAmbient / ComputeSunLight against tools/scene_light/reference.py, the same C# written out in Python
// (DynamicAmbientLight.cs:66, Sun.cs:136). Bit comparison, no tolerance.
#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "ksp/host/scene_light.hpp"

namespace {

float Bits(std::istringstream& in) {
    std::string hex;
    in >> hex;
    const uint32_t u = static_cast<uint32_t>(std::stoul(hex, nullptr, 16));
    float f;
    std::memcpy(&f, &u, sizeof f);
    return f;
}

uint32_t Word(float f) {
    uint32_t u;
    std::memcpy(&u, &f, sizeof u);
    return u;
}

}  // namespace

TEST_CASE("WP-UE-11e scene light: the Python reference of DynamicAmbientLight and Sun") {
    std::ifstream file(std::string(KSPCORE_TEST_DATA_DIR) + "/wpue11e/scene_light_reference.txt");
    REQUIRE(file.good());
    std::string line;
    int ambientRows = 0, sunRows = 0;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::istringstream in(line);
        std::string kind, name;
        in >> kind >> name;
        CAPTURE(name);
        if (kind == "ambient") {
            ++ambientRows;
            ksp::host::AmbientInputs a;
            for (float& v : a.vacuumAmbient) v = Bits(in);
            for (float& v : a.sceneAmbient) v = Bits(in);
            for (float& v : a.atmosphericAmbient) v = Bits(in);
            int disable, ready, map, editor;
            in >> disable >> ready >> map >> editor >> a.staticPressurekPa >> a.seaLevelPressurekPa;
            a.disableDynamicAmbient = disable != 0;
            a.flightGlobalsReady = ready != 0;
            a.mapEnabled = map != 0;
            a.editorScene = editor != 0;
            a.boostFactor = Bits(in);
            a.boostFactorMapOnly = Bits(in);
            a.boostFactorEditorOnly = Bits(in);
            const ksp::host::AmbientResult r = ksp::host::ComputeAmbient(a);
            for (const float v : r.ambient) CHECK(Word(v) == Word(Bits(in)));
            CHECK(Word(r.pressureFraction) == Word(Bits(in)));
            int source;
            in >> source;
            CHECK(static_cast<int>(r.source) == source);
        } else {
            REQUIRE(kind == "sun");
            ++sunRows;
            ksp::host::SunInputs s;
            s.intensity = Bits(in);
            s.fadeStart = Bits(in);
            s.fadeEnd = Bits(in);
            int hasBody;
            in >> hasBody >> s.bodyRadius >> s.targetAltitude;
            s.hasMainBody = hasBody != 0;
            for (float& v : s.upAxis) v = Bits(in);
            for (float& v : s.sunForward) v = Bits(in);
            const ksp::host::SunResult r = ksp::host::ComputeSunLight(s);
            CHECK(Word(r.intensity) == Word(Bits(in)));
            CHECK(Word(r.localTime) == Word(Bits(in)));
            CHECK(Word(r.fade) == Word(Bits(in)));
        }
        REQUIRE_FALSE(in.fail());
    }
    CHECK(ambientRows == 16);
    CHECK(sunRows == 11);
}
