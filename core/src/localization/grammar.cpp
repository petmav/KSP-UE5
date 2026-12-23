// The English subset of the Lingoona grammar engine that KSP's en-us texts use. The engine is a native library
// (Assembly-CSharp-firstpass/Lingoona/NativeMethods.cs), so it is not in the decompile: these rules come from the
// call sites in the C#, from how the dictionary uses each tag, and from the vendor's option list
// (https://lingoona.com/cgi-bin/grammar#l=en&oh=1). STATUS.md "WP-51b" says which is which, form by form.
//
//   tag    := "<<" [mods ":"] id ["," id] ["^" gender] ["[" form "/" form ["/" form] "]"] ">>"
//   mods   := n (number names) | g (genitive, two ids) | p P o (pronouns) | a (article) | m (plural)
//             | C (first letter upper case) | X (value unchanged)
// Anything else, including a documented modifier that no en-us text uses, stays in the text as it is.
#include <string>
#include <string_view>
#include <vector>

#include "ksp/localization/localizer.hpp"

namespace ksp::Lingoona {

namespace {

bool IsDigit(char c) { return c >= '0' && c <= '9'; }
bool IsAlpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool IsGender(char c) { return std::string_view("mfnpMFNP").find(c) != std::string_view::npos; }
char Lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }
char Upper(char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c; }
bool IsVowel(char c) { return std::string_view("aeiou").find(Lower(c)) != std::string_view::npos; }

struct Value {
    std::string raw;     // as passed
    std::string text;    // without the gender suffixes
    char gender = 0;     // the last suffix letter: m f n p (upper case: a proper name, no article)
    bool given = false;  // the id is one of the parameters
    bool Proper() const { return gender >= 'A' && gender <= 'Z'; }
};

// "name^M": the suffix is a caret, one gender letter, and then no further letter or digit ("m^2" is left alone).
Value MakeValue(const std::string& raw) {
    Value v;
    v.raw = raw;
    v.given = true;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '^' && i + 1 < raw.size() && IsGender(raw[i + 1]) &&
            (i + 2 == raw.size() || !(IsAlpha(raw[i + 2]) || IsDigit(raw[i + 2])))) {
            v.gender = raw[i + 1];
            ++i;
            continue;
        }
        v.text.push_back(raw[i]);
    }
    return v;
}

// An en-US number ("1", "-3", "1,234", "0.000"). `whole` is set when it has no fraction other than zeros and is not
// negative; `count` is then its value, saturated at 1000.
struct Number {
    bool isNumber = false;
    bool whole = false;
    int count = 0;
};

Number ParseNumber(const std::string& s) {
    Number n;
    size_t i = 0;
    const bool negative = !s.empty() && s[0] == '-';
    if (negative) i = 1;
    if (i >= s.size() || !IsDigit(s[i])) return n;
    int count = 0;
    for (; i < s.size() && (IsDigit(s[i]) || (s[i] == ',' && i + 1 < s.size() && IsDigit(s[i + 1]))); ++i)
        if (IsDigit(s[i]) && count < 1000) count = count * 10 + (s[i] - '0');
    bool fraction = false;
    if (i < s.size() && s[i] == '.') {
        for (++i; i < s.size() && IsDigit(s[i]); ++i)
            if (s[i] != '0') fraction = true;
    }
    if (i != s.size()) return n;
    n.isNumber = true;
    n.whole = !fraction && (!negative || count == 0);
    n.count = count;
    return n;
}

struct Tag {
    std::string mods;
    int id = 0;
    int id2 = -1;
    char gender = 0;
    bool hasForms = false;
    std::vector<std::string> forms;
};

bool ParseId(std::string_view s, size_t& i, int& id) {
    if (i >= s.size() || !IsDigit(s[i])) return false;
    id = 0;
    for (; i < s.size() && IsDigit(s[i]); ++i)
        if (id < 100000) id = id * 10 + (s[i] - '0');
    return true;
}

// The content between "<<" and ">>". false: not a form this engine knows.
bool ParseTag(std::string_view s, Tag& t) {
    size_t i = 0;
    const size_t colon = s.find(':');
    if (colon != std::string_view::npos && colon > 0 && colon < s.find('[')) {
        t.mods = std::string(s.substr(0, colon));
        for (char m : t.mods)
            if (std::string_view("ngpPoamCX").find(m) == std::string_view::npos) return false;
        i = colon + 1;
    }
    if (!ParseId(s, i, t.id)) return false;
    if (i < s.size() && s[i] == ',') {
        ++i;
        if (!ParseId(s, i, t.id2)) return false;
    }
    if (i + 1 < s.size() && s[i] == '^' && IsGender(s[i + 1])) {
        t.gender = s[i + 1];
        i += 2;
    }
    if (i < s.size() && s[i] == '[') {
        if (s.back() != ']') return false;
        const std::string_view inner = s.substr(i + 1, s.size() - i - 2);
        if (inner.find('[') != std::string_view::npos || inner.find(']') != std::string_view::npos) return false;
        size_t start = 0;
        for (size_t slash = inner.find('/'); slash != std::string_view::npos; slash = inner.find('/', start)) {
            t.forms.emplace_back(inner.substr(start, slash - start));
            start = slash + 1;
        }
        t.forms.emplace_back(inner.substr(start));
        if (t.forms.size() < 2 || t.forms.size() > 3) return false;
        t.hasForms = true;
        i = s.size();
    }
    if (i != s.size()) return false;
    const bool genitive = t.mods.find('g') != std::string::npos;
    if (genitive != (t.id2 >= 0)) return false;
    if (genitive && (t.mods.size() != 1 || t.hasForms)) return false;
    if (t.hasForms && t.mods.find_first_not_of("nC") != std::string::npos) return false;
    return true;
}

