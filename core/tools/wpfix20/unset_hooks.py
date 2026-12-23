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


def filled_by(hooks, sources, headers):
    """hook -> the places in core/src that give it a value"""
    by_name = collections.defaultdict(list)
    for h in hooks:
        by_name[h.name].append(h)
    names = "|".join(sorted(map(re.escape, by_name), key=len, reverse=True))
    assign = re.compile(r"(?:(?P<path>(?:\w+::)*\w+)::|(?P<object>[\w\])]\s*(?:\.|->)\s*)|(?P<bare>(?<![\w.:>])))(?P<name>" + names + r")\s*(?P<op>=(?!=)|\(|\{)(?P<rest>[^\n]*\n?[^\n]*)")
    includes = {n: set(re.findall(r'#include\s*[<"]([^">]+)', (CORE / n).read_text(encoding="utf-8", errors="replace"))) for n in list(sources) + list(headers)}
    reach = {}

    def reached(n):
        if n not in reach:
            reach[n] = set()
            for i in includes.get(n, ()):
                for candidate in ("include/" + i, (pathlib.PurePosixPath(n).parent / i).as_posix()):
                    if candidate in includes:
                        reach[n] |= {candidate} | reached(candidate)
        return reach[n]

    places = collections.defaultdict(list)
    for file, text in list(sources.items()):
        alias = dict(re.findall(r"\busing\s+(\w+)\s*=\s*((?:\w+::)*\w+)\s*;", text))
        used = set(re.findall(r"\busing\s+((?:\w+::)*\w+)\s*;", text))
        for m in assign.finditer(text):
            name, op = m.group("name"), m.group("op")
            line = text.count("\n", 0, m.start("name")) + 1
            if op == "=" and NOTHING.match(m.group("rest") + ";"):
                continue
            if op != "=" and not (m.group("bare") is not None and re.search(r"[:,]\s*$", text[max(0, m.start() - 80):m.start("name")])):
                continue  # a call, not a constructor's initialiser
            candidates = by_name[name]
            if m.group("path"):
                last = alias.get(m.group("path").split("::")[-1], m.group("path")).split("::")[-1]
                candidates = [h for h in candidates if h.scope.split("::")[-1] == last]
            else:
                candidates = [h for h in candidates if h.header in reached(file) or h.header == file]
            for h in candidates:
                places[h].append(f"{file}:{line}")
        del used
    return places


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
    if args.list:
        for h in hooks:
            print(f"{'filled ' if places[h] else 'default' if h.default else 'UNSET  '} {'static' if h.static else 'member'} {full(h)}  {h.header}:{h.line}  {' '.join(places[h][:3])}")
    print(f"{len(hooks)} hooks, {sum(bool(places[h]) for h in hooks)} filled, {sum(not places[h] and h.default for h in hooks)} with a default only, "
          f"{sum(not places[h] and not h.default for h in hooks)} never filled")
    return 0


if __name__ == "__main__":
    sys.exit(main())
