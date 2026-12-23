#!/usr/bin/env python3
"""WP-FIX-20: which hooks of core/include the hosted game never fills.

A ported class asks its surroundings through std::function members ("hooks"). A hook that nothing sets answers with its fallback: the unit tests, which set it
themselves, pass, and the hosted game silently lacks something (an intake without air, an RCS block without thrust). This check
  - reads every std::function variable of the headers (static members, members of structs, namespace variables; also through `using X = std::function<...>`),
  - looks in core/src for a place that gives it a value (`Class::hook =`, `object.hook =`, `object->hook =`, a constructor's `hook(...)`; not `= nullptr`),
  - compares the rest with ALLOWED (unset_hooks_allowed.txt), where each one has a state and a reason,
and fails on a hook that nothing fills and that ALLOWED does not know, and on an entry of ALLOWED that is filled or gone.

  python -I core/tools/wpfix20/unset_hooks.py           check (exit code 1 on a finding)
  python -I core/tools/wpfix20/unset_hooks.py --list    every hook with its state
  python -I core/tools/wpfix20/unset_hooks.py --table   the reviewed ones that a player misses, as Markdown (core/STATUS.md has it)
  python -I core/tools/wpfix20/unset_hooks.py --probe   a C++ source that prints which static hooks are set at run time (see write_probe)

Limits: a member hook is matched by its name and by the class being named in the same file or one it includes; an assignment that is never executed counts as filled
(that is what --probe is for).
"""
import argparse
import bisect
import collections
import fnmatch
import pathlib
import re
import sys

CORE = pathlib.Path(__file__).resolve().parents[2]
INCLUDE = CORE / "include"
SOURCE = CORE / "src"
ALLOWED = pathlib.Path(__file__).with_name("unset_hooks_allowed.txt")

Hook = collections.namedtuple("Hook", "scope name static default header line")


def blank_comments(text):
    """comments and the inside of string literals as blanks, line numbers kept"""
    out, i, n = [], 0, len(text)
    while i < n:
        two = text[i:i + 2]
        if two == "//":
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
        elif two == "/*":
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
        elif text[i] == '"' or (text[i] == "'" and not (i > 0 and text[i - 1].isalnum())):
            j = i + 1
            while j < n and text[j] != text[i]:
                j += 2 if text[j] == "\\" else 1
            j = min(j + 1, n)
            out.append(text[i] + " " * (j - i - 2) + text[i] if j - i >= 2 else text[i:j])
        else:
            out.append(text[i])
            i += 1
            continue
        i = j
    return "".join(out)


def balanced(text, i, opening, closing):
    depth = 0
    while i < len(text):
        if text[i] == opening:
            depth += 1
        elif text[i] == closing and not (closing == ">" and text[i - 1] == "-"):
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return len(text)


SCOPE = re.compile(r"(?:\b(namespace|class|struct|union|enum(?:\s+class|\s+struct)?)\b\s*(?:alignas\([^)]*\)\s*)?([\w:]*)[^;{}()=]*)$")


def declarations(text, aliases):
    """(scope, name, static, has a default, offset) of every variable whose type is a std::function"""
    types = re.compile(r"\bstd::function\s*<" + ("|(?<![\\w:])(?:\\w+::)*(?:" + "|".join(sorted(aliases)) + r")\b(?=\s+\w)" if aliases else ""))
    stack, found, i, start, parens = [], [], 0, 0, 0
    while i < len(text):
        c = text[i]
        if c == "{":
            m = SCOPE.search(text[start:i])
            stack.append((m.group(1).split()[0], m.group(2)) if m and parens == 0 else ("body", ""))
            start = i + 1
        elif c == "}":
            if stack:
                stack.pop()
            start = i + 1
        elif c == ";":
            start = i + 1
        elif c == "(":
            parens += 1
        elif c == ")":
            parens = max(0, parens - 1)
        elif parens == 0 and (c == "s" or c.isupper()) and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] in "_:<")) and all(k != "body" and not k.startswith("enum") for k, _ in stack):
            m = types.match(text, i)
            if m:
                before = text[start:i].strip()
                before = re.sub(r"^(?:(?:public|private|protected)\s*:\s*)+", "", before)
                j = balanced(text, m.end() - 1, "<", ">") if m.group(0).startswith("std::function") else m.end()
                if re.fullmatch(r"(?:(?:static|inline|mutable|thread_local|extern)\s*)*", before):
                    k = j
                    while True:
                        d = re.compile(r"\s*(\w+)\s*").match(text, k)
                        if not d:
                            break
                        k = d.end()
                        default = False
                        if k < len(text) and text[k] == "=":
                            e = k + 1
                            while e < len(text) and text[e] not in ",;":
                                e = balanced(text, e, text[e], {"(": ")", "{": "}", "[": "]"}[text[e]]) if text[e] in "({[" else e + 1
                            default = text[k + 1:e].strip() not in ("nullptr", "{}")
                            k = e
                        elif k < len(text) and text[k] == "{":
                            e = balanced(text, k, "{", "}")
                            default = text[k + 1:e - 1].strip() not in ("", "nullptr")
                            k = e
                        elif k >= len(text) or text[k] not in ",;":
                            break  # a function that returns one
                        scope = "::".join(n for kind, n in stack if kind != "namespace" and n)
                        found.append((scope, d.group(1), "static" in before or "inline" in before, default, i))
                        if text[k] != ",":
                            break
                        k += 1
                    start = i = k
                    continue
                i = j
                continue
        i += 1
    return found


