#!/usr/bin/env python3
"""Every K-citation in src/ and tests/ must name a row the ownership kernel defines (#5586).

A §-citation names a SECTION; a K-citation names a ROW of the ownership
kernel (spec Appendix F.1, v0.374).  `scripts/check_src_citations.py` resolves the
§-citations; before this file, NOTHING resolved the K-citations, so a row
number could be orphaned silently and nobody would hear of it.

That is not hypothetical.  The v0.288 K3.9/K3.10 merge folded the old K3.10
row into K3.9, so the consume table (§28.3, v0.361) has ELEVEN rows --
K3.1, K3.2, K3.3, K3.4, K3.5, K3.6, K3.7, K3.8, K3.9, K3.11, K3.12 -- and an
explicit `Dispose()` is now **K3.9**, the row "explicit disposal of an owned
binding".  Four comments still cited the row that no longer exists
(#5586):

    src/common/OwnershipFacts.cpp
    src/ownership/Ownership_Checks.cpp
    tests/ownership/owned_param_store_escape_3746_test.cpp
    tests/codegen/nested_lambda_capture_content_release_3752_test.cpp

The spec does not contain the token `K3.10` at all, so those citations
resolved NOWHERE -- a reader following them found no authority for the code
they annotate.

WHAT THIS CHECK DOES
  1. reads the spec's ownership-kernel subsection (the one whose heading names
     the kernel) and derives the set of rows it DEFINES:
       * the numbered clauses of each kernel block -- `**K<n> --` opens a
         block, and a top-level `N.` inside it is the row `K<n>.<N>`;
       * the consume table's ROW LABELS -- a `| K3.9 |` table row is a row;
  2. walks `src/` and `tests/` and reports every `K<n>.<m>` that is not in
     that set.

The derivation is a SUPERSET of every row the kernel's own prose names: the
rows the prose cites are all defined either by a numbered clause or by a
consume-table row, so a citation of a real row is never reported, and a
citation of a row that does not exist is always reported.

Exit 1 on any dangling K-citation.  Exit 2 when the spec's kernel section
cannot be read (wrong root, or the spec reorganised) -- the check FAILS
CLOSED rather than reporting every citation in the tree.
"""
import io
import os
import re
import sys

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

SPEC = 'docs/Bezel_Language_Spec.md'
# The kernel subsection.  Two ways to find it: by its number, and by its
# title.  Either suffices; the number is tried first, over the whole
# document, because the title occurs three times since v0.374: at the
# pointer that stands at the old number 28.3.1, at Appendix F, and at F.1,
# which holds the rows.
KERNEL_HEADING_NO = re.compile(r'^#{2,5}\s+F\.1\b')
KERNEL_HEADING_TITLE = re.compile(r'^#{2,5}\s+\S.*ownership\s+kernel', re.I)
# A kernel block opens with `**K1 -- Value classification.**`.
KERNEL_BLOCK = re.compile(r'^\*\*K(\d+)\s*[—–-]')
# A top-level numbered clause of a kernel block.
CLAUSE = re.compile(r'^(\d+)\.\s')
# A consume-table row label.
TABLE_ROW = re.compile(r'^\|\s*(K\d+\.\d+)\s*\|')
# A K-citation in a comment: `K3.9`.  The lookbehind keeps `AK3.9` and
# `xK3.9` out, so an identifier that merely ENDS in a row number is not
# read as a citation.
CITE = re.compile(r'(?<![A-Za-z0-9_])K(\d+)\.(\d+)')
# A file bigger than this is not a comment carrier.
MAX_BYTES = 4 * 1024 * 1024
# Directories that hold no citation.
SKIP_DIRS = frozenset(('.git', '__pycache__', '.cache'))


class KernelNotFound(Exception):
    """The spec's ownership kernel could not be read."""


def read(path):
    with io.open(path, encoding='utf-8', errors='replace') as fh:
        return fh.read()


def kernel_section(text):
    """Return the lines of the spec's ownership-kernel subsection.

    The subsection runs from its own heading to the next heading of the same
    or a higher level.  Returns None when no such heading exists.
    """
    lines = text.split('\n')
    start = None
    for heading in (KERNEL_HEADING_NO, KERNEL_HEADING_TITLE):
        start = next((i for i, ln in enumerate(lines) if heading.match(ln)),
                     None)
        if start is not None:
            break
    if start is None:
        return None
    level = len(lines[start]) - len(lines[start].lstrip('#'))
    end = len(lines)
    for i in range(start + 1, len(lines)):
        ln = lines[i]
        if ln.startswith('#'):
            lv = len(ln) - len(ln.lstrip('#'))
            if lv <= level:
                end = i
                break
    return lines[start:end]


