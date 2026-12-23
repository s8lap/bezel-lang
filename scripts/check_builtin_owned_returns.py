#!/usr/bin/env python3
"""check_builtin_owned_returns.py — ratchet: the built-in members that return `owned`.

`src/common/BuiltinRegistry.cpp` holds `kBuiltinOwnedReturns`, the one list of
standard-library members whose declared return carries `owned` (#10903, #8193).
Every "does this built-in call produce an owned value?" test reads it. This
checker derives the list from the declarations in
`docs/Bezel_Standard_Library.md` and fails when the two differ, so the table is a
checked transcription and is never extended by hand.

Usage: scripts/check_builtin_owned_returns.py [--strict] [--self-test] [--emit]
  (default)    compare; exit 1 on a mismatch (`--strict` is accepted for the
               gate's uniform invocation shape)
  --emit       print the table's rows as C++, for pasting after a stdlib change
  --self-test  require a synthetic mismatch to be detected

Exit codes: 0 agree, 1 disagree, 2 the inputs could not be parsed.
"""

import os
import re
import sys

try:
    from ratchet_identity import suffix as _ratchet_suffix
except ImportError:
    def _ratchet_suffix(*_a, **_k):
        return (' [tree=unknown checker=unknown'
                ' (scripts/ratchet_identity.py is missing)]')

NAME = "check_builtin_owned_returns"
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STDLIB = os.path.join(REPO, "docs", "Bezel_Standard_Library.md")
REGISTRY = os.path.join(REPO, "src", "common", "BuiltinRegistry.cpp")

TYPE_RE = re.compile(
    r"\s*(?:public |private |protected )?((?:static |abstract |sealed |open )*)"
    r"(class|interface|record|extension|choice)\s+([A-Za-z_]+)")
METHOD_RE = re.compile(r"\bmethod\s+([A-Za-z_]+)(?:<[^(]*>)?\(")
# A type parameter as a result: the call site substitutes it.
TYPE_PARAM_RE = re.compile(r"^(?:[A-Z]|TSelf|TKey|TValue)$")


def die(msg):
    sys.stderr.write("%s: %s\n" % (NAME, msg))
    sys.exit(2)


def read(path):
    try:
        with open(path, encoding="utf-8") as fh:
            return fh.read()
    except OSError as exc:
        die("cannot read %s: %s" % (path, exc))


def derive_from_stdlib(text):
    """{(head, member, result head or "", isStatic, inherited)}."""
    rows = set()
    lines = text.split("\n")
    code, head, inherited = False, None, False
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("```"):
            code, head = not code, None
        elif code and not line.strip().startswith("//"):
            t = TYPE_RE.match(line)
            if t:
                head = t.group(3)
                inherited = (t.group(2) == "interface" or
                             "abstract" in t.group(1) or
                             re.match(r"I[A-Z]", head) is not None)
            m = METHOD_RE.search(line)
            if m and head:
                decl = re.sub(r"//.*", "", line)
                while decl.count("(") > decl.count(")"):
                    i += 1
                    if i >= len(lines) or lines[i].startswith("```"):
                        die("unterminated declaration of %s.%s" %
                            (head, m.group(1)))
                    decl += " " + re.sub(r"//.*", "", lines[i]).strip()
                depth, k = 0, decl.index("(", decl.index("method"))
                for end in range(k, len(decl)):
                    depth += (decl[end] == "(") - (decl[end] == ")")
                    if depth == 0:
                        break
                r = re.match(r"\s*:\s*owned\s+([A-Za-z_]+)", decl[end + 1:])
                if r:
                    result = r.group(1)
                    if TYPE_PARAM_RE.match(result):
                        result = ""
                    rows.add((head, m.group(1), result,
                              "static" in decl[:k].split(), inherited))
        i += 1
    if len(rows) < 50:
        die("only %d `owned` declarations found in the standard library" %
            len(rows))
    return rows


def derive_from_source(text):
    m = re.search(r"kBuiltinOwnedReturns\[\]\s*=\s*\{(.*?)\n\};", text, re.S)
    if not m:
        die("no `kBuiltinOwnedReturns` array in src/common/BuiltinRegistry.cpp")
    rows = [(h, n, r, s == "true", b == "true") for h, n, r, s, b in re.findall(
        r'\{"(\w+)",\s*"(\w+)",\s*"(\w*)",\s*(true|false),\s*(true|false)\}',
        m.group(1))]
    if len(rows) != len(set(rows)):
        die("kBuiltinOwnedReturns has a duplicate row")
    if len(rows) != len(re.findall(r'\{"', m.group(1))):
        die("a kBuiltinOwnedReturns row could not be parsed")
    return set(rows)


def emit(rows):
    b = {True: "true", False: "false"}
    for h, n, r, s, inh in sorted(rows):
        print('    {"%s", "%s", "%s", %s, %s},' % (h, n, r, b[s], b[inh]))


def compare(want, have):
    out = []
    for row in sorted(want - have):
        out.append("  declared `owned` but not in the table: %s.%s -> %s" % (
            row[0], row[1], row[2] or "<type parameter>"))
    for row in sorted(have - want):
        out.append("  in the table but not declared so: %s.%s -> %s" % (
            row[0], row[1], row[2] or "<type parameter>"))
    return out


def main():
    want = derive_from_stdlib(read(STDLIB))
    if "--emit" in sys.argv:
        emit(want)
        return 0
    have = derive_from_source(read(REGISTRY))
    if "--self-test" in sys.argv:
        victim = sorted(want)[0]
        if not compare(want, want - {victim}) or not compare(want - {victim}, want):
            die("SELF-TEST FAILED: a missing `%s.%s` was not detected" % victim[:2])
        print("%s --self-test: OK (a missing or an extra `%s.%s` is detected)" %
              ((NAME,) + victim[:2]))
        return 0
    diff = compare(want, have)
    if diff:
        sys.stderr.write("%s: MISMATCH between the standard library and "
                         "kBuiltinOwnedReturns (regenerate with --emit)%s\n%s\n" %
                         (NAME, _ratchet_suffix(REPO), "\n".join(diff)))
        return 1
    print("%s: clean (%d `owned`-returning built-in members agree with the "
          "standard library)%s" % (NAME, len(have), _ratchet_suffix(REPO)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
