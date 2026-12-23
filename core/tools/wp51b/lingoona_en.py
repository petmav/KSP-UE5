"""The English tag forms of KSP's en-us texts, for the reference generators (no kspcore code).

The engine is a native library, so the rules come from the C# call sites, the dictionary's own use of each tag and the vendor's
option list (https://lingoona.com/cgi-bin/grammar#l=en&oh=1); core/STATUS.md "WP-51b" lists them form by form.
"""
import re

TAG = re.compile(r"<<(?:([ngpPoamCX]+):)?(\d+)(?:,(\d+))?(?:\^([mfnpMFNP]))?(?:\[([^\[\]]*)\])?>>")
NUMBER = re.compile(r"(-?)([0-9]+(?:,[0-9]+)*)(?:\.([0-9]*))?")
WORDS = "zero one two three four five six seven eight nine ten eleven twelve".split()
PRONOUNS = {"p": {"m": "he", "f": "she", "n": "it", "p": "they"},
            "P": {"m": "him", "f": "her", "n": "it", "p": "them"},
            "o": {"m": "his", "f": "her", "n": "its", "p": "their"}}


def split(raw):
    """(the text before the first '^', as the managed fallback of Grammar.useGrammar cuts it; the gender letter after it or '')"""
    text, caret, rest = raw.partition("^")
    return text, rest[:1] if caret and rest[:1] and rest[:1] in "mfnpMFNP" else ""


def number(text):
    """None when the text is no number; -1 for a number that is not a whole count; else the count"""
    m = NUMBER.fullmatch(text)
    if not m:
        return None
    value = int(m.group(2).replace(",", ""))
    if (m.group(3) or "").strip("0") or (m.group(1) and value):
        return -1
    return value


def article(text):
    return ("an " if text[0].lower() in "aeiou" else "a ") + text


def plural(text):
    if not text:
        return text
    if re.search(r"[^aeiouAEIOU][yY]$", text):
        return text[:-1] + "ies"
    if re.search(r"([sxzSXZ]|[cCsS][hH])$", text):
        return text + "es"
    return text + "s"


def choose(forms, text, gender):
    count = number(text)
    if count is None:
        if gender.lower() == "p":
            count = 2
        elif text == "" and gender == "":
            count = 0
        else:
            count = 1
    if len(forms) == 3:
        return forms[0] if count == 0 else forms[1] if count == 1 else forms[2]
    return forms[0] if count == 1 else forms[1]


def expand(match, params):
    mods, first, second, override, bracket = match.groups()
    mods = mods or ""
    forms = None if bracket is None else bracket.split("/")
    if ("g" in mods) != (second is not None):
        return match.group(0)
    if "g" in mods and (mods != "g" or forms is not None):
        return match.group(0)
    if forms is not None and (len(forms) not in (2, 3) or set(mods) - set("nC")):
        return match.group(0)

    def value(ident):
        return params[ident - 1] if 1 <= ident <= len(params) else None

    raw = value(int(first))
    if "g" in mods:
        owner_raw = value(int(second))
        if raw is None or owner_raw is None:
            return "".join(split(x)[0] for x in (raw, owner_raw) if x is not None)
        owner, gender = split(owner_raw)
        if gender and gender.islower() and owner:
            owner = article(owner)
        mark = "' " if gender.lower() == "p" and owner.lower().endswith("s") else "'s "
        return owner + mark + split(raw)[0]
    if raw is None:
        return ""
    text, gender = split(raw)
    gender = override or gender
    shown = text
    if "n" in mods:
        count = number(text)
        if count is not None and 0 <= count <= 12:
            shown = WORDS[count]
    if "X" in mods:
        shown = raw
    if forms is not None:
        out = re.sub(r"\$d|\$s|%d", lambda _: shown, choose(forms, text, gender))
    elif set(mods) & set("pPo"):
        kind = "p" if "p" in mods else "P" if "P" in mods else "o"
        out = PRONOUNS[kind][gender.lower() or "n"]
    elif "m" in mods:
        out = plural(shown)
    elif "a" in mods and not (gender and gender.isupper()) and shown:
        out = article(shown)
    else:
        out = shown
    return out[:1].upper() + out[1:] if "C" in mods else out


def use_grammar(template, params):
    out, done, pos = [], 0, 0
    while True:
        pos = template.find("<<", pos)
        if pos < 0:
            break
        end = template.find(">>", pos + 2)
        if end < 0:
            break
        match = TAG.fullmatch(template, pos, end + 2)
        if not match:
            pos += 1
            continue
        replacement = expand(match, params)
        out.append(template[done:pos])
        out.append(replacement)
        pos = done = end + 2
    out.append(template[done:])
    return "".join(out)
