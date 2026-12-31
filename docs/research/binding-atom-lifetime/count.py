#!/usr/bin/env python3
"""List the tests and rule cases with a binding atom that has an owned clause.

An atom that is the whole initializer, right-hand side or statement ends where
its full expression ends, so proposal 0228 moves no disposal there. The other
atoms stand inside a larger expression.
Run from the repository root.
"""
import re
import subprocess

FRESH = ("Array", "Dictionary", "SortedDictionary", "SortedSet", "Set", "StringBuilder", "Queue", "Stack")
files = subprocess.run(["git", "ls-files", "*.bzl", "tests/*.cpp"], capture_output=True, text=True, check=True).stdout.split()


def end_of_atom(t, i):
    depth = 0
    for j in range(i, len(t)):
        if t[j] in "([":
            depth += 1
        elif t[j] in ")]":
            depth -= 1
            if depth == 0:
                return j + 1
    return len(t)


atoms = owned_files = 0
rows = []
for f in files:
    if f.startswith("docs/research/binding-atom-lifetime/"):
        continue
    t = open(f, errors="replace").read()
    if f.endswith(".cpp"):
        t = re.sub(r'\\n"\s*"|"\s*\n\s*"', " ", t)
    t = re.sub(r"//[^\n]*", "", t)
    found = whole = 0
    has = False
    for m in re.finditer(r"\(\s*var (\w+)(?: ?: [^:=;()]+)? := ([^;]{0,160});", t):
        if re.search(r"\b(for|using)\s*$", t[max(0, m.start() - 6):m.start()]):
            continue
        if re.search(r'R"\w*$', t[max(0, m.start() - 20):m.start()]):
            continue  # the opening of a C++ raw string, not an atom
        has = True
        init = m[2].strip()
        new = re.match(r"new (\w+)[^(]*\((?:[^()]|\([^()]*\))*\)$", init)
        call = re.match(r"(?:\w+\.)?(\w+)(?:<[^>]*>)?\((?:[^()]|\([^()]*\))*\)$", init)
        if not (
            (new and (new[1] in FRESH or re.search(r"class " + new[1] + r"\b", t)))
            or init.startswith("move ")
            or (call and re.search(r"method " + call[1] + r"\b[^\n;]*?\): owned ", t))
        ):
            continue
        found += 1
        before = t[max(0, m.start() - 12):m.start()]
        after = t[end_of_atom(t, m.start()):][:3].lstrip()
        if re.search(r"(:=|=>|return|;|\n|do|then)\s*$", before) and after.startswith(";"):
            whole += 1
    atoms += has
    if found:
        owned_files += 1
        rows.append((f, found, found - whole))
print(f"files with a binding atom: {atoms}; with an owned clause: {owned_files}")
print(f"of these, with an atom inside a larger expression: {sum(1 for r in rows if r[2])}")
for f, a, b in rows:
    print(f"{a:3} owned, {b:3} inside a larger expression  {f}")
