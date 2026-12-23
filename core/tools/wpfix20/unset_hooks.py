#!/usr/bin/env python3
"""WP-FIX-20: which hooks of core/include the hosted game never fills.

A ported class asks its surroundings through std::function members ("hooks"). A hook that nothing sets answers with its fallback: the unit tests, which set it
themselves, pass, and the hosted game silently lacks something (an intake without air, an RCS block without thrust). This check
  - reads every std::function variable of the headers (static members, members of structs, namespace variables; also through `using X = std::function<...>`),
  - looks in core/src for a place that gives it a value (`Class::hook =`, `object.hook =`, `object->hook =`, a constructor's `hook(...)`; not `= nullptr`),
  - leaves out those whose readers all fall back on a call of core's own (`hook ? hook() : Core()`), those with a default and those nobody reads,
  - compares the rest with the reviewed list, unset_hooks_allowed.txt,
and fails on a hook that nothing fills and that the list does not have, and on an entry of the list that is filled or gone.

The same for the other direction: some classes put what KSP posts on the screen into a list (`static inline std::vector<..> screenMessages`). A list whose name ends in
"messages" that core/src writes and no file of core/src/host reads is a message that the player never sees; it counts as a hook that nothing fills.

  python -I core/tools/wpfix20/unset_hooks.py           check (exit code 1 on a finding); ctest tools.wpfix20_unset_hooks
  python -I core/tools/wpfix20/unset_hooks.py --list    every hook with its state
  python -I core/tools/wpfix20/unset_hooks.py --table   what a player misses, as Markdown, the big ones first
  python -I core/tools/wpfix20/unset_hooks.py --core D  the same on another tree's core directory, against this list

Limits: a member hook is matched by its name and by the type of the object, or, where the type is not to be seen, by the class's header being included; an assignment
that is never executed counts as filled. Members whose name ends in `_` are a class's own business and are left out.
"""
import argparse
import bisect
import collections
import fnmatch
import pathlib
import re
import sys

CORE = pathlib.Path(__file__).resolve().parents[2]
ALLOWED = pathlib.Path(__file__).with_name("unset_hooks_allowed.txt")
STATES = {"gap", "core", "shell", "editor", "test", "carrier", "nobody", "branch"}  # explained at the top of the list

Hook = collections.namedtuple("Hook", "scope name static default header line")


BLANK = re.compile(r'R"(?P<d>[^\s()\\]{0,16})\(.*?\)(?P=d)"|//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|(?<![0-9A-Za-z_])\'(?:\\.|[^\'\\\n])+\'', re.S)


def blank_comments(text):
    """comments and the inside of string literals as blanks, line numbers kept"""

    def blank(m):
        t = m.group(0)
        inside = re.sub(r"[^\n]", " ", t)
        return inside if t[0] == "/" else '"' + inside[2:] + '"' if t[0] != "'" else "'" + inside[2:] + "'"

    return BLANK.sub(blank, text)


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


def function_types(aliases):
    return re.compile(r"\bstd::function\s*<" + ("|(?<![\\w:])(?:\\w+::)*(?:" + "|".join(sorted(aliases)) + r")\b(?=\s+\w)" if aliases else ""))


def declarations(text, types):
    """(scope, name, static, has a default, offset) of every variable whose type matches `types`, which ends after a template's `<`"""
    stack, found, i, start, parens = [], [], 0, 0, 0
    interesting = re.compile(r"[{};()]|(?<![\w:<])(?:std::(?:function|vector)\b|(?=[A-Z]))")
    while True:
        at = interesting.search(text, i)
        if at is None:
            break
        i = at.start()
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
        elif parens == 0 and all(k != "body" and not k.startswith("enum") for k, _ in stack):
            m = types.match(text, i)
            if m:
                before = text[start:i].strip()
                before = re.sub(r"^(?:(?:public|private|protected)\s*:\s*)+", "", before)
                j = balanced(text, m.end() - 1, "<", ">") if m.group(0).endswith("<") else m.end()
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
        for scope, hook, static, default, at in declarations(text, function_types(aliases)):
            out.append(Hook(scope, hook, static, default, name, bisect.bisect(lines, at) + 1))
    return out


