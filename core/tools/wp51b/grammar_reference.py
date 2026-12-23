#!/usr/bin/env python3
"""WP-51b: expected texts of every en-us dictionary entry with a tag other than <<N>>, over a fixed set of parameters.

    python -I core/tools/wp51b/grammar_reference.py            writes core/tests/data/wp51b_reference.tsv
    python -I core/tools/wp51b/grammar_reference.py --census   prints the tag forms of the dictionary and their counts

Input: GameData-mirror/GameData/Squad/Localization/dictionary.cfg (en-us, KSP 1.12.5). No kspcore code.
"""
import collections
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import lingoona_en as lingoona  # noqa: E402

CORE = os.path.dirname(os.path.dirname(HERE))
DICT = os.path.join(CORE, "testdata", "GameData-mirror", "GameData", "Squad", "Localization", "dictionary.cfg")
OUT = os.path.join(CORE, "tests", "data", "wp51b_reference.tsv")

# every id of a template takes the value of its profile at (id - 1) mod len
PROFILES = [["0"], ["1"], ["2"], ["12"], ["13"], ["1,234"], ["0.000"], [""],
            ["Jebediah^M"], ["Valentina^F"], ["The Mun^N"], ["^m"], ["^f"], ["^p"],
            ["pilot"], ["engineer"], ["Orbit"], ["sword^n"],
            ["Jebediah^M", "2", "^m", "Kerbin^N"], ["1", "^f", "0", "1"], ["3", "^p", "1", "0"],
            ["Bob^M", "experience", ""], ["4", "Kerbin^N", "orbit", "Sentinel"]]


def dictionary():
    tags, depth, block = {}, 0, ""
    with open(DICT, encoding="utf-8-sig") as f:
        for line in f:
            s = line.strip()
            if s == "{":
                depth += 1
            elif s == "}":
                depth -= 1
            elif depth == 1 and s and "=" not in s:
                block = s
            elif depth == 2 and block == "en-us" and "=" in s:
                key, value = s.split("=", 1)
                value = value.strip().replace("\uff62", "{").replace("\uff63", "}")
                tags[key.strip()] = re.sub(r"\\[uU]([0-9A-F]{4})", lambda m: chr(int(m.group(1), 16)), value)
    return tags


def shape(tag):
    s = re.sub(r"\d+", "N", tag)
    return re.sub(r"\[[^\]]*\]", lambda m: "[%d forms]" % (m.group(0).count("/") + 1), s)


def esc(s):
    return s.replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n").replace("\r", "\\r")


def formatted(value, params):
    out = lingoona.use_grammar(value, params)
    # Localizer.unescapeFormattedString (Localizer.cs:489)
    return out.replace("\\n", "\n").replace('\\"', '"').replace("\\t", "\t")


def main():
    tags = dictionary()
    if "--census" in sys.argv:
        forms, entries, unknown = collections.Counter(), collections.Counter(), []
        for key, value in tags.items():
            seen = set()
            for tag in re.findall(r"<<(.*?)>>", value):
                forms[shape(tag)] += 1
                seen.add(shape(tag))
                if not lingoona.TAG.fullmatch("<<" + tag + ">>"):
                    unknown.append((key, tag))
            entries.update(seen)
        print("en-us entries:", len(tags))
        for form, count in forms.most_common():
            print("%-24s tags %5d  entries %5d" % (form, count, entries[form]))
        print("not understood:", unknown)
        return
    rows = []
    for key in sorted(tags):
        value = tags[key]
        if not any(not t.isdigit() for t in re.findall(r"<<(.*?)>>", value)):
            continue
        ids = [int(n) for m in lingoona.TAG.finditer(value) for n in m.group(2, 3) if n]
        arity = max(ids, default=1)
        seen = set()
        for profile in PROFILES:
            params = [profile[i % len(profile)] for i in range(max(arity, 1))]
            if tuple(params) in seen:
                continue
            seen.add(tuple(params))
            rows.append("\t".join([key, "\x1f".join(esc(p) for p in params), esc(formatted(value, params))]))
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(rows) + "\n")
    print("rows:", len(rows), "entries:", len({r.split("\t")[0] for r in rows}))


if __name__ == "__main__":
    main()
