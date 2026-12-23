"""extract_audio_map.build_map on synthetic type trees (no game files, no UnityPy):

    python -I ue5/Tools/test_extract_audio_map.py
"""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract_audio_map as am  # noqa: E402


def p(path_id):
    return {"m_FileID": 0, "m_PathID": path_id}


class Fake:
    """All objects live in one file per prefix; a PPtr resolves inside its own file."""

    def __init__(self):
        self.objs = {}

    def add(self, file, pid, type_name, tree, cls=None):
        self.objs[(file, pid)] = (type_name, tree, cls)

    def all(self, type_name):
        return sorted(k for k, v in self.objs.items() if v[0] == type_name)

    def mb_class(self, k):
        return self.objs[k][2]

    def mb_fields(self, k):
        return self.objs[k][1]

    def tt(self, k):
        return self.objs[k][1]

    def type_of(self, k):
        return self.objs[k][0]

    def ptr(self, file, v):
        if not v or v["m_PathID"] == 0:
            return None
        return (file, v["m_PathID"])

    def go(self, file, pid, active, father_transform=0):
        self.add(file, pid, "GameObject", {"m_Name": "go%d" % pid, "m_IsActive": active, "m_Component": [{"component": p(pid + 1)}]})
        self.add(file, pid + 1, "Transform", {"m_GameObject": p(pid), "m_Father": p(father_transform)})


def clip(g, file, pid, name, length):
    g.add(file, pid, "AudioClip", {"m_Name": name, "m_Length": length})


def key(t, v):
    return {"time": t, "value": v, "inSlope": 0.5, "outSlope": -0.5}


def scene():
    g = Fake()
    for i, n in enumerate(["theme", "amb", "one", "two", "flight", "vent"]):
        clip(g, "level0", 100 + i, "synthetic_" + n, 1.5 + i)
    g.go("level0", 10, True)
    curve = {"fCurve": {"m_Curve": [key(0.0, 1.0), key(1.0, 0.0)]}}
    music = {"m_GameObject": p(10), "menuTheme": p(100), "menuAmbience": p(101), "constructionPlaylist": [p(102), p(103)],
             "spacePlaylist": [p(103)], "missionBuilderPlayList": [], "dayVolumeCurve": curve, "nightVolumeCurve": curve,
             "flightMusicSpaceAltitude": 70000.0}
    g.add("level0", 1, "MonoBehaviour", music, "MusicLogic")
    # an inactive MusicLogic in another scene must not count
    g.go("level4", 20, False)
    g.add("level4", 2, "MonoBehaviour", {"m_GameObject": p(20)}, "MusicLogic")
    # AmbienceControl: its object's parent is active, one source has no AudioSource
    g.go("level0", 30, True, father_transform=11)
    g.add("level0", 40, "AudioSource", {"m_audioClip": p(104), "m_Volume": 0.25, "m_Pitch": 0.5})
    amb = {"m_GameObject": p(30), "ambienceGain": 5.0, "airspeed": p(40), "flightLowAltitudeCurve": {"m_Curve": [key(0.0, 2.0)]}}
    g.add("level0", 3, "MonoBehaviour", amb, "AmbienceControl")
    # two stage managers that agree
    for pid in (4, 5):
        g.add("level0", pid, "MonoBehaviour", {"nextStageClip": p(105)}, "KSP.UI.Screens.StageManager")
    return g


class BuildMap(unittest.TestCase):
    def setUp(self):
        self.out = am.build_map(scene())
        self.missing = {m["what"] for m in self.out["missing"]}

    def test_music_fields(self):
        m = self.out["music"]
        self.assertEqual(m["menuTheme"], "synthetic_theme")
        self.assertEqual(m["constructionPlaylist"], ["synthetic_one", "synthetic_two"])
        self.assertEqual(m["dayVolumeCurve"], [[0.0, 1.0, 0.5, -0.5], [1.0, 0.0, 0.5, -0.5]])
        self.assertIsNone(m["credits"])
        self.assertIn("MusicLogic.credits", self.missing)

    def test_ambience_sources(self):
        a = self.out["ambience"]
        self.assertEqual(a["sources"]["airspeed"], {"clip": "synthetic_flight", "volume": 0.25, "pitch": 0.5})
        self.assertNotIn("editorAmbience", a["sources"])
        self.assertIn("AmbienceControl.editorAmbience", self.missing)
        self.assertEqual(a["flightLowAltitudeCurve"], [[0.0, 2.0, 0.5, -0.5]])

    def test_cues_and_lengths(self):
        self.assertEqual(self.out["cues"]["StageManager.nextStageClip"], "synthetic_vent")
        self.assertIn("StageManager.cannotSeparateClip", self.missing)
        self.assertEqual(self.out["clips"]["synthetic_theme"]["length"], 1.5)

    def test_inactive_parent(self):
        g = scene()
        g.objs[("level0", 10)][1]["m_IsActive"] = False
        out = am.build_map(g)
        self.assertNotIn("music", out)
        self.assertNotIn("ambience", out)


if __name__ == "__main__":
    unittest.main()
