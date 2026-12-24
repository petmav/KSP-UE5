#!/usr/bin/env python3
"""WP-28c: which part modules tick in KSP, and who calls them in a hosted flight.

A module can be ported and tested on its own and still never run, because nothing in the host calls its FixedUpdate. This check reads
  - the decompiled C# (every class that derives from PartModule, with the tick messages it has or inherits),
  - the stock part configs of the mirror (which of those classes a stock part carries),
  - this repository's C++ (the call sites named in ENTRIES),
and fails when a tick of a stock class has no entry in ENTRIES, when a call site is gone, when an entry names a tick that no stock class has,
or when a class that ENTRIES calls "not ported" has that method in our headers by now.

  python -I core/tools/wp28c/module_ticks.py            check (exit code 1 on a finding)
  python -I core/tools/wp28c/module_ticks.py --table    the table, as Markdown (core/STATUS.md has it)
"""
import argparse
import collections
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
CSHARP = ROOT / "decompiled/KSP-Decompiled/Assembly-CSharp"
CONFIGS = ROOT / "core/testdata/GameData-mirror/GameData"
HEADERS = ROOT / "core/include/ksp"

# embedded third-party code: no part modules there
SKIP = {"TMPro", "Smooth", "VehiclePhysics", "EdyCommonTools", "LibNoise", "SoftMasking", "UniLinq"}
TICKS = ("FixedUpdate", "Update", "LateUpdate", "OnFixedUpdate", "OnUpdate")

FORCES = "core/src/physics/part_forces.cpp"
PROCESSING = "core/src/physics/part_processing.cpp"
MODELS = "core/src/host/part_model_host.cpp"
WHEELS = "core/src/physics/vessel_wheels.cpp"
EVA = "core/src/host/eva_host.cpp"

CALLED, EDITOR, GAP, UNPORTED = "called", "editor only", "gap", "not ported"