std::string NumberName(const Value& v) {
    static constexpr const char* kNames[] = {"zero", "one", "two",  "three", "four",   "five",  "six",
                                             "seven", "eight", "nine", "ten",   "eleven", "twelve"};
    const Number n = ParseNumber(v.text);
    if (n.isNumber && n.whole && n.count <= 12) return kNames[n.count];
    return v.text;
}

// Which of [singular/plural] or [zero/singular/plural] the value selects. A number goes by its value; a gender-only
// or non-numeric value is one thing unless its gender is plural; an empty value is nothing.
size_t Choice(const Value& v, size_t forms) {
    const size_t zero = 0, one = forms == 3 ? 1 : 0, many = forms == 3 ? 2 : 1;
    const size_t none = forms == 3 ? zero : many;
    const Number n = ParseNumber(v.text);
    if (n.isNumber) {
        if (n.whole && n.count == 1) return one;
        return (n.whole && n.count == 0) ? none : many;
    }
    if (Lower(v.gender) == 'p') return many;
    if (v.text.empty() && v.gender == 0) return none;
    return one;
}

std::string Pronoun(char mod, char gender) {
    const char g = gender == 0 ? 'n' : Lower(gender);
    const int row = g == 'm' ? 0 : g == 'f' ? 1 : g == 'p' ? 3 : 2;
    static constexpr const char* kSubject[] = {"he", "she", "it", "they"};        // p
    static constexpr const char* kObject[] = {"him", "her", "it", "them"};        // P
    static constexpr const char* kPossessive[] = {"his", "her", "its", "their"};  // o
    return mod == 'p' ? kSubject[row] : mod == 'P' ? kObject[row] : kPossessive[row];
}

std::string Plural(const std::string& s) {
    if (s.empty()) return s;
    const char last = Lower(s.back());
    const char before = s.size() > 1 ? Lower(s[s.size() - 2]) : 0;
    if (last == 'y' && before != 0 && !IsVowel(before)) return s.substr(0, s.size() - 1) + "ies";
    if (last == 's' || last == 'x' || last == 'z' || (last == 'h' && (before == 'c' || before == 's'))) return s + "es";
    return s + "s";
}

std::string Article(const std::string& s) { return (IsVowel(s[0]) ? "an " : "a ") + s; }

std::string Expand(const Tag& t, const std::vector<std::string>& parameters) {
    auto value = [&](int id) {
        if (id > 0 && static_cast<size_t>(id) <= parameters.size()) return MakeValue(parameters[static_cast<size_t>(id - 1)]);
        return Value{};
    };
    Value v = value(t.id);
    if (t.gender != 0) v.gender = t.gender;
    const auto has = [&](char m) { return t.mods.find(m) != std::string::npos; };
    std::string out;
    if (has('g')) {
        // "<<g:2,1>>": value 1's value 2. The first id is the thing, the second its owner.
        const Value owner = value(t.id2);
        if (!v.given || !owner.given) return v.text + owner.text;
        std::string whose = owner.text;
        // the article only for an owner that is marked as a common noun
        if (owner.gender != 0 && !owner.Proper() && !whose.empty()) whose = Article(whose);
        const bool bare = Lower(owner.gender) == 'p' && !whose.empty() && Lower(whose.back()) == 's';
        return whose + (bare ? "' " : "'s ") + v.text;
    }
    if (!v.given) return out;
    const std::string shown = has('X') ? v.raw : has('n') ? NumberName(v) : v.text;
    if (t.hasForms) {
        out = t.forms[Choice(v, t.forms.size())];
        for (const std::string_view ref : {"$d", "$s", "%d"})
            for (size_t p = out.find(ref); p != std::string::npos; p = out.find(ref, p + shown.size()))
                out.replace(p, ref.size(), shown);
    } else if (has('p') || has('P') || has('o')) {
        out = Pronoun(has('p') ? 'p' : has('P') ? 'P' : 'o', v.gender);
    } else if (has('m')) {
        out = Plural(shown);
    } else if (has('a') && !v.Proper() && !shown.empty()) {
        out = Article(shown);
    } else {
        out = shown;
    }
    if (has('C') && !out.empty()) out[0] = Upper(out[0]);
    return out;
}

}  // namespace

// Grammar.cs:53 (native branch): one pass, so text that comes from a parameter is never read as a tag.
std::string Grammar::useEnglishGrammar(const std::string& templ, const std::vector<std::string>& parameters) {
    std::string out;
    out.reserve(templ.size());
    size_t done = 0;
    for (size_t p = templ.find("<<"); p != std::string::npos; p = templ.find("<<", p)) {
        const size_t end = templ.find(">>", p + 2);
        if (end == std::string::npos) break;
        Tag tag;
        if (!ParseTag(std::string_view(templ).substr(p + 2, end - p - 2), tag)) {
            ++p;
            continue;
        }
        out.append(templ, done, p - done);
        out += Expand(tag, parameters);
        p = done = end + 2;
    }
    out.append(templ, done, std::string::npos);
    return out;
}

}  // namespace ksp::Lingoona
