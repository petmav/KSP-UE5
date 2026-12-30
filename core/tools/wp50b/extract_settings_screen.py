"""WP-50b: the settings screen of KSP 1.12.5 as its prefabs build it -> core/data/settings_screen.cfg.

Reads (never writes) an unmodded install: the SettingsScreen prefab's SettingsScreenSetup (tabs and sub tabs), the reflected windows'
TabWrapper data (screens and controls), SettingsInput's input groups, and the label tags of the prefabs' own text objects, all in
KSP_x64_Data/sharedassets3.assets. The output carries no timestamp: a second run over the same install gives the same bytes.

  python -I core/tools/wp50b/extract_settings_screen.py <game_root> <lib_dir> [out_file]

<lib_dir> is harness/lib (the assemblies the type-tree generator needs); <game_root> must be the clean "(vanilla)" copy.
"""
import hashlib
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.dirname(os.path.dirname(HERE))
sys.path.append(os.path.join(os.path.dirname(CORE), "ue5", "Tools"))
from ksp_unity import Game  # noqa: E402

ASSET = "sharedassets3.assets"
NS = "KSP.UI.Screens.Settings."


class Node:
    def __init__(self, name):
        self.name = name
        self.values = []
        self.nodes = []

    def add(self, key, value):
        # ConfigNode cannot hold braces or line breaks in a value: the dictionary's own escapes (Localizer.cs:489) and "\n"
        self.values.append((key, str(value).replace("\r", "").replace("\n", "\\n").replace("{", "\uff62").replace("}", "\uff63")))

    def node(self, name):
        n = Node(name)
        self.nodes.append(n)
        return n

    def lines(self, depth=0):
        t = "\t" * depth
        out = [t + self.name, t + "{"]
        for k, v in self.values:
            assert "//" not in v, (k, v)
            out.append("%s\t%s = %s" % (t, k, v))
        for n in self.nodes:
            out += n.lines(depth + 1)
        out.append(t + "}")
        return out