# DeclaringClass.Message -> (state, file, regex of the call site) for CALLED, else (state, reason)
ENTRIES = {
    # ---- PartModuleForces::FixedUpdateVessel, module order within the part (the stage of the flight's force modules)
    "ModuleEngines.FixedUpdate": (CALLED, FORCES, r"EngineFixedUpdate\(\*part, static_cast<ModuleEngines&>"),
    "ModuleRCS.FixedUpdate": (CALLED, FORCES, r"RcsFixedUpdate\(\*part, static_cast<ModuleRCS&>"),
    "ModuleRCS.Update": (CALLED, FORCES, r"static_cast<ModuleRCS\*>\(m\)->Update\("),
    "ModuleLiftingSurface.FixedUpdate": (CALLED, FORCES, r"ls->FixedUpdateAero\("),
    "ModuleControlSurface.FixedUpdate": (CALLED, FORCES, r"cs->FixedUpdateAero\("),
    "ModuleResourceIntake.FixedUpdate": (CALLED, FORCES, r"IntakeFixedUpdate\(\*part"),
    "ModuleCommand.FixedUpdate": (CALLED, FORCES, r"static_cast<ModuleCommand\*>\(m\)->FixedUpdate\(\)"),
    "ModuleSAS.FixedUpdate": (CALLED, FORCES, r"static_cast<ModuleSAS\*>\(m\)->FixedUpdate\(\)"),
    "ModuleGimbal.FixedUpdate": (CALLED, FORCES, r"GimbalFixedUpdate\(\*part"),
    "ModuleReactionWheel.FixedUpdate": (CALLED, FORCES, r"w->FixedUpdate\(\)"),
    "ModuleDockingNode.FixedUpdate": (CALLED, FORCES, r"static_cast<ModuleDockingNode\*>\(m\)->FixedUpdate\(\)"),
    "ModuleGrappleNode.FixedUpdate": (CALLED, FORCES, r"static_cast<ModuleGrappleNode\*>\(m\)->FixedUpdate\(\)"),
    # ---- the same stage, core/src/physics/part_processing.cpp (WP-28c)
    "ModuleGenerator.FixedUpdate": (CALLED, PROCESSING, r"static_cast<ModuleGenerator&>\(m\)\.FixedUpdate\(\)"),
    "ModuleAlternator.FixedUpdate": (CALLED, PROCESSING, r"static_cast<ModuleAlternator&>\(m\)\.FixedUpdate\(\)"),
    "BaseConverter.FixedUpdate": (CALLED, PROCESSING, r"static_cast<BaseConverter&>\(m\)\.FixedUpdate\(\)"),
    "ModuleAblator.FixedUpdate": (CALLED, PROCESSING, r"static_cast<ModuleAblator&>\(m\)\.FixedUpdate\(\)"),
    "ModuleAblator.Update": (CALLED, PROCESSING, r"static_cast<ModuleAblator&>\(m\)\.Update\(\)"),
    "ModuleActiveRadiator.FixedUpdate": (CALLED, PROCESSING, r"static_cast<ModuleActiveRadiator&>\(m\)\.FixedUpdate\(\)"),
    "ModuleCoreHeat.FixedUpdate": (CALLED, PROCESSING, r"static_cast<ModuleCoreHeat&>\(m\)\.FixedUpdate\(\)"),
    "ModuleConductionMultiplier.FixedUpdate": (CALLED, PROCESSING, r"static_cast<ModuleConductionMultiplier&>\(m\)\.FixedUpdate\(\)"),
    "ModuleEnviroSensor.FixedUpdate": (CALLED, PROCESSING, r"static_cast<ModuleEnviroSensor&>\(m\)\.FixedUpdate\(\)"),
    "ModuleResourceDrain.FixedUpdate": (CALLED, PROCESSING, r"d\.FixedUpdate\(\)"),
    "ModuleBiomeScanner.FixedUpdate": (CALLED, PROCESSING, r"static_cast<ModuleBiomeScanner&>\(m\)\.FixedUpdate\(\)"),
    "ModuleAsteroidDrill.OnUpdate": (CALLED, PROCESSING, r"static_cast<BaseConverter&>\(m\)\.OnUpdate\(\)"),
    "ModuleCometDrill.OnUpdate": (CALLED, PROCESSING, r"static_cast<BaseConverter&>\(m\)\.OnUpdate\(\)"),
    "MultiModeEngine.OnUpdate": (CALLED, PROCESSING, r"static_cast<MultiModeEngine&>\(m\)\.OnUpdate\(\)"),
    "ModuleScienceExperiment.Update": (CALLED, PROCESSING, r"static_cast<ModuleScienceExperiment&>\(m\)\.Update\(\)"),
    "ModuleResourceScanner.Update": (CALLED, PROCESSING, r"static_cast<ModuleResourceScanner&>\(m\)\.Update\(\)"),
    "ModuleOrbitalSurveyor.Update": (CALLED, PROCESSING, r"static_cast<ModuleOrbitalSurveyor&>\(m\)\.Update\(\)"),
    "ModuleGPS.Update": (CALLED, PROCESSING, r"static_cast<ModuleGPS&>\(m\)\.Update\(\)"),
    "ModuleAsteroidInfo.Update": (CALLED, PROCESSING, r"static_cast<ModuleSpaceObjectInfoBase&>\(m\)\.Update\(\)"),
    "ModuleCometInfo.Update": (CALLED, PROCESSING, r"static_cast<ModuleSpaceObjectInfoBase&>\(m\)\.Update\(\)"),
    "ModuleAnalysisResource.Update": (CALLED, PROCESSING, r"static_cast<ModuleAnalysisResource&>\(m\)\.Update\(\)"),
    "SentinelModule.FixedUpdate": (CALLED, PROCESSING, r"SentinelModule&>\(m\)\.FixedUpdate\(\)"),
    "ModuleOverheatDisplay.OnUpdate": (CALLED, PROCESSING, r"static_cast<ModuleOverheatDisplay&>\(m\)\.OnUpdate\(\)"),
    # ---- PartModelHost: the modules that move the model, after the force modules of the same step
    "ModuleParachute.FixedUpdate": (CALLED, MODELS, r"static_cast<ModuleParachute&>\(\*e\.module\);\s*m\.FixedUpdate\(\)"),
    "ModuleEvaChute.FixedUpdate": (CALLED, MODELS, r"static_cast<ModuleParachute&>\(\*e\.module\);\s*m\.FixedUpdate\(\)"),
    "ModuleDeployablePart.FixedUpdate": (CALLED, MODELS, r"static_cast<ModuleDeployablePart&>\(\*e\.module\)\.FixedUpdate\(\)"),
    "ModuleDeployableSolarPanel.FixedUpdate": (CALLED, MODELS, r"static_cast<ModuleDeployablePart&>\(\*e\.module\)\.FixedUpdate\(\)"),
    "ModuleDeployablePart.LateUpdate": (CALLED, MODELS, r"static_cast<ModuleDeployablePart&>\(\*e\.module\)\.LateUpdate\(\)"),
    "ModuleAnimateGeneric.FixedUpdate": (CALLED, MODELS, r"static_cast<ModuleAnimateGeneric&>\(\*e\.module\)\.FixedUpdate\(\)"),
    "ModuleAnimationGroup.Update": (CALLED, MODELS, r"static_cast<ModuleAnimationGroup&>\(\*e\.module\);[\s\S]{0,240}m\.Update\(\)"),
    "ModuleAnimationGroup.LateUpdate": (CALLED, MODELS, r"static_cast<ModuleAnimationGroup&>\(\*e\.module\)\.LateUpdate\(\)"),
    "FXModuleAnimateThrottle.FixedUpdate": (CALLED, MODELS, r"static_cast<FXModuleAnimateThrottle&>\(\*e\.module\);\s*m\.FixedUpdate\(\)"),
    "FXModuleAnimateRCS.FixedUpdate": (CALLED, MODELS, r"static_cast<FXModuleAnimateRCS&>\(\*e\.module\);\s*m\.FixedUpdate\(\)"),
    "FXModuleLookAtConstraint.FixedUpdate": (CALLED, MODELS, r"static_cast<FXModuleLookAtConstraint&>\(\*e\.module\);\s*m\.OnFixedUpdate\(\)"),
    "FXModuleLookAtConstraint.Update": (CALLED, MODELS, r"static_cast<FXModuleLookAtConstraint&>\(\*e\.module\);\s*m\.OnUpdate\(\)"),
    "FXModuleLookAtConstraint.LateUpdate": (CALLED, MODELS, r"static_cast<FXModuleLookAtConstraint&>\(\*e\.module\);\s*m\.LateUpdate\(\)"),
    "FXModuleConstrainPosition.FixedUpdate": (CALLED, MODELS, r"static_cast<FXModuleConstrainPosition&>\(\*e\.module\);\s*m\.OnFixedUpdate\(\)"),
    "FXModuleConstrainPosition.Update": (CALLED, MODELS, r"static_cast<FXModuleConstrainPosition&>\(\*e\.module\);\s*m\.OnUpdate\(\)"),
    "FXModuleConstrainPosition.LateUpdate": (CALLED, MODELS, r"static_cast<FXModuleConstrainPosition&>\(\*e\.module\);\s*m\.LateUpdate\(\)"),
    "RetractableLadder.FixedUpdate": (CALLED, MODELS, r"static_cast<RetractableLadder&>\(\*e\.module\)\.FixedUpdate\(\)"),
    "RetractableLadder.Update": (CALLED, MODELS, r"static_cast<RetractableLadder&>\(\*e\.module\)\.Update\(\)"),
    "ModuleAnimateHeat.Update": (CALLED, MODELS, r"static_cast<ModuleAnimationSetter&>\(\*e\.module\)\.Update\(\)"),
    # ---- WheelPhysicsHost
    "ModuleWheelBase.FixedUpdate": (CALLED, WHEELS, r"b->FixedUpdate\(\)"),
    "ModuleWheelMotor.FixedUpdate": (CALLED, WHEELS, r"mo->FixedUpdate\(\)"),
    "ModuleWheelBrakes.FixedUpdate": (CALLED, WHEELS, r"br->FixedUpdate\(\)"),
    "ModuleWheelSuspension.FixedUpdate": (CALLED, WHEELS, r"su->FixedUpdate\(\)"),
    "ModuleWheelSuspension.LateUpdate": (CALLED, WHEELS, r"su->LateUpdate\(\)"),
    "ModuleWheelSteering.FixedUpdate": (CALLED, WHEELS, r"st->FixedUpdate\(\)"),
    "ModuleWheelDamage.FixedUpdate": (CALLED, WHEELS, r"da->FixedUpdate\(\)"),
    "ModuleWheelDeployment.FixedUpdate": (CALLED, WHEELS, r"de->FixedUpdate\(\)"),
    "ModuleWheelDeployment.Update": (CALLED, WHEELS, r"de->Update\(\)"),
    "ModuleWheelDeployment.LateUpdate": (CALLED, WHEELS, r"de->LateUpdate\(\)"),
    "ModuleWheelBogey.LateUpdate": (CALLED, WHEELS, r"bo->LateUpdate\(\)"),
    # ---- the hosts of their own
    "KerbalEVA.FixedUpdate": (CALLED, EVA, r"k\.eva->FixedUpdate\(\)"),
    "KerbalEVA.Update": (CALLED, EVA, r"k\.eva->Update\(\)"),
    "KerbalEVA.LateUpdate": (CALLED, EVA, r"k\.eva->LateUpdate\(\)"),
    "ModuleDecouplerBase.LateUpdate": (CALLED, "core/src/modules/module_decouplers.cpp", r"m->LateUpdate\(\)"),
    "ModuleDockingNode.Update": (CALLED, "core/src/modules/module_docking_node.cpp", r"else m->Update\(\)"),
    "ModuleDockingNode.LateUpdate": (CALLED, "core/src/modules/module_docking_node.cpp", r"if \(late\) m->LateUpdate\(\)"),
    "ModuleGrappleNode.Update": (CALLED, "core/src/modules/module_grapple_node.cpp", r"else m->Update\(\)"),
    "ModuleGrappleNode.LateUpdate": (CALLED, "core/src/modules/module_grapple_node.cpp", r"if \(late\) m->LateUpdate\(\)"),
    # once, as the parts start: in flight the later ones only repeat what Jettison() has set
    "ModuleJettison.LateUpdate": (CALLED, "core/src/physics/flight_integrator.cpp", r"dynamic_cast<ModuleJettison\*>\(.*\)\) j->LateUpdate\(\)"),
    # while the cursor is over a slot (its only effect in KSP: the preview of what the slot would hold)
    "ModuleInventoryPart.Update": (CALLED, "core/src/host/inventory_host.cpp", r"e\.module->Update\(\)"),
    "ModuleInventoryPart.OnUpdate": (CALLED, "core/src/host/inventory_host.cpp", r"placing_->OnUpdate\(\)"),
    # ---- nothing to do in flight
    "LaunchClamp.Update": (EDITOR, "stretches the tower to the editor's floor"),
    "ModuleControlSurface.LateUpdate": (EDITOR, "CtrlSurfaceEditorUpdate"),
    "ModuleStructuralNode.LateUpdate": (EDITOR, "CheckDisplay"),
    "ModuleSeeThroughObject.LateUpdate": (EDITOR, "fades the shroud under the mouse"),
    # ---- gaps: what a player misses
    "ModuleLight.FixedUpdate": (UNPORTED, "lights neither shine nor use electric charge (resourceAmount 0.005 to 0.04 a second in the cfg files)"),
    "ModuleColorChanger.FixedUpdate": (UNPORTED, "visual: the glow of lit windows and solar cells, the char of a heat shield"),
    "ModuleColorChanger.Update": (UNPORTED, "visual, as its FixedUpdate"),
    "ModuleSurfaceFX.Update": (UNPORTED, "visual: the dust an engine raises from the ground"),
    "ModuleJettison.Update": (UNPORTED, "visual: the shroud's own heat glow"),
    "ModuleCargoPart.OnUpdate": (GAP, "ported, not called: it only draws the outline of a part in the EVA construction mode, and nearly every part has the module"),
    "ModuleGroundPart.OnUpdate": (GAP, "ported, not called: two texts of the part window (deployed science)"),
    "ModuleProceduralFairing.Update": (UNPORTED, "the state machine is state names here: st_idle's OnUpdate releases the payload strut once its two parts are on two vessels"),
    "ModuleProceduralFairing.FixedUpdate": (UNPORTED, "neither flight state has an OnFixedUpdate (ModuleProceduralFairing.cs:1068)"),
    "ModuleProceduralFairing.LateUpdate": (UNPORTED, "neither flight state has an OnLateUpdate (ModuleProceduralFairing.cs:1068)"),
    "ModuleComet.OnFixedUpdate": (UNPORTED, "a comet breaks up at high dynamic pressure (CheckExplosion, CometManager.SpawnCometFragments)"),
    "ModuleComet.OnUpdate": (UNPORTED, "visual: geysers and dust near a comet"),
    "ModuleOrbitalScanner.FixedUpdate": (GAP, "acts on the resource overlay of the map (OverlayGenerator), which is not hosted"),
}


