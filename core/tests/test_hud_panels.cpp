// WP-UE-04: the resource panel (ksp/ui/resource_display.hpp) and the screen-message queue (ksp/ui/screen_messages.hpp) against the
// independent Python reference tools/wpue04/panel_reference.py -> tests/data/wpue04_panel_reference.json (inputs: the parts of the
// crafts of captures C8 and part_database, frame times of C6; see that file), at 0 ULP.
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "nlohmann/json.hpp"
#include "test_hygiene.hpp"

#include "ksp/ui/resource_display.hpp"
#include "ksp/ui/screen_messages.hpp"

using json = nlohmann::json;
using ksp::KSP::UI::Screens::ResourceDisplay;
using ksp::KSP::UI::Screens::ResourceItem;
using ksp::KSP::UI::Screens::ResourceSample;

namespace {

const json& PanelReference() {
    static const json ref = [] {
        std::ifstream f(std::string(KSPCORE_TEST_DATA_DIR) + "/wpue04_panel_reference.json", std::ios::binary);
        REQUIRE(f.good());
        return json::parse(f);
    }();
    return ref;
}

float F(const json& h) {
    const uint32_t u = static_cast<uint32_t>(std::stoul(h.get<std::string>(), nullptr, 16));
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
double D(const json& h) {
    const uint64_t u = std::stoull(h.get<std::string>(), nullptr, 16);
    double d;
    std::memcpy(&d, &u, 8);
    return d;
}
template <class T>
bool Same(T a, T b) {
    return std::memcmp(&a, &b, sizeof(T)) == 0;
}

}  // namespace

TEST_CASE("WP-UE-04 resource panel: list order, sums, rate and texts against the Python reference (0 ULP)") {
    kspcore_tests::LocalizerScope loc;
    long long compared = 0, mismatches = 0;
    for (const json& session : PanelReference().at("resources")) {
        std::vector<std::vector<ResourceSample>> parts;
        for (const json& part : session.at("parts")) {
            parts.emplace_back();
            for (const json& r : part)
                parts.back().push_back({r[0].get<int>(), r[1].get<std::string>(), D(r[2]), D(r[2]), r[3].get<bool>()});
        }
        ResourceDisplay panel;
        panel.CreateResourceList(parts);
        for (const json& step : session.at("steps")) {
            const float dt = F(step.at("dt"));
            const json& amounts = step.at("amounts");
            const json& rows = step.at("rows");
            REQUIRE(panel.resourceItems.size() == rows.size());
            for (size_t i = 0; i < rows.size(); ++i) {
                ResourceItem& item = panel.resourceItems[i];
                double current = 0.0, total = 0.0;
                for (size_t j = parts.size(); j-- > 0;) {
                    for (size_t r = 0; r < parts[j].size(); ++r) {
                        if (parts[j][r].id != item.resourceID) continue;
                        total += parts[j][r].maxAmount;
                        current += D(amounts[j][r]);
                    }
                }
                item.FixedUpdate(current, total, dt);
                item.Update();
                const json& e = rows[i];
                const bool same[] = {item.resourceID == e[0].get<int>(),
                                     item.nameText == e[1].get<std::string>(),
                                     Same(item.vesselResourceCurrent, D(e[2])),
                                     Same(item.vesselResourceTotal, D(e[3])),
                                     Same(item.barValue, F(e[4])),
                                     Same(item.deltaSmoothed, F(e[5])),
                                     item.amountText == e[6].get<std::string>(),
                                     item.maxText == e[7].get<std::string>(),
                                     item.deltaText == e[8].get<std::string>()};
                for (const bool s : same) {
                    ++compared;
                    if (!s && ++mismatches <= 5)
                        MESSAGE("craft " << session.at("craft").get<std::string>() << " row " << i << ": " << item.amountText << " "
                                         << item.deltaText << " expected " << e[6].get<std::string>() << " " << e[8].get<std::string>());
                }
            }
        }
    }
    MESSAGE(compared << " values compared, " << mismatches << " mismatches");
    CHECK(mismatches == 0);
    CHECK(compared > 9000);
}

TEST_CASE("WP-UE-04 screen messages: post, replace and expiry against the Python reference") {
    ksp::ui::ScreenMessages messages;
    long long compared = 0, mismatches = 0;
    for (const json& step : PanelReference().at("messages")) {
        const float now = F(step.at("now"));
        for (const json& p : step.at("posts")) messages.PostScreenMessage(p[0].get<std::string>(), F(p[1]), p[2].get<int>(), now);
        messages.Update(now);
        const json& active = step.at("active");
        ++compared;
        if (messages.activeMessages.size() != active.size()) {
            ++mismatches;
            continue;
        }
        for (size_t i = 0; i < active.size(); ++i) {
            const ksp::ui::ScreenMessage& m = messages.activeMessages[i];
            ++compared;
            if (m.message != active[i][0].get<std::string>() || !Same(m.duration, F(active[i][1])) || !Same(m.startTime, F(active[i][2])) ||
                m.style != active[i][3].get<int>())
                ++mismatches;
        }
    }
    messages.DestroyMessages();
    CHECK(messages.activeMessages.empty());
    MESSAGE(compared << " values compared, " << mismatches << " mismatches");
    CHECK(mismatches == 0);
    CHECK(compared > 900);
}
