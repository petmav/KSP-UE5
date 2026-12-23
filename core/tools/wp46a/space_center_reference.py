#!/usr/bin/env python3
# WP-46a: the expected values of the capi.space_center gate, computed from the game's config files of the mirror and written from the
# decompiled C# (not from the port):
#   R&D node state      RDNode.cs:325-397 (UpdateGraphics), RDTech.cs:61-105 (cost 0 is researched), RDNode.cs:436 (visible parts)
#   science cost limit  GameVariables.GetScienceCostLimit: < 0.25 -> 100, < 0.5 -> 300, < 0.75 -> 500, else unlimited
#   purchases           RDController.cs:222-290 / RDTech.cs:152-181 (entryCost, identicalParts charged once)
#   hire cost           GameVariables.GetRecruitHireCost: Round(2000 + 80000 * (Log(0.25 * active + 1.12f) / 500) * 500) in float32
# Usage: python -I space_center_reference.py <GameData-mirror> <out.csv>
# The career states (science, researched nodes, R&D level) are the ones capi_space_center.c writes into the save.
import hashlib
import math
import os
import re
import struct
import sys

SKIP_DIRS = ("zDeprecated",)  # parts PartLoader does not list in a stock game


def nodes_of(path):
    """A minimal ConfigNode reader: (name, values, children)."""
    with open(path, encoding="utf-8-sig", errors="replace") as f:
        text = f.read()
    root = ("", [], [])
    stack = [root]
    pending = None
    for line in text.split("\n"):
        line = line.split("//")[0].strip()
        while line:
            if line.startswith("{"):
                node = (pending or "", [], [])
                stack[-1][2].append(node)
                stack.append(node)
                pending = None
                line = line[1:].strip()
            elif line.startswith("}"):
                if len(stack) > 1:
                    stack.pop()
                line = line[1:].strip()
            else:
                m = re.match(r"^([^{}]*)(.*)$", line)
                head, line = m.group(1).strip(), m.group(2).strip()
                if "=" in head:
                    k, v = head.split("=", 1)
                    stack[-1][1].append((k.strip(), v.strip()))
                elif head:
                    pending = head
    return root


def value(node, key, default=None):
    for k, v in node[1]:
        if k == key:
            return v
    return default


def parts_of(game_data):
    parts = []
    for folder, dirs, files in os.walk(game_data):
        dirs[:] = sorted(d for d in dirs if d not in SKIP_DIRS)
        for name in sorted(files):
            if not name.lower().endswith(".cfg"):
                continue
            for top in nodes_of(os.path.join(folder, name))[2]:
                if top[0] != "PART":
                    continue
                parts.append({
                    "name": value(top, "name", "").replace("_", "."),
                    "tech": value(top, "TechRequired", ""),
                    "hidden": value(top, "TechHidden", "False").lower() == "true",
                    "cost": int(float(value(top, "entryCost", "0"))),
                    "identical": [p.strip() for p in value(top, "identicalParts", "").replace("_", ".").split(",") if p.strip()],
                })
    return parts


def parts_digest(game_data):
    total = hashlib.sha256()
    for folder, dirs, files in os.walk(game_data):
        dirs[:] = sorted(d for d in dirs if d not in SKIP_DIRS)
        for name in sorted(files):
            if name.lower().endswith(".cfg"):
                data = open(os.path.join(folder, name), "rb").read()
                if re.search(rb"(?m)^\s*PART\s*(\{|$)", data):
                    total.update(hashlib.sha256(data).digest())
    return total.hexdigest()


def f32(x):
    return struct.unpack("f", struct.pack("f", x))[0]


def limit(level):
    return 100.0 if level < 0.25 else 300.0 if level < 0.5 else 500.0 if level < 0.75 else float("inf")


def states(tree, parts, researched, level, bypass=True):
    """RDNode.UpdateGraphics for every node: (state code, parts, parts not unlocked)."""
    done = {n["id"] for n in tree if n["cost"] == 0} | set(researched)
    purchased = {p["name"] for p in parts if p["tech"] == "start"}  # the new career's start node holds its parts
    if bypass:  # ResearchAndDevelopment.cs:271-290: with BypassEntryPurchaseAfterResearch a load buys every researched part
        purchased |= {p["name"] for p in parts if p["tech"] in done}
    out = {}
    for n in tree:
        mine = [p for p in parts if p["tech"] == n["id"] and not p["hidden"]]
        bought = [p for p in mine if p["name"] in purchased]
        if n["id"] in done:
            state = 0
        else:
            state = 1 if n["cost"] < limit(level) else 2
        if n["hide"] and not mine and not bought:
            state = 3
        else:
            have = [p for p in n["parents"] if p in done]
            missing = [p for p in n["parents"] if p not in done]
            if missing and not (have and n["any"]):
                state = 2
        out[n["id"]] = (state, len(mine), max(0, len(mine) - len(bought)))
    return out