def message_lists(headers, sources):
    """list of messages -> its state and the places in core/src/host that read it"""
    state, places = {}, {}
    for name, text in headers.items():
        lines = [m.start() for m in re.finditer("\n", text)]
        for scope, what, static, _, at in declarations(text, re.compile(r"\bstd::vector\s*<")):
            if not static or not name.startswith("include/") or not re.search("messages$", what, re.I):
                continue
            h = Hook(scope, what, True, False, name, bisect.bisect(lines, at) + 1)
            use = re.compile(r"\b" + re.escape(scope.split("::")[-1]) + r"\s*::\s*" + what + r"\b(?!\s*\.\s*(?:clear|push_back|emplace_back)\b)")
            places[h] = [f"{f}:{t.count(chr(10), 0, m.start()) + 1}" for f, t in sources.items() if f.startswith("src/host/") for m in use.finditer(t)]
            state[h] = "filled" if places[h] else "UNSET"
    return state, places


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
    assign = re.compile(r"\b(\w+)\s*(=(?!=)|\(|\{)")
    owner = re.compile(r"(?:(?P<path>(?:\w+::)*\w+)::|(?P<object>\w*)[)\]]?\s*(?P<of>\.|->)\s*|(?<![\w.:>])(?P<bare>))$")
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
            name, op = m.groups()
            if name not in by_name or op == "=" and NOTHING.match(text, m.end()):
                continue
            candidates = by_name[name]
            before = text[max(0, m.start() - 200):m.start()]
            by = owner.search(before)
            if by is None:
                continue
            before = before.rstrip()
            if op != "=":  # a constructor's initialiser, or a call
                if by.group("bare") is None or before[-1:] not in (":", ",") or before.endswith("::"):
                    continue
            if by.group("path"):
                last = by.group("path").split("::")[-1]
                last = alias.get(last, last)
                candidates = [h for h in candidates if h.scope.split("::")[-1] == last]
            elif by.group("of"):
                types = here.get(by.group("object"), set()) or everywhere.get(by.group("object"), set())
                types = {alias.get(t, t) for t in types}
                members = [h for h in candidates if not h.static]
                known = [h for h in members if h.scope.split("::")[-1] in types]
                candidates = known or [h for h in members if h.header in reached(file)]
            else:
                if op == "=" and not re.search(r"(?:^|[;{}):])$", before):
                    continue  # the declaration of a local variable
                candidates = [h for h in candidates if h.header in reached(file)]  # in a method of the class or of one derived from it
            for h in candidates:
                places[h].append(f"{file}:{text.count(chr(10), 0, m.start()) + 1}")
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
    word = re.compile(r"\b[A-Za-z_]\w+")
    for file, text in texts.items():
        for m in word.finditer(text):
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
            guard = re.match(r"\)\s*(?:\{\s*)?return\b[^;]*;\s*(?:\}\s*)?(?:else\s+)?return\b", text[b:b + 400]) if re.search(r"\bif\s*\((?:\w+::)*$", text[max(0, a - 120):a]) else None
            if guard:
                state = "hook" if state == "hook" or LITERAL.match(text[b + guard.end():b + 600]) else "core"
            elif m:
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
    """name -> (line, state, reason) from lines `Scope::{a, b} | state | reason` or `Scope::a | state | reason`; `#` comments"""
    out = {}
    for n, line in enumerate(ALLOWED.read_text(encoding="utf-8").splitlines(), 1):
        if not line.strip() or line.startswith("#"):
            continue
        parts = [p.strip() for p in line.split("|", 2)]
        if len(parts) != 3 or not all(parts) or parts[1] not in STATES:
            raise SystemExit(f"{ALLOWED.name}:{n}: want `Scope::{{a, b}} | state | reason` with a state of {', '.join(sorted(STATES))}")
        if parts[1] == "gap" and not re.match(r"[SML]: \S", parts[2]):
            raise SystemExit(f"{ALLOWED.name}:{n}: a gap's reason starts with its size (`S: `, `M: `, `L: `) and says what a player misses")
        m = re.fullmatch(r"((?:\w+::)*)(?:\{([\w\s,]+)\}|(\w+))", parts[0])
        if m is None:
            raise SystemExit(f"{ALLOWED.name}:{n}: cannot read the names `{parts[0]}`")
        for name in re.split(r"\s*,\s*", (m.group(2) or m.group(3)).strip()):
            if m.group(1) + name in out:
                raise SystemExit(f"{ALLOWED.name}:{n}: {m.group(1) + name} is already in line {out[m.group(1) + name][0]}")
            out[m.group(1) + name] = (n, parts[1], parts[2])
    return out


