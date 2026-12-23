#!/usr/bin/env python3
"""Every §-citation in src/ must name a section some document defines (#4455).

A citation is how a reader finds the authority for what the code does
(CLAUDE.md, "Comments"). One that resolves nowhere is worse than none: it
claims an authority and spends the reader's time proving the claim false.

Three defect classes were found the first time this ran, at 298 sites:
  * 165 cited §24.1-§24.7. Spec §24 is now a tombstone -- "Events (retired
    member kind)" -- whose own text keeps its anchor "for citation stability"
    but which has no subsections at all.
  * 113 were ISSUE numbers wearing a section sigil: `§2923's fix` means #2923.
  * 20 named sections no document has (§35.4.1-.3, §17.1.1, §18.9, §20.5).

Six more looked dangling and were NOT: §3.8, §3.9, §5.6, §5.11, §5.13 and
§5.20 are RATIONALE sections. Any checker here must read every document's
headings, not the spec's alone, or it manufactures false positives -- which
is exactly what the first measurement did before this file existed.

Additionally, detect misattributed clause citations (#5439): a comment citing
"§N.N clause M" (or "rule", "step", "item") where the spec's §N.N has no
numbered clause M.  The check is conservative: it only flags when the cited
clause number EXCEEDS the highest numbered item found in that section -- a
well-formed citation to a section that genuinely has no items at all passes
silently.

Also detect fabricated version citations: any vN.N newer than the current
spec revision is flagged.  Older and current versions are valid -- the spec
is never edited retroactively.

Also hold the citations of MOVED sections to a ceiling.  Since v0.374 the
subsections of §28 are one-line pointers to §36-§41 and Appendix F.  The old
citations still resolve, so nothing above objects to them, but new code should
cite the new number.  scripts/moved_section_citations.baseline records how many
each file has, and a file that gains one fails.
  * A citation that names an older revision (`§28.2, v0.303`) is not counted:
    it is right for that revision.
  * The counts are ceilings, unlike the sibling baselines, which are exact.
    An exact count would make every change that deletes a comment edit one
    shared file, and the lanes would conflict there.  `--update` lowers them.
  * `--update` also accepts citations that moved between files.  It refuses a
    higher total without `--force`.
  * `--moved` prints the table from old to new numbers.

Exit 1 on any unresolvable citation, misattributed clause, fabricated
version, or new citation of a moved section.  Exit 2 when it cannot measure.
Build-free: it is a text cross-reference, so it belongs in the fast gate
phase, not the compile path.

Usage: check_src_citations.py [--strict] [--self-test] [--moved]
                              [--update [--force]]
"""
import glob, io, os, re, sys

# #10334: every verdict line names the TREE and the CHECKER that produced it.
# Fail-soft on purpose: three committed gate tests copy a checker into a
# synthetic tree without its neighbours and assert an exact exit code, so a
# hard import would turn those rows red.  The fallback SAYS the identity is
# unknown rather than dropping it silently.
try:
    from ratchet_identity import suffix as _ratchet_suffix
except ImportError:
    def _ratchet_suffix(*_a, **_k):
        return (' [tree=unknown checker=unknown'
                ' (scripts/ratchet_identity.py is missing)]')

DOCS = (['docs/Bezel_Language_Spec.md', 'docs/Bezel_Standard_Library.md',
         'docs/Bezel_Design_Rationale.md'] + sorted(glob.glob('docs/Bezel_Guide_*.md')))
HEADING = re.compile(r'^#{2,4}\s+([A-Za-z]?\.?\d+(?:\.\d+)*)\.?\s', re.M)
# Matches a numbered clause/item at the start of a line within a section body.
# Requires: start of line / whitespace, digit(s), period, space, letter start
# of content.  Excludes version strings (v0.301), section anchors (§14.2),
# footnote-like [1] patterns, and em-dashes.
NUMBERED_ITEM = re.compile(r'(?m)^(\s*)(\d+)\. ([a-zA-Z**])')
CITE = re.compile('§(\\d+(?:\\.\\d+)*)')
# Matches a clause-style citation: §N.N followed by clause/rule/step/item + number
CLAUSE_CITE = re.compile(
    r'§(\d+(?:\.\d+)*)\s+(cl(?:ause)?|rule|step|item)\s+(\d+)',
    re.IGNORECASE)
