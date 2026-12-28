#!/usr/bin/env python3
"""Count enumerator members that return `this`, by file. Run at the repository root."""
import re
import subprocess

DECL = re.compile(
    r"Get(?:Owning)?(?:Async)?Enumerator\(\)\s*:\s*[^;]{0,60}?"
    r"(?:return\s+this\s*;|=>\s*this\s*;)")

files = subprocess.run(["git", "ls-files"], capture_output=True, text=True,
                       check=True).stdout.split("\n")
total = 0
for name in files:
    if not name.endswith((".bzl", ".cpp", ".md", ".test")):
        continue
    if name.startswith(("docs/research/", "docs/proposals/", "docs/Bezel_Changelog")):
        continue
    if name.startswith("src/"):  # two comments that quote the form
        continue
    with open(name, errors="replace") as handle:
        found = len(DECL.findall(handle.read()))
    if found:
        total += 1
        print(f"{found}\t{name}")
print(f"{total} files")