def check(state, places):
    """the findings: unfilled hooks that the list does not have, entries that are no longer true"""
    known, findings, seen = allowed(), [], {}
    for h, s in state.items():
        seen.setdefault(full(h), []).append(h)
        if s == "UNSET" and full(h) not in known:
            findings.append(f"{h.header}:{h.line}: nothing in core/src {'shows' if re.search('messages$', h.name, re.I) else 'fills'} {full(h)}: the hosted game runs without. Fill it (a host file), or add to {ALLOWED.name}: "
                            f"`{full(h)} | gap | S: <what a player misses>`")
    for name, (n, st, _) in known.items():
        hs = seen.get(name, [])
        if st == "branch":
            continue  # an open package fills or removes it: either way is right until its merge
        if not hs:
            findings.append(f"{ALLOWED.name}:{n}: there is no hook {name} (any more): remove it")
        elif all(state[h] != "UNSET" for h in hs):
            at = next((places[h][0] for h in hs if places[h]), None)
            findings.append(f"{ALLOWED.name}:{n}: {name} is {'filled at ' + at if at else state[hs[0]]}: remove it")
    return findings


def table():
    rows = collections.OrderedDict()
    for name, (n, st, why) in allowed().items():
        if st == "gap":
            rows.setdefault((why[0], why[3:]), []).append(name)
    out = ["| Size | What a player misses | Hooks |", "|---|---|---|"]
    for (size, why), names in sorted(rows.items(), key=lambda r: "LMS".index(r[0][0])):
        scopes = collections.OrderedDict()
        for name in names:
            scope, _, hook = name.rpartition("::")
            scopes.setdefault(scope, []).append(hook)
        out.append(f"| {size} | {why} | {'; '.join('`' + (k + '::' if k else '') + (v[0] if len(v) == 1 else '{' + ', '.join(v) + '}') + '`' for k, v in scopes.items())} |")
    return "\n".join(out)


def full(h):
    return (h.scope + "::" if h.scope else "") + h.name


def main():
    global CORE
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--table", action="store_true")
    ap.add_argument("--core", type=pathlib.Path, default=CORE)
    args = ap.parse_args()
    if args.table:
        print(table())
        return 0
    CORE = args.core.resolve()
    sources = read(CORE / "src", {".cpp", ".hpp", ".h"})
    headers = read(CORE / "include", {".hpp", ".h"})
    headers.update({n: t for n, t in sources.items() if not n.endswith(".cpp")})
    hooks = [h for h in hooks_of(headers) if h.header.startswith("include/") and not h.name.endswith("_")]
    places = filled_by(hooks, sources, headers)
    readers = asked(hooks, {**headers, **sources})
    state = {h: "filled" if places[h] else "default" if h.default else {"hook": "UNSET"}.get(readers[h], readers[h]) for h in hooks}
    messages, shown = message_lists(headers, sources)
    state.update(messages)
    places.update(shown)
    if args.list:
        for h in state:
            print(f"{state[h]:7} {'static' if h.static else 'member'} {full(h)}  {h.header}:{h.line}  {' '.join(places[h][:3])}")
    print(f"{len(hooks)} hooks, {len(messages)} lists of messages: " + ", ".join(f"{n} {k}" for k, n in collections.Counter(state.values()).most_common()))
    if args.list:
        return 0
    findings = check(state, places)
    print("\n".join(findings) if findings else "every unfilled hook is in the reviewed list")
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