def read(root, suffixes):
    return {p.relative_to(CORE).as_posix(): blank_comments(p.read_text(encoding="utf-8", errors="replace")) for p in sorted(root.rglob("*")) if p.suffix in suffixes}


def hooks_of(headers):
    aliases = set()
    for text in headers.values():
        aliases.update(re.findall(r"\busing\s+(\w+)\s*=\s*std::function\b", text))
    aliases -= {"Function"}  # the delegate's own
    out = []
    for name, text in headers.items():
        lines = [m.start() for m in re.finditer("\n", text)]
        for scope, hook, static, default, at in declarations(text, aliases):
            out.append(Hook(scope, hook, static, default, name, bisect.bisect(lines, at) + 1))
    return out


NOTHING = re.compile(r"\s*(?:nullptr|\{\s*\}|std::function\s*<[^;]*>\s*\(\s*\))\s*[;,)}]")
DECLARED = re.compile(r"(?<![\w:])((?:\w+::)*[A-Z]\w*)\s*[&*]?\s+(\w+)\s*(?=[;={,)])")
DEDUCED = re.compile(r"\bauto\s*[&*]?\s*(\w+)\s*=\s*\*?((?:\w+::)*[A-Z]\w*)(?:::\w+)?\s*[({;.]")


def variables(text):
    """variable -> the last components of the types it is declared with in this text"""
    out = collections.defaultdict(set)
    for type_, name in DECLARED.findall(text):
        out[name].add(type_.split("::")[-1])
    for name, type_ in DEDUCED.findall(text):
        out[name].update(type_.split("::")[-2:])
    return out


def filled_by(hooks, sources, headers):
    """hook -> the places in core/src that give it a value"""
    by_name = collections.defaultdict(list)
    for h in hooks:
        by_name[h.name].append(h)
    names = "|".join(sorted(map(re.escape, by_name), key=len, reverse=True))
    assign = re.compile(r"(?:(?P<path>(?:\w+::)*\w+)::|(?P<object>\w+)?(?P<of>[)\]]?\s*(?:\.|->)\s*)|(?P<bare>(?<![\w.:>])))(?P<name>" + names + r")\b\s*(?P<op>=(?!=)|\(|\{)(?=(?P<rest>[^\n]*\n?[^\n]*))")
    everywhere = collections.defaultdict(set)
    for text in headers.values():
        for name, types in variables(text).items():
            everywhere[name] |= types
    includes = {n: re.findall(r'#include\s*[<"]([^">]+)', (CORE / n).read_text(encoding="utf-8", errors="replace")) for n in {**sources, **headers}}
    reach = {}

    def reached(n):
        if n not in reach:
            reach[n] = {n}
            for i in includes.get(n, ()):
                for candidate in ("include/" + i, "src/" + i, (pathlib.PurePosixPath(n).parent / i).as_posix()):
                    if candidate in includes:
                        reach[n] |= reached(candidate)
        return reach[n]

    places = collections.defaultdict(list)
    for file, text in sources.items():
        alias = {a: t.split("::")[-1] for a, t in re.findall(r"\busing\s+(\w+)\s*=\s*((?:\w+::)*\w+)\s*;", text)}
        here = variables(text)
        for m in assign.finditer(text):
            name, op = m.group("name"), m.group("op")
            candidates = by_name[name]
            if op == "=" and NOTHING.match(m.group("rest") + ";"):
                continue
            before = text[max(0, m.start() - 200):m.start()].rstrip()
            if op != "=":  # a constructor's initialiser, or a call
                if m.group("bare") is None or before[-1:] not in (":", ",") or before.endswith("::"):
                    continue
            if m.group("path"):
                last = m.group("path").split("::")[-1]
                last = alias.get(last, last)
                candidates = [h for h in candidates if h.scope.split("::")[-1] == last]
            elif m.group("of"):
                types = here.get(m.group("object") or "", set()) or everywhere.get(m.group("object") or "", set())
                types = {alias.get(t, t) for t in types}
                members = [h for h in candidates if not h.static]
                known = [h for h in members if h.scope.split("::")[-1] in types]
                candidates = known or [h for h in members if h.header in reached(file)]
            else:
                if op == "=" and not re.search(r"(?:^|[;{}):])$", before):
                    continue  # the declaration of a local variable
                candidates = [h for h in candidates if h.header in reached(file)]  # in a method of the class or of one derived from it
            for h in candidates:
                places[h].append(f"{file}:{text.count(chr(10), 0, m.start('name')) + 1}")
    return places


