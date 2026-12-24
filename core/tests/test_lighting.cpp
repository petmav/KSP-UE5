// WP-48a: ModuleLight, ModuleColorChanger, ModuleStatusLight on every stock part that has them, against tools/wp48a/tables_reference.py.
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "resource_fixture.hpp"

#include "ksp/curves/float_curve.hpp"
#include "ksp/modules/base_field.hpp"
#include "ksp/modules/lighting_modules.hpp"

using namespace ksp;
using namespace ksp::rtest;
using nlohmann::json;

namespace {

uint32_t Bits(float f) {
    uint32_t u = 0;
    std::memcpy(&u, &f, 4);
    return u;
}
float FromBits(uint32_t u) {
    float f = 0.0f;
    std::memcpy(&f, &u, 4);
    return f;
}

}  // namespace

TEST_CASE("WP-48a stock lighting modules: fields, colour curves and tweakable ranges, 0 ULP") {
    if (!GameAvailable()) return;
    Game15 game;
    std::ifstream in(std::string(KSPCORE_TESTDATA_DIR) + "/wp48a/lighting_tables.json", std::ios::binary);
    REQUIRE(in.good());
    const json rows = json::parse(in);
    REQUIRE(rows.size() == 43);
    size_t fields = 0, samples = 0, ranges = 0;
    for (const json& row : rows) {
        const std::string part = row.at("part"), cls = row.at("module");
        CAPTURE(part);
        auto p = game.New(part);
        const size_t index = row.at("index").get<size_t>();
        REQUIRE(index < p->Modules().Count());
        PartModule& m = *p->Modules().GetModule(index);
        REQUIRE(m.IsA(cls));
        m.OnStart(static_cast<PartModule::StartState>(0));
        for (const auto& [name, want] : row.at("fields").items()) {
            CAPTURE(name);
            ++fields;
            // fields the module's own start changes
            if (cls == "ModuleLight" && (name == "rotationAngle" || name == "pitchAngle" || name == "blinkRate")) continue;
            if (cls == "ModuleLight" && name == "isBlinking" && !row.at("fields").at("canBlink").get<bool>()) continue;
            if (cls == "ModuleLight" && name == "useAutoDim") continue;  // UpdateLightColors sets it (ModuleLight.cs:452)
            if (want.is_boolean()) CHECK(m.Get<bool>(name) == want.get<bool>());
            else if (want.is_string()) CHECK((m.IsNull(name) ? std::string() : m.Get<std::string>(name)) == want.get<std::string>());
            else CHECK(Bits(m.Get<float>(name)) == want.get<uint32_t>());
        }
        if (auto* c = dynamic_cast<ModuleColorChanger*>(&m)) {
            c->Start();
            for (const auto& [curve, points] : row.at("curves").items())
                for (const json& pt : points) {
                    ++samples;
                    CHECK(Bits(m.Get<FloatCurve>(curve).Evaluate(FromBits(pt.at(0).get<uint32_t>()))) == pt.at(1).get<uint32_t>());
                }
            const json& r = row.at("curves");
            if (!m.Get<std::string>("shaderProperty").empty()) {
                c->SetState(FromBits(r.at("redCurve").at(10).at(0).get<uint32_t>()));  // 0.5
                CHECK(Bits(c->color.r) == r.at("redCurve").at(10).at(1).get<uint32_t>());
                CHECK(Bits(c->color.g) == r.at("greenCurve").at(10).at(1).get<uint32_t>());
                CHECK(Bits(c->color.b) == r.at("blueCurve").at(10).at(1).get<uint32_t>());
                CHECK(Bits(c->color.a) == r.at("alphaCurve").at(10).at(1).get<uint32_t>());
            }
        }
        if (cls == "ModuleLight")
            for (const auto& [name, v] : row.at("ranges").items()) {
                CAPTURE(name);
                const auto* axis = dynamic_cast<const BaseAxisField*>(m.Fields()[name]);
                REQUIRE(axis != nullptr);
                ++ranges;
                CHECK(Bits(static_cast<float>(axis->minValue)) == v.at(0).get<uint32_t>());
                CHECK(Bits(static_cast<float>(axis->maxValue)) == v.at(1).get<uint32_t>());
                CHECK(Bits(m.Get<float>(name)) == v.at(2).get<uint32_t>());
            }
    }
    CHECK(fields > 700);
    CHECK(samples == 25 * 4 * 26);
    CHECK(ranges == 14 * 3);
}