def strip_generics(name):
    return name.split("<")[0].strip().split(".")[-1]


def csharp_modules():
    """class -> [(class, file, {message: (line, empty)})] from the class up to (not with) PartModule"""
    head = re.compile(r"^(\t*)(?:\[[^\]]*\]\s*)?(?:public |internal |private |protected |abstract |sealed |static |partial |new )*class (\w+)"
                      r"(?:<[^>]*>)?(?:\s*:\s*([^\n{]+))?", re.M)
    message = re.compile(r"^(\t+)(?:(?:public|private|protected|internal|virtual|override|new|sealed|abstract) )*(?:void|IEnumerator) (%s)\(\)"
                         % "|".join(TICKS), re.M)
    classes = collections.defaultdict(list)
    for path in sorted(CSHARP.rglob("*.cs")):
        if path.relative_to(CSHARP).parts[0] in SKIP:
            continue
        text = path.read_text(encoding="utf-8-sig", errors="replace")
        if "class " not in text:
            continue
        for m in head.finditer(text):
            depth = len(m.group(1))
            end = re.compile("^" + "\t" * depth + "}", re.M).search(text, m.end())
            body = text[m.end():end.start() if end else len(text)]
            ticks = {}
            for k in message.finditer(body):
                if len(k.group(1)) != depth + 1:
                    continue
                inner = body[k.end():]
                inner = inner[:inner.find("\n" + "\t" * (depth + 1) + "}")]
                line = text.count("\n", 0, m.end() + k.start()) + 1
                ticks[k.group(2)] = (line, not re.sub(r"[\s{}]", "", inner))
            base = strip_generics((m.group(3) or "").split(",")[0].split(" where")[0])
            classes[m.group(2)].append((path.relative_to(CSHARP).as_posix(), base, ticks))

    def chain(name, seen=()):
        if name == "PartModule":
            return []
        for file, base, ticks in classes.get(name, []) if name not in seen else []:
            rest = chain(base, seen + (name,))
            if rest is not None:
                return [(name, file, ticks)] + rest
        return None

    found = {}
    for name in classes:
        c = chain(name)
        if c:
            found[name] = c
    return found