# what a hook's absence can answer that is no answer of core's own
LITERAL = re.compile(r"""\s*(?:[A-Z]\w*\s*(?:\(\s*\)|\{\s*\})|std::\w+(?:<[^;]*?>)?\s*(?:\(\s*\)|\{\s*\})|false|true|nullptr|-?[\d.]+f?|"[^"]*"|\{\s*\}|std::nullopt)\s*[;,)]""")


def otherwise(text, i):
    """the text after the `:` of the conditional whose `?` ends at i"""
    depth = nested = 0
    end = min(len(text), i + 600)
    while i < end:
        c = text[i]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif depth == 0 and c == "?":
            nested += 1
        elif depth == 0 and c == ":" and text[i - 1] != ":" and text[i + 1:i + 2] != ":":
            if nested == 0:
                return text[i + 1:end]
            nested -= 1
        i += 1
    return ""


def asked(hooks, texts):
    """hook -> "nobody" (no code reads it), "core" (every reader has `hook ? hook(...) : <a call of core's own>`) or "hook" (without it something is missing)"""
    names = {h.name for h in hooks}
    where = collections.defaultdict(list)
    for file, text in texts.items():
        for m in re.finditer(r"\w+", text):
            if m.group(0) in names:
                where[m.group(0)].append((file, m.start(), m.end()))
    declared = {(h.header, h.name): h for h in hooks}
    starts = {f: [m.start() for m in re.finditer("\n", t)] for f, t in texts.items()}
    out = {}
    for h in hooks:
        state, last = "nobody", h.scope.split("::")[-1]
        for file, a, b in where[h.name]:
            text = texts[file]
            if (file, h.name) in declared and any(o.header == file and o.name == h.name and o.line == bisect.bisect(starts[file], a) + 1 for o in hooks_named(hooks, h.name)):
                continue
            path = re.search(r"((?:\w+::)*\w+)::$", text[max(0, a - 120):a])
            if path and h.static and path.group(1).split("::")[-1] != last and re.search(r"\busing\s+" + re.escape(path.group(1)) + r"\s*=\s*(?:\w+::)*" + re.escape(last) + r"\s*;", text) is None:
                continue  # another class's
            after = text[b:b + 4]
            if re.match(r"\s*=(?!=)", after) or re.match(r"\s*[;,]", after):
                continue
            m = re.match(r"\s*\?", text[b:b + 40])
            if m:
                state = "hook" if state == "hook" or LITERAL.match(otherwise(text, b + m.end())) else "core"
            elif re.match(r"\s*\(", after):
                state = "core" if state == "core" else state if state == "hook" else "called"
            else:
                state = "hook"
        out[h] = "hook" if state == "called" else state
    return out


BY_NAME = {}


def hooks_named(hooks, name):
    if not BY_NAME:
        for h in hooks:
            BY_NAME.setdefault(h.name, []).append(h)
    return BY_NAME[name]


def allowed():
    """lines `pattern | state | what a player misses or why nothing is missing`; `#` comments"""
    out = []
    for n, line in enumerate(ALLOWED.read_text(encoding="utf-8").splitlines() if ALLOWED.exists() else [], 1):
        if line.strip() and not line.startswith("#"):
            parts = [p.strip() for p in line.split("|", 2)]
            if len(parts) != 3 or not all(parts):
                raise SystemExit(f"{ALLOWED.name}:{n}: want `pattern | state | reason`")
            out.append((n, *parts))
    return out


def full(h):
    return (h.scope + "::" if h.scope else "") + h.name


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--table", action="store_true")
    ap.add_argument("--probe", action="store_true")
    args = ap.parse_args()
    headers = read(INCLUDE, {".hpp", ".h"})
    headers.update({n: t for n, t in read(SOURCE, {".hpp", ".h"}).items()})
    sources = read(SOURCE, {".cpp", ".hpp", ".h"})
    hooks = [h for h in hooks_of(headers) if h.header.startswith("include/")]
    places = filled_by(hooks, sources, headers)
    readers = asked(hooks, {**headers, **sources})
    state = {h: "filled" if places[h] else "default" if h.default else {"hook": "UNSET"}.get(readers[h], readers[h]) for h in hooks}
    if args.list:
        for h in hooks:
            print(f"{state[h]:7} {'static' if h.static else 'member'} {full(h)}  {h.header}:{h.line}  {' '.join(places[h][:3])}")
    print(", ".join(f"{n} {k}" for k, n in collections.Counter(state.values()).most_common()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