VERSION_ANY = re.compile(r'\bv(\d+)\.(\d+)\b')
SRC_EXT = ('.cpp', '.hpp', '.h', '.cc')

# Narrow allowlist for clause citations that are imprecise but whose behaviour
# is correct.  Each entry is a (file, line, section, kind, n) -> reason map.
# Only the exact citation string is allowlisted -- a different citation from
# the same line would still be checked.
# Format: section, kind, n are all strings (kind is lowercased).
_IMPRECISE_ALLOWLIST = {
    # (empty -- kept as mechanism for future narrow suppressions)
}

def defined_sections(root='.'):
    out = set()
    for doc in DOCS:
        p = os.path.join(root, doc)
        if not os.path.exists(p): continue
        for m in HEADING.finditer(io.open(p, encoding='utf-8').read()):
            out.add(m.group(1).lstrip('.'))
    return out

def get_spec_version(root='.'):
    """Read the current spec version from the spec header.

    Returns a comparable (major, minor) tuple, e.g. (0, 315) for v0.315.
    Returns None if the version cannot be determined.
    """
    spec_path = os.path.join(root, 'docs/Bezel_Language_Spec.md')
    if not os.path.exists(spec_path):
        return None
    content = io.open(spec_path, encoding='utf-8').read()
    m = re.search(r'\*\*Version\s+(\d+)\.(\d+)', content)
    if m:
        return (int(m.group(1)), int(m.group(2)))
    return None

def section_max_clause_number(content):
    """Return the highest numbered item found in section content.

    Numbers must start at the beginning of a line (allowing leading whitespace)
    to avoid false positives from version strings like v0.301, anchors like
    §14.2, footnote markers [1], or em-dash lists.
    """
    max_n = 0
    for m in NUMBERED_ITEM.finditer(content):
        indent, digits, first_char = m.group(1), int(m.group(2)), m.group(3)
        # Reject footnote-like lines where the digit is inside [brackets].
        # e.g. "   [1] foo" — the digit is preceded by '['.
        line_start = m.start() - len(indent)
        if line_start >= 0:
            ch = content[line_start] if content[line_start] != '\n' else ''
            if ch == '[': continue
        max_n = max(max_n, digits)
    return max_n

def build_section_items_map(root='.'):
    """Return {section_id: max_clause_number} for each doc section."""
    section_items = {}
    for doc in DOCS:
        p = os.path.join(root, doc)
        if not os.path.exists(p): continue
        text = io.open(p, encoding='utf-8').read()
        # Find all heading matches and their positions
        headings = [(m.group(1).lstrip('.'), m.start(), m.end())
                    for m in HEADING.finditer(text)]
        for i, (sec_id, start, end) in enumerate(headings):
            # Content spans from end of this heading to start of next heading (or EOF)
            next_start = headings[i+1][1] if i+1 < len(headings) else len(text)
            content = text[end:next_start]
            max_n = section_max_clause_number(content)
            if max_n > 0:
                section_items[sec_id] = max_n
    return section_items

# A section that has moved keeps its old heading, followed by one line that
# says where it is now: `Now [§37.4](#...)`, possibly with a second place
# for a part of it.  A clause citation of the old number is held to the
# clauses of the places the line names.
MOVED = re.compile(r'(?m)^#{2,4}\s+(\d+(?:\.\d+)*)\.?\s.*\n+Now (\[.*)$')
MOVED_TO = re.compile(r'\[(?:§|Appendix )([A-Z]?\.?\d+(?:\.\d+)*)\]\(#')

def follow_moved_sections(section_items, root='.'):
    """Give each moved section the highest clause of the places it moved to."""
    for doc in DOCS:
        p = os.path.join(root, doc)
        if not os.path.exists(p): continue
        for m in MOVED.finditer(io.open(p, encoding='utf-8').read()):
            top = max([section_items.get(n, 0) for n in MOVED_TO.findall(m.group(2))] or [0])
            if top: section_items[m.group(1)] = top
    return section_items

# The revision in which the sections of MOVED became pointers.
MOVED_AT = (0, 374)
MOVED_BASELINE = 'scripts/moved_section_citations.baseline'
# What may stand between a section number and the revision it is cited at:
# `§28.2, v0.303`, `§28.2 (v0.303)`, `§22.3/§28.14, v0.180`.
DATED = re.compile(r"(?:\s*[/,]\s*§\d+(?:\.\d+)*)*(?:'s)?[,;]?\s*\(?v(\d+)\.(\d+)\b")