def effective_ticks(chain):
    """message -> (declaring class, file, line); an empty override hides the inherited one"""
    out = {}
    for name, file, ticks in chain:
        for message, (line, empty) in ticks.items():
            if message not in out:
                out[message] = None if empty else (name, file, line)
    return {k: v for k, v in out.items() if v}


def stock_use():
    use = collections.Counter()
    for path in CONFIGS.rglob("*.cfg"):
        text = re.sub(r"//.*", "", path.read_text(encoding="utf-8-sig", errors="replace"))
        for m in re.finditer(r"\bMODULE\s*\{\s*name\s*=\s*(\S+)", text):
            use[m.group(1)] += 1
    return use


def ported_methods():
    """class -> names of the methods its C++ declaration in our headers has"""
    out = collections.defaultdict(set)
    for path in HEADERS.rglob("*.hpp"):
        text = path.read_text(encoding="utf-8")
        for m in re.finditer(r"^( *)class (\w+)[^;{]*\{", text, re.M):
            end = re.compile("^" + m.group(1) + "};", re.M).search(text, m.end())
            body = text[m.end():end.start() if end else len(text)]
            out[m.group(2)].update(re.findall(r"\bvoid (\w+)\(", body))
            out[m.group(2)].add("")  # the class itself exists
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--table", action="store_true", help="print the table as Markdown")
    args = ap.parse_args()

    modules, use, ported = csharp_modules(), stock_use(), ported_methods()
    findings, rows, wanted = [], [], {}
    if len(modules) < 140 or sum(1 for n in modules if use[n]) < 100:
        findings.append("the scan found %d part modules, %d of them on stock parts: the sources moved or the parser broke"
                        % (len(modules), sum(1 for n in modules if use[n])))
    for name in sorted(modules):
        if not use[name]:
            continue
        for message, (owner, file, line) in sorted(effective_ticks(modules[name]).items()):
            key = owner + "." + message
            wanted.setdefault(key, (file, line, []))[2].append("%s (%d)" % (name, use[name]))
    files = {}
    for key, (file, line, users) in sorted(wanted.items()):
        entry = ENTRIES.get(key)
        owner, message = key.split(".")
        if entry is None:
            findings.append("%s (%s:%d), on the stock classes %s: no entry. Call it in the hosted flight and name the call site, or say why not"
                            % (key, file, line, ", ".join(users)))
            continue
        if entry[0] == CALLED:
            _, path, pattern = entry
            if path not in files:
                p = ROOT / path
                files[path] = p.read_text(encoding="utf-8") if p.exists() else ""
            hit = re.search(pattern, files[path])
            if hit is None:
                findings.append("%s (%s:%d): the call site %s /%s/ is gone" % (key, file, line, path, pattern))
                where = path
            else:
                where = "%s:%d" % (path, files[path].count("\n", 0, hit.start()) + 1)
            rows.append((key, file, line, users, "called", where))
        else:
            if entry[0] == UNPORTED and message in ported.get(owner, ()):
                findings.append("%s: ENTRIES says not ported, but our class has %s(): call it" % (key, message))
            rows.append((key, file, line, users, entry[0], entry[1]))
    for key in sorted(set(ENTRIES) - set(wanted)):
        findings.append("%s: an entry for a tick no stock class has (renamed or a typo)" % key)

    if args.table:
        print("| Tick | C# | Stock classes (parts) | State | Where / why |\n|---|---|---|---|---|")
        for key, file, line, users, state, where in rows:
            print("| %s | %s:%d | %s | %s | %s |" % (key, file, line, ", ".join(users), state, where))
    count = collections.Counter(r[4] for r in rows)
    print("module_ticks: %d part modules, %d on stock parts, %d ticks: %s" %
          (len(modules), sum(1 for n in modules if use[n]), len(wanted), ", ".join("%d %s" % (v, k) for k, v in sorted(count.items()))))
    for f in findings:
        print("FAIL " + f)
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