def hire_cost(active):
    lg = f32(math.log(f32(0.25 * active + f32(1.12))))
    return float(round(f32(2000.0 + 80000.0 * f32(lg / 500.0) * 500.0)))  # Mathf.Round: half to even, as round()


def main():
    mirror, out_path = sys.argv[1], sys.argv[2]
    game_data = os.path.join(mirror, "GameData")
    tree_path = os.path.join(game_data, "Squad", "Resources", "TechTree.cfg")
    tree = []
    for n in nodes_of(tree_path)[2][0][2]:
        if n[0] != "RDNode":
            continue
        tree.append({
            "id": value(n, "id"),
            "cost": int(value(n, "cost", "0")),
            "hide": value(n, "hideEmpty", "False").lower() == "true",
            "any": value(n, "anyToUnlock", "False").lower() == "true",
            "parents": [value(p, "parentID") for p in n[2] if p[0] == "Parent"],
        })
    parts = parts_of(game_data)
    rows = []
    sha = hashlib.sha256(open(tree_path, "rb").read()).hexdigest()

    s1 = ["basicRocketry", "engineering101"]
    s2 = s1 + ["survivability", "stability", "generalRocketry"]
    # s1 is the state with entry purchases (the save sets BypassEntryPurchaseAfterResearch = False)
    for tag, researched, level, bypass in (("s0", [], 0.0, True), ("s1", s1, 0.0, False), ("s2", s2, 0.0, True), ("s3", s2, 1.0, True)):
        for tech, (state, total, locked) in states(tree, parts, researched, level, bypass).items():
            rows.append(("node", f"{tag}:{tech}", f"{state}:{total}:{locked}"))

    cost = {n["id"]: n["cost"] for n in tree}
    # a node over the level-0 limit (cost > 100) with all its ancestors researched: ResearchTech's limit refusal
    by_id = {n["id"]: n for n in tree}
    over = next(n["id"] for n in tree if n["cost"] > 100)
    ancestors, queue = [], list(by_id[over]["parents"])
    while queue:
        p = queue.pop(0)
        if p != "start" and p not in ancestors:
            ancestors.append(p)
            queue += by_id[p]["parents"]
    rows.append(("over_limit", over, ";".join(ancestors)))
    for tech, (state, total, locked) in states(tree, parts, ancestors, 0.0).items():
        rows.append(("node", f"s4:{tech}", f"{state}:{total}:{locked}"))
    rows.append(("tech_cost", "generalRocketry", str(cost["generalRocketry"])))
    mine = [p for p in parts if p["tech"] == "generalRocketry" and not p["hidden"]]
    seen, total, count = set(), 0, 0
    for p in mine:
        if p["name"] in seen:
            continue
        seen.add(p["name"])
        seen.update(p["identical"])
        total += p["cost"]
        count += 1
    first = mine[0]
    rows.append(("first_part", first["name"], str(first["cost"])))
    rows.append(("purchase_all", "generalRocketry", str(total)))
    rows.append(("hire_cost", "4", repr(hire_cost(4))))
    rows.append(("hire_cost", "5", repr(hire_cost(5))))

    # Strategy.InitialCostFunds = Mathf.Lerp(min, max, factor) (Strategy.cs:146, :312), factor 0.1f
    cfg = os.path.join(game_data, "Squad", "Strategies", "Strategies.cfg")
    for top in nodes_of(cfg)[2]:
        if top[0] == "STRATEGY" and value(top, "name") == "OutsourcedResearchCfg":
            lo, hi = float(value(top, "initialCostFundsMin")), float(value(top, "initialCostFundsMax"))
            rows.append(("strategy_cost", "OutsourcedResearchCfg", repr(f32(lo + (hi - lo) * f32(0.1)))))
    with open(out_path, "w", newline="\n") as f:
        f.write("# wp46a expected values: core/tools/wp46a/space_center_reference.py over core/testdata/GameData-mirror\n")
        f.write(f"# TechTree.cfg GameData/Squad/Resources/TechTree.cfg sha256 {sha}; {len(parts)} PART nodes\n")
        cfg_sha = hashlib.sha256(open(cfg, "rb").read()).hexdigest()
        f.write(f"# Strategies.cfg GameData/Squad/Strategies/Strategies.cfg sha256 {cfg_sha}\n")
        f.write(f"# part cfgs under GameData (zDeprecated left out): sha256 of their digests in path order {parts_digest(game_data)}\n")
        f.write("kind,key,value\n")
        for r in rows:
            f.write(",".join(r) + "\n")
    print(len(rows), "rows,", len(tree), "nodes,", len(parts), "parts")


if __name__ == "__main__":
    main()