def moved_sections(root='.'):
    """Return {old number: the new places, as the pointer line names them}."""
    out = {}
    for doc in DOCS:
        p = os.path.join(root, doc)
        if not os.path.exists(p): continue
        for m in MOVED.finditer(io.open(p, encoding='utf-8').read()):
            out[m.group(1)] = [('§' if n[0].isdigit() else 'Appendix ') + n
                               for n in MOVED_TO.findall(m.group(2))]
    return out

def moved_citations(root='.'):
    """Return {file: [(line, old number), ...]} for the undated citations."""
    moved = moved_sections(root)
    out = {}
    if not moved: return out
    for base, _, files in os.walk(os.path.join(root, 'src')):
        for f in sorted(files):
            if not f.endswith(SRC_EXT): continue
            p = os.path.join(base, f)
            rel = os.path.relpath(p, root).replace(os.sep, '/')
            for i, ln in enumerate(io.open(p, encoding='utf-8', errors='replace'), 1):
                for m in CITE.finditer(ln):
                    if m.group(1) not in moved: continue
                    d = DATED.match(ln, m.end())
                    if d and (int(d.group(1)), int(d.group(2))) < MOVED_AT: continue
                    out.setdefault(rel, []).append((i, m.group(1)))
    return out

def read_moved_baseline(root='.'):
    """Return {file: count}, or None when there is no readable baseline."""
    p = os.path.join(root, MOVED_BASELINE)
    if not os.path.exists(p): return None
    out = {}
    for ln in io.open(p, encoding='utf-8'):
        if ln.startswith('#') or not ln.strip(): continue
        parts = ln.split()
        if len(parts) != 2 or not parts[1].isdigit(): return None
        out[parts[0]] = int(parts[1])
    return out

def check_moved(root='.'):
    """Return (exit code, [message, ...]) for the citations of moved sections."""
    moved = moved_sections(root)
    if not moved: return 0, []
    base = read_moved_baseline(root)
    if base is None:
        return 2, ['  %s is missing or cannot be read' % MOVED_BASELINE]
    bad = []
    for f, cites in sorted(moved_citations(root).items()):
        had = base.get(f, 0)
        if len(cites) <= had: continue
        bad.append('  %s: %d citation(s) of moved sections, the baseline allows %d'
                   % (f, len(cites), had))
        for s in sorted(set(s for _, s in cites),
                        key=lambda s: [int(n) for n in s.split('.')]):
            at = [str(i) for i, c in cites if c == s]
            parts = any(k.startswith(s + '.') for k in moved)
            bad.append('      §%s is now %s%s (line%s %s%s)'
                       % (s, ', '.join(moved[s]),
                          ' for its opening; its parts are listed in §%s of the spec'
                          % s.split('.')[0] if parts else '', 's' if len(at) > 1 else '',
                          ', '.join(at[:8]), ', ...' if len(at) > 8 else ''))
    if bad:
        bad.append('  Cite the new number in the lines you added (`git diff` shows them). If lines only moved '
                   'between files, run --update.')
    return (1 if bad else 0), bad

def update_moved(root='.', force=False):
    """Write the baseline.  Return (exit code, message)."""
    now = dict((f, len(c)) for f, c in moved_citations(root).items())
    old = read_moved_baseline(root)
    total = sum(now.values())
    if old is not None and total > sum(old.values()) and not force:
        return 1, ('refused: the total would rise from %d to %d. Cite the new numbers, '
                   'or pass --force.' % (sum(old.values()), total))
    p = os.path.join(root, MOVED_BASELINE)
    with io.open(p, 'w', encoding='utf-8') as fh:
        fh.write('# moved_section_citations.baseline - how many citations of a moved spec\n'
                 '# section (the old numbers under §28) each file in src/ may have.  Written by\n'
                 '#   scripts/check_src_citations.py --update\n'
                 '# The counts are ceilings and may only go down.  After a merge conflict here,\n'
                 '# take either side and run --update.  The reasons are in that script.\n')
        for f in sorted(now): fh.write('%s %d\n' % (f, now[f]))
    return 0, '%d citation(s) in %d file(s) recorded' % (total, len(now))