def main(game_root, lib_dir, out_path):
    g = Game(game_root, lib_dir)
    by_class = {}
    for k in g.all("MonoBehaviour", file=ASSET):
        c = g.mb_class(k)
        if c.startswith(NS):
            by_class.setdefault(c[len(NS):], []).append(k)

    def one(cls):
        hits = by_class[cls]
        assert len(hits) == 1, (cls, hits)
        return hits[0]

    def follow(src, pptr):
        return None if pptr is None else g.ptr(src[0], pptr)

    def class_of(key):
        return g.mb_class(key).rsplit(".", 1)[1]

    def text_of(key, pptr):
        t = follow(key, pptr)
        return "" if t is None else g.mb_fields(t)["m_text"]

    def texts_below(go_key, out):
        for kind, c in g.components(go_key):
            if kind == "MonoBehaviour" and g.mb_class(c).startswith("TMPro."):
                f = g.mb_fields(c)
                if "m_text" in f:  # not the TMP sub-mesh objects
                    out.append((g.tt(go_key)["m_Name"], f["m_text"]))
        for ch in g.children(go_key):
            texts_below(ch, out)

    def controls(section, wrappers, window_key):
        for c in wrappers:
            prefab = follow(window_key, c["prefab"])
            n = section.node("CONTROL")
            n.add("kind", class_of(prefab))
            n.add("title", c["name"])
            n.add("setting", c["settingName"])
            n.add("platform", c["platform"])
            n.add("expansion", c["expansion"])
            values = n.node("VALUES")
            for v in c["values"]:
                values.add(v["name"], v["value"])

    def reflected(page, window_key, values):
        """ReflectedSettingsWindow.Setup: the TabWrapper named settingsTab, its screens (settingsSubTab empty: all)."""
        fields = g.mb_fields(window_key)
        template = follow(window_key, fields["templatePrefab"])
        page.add("columns", 2 if class_of(template) == "SettingsTemplateDualLayouts" else 1)
        for tab in fields["tabs"]:
            if tab["name"] != values["settingsTab"]:
                continue
            page.add("windowPlatform", tab["platform"])
            page.add("windowExpansion", tab["expansion"])
            for screen in tab["tabs"]:
                if values.get("settingsSubTab") and screen["name"] != values["settingsSubTab"]:
                    continue
                s = page.node("SECTION")
                s.add("title", screen["name"])
                s.add("platform", screen["platform"])
                s.add("expansion", screen["expansion"])
                controls(s, screen["controls"], window_key)
            return
        raise SystemExit("window has no tab %r" % values["settingsTab"])

    def input_window(page, window_key, values):
        """SettingsInput.Start: the InputTab named settingsTab: key groups in the first column, axis groups in the second."""
        fields = g.mb_fields(window_key)
        page.add("columns", 2)
        tabs = fields["inputSettings"]["tabs"]
        name = values.get("settingsTab") or tabs[0]["name"]
        key_prefab = class_of(follow(window_key, fields["keyPrefab"]))
        axis_prefab = class_of(follow(window_key, fields["axisPrefab"]))
        for tab in tabs:
            if tab["name"] != name:
                continue
            for column, (field, kind) in enumerate((("keyBindings", key_prefab), ("axisBindings", axis_prefab))):
                for group in tab[field]:
                    s = page.node("SECTION")
                    s.add("title", group["name"])
                    s.add("column", column)
                    s.add("useModes", int(group["useModes"]))
                    for setting in group["settings"] or []:
                        c = s.node("CONTROL")
                        c.add("kind", kind)
                        c.add("title", setting["name"])
                        c.add("setting", setting["settingName"])
            return
        raise SystemExit("input settings have no tab %r" % name)

    def layout_window(page, window_key):
        """SettingsLayoutConfig.Start: a group title, the OS layout, the layout selector, the apply button."""
        fields = g.mb_fields(window_key)
        page.add("columns", 1)
        s = page.node("SECTION")
        s.add("title", "#autoLOC_6001210")  # SettingsLayoutConfig.cs:71
        for field in ("keyboardLayoutOsPrefab", "keyboardLayoutInputPrefab", "keyboardLayoutApplyPrefab"):
            prefab = follow(window_key, fields[field])
            c = s.node("CONTROL")
            c.add("kind", class_of(prefab))
            c.add("title", text_of(prefab, g.mb_fields(prefab)["titleText"]))
            c.add("setting", "")

    def window_page(parent_node, window):
        prefab = follow(setup_key, window["prefab"])
        values = {v["name"]: v["value"] for v in window["values"]}
        cls = class_of(prefab)
        page = parent_node.node("PAGE")
        page.add("window", cls)
        if cls.startswith("ReflectedSettingsWindow"):
            reflected(page, prefab, values)
        elif cls == "SettingsInput":
            input_window(page, prefab, values)
        elif cls == "SettingsLayoutConfig":
            layout_window(page, prefab)
        else:
            raise SystemExit("unknown window class " + cls)

    path = os.path.join(g.data_dir, ASSET)
    with open(path, "rb") as f:
        sha = hashlib.sha256(f.read()).hexdigest()

    root = Node("SETTINGS_SCREEN")
    root.add("origin", "KSP_x64_Data/" + ASSET)
    root.add("sha256", sha)

    setup_key = one("SettingsScreenSetup")
    root.add("setupPathId", setup_key[1])
    for tab in g.mb_fields(setup_key)["setup"]["tabs"]:
        t = root.node("TAB")
        for k in ("name", "platform", "expansion"):
            t.add(k, tab[k])
        if tab["subTabs"]:
            for sub in tab["subTabs"]:
                s = t.node("SUBTAB")
                for k in ("name", "platform", "expansion"):
                    s.add(k, sub[k])
                window_page(s, sub["window"])
        else:
            window_page(t, tab["window"])

    # the labels and buttons that are not rows: the screen's own, the two popups, the axis row and the binding dialog
    texts = root.node("TEXTS")

    def add_texts(group, go_key):
        n = texts.node(group)
        out = []
        texts_below(go_key, out)
        for name, text in out:
            t = n.node("TEXT")
            t.add("object", name)
            t.add("text", text)

    def go_of(key):
        return follow(key, g.mb_fields(key)["m_GameObject"])

    screen = one("SettingsScreen")
    add_texts("SCREEN", go_of(screen))
    layout = g.mb_fields(one("Controls.SettingsLayoutConfig"))
    add_texts("REBIND_POPUP", follow(one("Controls.SettingsLayoutConfig"), layout["rebindPopUp"]))
    add_texts("LAYOUT_POPUP", follow(one("Controls.SettingsLayoutConfig"), layout["layoutPopUp"]))
    add_texts("AXIS_ROW", go_of(one("Controls.SettingsInputAxis")))
    add_texts("BINDING_DIALOG", go_of(one("Controls.SettingsInputBinding")))

    data = ("\r\n".join(root.lines()) + "\r\n").encode("utf-8")
    with open(out_path, "wb") as f:
        f.write(data)
    print("%s: %d bytes, sha256 %s" % (os.path.basename(out_path), len(data), hashlib.sha256(data).hexdigest()))


if __name__ == "__main__":
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    main(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else os.path.join(CORE, "data", "settings_screen.cfg"))
