// WP-49: reads audio_map.json (ue5/Tools/extract_audio_map.py): which clip the game's components carry, their curves and lengths.
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "nlohmann/json.hpp"

#include "ksp/audio/audio_system.hpp"

namespace ksp::audio {

namespace {

std::string Name(const nlohmann::json& o, const char* key) {
    const auto it = o.find(key);
    return it == o.end() || it->is_null() ? std::string() : it->get<std::string>();
}

AnimationCurve Curve(const nlohmann::json& o, const char* key) {
    std::vector<Keyframe> keys;
    const auto it = o.find(key);
    if (it != o.end()) {
        for (const nlohmann::json& k : *it)
            keys.emplace_back(k.at(0).get<float>(), k.at(1).get<float>(), k.at(2).get<float>(), k.at(3).get<float>());
    }
    return AnimationCurve::CreateFromSerialized(keys, 2, 2);  // ClampForever, as the game serializes them
}

std::vector<std::string> Names(const nlohmann::json& o, const char* key) {
    const auto it = o.find(key);
    return it == o.end() ? std::vector<std::string>() : it->get<std::vector<std::string>>();
}

}  // namespace

AudioMap AudioMap::Parse(const std::string& text) {
    try {
        const nlohmann::json doc = nlohmann::json::parse(text);
        if (doc.at("version").get<int>() != 1) throw std::runtime_error("audio map: unknown version");
        AudioMap m;
        const nlohmann::json none = nlohmann::json::object();
        const nlohmann::json& music = doc.contains("music") ? doc.at("music") : none;
        m.menuTheme = Name(music, "menuTheme");
        m.menuAmbience = Name(music, "menuAmbience");
        m.credits = Name(music, "credits");
        m.trackingAmbience = Name(music, "trackingAmbience");
        m.spaceCenterAmbienceDay = Name(music, "spaceCenterAmbienceDay");
        m.spaceCenterAmbienceNight = Name(music, "spaceCenterAmbienceNight");
        m.vabAmbience = Name(music, "VABAmbience");
        m.sphAmbience = Name(music, "SPHAmbience");
        m.astroComplexAmbience = Name(music, "astroComplexAmbience");
        m.researchComplexAmbience = Name(music, "researchComplexAmbience");
        m.missionControlAmbience = Name(music, "missionControlAmbience");
        m.adminFacilityAmbience = Name(music, "adminFacilityAmbience");
        m.constructionPlaylist = Names(music, "constructionPlaylist");
        m.spacePlaylist = Names(music, "spacePlaylist");
        m.missionBuilderPlayList = Names(music, "missionBuilderPlayList");
        m.dayVolumeCurve = Curve(music, "dayVolumeCurve");
        m.nightVolumeCurve = Curve(music, "nightVolumeCurve");
        if (music.contains("flightMusicSpaceAltitude")) m.flightMusicSpaceAltitude = music.at("flightMusicSpaceAltitude").get<double>();
        const nlohmann::json& ambience = doc.contains("ambience") ? doc.at("ambience") : none;
        m.flightLowAltitudeCurve = Curve(ambience, "flightLowAltitudeCurve");
        m.flightHighAltitudeCurve = Curve(ambience, "flightHighAltitudeCurve");
        if (ambience.contains("ambienceGain")) m.ambienceGain = ambience.at("ambienceGain").get<float>();
        static const char* const kNames[kAmbienceCount] = {"editorAmbience", "flightAmbienceHigh", "flightAmbienceLow", "airspeed",
                                                          "gForceNoise"};
        const nlohmann::json& sources = ambience.contains("sources") ? ambience.at("sources") : none;
        for (int i = 0; i < kAmbienceCount; ++i) {
            if (!sources.contains(kNames[i])) continue;
            const nlohmann::json& s = sources.at(kNames[i]);
            m.ambience[static_cast<size_t>(i)] = {Name(s, "clip"), s.at("volume").get<float>(), s.at("pitch").get<float>()};
        }
        if (doc.contains("cues")) m.cues = doc.at("cues").get<std::map<std::string, std::string>>();
        for (const auto& [name, c] : doc.at("clips").items()) m.clips[name] = {c.at("length").get<float>(), std::string()};
        if (doc.contains("missing")) {
            for (const nlohmann::json& miss : doc.at("missing"))
                m.missing.push_back(miss.at("what").get<std::string>() + ": " + miss.at("why").get<std::string>());
        }
        return m;
    } catch (const nlohmann::json::exception& e) {
        throw std::runtime_error(std::string("audio map: ") + e.what());
    }
}

AudioMap AudioMap::Load(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("audio map: cannot read " + path);
    std::ostringstream s;
    s << f.rdbuf();
    return Parse(s.str());
}

}  // namespace ksp::audio