def scan(root='.'):
    known = defined_sections(root)
    section_items = follow_moved_sections(build_section_items_map(root), root)
    if not known:
        print("check_src_citations: no document headings found -- wrong root?"); sys.exit(2)
    spec_ver = get_spec_version(root)
    bad = []
    for base, _, files in os.walk(os.path.join(root, 'src')):
        for f in sorted(files):
            if not f.endswith(SRC_EXT): continue
            p = os.path.join(base, f)
            for i, ln in enumerate(io.open(p, encoding='utf-8', errors='replace'), 1):
                # Section-resolution check
                for m in CITE.finditer(ln):
                    s = m.group(1)
                    if s in known: continue
                    hint = (" -- an issue number? write `#%s`" % s
                            if '.' not in s and len(s) >= 3 else "")
                    bad.append(f"  {os.path.relpath(p, root)}:{i}: §{s} resolves nowhere{hint}")
                # Clause-citation check
                for m in CLAUSE_CITE.finditer(ln):
                    sec = m.group(1)
                    kind = m.group(2).lower()
                    n_str = m.group(3)
                    n = int(n_str)
                    rel = os.path.relpath(p, root)
                    # Check allowlist first
                    key = (rel, str(i), sec, kind, n_str)
                    if key in _IMPRECISE_ALLOWLIST:
                        continue
                    # Only check clauses for sections that have numbered items
                    if sec in section_items:
                        max_n = section_items[sec]
                        if n > max_n:
                            bad.append(
                                f"  {rel}:{i}: "
                                f"§{sec} has no {kind} {n} (highest: {max_n})")
                # Version-string check: vN.N newer than current spec is fabricated
                # (older and current versions are valid -- spec is never edited retroactively)
                for m in VERSION_ANY.finditer(ln):
                    if spec_ver is None: continue
                    cited_ver = (int(m.group(1)), int(m.group(2)))
                    if cited_ver > spec_ver:
                        bad.append(f"  {os.path.relpath(p, root)}:{i}: v{m.group(1)}.{m.group(2)} is a spec revision newer than the current v{spec_ver[0]}.{spec_ver[1]}")
    return bad