def kernel_rows(section):
    """Return the set of K-rows the kernel section DEFINES.

    Two definition sites, and only two:
      * a kernel block's numbered clause -- `**K<n> --` opens the block and a
        top-level `N.` inside it is the row `K<n>.<N>`;
      * a consume-table row label -- `| K3.9 |` is a row.
    """
    rows = set()
    block = None
    for ln in section:
        m = KERNEL_BLOCK.match(ln)
        if m:
            block = int(m.group(1))
            continue
        if block is not None:
            c = CLAUSE.match(ln)
            if c:
                rows.add('K%d.%s' % (block, c.group(1)))
        r = TABLE_ROW.match(ln)
        if r:
            rows.add(r.group(1))
    return rows


def defined_rows(root='.'):
    """Return the K-rows the spec defines; raise KernelNotFound if it cannot."""
    path = os.path.join(root, SPEC)
    if not os.path.exists(path):
        raise KernelNotFound('no %s -- wrong root?' % SPEC)
    section = kernel_section(read(path))
    if section is None:
        raise KernelNotFound('%s has no ownership-kernel subsection' % SPEC)
    rows = kernel_rows(section)
    if not rows:
        raise KernelNotFound('%s defines no K-row in its kernel subsection'
                             % SPEC)
    return rows


def _text_files(root, top):
    """Yield the readable text files under `root/top`."""
    base_dir = os.path.join(root, top)
    if not os.path.isdir(base_dir):
        return
    for base, dirs, files in os.walk(base_dir):
        dirs[:] = sorted(d for d in dirs if d not in SKIP_DIRS)
        for f in sorted(files):
            p = os.path.join(base, f)
            try:
                if os.path.getsize(p) > MAX_BYTES:
                    continue
                with open(p, 'rb') as fh:
                    blob = fh.read()
            except OSError:
                continue
            if b'\0' in blob:
                continue  # a binary, not a comment carrier
            try:
                blob.decode('utf-8')
            except UnicodeDecodeError:
                continue
            yield p


def scan(root='.'):
    """Return the list of dangling K-citations under `root`."""
    rows = defined_rows(root)
    bad = []
    for top in ('src', 'tests'):
        for p in _text_files(root, top):
            rel = os.path.relpath(p, root)
            with io.open(p, encoding='utf-8', errors='replace') as fh:
                for i, ln in enumerate(fh, 1):
                    for m in CITE.finditer(ln):
                        k = 'K%s.%s' % (m.group(1), m.group(2))
                        if k in rows:
                            continue
                        bad.append('  %s:%d: %s resolves to no kernel row%s'
                                   % (rel, i, k, _hint(k, rows)))
    return bad


def _hint(k, rows):
    """Name the rows of the same family that DO exist, so the reader is not
    left with a bare 'no'."""
    fam = k.split('.')[0]
    same = sorted((r for r in rows if r.startswith(fam + '.')),
                  key=lambda r: int(r.split('.')[1]))
    if not same:
        return ''
    return ' (the kernel defines %s)' % _ranges(same)


def _ranges(tokens):
    """Compress K3.1, K3.2, ... K3.9, K3.11 into 'K3.1-K3.9, K3.11'."""
    out = []
    start = prev = None
    for t in tokens:
        num = int(t.split('.')[1])
        if start is None:
            start = prev = num
            continue
        if num == prev + 1:
            prev = num
            continue
        out.append((start, prev))
        start = prev = num
    if start is not None:
        out.append((start, prev))
    fam = tokens[0].split('.')[0]
    return ', '.join('%s.%d' % (fam, a) if a == b else '%s.%d-%s.%d' % (fam, a, fam, b)
                     for a, b in out)


