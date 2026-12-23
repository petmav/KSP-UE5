// WP-51b: the English grammar forms of Lingoona.Grammar.useGrammar (src/localization/grammar.cpp).
// Two independent expectations: texts written out by hand from the meaning at the C# call site, and
// tests/data/wp51b_reference.tsv from tools/wp51b/grammar_reference.py (every en-us entry with such a tag).
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "game_root.hpp"
#include "ksp/config/config_node.hpp"
#include "ksp/localization/localizer.hpp"

using namespace ksp;
using KSP::Localization::Localizer;

namespace {

struct FullDictionary {
    bool loaded = false;
    FullDictionary() {
        Localizer::Shutdown();
        Localizer::Init();
        const std::string path = ksp::testing::GameRoot() + "/GameData/Squad/Localization/dictionary.cfg";
        if (!std::filesystem::exists(path)) return;
        auto root = ConfigNode::Load(path);
        if (!root || root->GetNode("Localization") == nullptr) return;
        std::vector<ConfigNode*> nodes{root->GetNode("Localization")};
        Localizer::Instance()->AddTagValuesForLanguage(nodes, "en-us");
        loaded = true;
    }
    ~FullDictionary() { Localizer::Shutdown(); }
};

std::string Unescape(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 == s.size()) {
            out.push_back(s[i]);
            continue;
        }
        const char c = s[++i];
        out.push_back(c == 't' ? '\t' : c == 'n' ? '\n' : c == 'r' ? '\r' : c);
    }
    return out;
}

std::vector<std::string> Split(const std::string& s, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t p = s.find(sep); p != std::string::npos; p = s.find(sep, start)) {
        out.push_back(s.substr(start, p - start));
        start = p + 1;
    }
    out.push_back(s.substr(start));
    return out;
}

std::string F(const char* tag, std::vector<std::string> p) { return Localizer::Format(tag, p); }

}  // namespace

TEST_CASE("WP-51b: the game's texts read as sentences (expectations written from the C# call sites)") {
    FullDictionary dict;
    REQUIRE(dict.loaded);
    // RDArchivesController.cs:530
    CHECK(F("#autoLOC_468662", {"0", "40"}) == "0 science reports found. Out of a total of 40.");
    CHECK(F("#autoLOC_468662", {"1", "40"}) == "1 science report found. Out of a total of 40.");
    CHECK(F("#autoLOC_468662", {"7", "40"}) == "7 science reports found. Out of a total of 40.");
    // ModuleGPS.cs:122: the second parameter is Convert.ToInt32(lat >= 0)
    CHECK(F("#autoLOC_6001052", {"12.345", "1", "67.000"}) == "12.345 N : [67.000N]");
    CHECK(F("#autoLOC_6001052", {"12.345", "0", "67.000"}) == "12.345 S : [67.000N]");
    // SettingsInputBinding.cs:149 / 153: an unbound key passes ""
    CHECK(F("#autoLOC_472324", {""}) == "Current Assignment: <b>None</b>");
    CHECK(F("#autoLOC_472324", {"escape"}) == "Current Assignment: <b>Escape</b>");
    CHECK(F("#autoLOC_272741", {"3"}) == "You have successfully visited three celestial bodies with a single vessel!");
    CHECK(F("#autoLOC_272741", {"13"}) == "You have successfully visited 13 celestial bodies with a single vessel!");
    // TourismContract.cs:261: contractSubject is the gender of the one tourist, or "^p"
    CHECK(F("#autoLOC_7000000", {"Jebediah", "1", "^m"}) ==
          "Jebediah has chartered a tour on a high performance craft. Keep him alive, and show him the limits of Kerbal endurance.");
    CHECK(F("#autoLOC_7000000", {"Bob and Val", "2", "^p"}) ==
          "Bob and Val have chartered a tour on a high performance craft. Keep them alive, and show them the limits of Kerbal endurance.");
    // TourismContract.cs:247
    CHECK(F("#autoLOC_7000003", {"3", "^p", "0", "1"}) == "Ferry three tourists safely to their destination and back.");
    CHECK(F("#autoLOC_7000003", {"1", "^f", "1", "0"}) == "Ferry  a VIP safely to her destinations.");
    // ModuleExperienceManagement.cs:55 / 58
    CHECK(F("#autoLOC_6001016", {"Valentina^F", "2", "pilot"}) == "and upgraded her to a level 2 pilot");
    CHECK(F("#autoLOC_6001015", {"Jebediah^M", "experience", ""}) == "Recorded Jebediah's experience ");
    // CrewTraitParameter.cs:64
    CHECK(F("#autoLOC_6001095", {"engineer", "vessel"}) == "Have an engineer on the vessel");
    CHECK(F("#autoLOC_6001095", {"scientist", "vessel"}) == "Have a scientist on the vessel");
    // VesselRestriction_Crew.cs:152
    CHECK(F("#autoLOC_8100144", {"2", "Pilot", "1"}) == "The vessel requires exactly 2 Pilots .\nCurrent Pilots : 1");
    CHECK(F("#autoLOC_5700000", {"1", "1", "2"}) == "Part ,  Resources Recovered");
}

TEST_CASE("WP-51b: what the engine does not know stays in the text") {
    FullDictionary dict;
    REQUIRE(dict.loaded);
    // the one en-us tag that is not closed (a typo in the dictionary)
    CHECK(F("#autoLOC_190902", {"a", "b"}) == "An error occured trying to delete the save directory <<1>: b");
    using Lingoona::Grammar;
    CHECK(Grammar::useGrammar("<<t:1>> <<A:1>> <<x>> <<1[a/b/c/d]>> <<g:1>> <<1,2>>", {"one", "two"}) ==
          "<<t:1>> <<A:1>> <<x>> <<1[a/b/c/d]>> <<g:1>> <<1,2>>");
    // a parameter is never read as a tag, it ends at its first caret, a missing parameter is empty
    CHECK(Grammar::useGrammar("<<1>>|<<2>>|<<3>>", {"<<2>>", "kg/m^2"}) == "<<2>>|kg/m|");
    CHECK(Grammar::useGrammar("<<1^n>>'s <<o:1>>", {"Kerbin^N"}) == "Kerbin's its");
    CHECK(Grammar::useGrammar("the <<1>> project", {"The Mun^N Base"}) == "the The Mun project");  // as the fallback
}

TEST_CASE("WP-51b: every en-us entry with a tag vs tools/wp51b/grammar_reference.py") {
    FullDictionary dict;
    REQUIRE(dict.loaded);
    std::ifstream in(std::string(KSPCORE_TEST_DATA_DIR) + "/wp51b_reference.tsv", std::ios::binary);
    REQUIRE(in);
    size_t rows = 0, failed = 0;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const auto c = Split(line, '\t');
        REQUIRE(c.size() == 3);
        std::vector<std::string> params;
        for (const auto& p : Split(c[1], '\x1f')) params.push_back(Unescape(p));
        ++rows;
        const std::string got = Localizer::Format(c[0], params), want = Unescape(c[2]);
        if (got != want && ++failed <= 10) FAIL_CHECK(c[0] << " (" << c[1] << "): \"" << got << "\" != \"" << want << "\"");
    }
    CHECK(failed == 0);
    CHECK(rows == 2602);
}