def selftest():
    import tempfile, textwrap
    with tempfile.TemporaryDirectory() as d:
        os.makedirs(os.path.join(d, 'docs')); os.makedirs(os.path.join(d, 'src'))
        io.open(os.path.join(d, 'docs/Bezel_Language_Spec.md'), 'w', encoding='utf-8').write(
            "# S\n\n### 9.7 Records\n\n"
            "1. First item\n"
            "2. Second item\n"
            "3. Third item\n\n"
            "### 24. Events (retired member kind)\n\n"
            "### 14.2 Constraints\n\n"
            "1. Class constraint\n"
            "2. Interface constraint\n"
            "3. Value constraint\n"
            "4. Notnull constraint\n"
            "5. Sendable constraint\n"
            "6. Hashable constraint\n"
            "7. New constraint\n\n"
            "### 2.8.2 The artifact interface\n\n"
            "1. **The build supplies the transitive closure.**\n"
            "2. **Use without import.**\n"
            "3. **Program-wide type identity.**\n\n"
            "### 2.8.3 Transitive closure\n\n"
            "1. Build supplies closure.\n"
            "2. Use without import.\n"
            "3. Program-wide type identity.\n"
            "4. Staleness error.\n\n"
            "### 2.8.4 Program assembly\n\n"
            "1. Artifact kind by build.\n"
            "2. Main module defined.\n"
            "3. Entry-point search scope.\n"
            "4. Dependency is library.\n"
            "5. One copy per process.\n"
            "6. Static init across artifacts.\n\n"
            "### 32.13 Foreign-memory\n\n"
            "   1. First sub-item\n"
            "   2. Second sub-item\n\n"
            "**Version 0.300 — October 2026**\n"
        )
        io.open(os.path.join(d, 'docs/Bezel_Design_Rationale.md'), 'w', encoding='utf-8').write(
            "# R\n\n### 5.11 Ownership\n"
        )
        src = os.path.join(d, 'src/a.cpp')

        # Test 1: valid section citations
        io.open(src, 'w', encoding='utf-8').write(
            "// §9.7 ok\n"
            "// §5.11 ok (rationale)\n"
            "// §24 ok (no numbered items, passes silently)\n"
            "// §9.7 ok (rationale)\n"
        )
        bad = scan(d)
        assert bad == [], f"expected [] for valid sections, got {bad}"

        # Test 2: unresolvable section
        io.open(src, 'w', encoding='utf-8').write("// §2923 issue\n")
        bad = scan(d)
        assert len(bad) == 1 and '§2923' in bad[0] and 'issue number' in bad[0], bad

        # Test 3: valid clause citations
        io.open(src, 'w', encoding='utf-8').write(
            "// §9.7 rule 1 ok\n"
            "// §14.2 clause 5 ok\n"
            "// §2.8.2 rule 3 ok\n"
            "// §14.2 step 7 ok\n"
        )
        bad = scan(d)
        assert bad == [], f"expected [] for valid clauses, got {bad}"

        # Test 4: out-of-range clause (the fabricated-citation pattern)
        io.open(src, 'w', encoding='utf-8').write(
            "// §14.2 clause 8 out-of-range (max 7)\n"
        )
        bad = scan(d)
        assert len(bad) == 1 and 'no clause 8' in bad[0] and '§14.2' in bad[0], bad

        # Test 5: section with no numbered items (passes silently)
        io.open(src, 'w', encoding='utf-8').write(
            "// §5.11 rule 99 passes (no items in rationale section)\n"
        )
        bad = scan(d)
        assert bad == [], f"expected [] for section with no items, got {bad}"

        # Test 6: out-of-range clause in §2.8.2 (max 3)
        io.open(src, 'w', encoding='utf-8').write(
            "// §2.8.2 clause 5 out-of-range (max 3)\n"
        )
        bad = scan(d)
        assert len(bad) == 1 and 'no clause 5' in bad[0] and '§2.8.2' in bad[0], bad

        # Test 7: mixed valid and invalid in same file
        io.open(src, 'w', encoding='utf-8').write(
            "// §14.2 clause 5 ok\n"
            "// §14.2 clause 20 out-of-range\n"
        )
        bad = scan(d)
        assert len(bad) == 1 and 'no clause 20' in bad[0], bad

        # Test 8: the bug-class this found -- adjacent-section item N (#5439).
        # §2.8.3 has rules 1-4; §2.8.4 has rules 1-6 including rule 5.
        # Citing "§2.8.3 rule 5" should fail (rule 5 is in §2.8.4, not §2.8.3).
        io.open(src, 'w', encoding='utf-8').write(
            "// §2.8.3 rule 5 out-of-range (rule 5 is in §2.8.4)\n"
        )
        bad = scan(d)
        assert len(bad) == 1 and 'no rule 5' in bad[0] and '§2.8.3' in bad[0], bad

        # And the corrected form (§2.8.4 rule 5) should pass.
        io.open(src, 'w', encoding='utf-8').write(
            "// §2.8.4 rule 5 ok\n"
        )
        bad = scan(d)
        assert bad == [], f"expected [] for §2.8.4 rule 5, got {bad}"

        # Test 9: version-string checks
        src2 = os.path.join(d, 'src/b.cpp')
        # Current revision (v0.300 = spec) -- ok
        io.open(src2, 'w', encoding='utf-8').write("// §9.7, v0.300 ok\n")
        assert scan(d) == [], scan(d)
        # Older revision -- ok (spec is never edited retroactively)
        io.open(src2, 'w', encoding='utf-8').write("// §9.7, v0.299 ok\n")
        assert scan(d) == [], scan(d)
        # Future revision -- must be flagged
        io.open(src2, 'w', encoding='utf-8').write("// §9.7, v0.301 fabricated\n")
        bad2 = scan(d)
        assert len(bad2) == 1, bad2
        assert 'v0.301' in bad2[0], bad2
        assert 'newer than' in bad2[0], bad2
        # v0.320 (clearly fabricated, much newer than current)
        io.open(src2, 'w', encoding='utf-8').write("// §9.7, v0.320 fabricated\n")
        bad3 = scan(d)
        assert len(bad3) == 1, bad3
        assert 'v0.320' in bad3[0], bad3

    # Moved sections.
    with tempfile.TemporaryDirectory() as d:
        for sub in ('docs', 'src', 'scripts'): os.makedirs(os.path.join(d, sub))
        def put(rel, text): io.open(os.path.join(d, rel), 'w', encoding='utf-8').write(text)
        put('docs/Bezel_Language_Spec.md',
            "# S\n\n**Version 0.375 — x**\n\n"
            "### 28.2 Contract\n\nNow [§37.1](#a); *Use after* is in [§39.3](#b).\n\n"
            "#### 28.3.1 Kernel\n\nNow [Appendix F.1](#k).\n\n"
            "### 28.10 Not a pointer\n\nText.\n\n"
            "### 37.1 Contract\n\n1. First\n2. Second\n\n### 39.3 After\n\n1. A\n2. B\n3. C\n\n"
            "### F.1 Kernel\n\n1. A\n")
        assert moved_sections(d) == {'28.2': ['§37.1', '§39.3'], '28.3.1': ['Appendix F.1']}, \
            moved_sections(d)
        put('src/a.cpp', "// per §28.2\n")
        assert check_moved(d)[0] == 2, 'a missing baseline must fail closed'
        assert update_moved(d)[0] == 0 and check_moved(d) == (0, [])
        # A new one fails, in the same file and in a new file, and names the new place.
        put('src/a.cpp', "// per §28.2\n// per §28.3.1\n")
        rc, msg = check_moved(d)
        assert rc == 1 and any('§28.3.1 is now Appendix F.1 (line 2)' in m for m in msg), msg
        put('src/a.cpp', "// per §28.2\n"); put('src/b.cpp', 'err("(§28.2)");\n')
        assert check_moved(d)[0] == 1
        assert update_moved(d)[0] == 1 and check_moved(d)[0] == 1, '--update banked a rise'
        # The new number, a section that is no pointer, and an old revision are fine.
        put('src/b.cpp', "// §37.1, §28.10; §28.2, v0.303; §28.2's (v0.300) §28.3.1/§28.2, v0.180\n")
        assert check_moved(d) == (0, []), check_moved(d)
        # The old number at a revision that no longer has the rule there is not.
        put('src/b.cpp', "// §28.2, v0.374\n")
        assert check_moved(d)[0] == 1
        # A line that moved to another file: refused until --update, which accepts it.
        put('src/a.cpp', "// none\n"); put('src/b.cpp', "// per §28.2\n")
        assert check_moved(d)[0] == 1 and update_moved(d)[0] == 0 and check_moved(d)[0] == 0
        # A fall passes, and --update takes the room away.
        put('src/b.cpp', "// none\n")
        assert check_moved(d)[0] == 0 and update_moved(d)[0] == 0
        put('src/b.cpp', "// per §28.2\n")
        assert check_moved(d)[0] == 1
        put('scripts/moved_section_citations.baseline', "<<<<<<< ours\n")
        assert check_moved(d)[0] == 2, 'a conflicted baseline must fail closed'
        # A clause of an old number is held to the clauses of its new places.
        put('src/b.cpp', "// §28.2 clause 3 ok\n"); assert scan(d) == [], scan(d)
        put('src/b.cpp', "// §28.2 clause 4\n"); assert len(scan(d)) == 1, scan(d)

    print("check_src_citations: self-test OK")