def selftest():
    import tempfile
    with tempfile.TemporaryDirectory() as d:
        os.makedirs(os.path.join(d, 'docs'))
        os.makedirs(os.path.join(d, 'src'))
        os.makedirs(os.path.join(d, 'tests'))
        io.open(os.path.join(d, SPEC), 'w', encoding='utf-8').write(
            "# S\n\n"
            "#### 28.3.1 The ownership kernel (K1-K9)\n\n"
            "Stated in [Appendix F.1](#sec-ownership-kernel).\n\n"
            "## Appendix F: The ownership kernel\n\n"
            "### F.1 The ownership kernel (K1-K9)\n\n"
            "**K1 -- Value classification.** Every expression has one kind:\n\n"
            "1. **owned** -- the holder carries the obligation.\n"
            "2. **borrowed** -- no obligation.\n\n"
            "**K2 -- The source algebra.** Every borrow carries a source set:\n\n"
            "1. A source is one of the storage holders.\n"
            "2. A borrow's sources are its source set.\n\n"
            "**K3 -- Discharge and consumption.** The obligation is discharged at\n"
            "one of the consuming positions -- the rows of the consume table:\n\n"
            "| Row | Position | Spelling | Post-state |\n"
            "| --- | --- | --- | --- |\n"
            "| K3.9 | explicit disposal of an owned binding | the call | "
            "explicitly-disposed |\n\n"
            "13. **Marker economy.** A consume is spelled by the marker.\n"
            "14. **Affinity.** An undischarged value is disposed at scope end.\n"
            "15. **Ownership.** The obligation moves with the value.\n\n"
            "### F.2 The axiom register (A1-A15)\n\n"
            "1. **A1.** Nothing here is a kernel row.\n\n"
        )
        src = os.path.join(d, 'src/a.cpp')

        # (1) the kernel's rows are derived, and ONLY those.
        rows = defined_rows(d)
        assert rows == set(['K1.1', 'K1.2', 'K2.1', 'K2.2', 'K3.9',
                            'K3.13', 'K3.14', 'K3.15']), \
            'the derived row set is %s' % sorted(rows)

        # (2) a citation of a row that EXISTS is clean -- no false positive.
        io.open(src, 'w', encoding='utf-8').write(
            "// per K1.1 (owned) and K3.9 (explicit disposal)\n")
        assert scan(d) == [], scan(d)

        # (3) the DEFECT CLASS: K3.10, the row the v0.288 merge removed.
        io.open(src, 'w', encoding='utf-8').write(
            "// Explicit `x.Dispose()` (K3.10; the `x!.Dispose()` spelling too).\n")
        bad = scan(d)
        assert len(bad) == 1, bad
        assert 'K3.10' in bad[0] and 'src/a.cpp:1' in bad[0], bad
        assert 'K3.9' in bad[0], bad   # the hint names the row that exists

        # (4) the check reads tests/ as well as src/, and every extension.
        io.open(src, 'w', encoding='utf-8').write("// per K1.1\n")
        bzl = os.path.join(d, 'tests/case.bzl')
        io.open(bzl, 'w', encoding='utf-8').write("// per K3.10 (a row that is gone)\n")
        bad = scan(d)
        assert len(bad) == 1 and 'tests/case.bzl:1' in bad[0], bad

        # (5) an identifier that merely ENDS in a row number is not a
        # citation -- a checker that read those would drown in false
        # positives.
        io.open(bzl, 'w', encoding='utf-8').write("// see AK3.10 and xK3.10\n")
        assert scan(d) == [], scan(d)

        # (6) a spec with no kernel subsection FAILS CLOSED rather than
        # reporting every citation in the tree.
        io.open(os.path.join(d, SPEC), 'w', encoding='utf-8').write(
            "# S\n\n### 9.7 Records\n\n1. First item\n")
        try:
            defined_rows(d)
            raise AssertionError('a spec with no kernel subsection did not '
                                 'fail closed')
        except KernelNotFound:
            pass

    print('check_k_citations: self-test OK')


if __name__ == '__main__':
    if '--self-test' in sys.argv:
        selftest()
        sys.exit(0)
    try:
        bad = scan()
    except KernelNotFound as exc:
        print('check_k_citations: %s -- refusing to report (fail closed)'
              % exc + _ratchet_suffix(os.getcwd()))
        sys.exit(2)
    if bad:
        print('check_k_citations: %d dangling K-citation(s):' % len(bad)
              + _ratchet_suffix(os.getcwd()))
        print('\n'.join(bad[:40]))
        if len(bad) > 40:
            print('  ... and %d more' % (len(bad) - 40))
        sys.exit(1)
    print('check_k_citations: clean (every K-citation in src/ and tests/ '
          'names a row the ownership kernel defines)' + _ratchet_suffix(os.getcwd()))