if __name__ == '__main__':
    if '--self-test' in sys.argv: selftest(); sys.exit(0)
    if '--moved' in sys.argv:
        for old, new in moved_sections().items(): print('§%s -> %s' % (old, ', '.join(new)))
        sys.exit(0)
    if '--update' in sys.argv:
        rc, msg = update_moved(force='--force' in sys.argv)
        print('check_src_citations: ' + msg + _ratchet_suffix(os.getcwd())); sys.exit(rc)
    bad = scan()
    if bad:
        print(f"check_src_citations: {len(bad)} unresolvable §-citation(s), misattributed clause(s), or fabricated version(s):"
              + _ratchet_suffix(os.getcwd()))
        print("\n".join(bad[:40]))
        if len(bad) > 40: print(f"  ... and {len(bad)-40} more")
        sys.exit(1)
    rc, moved_bad = check_moved()
    if rc:
        print("check_src_citations: new citation(s) of moved sections:" if rc == 1 else
              "check_src_citations: cannot check the citations of moved sections:",
              _ratchet_suffix(os.getcwd()).strip())
        print("\n".join(moved_bad))
        sys.exit(rc)
    print("check_src_citations: clean (every §-citation in src/ resolves, "
          "every clause citation is within the section's numbered items, "
          "no version cites a future spec revision, "
          "and no file gained a citation of a moved section)" + _ratchet_suffix(os.getcwd()))
