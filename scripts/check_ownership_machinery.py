#!/usr/bin/env python3
"""check_ownership_machinery.py - ratchet the OWNERSHIP MACHINERY of codegen.

WHY THIS EXISTS (#9543).  The uniform-ownership campaign (issue #9543) wants
to REPLACE codegen's ad-hoc ownership machinery with one uniform mechanism.
The campaign's inventory (the design note's §1.1/§1.6) found that the
"ownership" surface of `src/codegen` is not one thing but SEVEN countable
things, and that a design which deleted every predicate and every walker while
leaving the other five in place would have changed nothing a user could
observe.  The note's own recommendation (Q5) is to ratchet all of them.

Until now those numbers lived in PROSE - in a design note, with the measured
values beside them.  A number in prose is a number nobody re-measures, so it
tracks nothing: deleting a comment moves the "raw sites" number and deleting
code may not.  THAT is the defect this script fixes.  The counting is
incidental; the thing being fixed is that the rule was a paragraph.

THE SEVEN COUNTERS, and what each one is FOR.  Every number is measured over
`src/codegen/*.cpp`, `*.hpp` and `*.h` under THIS tree (rooted at
`__file__`, never at the cwd - see ROOT below).

  predicates               DISTINCT identifiers that decide ownership:
                           `is*Producer`, `is*Fresh*`, `is*Borrow*`,
                           `is*NonRetaining*`, `is*CallBounded*`, `is*Escap*`,
                           `is*Minting*`, `is*Forward*`, and
                           `collect*ReleaseEligible*`.  A predicate is the
                           unit of DECISION: it answers "does this value
                           carry a reference, and who owns it".  The more of
                           them there are, the more decisions are made in
                           many places - the campaign replaces them with one
                           uniform answer, so they may only go away.

  walkers                  DISTINCT `struct`/`class` names ending in
                           `EscapeWalker`, `SlotPolicy` or `Walk`.  A walker
                           is the unit of ANALYSIS: it walks a body to
                           decide who escapes.  Same argument.

  raw_sites                OCCURRENCES of `bz_string_retain`,
                           `bz_string_release`, `bz_closure_retain`,
                           `bz_closure_release`, `bz_box_retain`,
                           `bz_box_release` in `src/codegen/*.cpp`.  These are
                           the RUNTIME symbols the raw machinery calls.  They
                           are the direct interface to the runtime's
                           reference counting.

  wrapper_sites            OCCURRENCES of the six ownership wrappers'
                           CALLS - `emitStringRetain`, `emitStringRelease`,
                           `emitClosureRetain`, `emitClosureRelease`,
                           `emitBoxRetain`, `emitBoxRelease` - excluding the
                           wrappers' own DECLARATIONS.  This is the number
                           that tracks the machinery: the raw sites are
                           declared in a handful of places, but every one of
                           these is a decision to retain or release.

  disposal_rc_registrations  The `Disposal` rc-flag registration sites: a
                           `.stringRelease = true` (and the other sixteen rc
                           flags) that asks a scope-end or unwind release to
                           be emitted.  A second, independent way to request a
                           release, and the one the campaign has to migrate
                           too.

  eligible_sets            DISTINCT `*Eligible_` members - the per-scope
                           eligibility sets the collectors fill
                           (`stringReleaseEligible_`,
                           `closureReleaseEligible_`, ...).  They are the
                           machinery's STATE.

  legacy_guards            OCCURRENCES of `LegacyOwnership` - the guard the
                           campaign INSTALLS while it migrates a consumer
                           (design note §3.3, §4 step P0.4) and deletes when
                           that consumer is gone.  It is 0 today.

THE ONE RISE THAT IS ALLOWED, and why.  `legacy_guards` may RISE, but ONLY
together with a FALL in `wrapper_sites`.  The campaign's migration step P0.4
installs a `LegacyOwnership` guard in a consumer function BEFORE that consumer
is moved off the raw wrapper, so the guard count and the wrapper count move in
OPPOSITE directions for as long as the migration runs.  A guard that appears
with NO wrapper site removed is not the migration - it is a new mechanism
growing next to the old one, which is exactly what the ratchet exists to
stop.  Every other counter may only FALL or stay FLAT.

WHAT "FALL" MEANS HERE, and how it differs from the sibling ratchets.  The
sibling ratchets (`check_deprecated_jit_oracle.py`,
`check_localdecl_only_walkers.py`, `check_ambiguous_ran_false.py`) treat a
count BELOW its baseline as STALE HEADROOM and FAIL it, because for them the
baseline is an EXACT value.  Here a fall is the DESIRED direction and the
brief for this ratchet says so: a counter "may only FALL or stay FLAT", and a
fall prints the `--update` hint so the fall is banked.  So a fall is GREEN
with a NOTE, and only a RISE is RED.  The baseline is therefore a CEILING
here, not an exact value - which means an un-banked fall leaves headroom
that a later rise can use.  Bank it: `--update` rewrites the baseline with
the measured values, and it REFUSES to bank a rise (the repo's convention:
`--update` may lower a count, raising one takes a deliberate `--force` and a
reason in the commit body).

THE METHOD, and the two places this script departs from "strip the text and
grep it".  Comments are stripped before every count: a prose MENTION of a
predicate is not a predicate, and counting mentions would make the ratchet
fire on documentation - which trains readers to route around it.  The
comment-stripping algorithm is `strip_comments()` below, copied verbatim
from `scripts/check_localdecl_only_walkers.py` so the two ratchets cannot
drift in what "a comment" means.

  (1) STRING LITERALS ARE STRIPPED for SIX of the seven counters, and KEPT
      for `raw_sites`.  The brief for this ratchet asks for both to be
      stripped.  For six counters the difference is ZERO on today's tree
      (MEASURED: `predicates` 73 either way, `walkers` 11 either way,
      `wrapper_sites` 553 either way) - a predicate cannot be spelled inside a
      string literal in a way that changes a count.  For `raw_sites` the
      difference is EVERYTHING: all 37 real raw sites ARE string literals -
      they are the `declare("bz_string_release", ...)` calls that declare
      the runtime symbol - and stripping string contents would drive the
      counter to a permanent 0 and make it VACUOUS (a counter that can never
      be non-zero detects nothing).  The design note's own §1.1 agrees: "Of
      the 427 raw mentions only 37 are CODE: the `declare` string literals
      inside the six wrappers and a few direct declares".  So `raw_sites` is
      measured with string-literal CONTENTS PRESERVED, and the other six with
      them stripped.  This is stated here because a silent choice is one
      nobody can revisit (lane-contract item 13).

  (2) THE PREDICATE COUNT IS 73, NOT 81.  The design note's §1.4 heading
      says "The 81 predicate identifiers", and its own table says the second
      column counts mentions "comments included" - and the note itself bins
      nine of them as "X = not a predicate. A grep artefact" (for instance
      `isAsyncCallBoundedArg`, a comment fragment of the next name).  This
      ratchet counts the identifiers that survive comment-stripping, so the
      artefact mentions are not counted: 73.  The note's 81 is 72 counted
      predicates + those 9 artefacts, and it is itself one predicate
      SHORT: `isProvablyFreshImportedRecordFactoryMethod_` is a real
      ownership predicate whose name ends in `_`, and a grep that ends the
      name with `\b` cannot match it (the `\b` after the trailing `_` needs
      a word character, and the name has none).  So the true count is
      73 = 81 - 9 + 1, the note's comments-included census reads 82
      (MEASURED), and this ratchet's first version - which used the same
      trailing-`\b` - counted 72.  The other 9 are counted here as a FALL
      against the note's 81 would be, but the note's 81 is not a
      baseline this script can bank - it is a different MEASUREMENT, not a
      tree state.

THE COUNTS ON THIS TREE, and how they were obtained.  Every number below was
MEASURED, not quoted:

  predicates                73   (82 with comments included - see above)
  walkers                   11
  raw_sites                 37   (in `src/codegen/*.cpp`; 43 with the headers)
  wrapper_sites            547   (553 with the six wrapper DECLARATIONS
                                  included; the design note's §1.1 table
                                  totals 547, and its per-wrapper rows
                                  196/120/113/79/34/5 are reproduced exactly)
  disposal_rc_registrations 86   (design note §1.1: "Total 81", and every
                                  per-flag row of that table is reproduced -
                                  plus the two flags a `= true` grep misses:
                                  `dictEntryKeyReleaseDeferred` (4) and
                                  `dictEntryForReleaseInFlightKey` (1, assigned
                                  from an expression).  86 over 17 flags.)
  eligible_sets             26   (design note §1.6 item 1)
  legacy_guards              0

`wrapper_sites` is also reported, in `--list`, with the note's own census: the
547 call sites sit in 139 functions.  That census is INFORMATIONAL and is NOT
ratcheted: it is an attribution heuristic (the design note's own method), and
a rename or a signature change moves it without any machinery changing.

THE BASELINE IS A CEILING, and it is banked ON THE TREE THAT IS MEASURED.
`scripts/ownership_machinery.baseline` holds the seven counts, the names
behind the three distinct-identifier counters (so a RISE can NAME the
identifier that caused it), and the per-file counts behind `raw_sites` and
`wrapper_sites` (so a RISE can name the FILE that caused it).  It was
banked on the base commit this ratchet was written on.  ⚠ THE INTEGRATOR
RE-BANKS IT ON THE MERGED TREE AT GATE TIME: lanes in flight against this
base may have added machinery, and a baseline that names a tree which no
longer exists is a baseline measuring the wrong thing.  `--update` does the
re-banking and prints what it changed.

THE RAW-SITE ALLOWLIST is EMPTY on purpose: every raw retain/release mention
in `src/codegen/*.cpp` is counted today.  Adding a file to it is a DELIBERATE
EXEMPTION and the reason MUST name the design-note step that justifies it -
the checker REFUSES to run with an entry whose reason does not cite a step, so
an exemption can never be a silent one.

THE SELF-TEST lives in `scripts/check_ownership_machinery_test.py` and is
run by `--self-test`, which the gate runs BEFORE the ratchet itself: a
detector that has silently stopped detecting reports the same green as a
clean tree.  The test file is also runnable on its own
(`python3 scripts/check_ownership_machinery_test.py`).

Every verdict line names the TREE and the CHECKER that produced it
(`scripts/ratchet_identity.py`, #10334): this repository has ~70 worktrees
plus a main checkout that is deliberately STALE, and a stale checkout is a
SELF-CONSISTENT measurement - it prints a green, confident number about a
tree nobody was asking about.  `scripts/ratchet_sweep.sh` REDs a checker
that prints no identity at all.

Usage:  scripts/check_ownership_machinery.py [--strict] [--self-test]
                                               [--update [--force]] [--list]
"""
import argparse
import bisect
import collections
import pathlib
import re
import sys

# #10334: every verdict line names the TREE and the CHECKER that produced it.
# Fail-soft on purpose: a committed gate test may copy a checker into a
# synthetic tree WITHOUT its neighbours, so a hard import would turn that row
# red.  The fallback SAYS the identity is unknown rather than dropping it.
try:
    from ratchet_identity import suffix as _ratchet_suffix
except ImportError:
    def _ratchet_suffix(*_a, **_k):
        return (' [tree=unknown checker=unknown'
                ' (scripts/ratchet_identity.py is missing)]')

# ROOT is the tree THIS CHECKER LIVES IN - never the cwd.  A checker that
# roots at the cwd measures whatever directory it was started in, which is
# how a number about the wrong tree gets quoted as a number about this one.
ROOT = pathlib.Path(__file__).resolve().parent.parent
BASELINE = ROOT / 'scripts' / 'ownership_machinery.baseline'

# The scanned surface.  `.h` is included for completeness: there are none in
# src/codegen today, and a future one would otherwise be invisible.
SCAN_SUFFIXES = ('.cpp', '.hpp', '.h')
CODEGEN_DIR = 'src/codegen'

# ---------------------------------------------------------------------------
# THE SEVEN COUNTERS, in the order they are reported.
# ---------------------------------------------------------------------------
COUNTERS = ('predicates', 'walkers', 'raw_sites', 'wrapper_sites',
            'disposal_rc_registrations', 'eligible_sets', 'legacy_guards')

# A predicate: an identifier that DECIDES ownership.  Every group is
# non-capturing so `findall` returns the whole match (the name).
#
# THE TRAILING `_?` IS LOAD-BEARING.  A predicate whose name ends in `_` -
# `isProvablyFreshImportedRecordFactoryMethod_` is one - is a real predicate,
# and the closing `\b` alone cannot match it: a `\b` after the trailing `_`
# needs a WORD character on the other side, and the name has none.  The
# first version of this ratchet used `[A-Za-z]*\b`, so that predicate was
# invisible to the counter: a RISE in underscore-named predicates would have
# passed (MEASURED: 72 predicates before, 73 after - the one new name is
# `isProvablyFreshImportedRecordFactoryMethod_`).
RE_PREDICATE = re.compile(
    r'\b(?:is[A-Za-z]*(?:Producer|Fresh|Borrow|NonRetaining|CallBounded'
    r'|Escap|Minting|Forward)[A-Za-z]*_?'
    r'|collect[A-Za-z]*ReleaseEligible[A-Za-z]*_?)\b')

# A walker: a `struct`/`class` whose NAME says it walks or carries a slot
# policy.  `enum class` is excluded by the lookbehind: an `enum class` is a
# type fact, not an analysis.
RE_WALKER = re.compile(
    r'(?<!\benum\s)\b(?:struct|class)\s+([A-Za-z_][A-Za-z0-9_]*)')
RE_WALKER_NAME = re.compile(r'^[A-Za-z]*(?:EscapeWalker|SlotPolicy|Walk)\b')

# A raw runtime retain/release site.
RE_RAW = re.compile(r'\bbz_(?:string|closure|box)_(?:retain|release)\b')

# An ownership wrapper CALL.  The wrappers' own declarations are excluded by
# `_is_wrapper_definition` below: a declaration is not a decision.
RE_WRAPPER = re.compile(
    r'\bemit(?:String|Closure|Box)(?:Retain|Release)[A-Za-z]*\s*\(')

# What precedes the name in an out-of-class member definition: a return type
# starting at column 0, then one or more `Class::` qualifiers.  A call sits in a
# body, so it is indented.
RE_OUT_OF_CLASS_PREFIX = re.compile(
    r'[A-Za-z_][^=]*[\s*&](?:[A-Za-z_]\w*::)+$')

# The `Disposal` rc flags - the second way a release is requested.  The
# seventeen are the rc flags of the `Disposal` struct; the non-rc flags
# (subscription, collection, dict, task, ...) are not ownership machinery.
#
# The last TWO are the ones a `flag = true` grep misses: the design note's
# §1.1 table lists fifteen flags and 81 registrations, and its own text says
# "Two more string-release flags are missed by a `flag = true` grep:
# `dictEntryKeyReleaseDeferred` (4 registrations) and
# `dictEntryForReleaseInFlightKey` (1, assigned from an expression).  Real
# total 86 over 17 flags."  The first of the two is assigned `true` like the
# rest but was not in the list; the second is assigned from an EXPRESSION
# (`isStringKey && !forVarCapturedEscaping`), which no `= true` grep can see.
# Both are string releases, so a RISE in either was invisible to the
# ratchet.  MEASURED: 86 registrations over 17 flags.
DISPOSAL_RC_FLAGS = (
    'stringRelease', 'closureRelease', 'objectFnvalRelease',
    'recordStringFields', 'inlineArrayStringFields', 'choiceStringFields',
    'boxRelease', 'cellRelease', 'capturedCellContentRelease',
    'valueLikeChoiceStrRelease', 'recordClosureFields', 'objectStringRelease',
    'valueLikeChoiceClosureRelease', 'dictEntryValueRelease',
    'dictEntryKeyRelease',
    'dictEntryKeyReleaseDeferred', 'dictEntryForReleaseInFlightKey',
)
# A registration site: an ASSIGNMENT to the flag - `.stringRelease = true`,
# `.dictEntryForReleaseInFlightKey = isStringKey && !escaping` - whose
# right-hand side is not the literal `false` (a CLEARING, not a request for a
# release).  `(?<![=!<>])` and `(?!=)` keep a COMPARISON (`==`, `!=`, `>=`)
# from being read as an assignment: `d.stringRelease == true` asks nothing
# of the flag.
RE_DISPOSAL_FLAG = {f: re.compile(r'\.%s\s*(?<![=!<>])=(?!=)(?!\s*false\b)' % f)
                    for f in DISPOSAL_RC_FLAGS}

# An eligibility set member: the machinery's per-scope STATE.  The trailing
# underscore is what separates a set member (`stringReleaseEligible_`) from
# the collector predicate of the same name (`collectStringReleaseEligible`).
RE_ELIGIBLE = re.compile(r'\b[A-Za-z_][A-Za-z0-9_]*Eligible_[A-Za-z0-9_]*\b')

# The campaign's migration guard.
RE_LEGACY = re.compile(r'\bLegacyOwnership\b')

# ---------------------------------------------------------------------------
# THE RAW-SITE ALLOWLIST.  EMPTY on purpose.
#
# Each entry is a repo-relative path -> the design-note step that justifies
# the exemption.  A reason that does not cite a step is REFUSED (see
# `validate_allowlist`), so an exemption can never be a silent one: it
# always says, in the file itself, which step of issue #9543's design note
# it is exempting.
#
#   RAW_SITE_ALLOWLIST = {
#       'src/codegen/LlvmBackend_Foo.cpp': 'design note §4 step S3',
#   }
# ---------------------------------------------------------------------------
RAW_SITE_ALLOWLIST = {}

# The reason must cite a step: a section sign with a number, or the word
# "step" with a name/number.  Both spellings the design note uses.
RE_ALLOWLIST_REASON = re.compile(r'(?:§\s*\d|step\s+[A-Z]?\d)', re.IGNORECASE)


# ---------------------------------------------------------------------------
# TEXT TRANSFORMS
# ---------------------------------------------------------------------------

def strip_comments(text):
    """Blank out // and /* */ comments, preserving length and newlines.

    Copied VERBATIM from `scripts/check_localdecl_only_walkers.py` so the two
    ratchets cannot drift in what "a comment" means.  A prose MENTION of a
    predicate (or of `LocalDecl`) is not a predicate (or a handling arm);
    counting mentions would make the ratchet fire on documentation, which
    trains readers to route around it.  String literals are PRESERVED here -
    `strip_strings` is a separate, second step, and the two counters that
    need different answers apply them differently (see the module docstring).
    """
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c == '/' and i + 1 < n and text[i + 1] == '/':
            j = text.find('\n', i)
            j = n if j < 0 else j
            out.append(' ' * (j - i)); i = j
        elif c == '/' and i + 1 < n and text[i + 1] == '*':
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            out.append(''.join(ch if ch == '\n' else ' ' for ch in text[i:j]))
            i = j
        elif c in '"\'':
            q, j = c, i + 1
            while j < n and text[j] != q:
                j += 2 if text[j] == '\\' else 1
            j = min(j + 1, n)
            out.append(text[i:j]); i = j
        else:
            out.append(c); i += 1
    return ''.join(out)


def strip_strings(text):
    """Blank out string- and character-literal CONTENTS, keeping the frames.

    Same shape as `strip_comments`: length and newlines are preserved, so a
    position in the stripped text still names a line.  The quote characters
    themselves are blanked too, so a literal can never be read as code.
    """
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c in '"\'':
            q, j = c, i + 1
            while j < n and text[j] != q:
                j += 2 if text[j] == '\\' else 1
            j = min(j + 1, n)
            out.append(''.join(ch if ch == '\n' else ' ' for ch in text[i:j]))
            i = j
        else:
            out.append(c); i += 1
    return ''.join(out)


def code_text(text):
    """Comments AND string contents removed - the default for six counters."""
    return strip_strings(strip_comments(text))


def _is_wrapper_definition(text, match):
    """True when `match` is a wrapper's own DECLARATION or definition, not a
    call.

    A declaration reads `    void emitStringRelease(llvm::Value* s) {` - the
    name is preceded on its line by a return type and nothing else.  An
    out-of-class definition reads `void RefCounting::emitStringRelease(` -
    at column 0, a return type and then the class qualifier.  A call
    is preceded by an expression (`if (x) emitStringRelease(y);`,
    `return emitStringRelease(z);`), so the line prefix contains a bracket or
    a semicolon and the rule below rejects it.

    The six wrappers' declarations are excluded from `wrapper_sites`: a
    declaration is not a decision to retain or release, and counting it would
    make the counter depend on how the wrappers are spelled rather than on
    how often they are used.  MEASURED: excluding exactly these six
    reproduces the design note's §1.1 table (196/120/113/79/34/5 = 547).
    """
    line_start = text.rfind('\n', 0, match.start()) + 1
    prefix = text[line_start:match.start()]
    if '(' in prefix or ')' in prefix or ';' in prefix:
        return False
    if RE_OUT_OF_CLASS_PREFIX.match(prefix):
        return True
    return re.search(r'\bvoid\s+$', prefix) is not None


# ---------------------------------------------------------------------------
# THE INFORMATIONAL FUNCTION CENSUS (design note §1.1's own method).
#
# The note reports the 547 wrapper call sites as sitting "in 139 functions".
# Reproducing that number is the CROSS-CHECK that this script's 547 is the
# note's 547 and not merely a number that happens to be equal.  It is NOT
# ratcheted: it is an attribution heuristic, and a rename or a signature
# change moves it without any machinery changing.
#
# The attribution is the note's own: a line at COLUMN 0 that looks like a
# definition owns every line until the next such definition.
# ---------------------------------------------------------------------------
_DEF_RE = re.compile(
    r'^(?!\s)(?!//)(?!#)(?!namespace\b)(?!using\b)(?!typedef\b)(?!static_assert)'
    r'(.*?)\b((?:[A-Za-z_]\w*::)*)(~?[A-Za-z_]\w*)\s*\(')
_STRUCT_RE = re.compile(r'^\s*(?:struct|class)\s+([A-Za-z_]\w*)\b(?!.*;\s*$)')


def _enclosing_definitions(lines):
    """-> [enclosing name or None per line] (the design note's method)."""
    enc = [None] * len(lines)
    cur = None
    i = 0
    n = len(lines)
    while i < n:
        ln = lines[i]
        if (ln and not ln[0].isspace() and not ln.startswith('//')
                and not ln.startswith('#') and not ln.startswith('}')):
            ms = _STRUCT_RE.match(ln)
            m = _DEF_RE.match(ln)
            if ms and not ln.rstrip().endswith(';'):
                cur = 'struct ' + ms.group(1)
            elif m:
                # A header whose statement ends in `{` opens a body; one that
                # ends in `;` is only a declaration.
                j, txt = i, ''
                while j < n and j < i + 40:
                    txt += lines[j]
                    if '{' in lines[j] or ';' in lines[j]:
                        break
                    j += 1
                bi, si = txt.find('{'), txt.find(';')
                if bi != -1 and (si == -1 or bi < si):
                    cur = (m.group(2) or '') + m.group(3)
        enc[i] = cur
        i += 1
    return enc


def wrapper_function_census(root):
    """-> (functions with >=1 wrapper call, call sites) - INFORMATIONAL."""
    functions = set()
    sites = 0
    for _rel, path in scan_files(root):
        text = path.read_text(errors='replace')
        lines = text.split('\n')
        enc = _enclosing_definitions(lines)
        code = code_text(text)
        offsets, acc = [], 0
        for ln in lines:
            offsets.append(acc)
            acc += len(ln) + 1
        for m in RE_WRAPPER.finditer(code):
            if _is_wrapper_definition(code, m):
                continue
            sites += 1
            li = bisect.bisect_right(offsets, m.start()) - 1
            if 0 <= li < len(enc) and enc[li]:
                functions.add((enc[li], path.name))
    return len(functions), sites


# ---------------------------------------------------------------------------
# SCANNING
# ---------------------------------------------------------------------------

def scan_files(root):
    """-> [(repo-relative path, path)] for the scanned codegen files.

    Sorted by path so every measurement of the same tree is the same
    measurement, in the same order, on every machine.
    """
    d = root / CODEGEN_DIR
    out = []
    if not d.is_dir():
        return out
    for suf in SCAN_SUFFIXES:
        for p in d.glob('*' + suf):
            if p.is_file():
                out.append((p.relative_to(root).as_posix(), p))
    out.sort(key=lambda kv: kv[0])
    return out


def validate_allowlist(allowlist=None):
    """-> list of refusal messages (empty when the allowlist is well-formed).

    A raw-site exemption is a hole in a ratchet, so it has to say which step
    of the design note it is exempting.  An entry whose reason does not cite
    a step is REFUSED, loudly, rather than silently reducing the count.
    """
    if allowlist is None:
        allowlist = RAW_SITE_ALLOWLIST
    bad = []
    for path, reason in sorted(allowlist.items()):
        if not path.startswith(CODEGEN_DIR + '/'):
            bad.append('raw-site allowlist entry %r is not under %s/'
                       % (path, CODEGEN_DIR))
        if not reason or not RE_ALLOWLIST_REASON.search(str(reason)):
            bad.append(
                'raw-site allowlist entry %r has no design-note step in its '
                'reason (%r). An exemption from a ratchet must name the step '
                'of issue #9543\'s design note that justifies it (e.g. '
                '"design note §4 step S3").' % (path, reason))
    return bad


def measure(root, allowlist=None):
    """Measure every counter on `root`.

    -> (counts, names, per_file).  `counts` maps each of the seven counter
    names to an int; `names` maps the three distinct-identifier counters to
    {identifier: occurrences}; `per_file` maps 'raw_sites'/'wrapper_sites' to
    {repo-relative path: occurrences}.
    """
    if allowlist is None:
        allowlist = RAW_SITE_ALLOWLIST
    files = scan_files(root)
    if not files:
        # A checker that measured NOTHING reports zeros, and zeros are BELOW
        # every baseline - so a tree whose src/codegen has gone missing (or a
        # checker copied into a synthetic tree without its neighbours) would
        # read as "all the machinery was removed" and be GREEN.  That is the
        # vacuous pass this family keeps paying for, so refuse instead.
        sys.stderr.write(
            'check_ownership_machinery: no files to scan under %s/ - refusing '
            'to report zero counts. A tree with no machinery and a tree this '
            'checker cannot read are different trees, and only one of them '
            'is a pass.\n' % CODEGEN_DIR)
        raise SystemExit(2)
    preds = collections.Counter()
    walkers = collections.Counter()
    elig = collections.Counter()
    raw_files = collections.Counter()
    wrap_files = collections.Counter()
    disposal = 0
    legacy = 0
    for rel, path in files:
        try:
            raw = path.read_text(errors='replace')
        except OSError:
            continue
        code = code_text(raw)
        preds.update(RE_PREDICATE.findall(code))
        for name in RE_WALKER.findall(code):
            if RE_WALKER_NAME.match(name):
                walkers[name] += 1
        elig.update(RE_ELIGIBLE.findall(code))
        for flag in DISPOSAL_RC_FLAGS:
            disposal += len(RE_DISPOSAL_FLAG[flag].findall(code))
        legacy += len(RE_LEGACY.findall(code))
        # raw_sites: the .cpp files only, and with string-literal CONTENTS
        # PRESERVED - a `declare("bz_string_release", ...)` IS the raw site.
        if path.suffix == '.cpp' and rel not in allowlist:
            n = len(RE_RAW.findall(strip_comments(raw)))
            if n:
                raw_files[rel] = n
        # wrapper_sites: calls only, not the wrappers' own declarations.
        n = 0
        for m in RE_WRAPPER.finditer(code):
            if _is_wrapper_definition(code, m):
                continue
            n += 1
        if n:
            wrap_files[rel] = n
    counts = {
        'predicates': len(preds),
        'walkers': len(walkers),
        'raw_sites': sum(raw_files.values()),
        'wrapper_sites': sum(wrap_files.values()),
        'disposal_rc_registrations': disposal,
        'eligible_sets': len(elig),
        'legacy_guards': legacy,
    }
    names = {'predicates': dict(preds),
             'walkers': dict(walkers),
             'eligible_sets': dict(elig)}
    per_file = {'raw_sites': dict(raw_files),
                'wrapper_sites': dict(wrap_files)}
    return counts, names, per_file


# ---------------------------------------------------------------------------
# BASELINE
# ---------------------------------------------------------------------------
# The format is `key = value` for the seven counters, plus named sections for
# the things a RISE has to name:
#
#   [predicate_names]      identifier = occurrences
#   [walker_names]         identifier = occurrences
#   [eligible_set_names]   identifier = occurrences
#   [raw_site_files]       repo-relative path = occurrences
#   [wrapper_site_files]   repo-relative path = occurrences
#
# The names sections are what make a rise SPECIFIC: "predicates ROSE" is a
# fact, "predicates ROSE: isFreshValue is new" is a finding.

_SECTIONS = ('predicate_names', 'walker_names', 'eligible_set_names',
             'raw_site_files', 'wrapper_site_files')


def _parse_baseline(text, path='<baseline>'):
    """-> (counters, sections).  Raises SystemExit(2) on a malformed file."""
    counters = {}
    sections = {name: {} for name in _SECTIONS}
    current = None
    for raw_line in text.splitlines():
        s = raw_line.strip()
        if not s or s.startswith('#'):
            continue
        if s.startswith('<<<<<<<') or s.startswith('=======') \
                or s.startswith('>>>>>>>'):
            sys.stderr.write(
                '%s has unresolved merge conflict markers.\n'
                '  Resolve by taking EITHER side (the counts are re-measured,\n'
                '  so it does not matter which), then re-run with --update on\n'
                '  the merged tree.\n'
                '  Do NOT hand-merge the counts: --update measures the merged\n'
                '  tree, which is the only tree whose counts are correct.\n'
                % path)
            raise SystemExit(2)
        if s.startswith('[') and s.endswith(']'):
            current = s[1:-1].strip()
            if current not in sections:
                sys.stderr.write(
                    '%s has an unknown section [%s]; the known sections are '
                    '%s.\n' % (path, current, ', '.join(_SECTIONS)))
                raise SystemExit(2)
            continue
        if '=' not in s:
            sys.stderr.write('%s: cannot parse %r\n' % (path, s))
            raise SystemExit(2)
        k, _, v = s.partition('=')
        k, v = k.strip(), v.strip()
        try:
            value = int(v)
        except ValueError:
            sys.stderr.write('%s: cannot parse %r\n' % (path, s))
            raise SystemExit(2)
        if current is None:
            counters[k] = value
        else:
            sections[current][k] = value
    for key in COUNTERS:
        if key not in counters:
            sys.stderr.write('%s is missing %r.\n' % (path, key))
            raise SystemExit(2)
        if counters[key] < 0:
            sys.stderr.write('%s has a negative %s (%d).\n'
                             % (path, key, counters[key]))
            raise SystemExit(2)
    # The sections must agree with the counts they explain, or the rise
    # diagnostic would name a set that does not match the number.
    for section, counter in (('predicate_names', 'predicates'),
                             ('walker_names', 'walkers'),
                             ('eligible_set_names', 'eligible_sets')):
        if len(sections[section]) != counters[counter]:
            sys.stderr.write(
                '%s: section [%s] lists %d name(s) but %s is %d. Re-bank the '
                'baseline with --update.\n'
                % (path, section, len(sections[section]), counter,
                   counters[counter]))
            raise SystemExit(2)
    for section, counter in (('raw_site_files', 'raw_sites'),
                             ('wrapper_site_files', 'wrapper_sites')):
        total = sum(sections[section].values())
        if total != counters[counter]:
            sys.stderr.write(
                '%s: section [%s] totals %d but %s is %d. Re-bank the baseline '
                'with --update.\n' % (path, section, total, counter,
                                      counters[counter]))
            raise SystemExit(2)
    return counters, sections


def read_baseline(path=BASELINE):
    path = pathlib.Path(path)
    if not path.exists():
        sys.stderr.write('missing baseline: %s\n' % path)
        raise SystemExit(2)
    return _parse_baseline(path.read_text(), str(path))


def write_baseline(counts, names, per_file, path=BASELINE):
    """Write the baseline.  Only ever called from --update (or --force)."""
    lines = [
        '# ownership_machinery.baseline - the ratchet for the ownership',
        '# machinery of src/codegen (issue #9543, the uniform-ownership',
        '# campaign; the design note\'s §1.1/§1.6 inventory).',
        '#',
        '# Regenerate with scripts/check_ownership_machinery.py --update.',
        '# --update REFUSES to raise a count: landing a rise takes a',
        '# deliberate --force and a reason in the commit body.',
        '#',
        '# ⚠ THE BASELINE IS A CEILING, NOT AN EXACT VALUE.  A counter below',
        '# its baseline is GREEN here (a fall is the desired direction), and',
        '# the checker prints the --update hint so the fall is banked.  Only',
        '# a RISE is RED.',
        '#',
        '# ⚠ RE-BANK ON THE MERGED TREE.  These counts describe ONE tree.',
        '# Lanes in flight against the same base may have added machinery, so',
        '# the INTEGRATOR re-banks this file at gate time on the merged tree.',
        '# A baseline that names a tree which no longer exists measures the',
        '# wrong thing.',
        '#',
        '# predicates                distinct ownership-DECIDING identifiers',
        '# walkers                   distinct ownership-ANALYSIS types',
        '# raw_sites                 raw runtime retain/release mentions in',
        '#                           src/codegen/*.cpp (string literals kept:',
        '#                           a declare("bz_string_release", ...) IS',
        '#                           the raw site)',
        '# wrapper_sites             ownership-wrapper CALLS (the wrappers\'',
        '#                           own declarations excluded)',
        '# disposal_rc_registrations Disposal rc-flag registration sites',
        '# eligible_sets             distinct *Eligible_ state members',
        '# legacy_guards             LegacyOwnership guards (the campaign\'s',
        '#                           migration guard; may rise ONLY with a',
        '#                           fall in wrapper_sites)',
        '',
    ]
    for key in COUNTERS:
        lines.append('%s = %d' % (key, counts[key]))
    for section, counter in (('predicate_names', 'predicates'),
                             ('walker_names', 'walkers'),
                             ('eligible_set_names', 'eligible_sets')):
        lines.append('')
        lines.append('[%s]' % section)
        for name in sorted(names[counter]):
            lines.append('%s = %d' % (name, names[counter][name]))
    for section, counter in (('raw_site_files', 'raw_sites'),
                             ('wrapper_site_files', 'wrapper_sites')):
        lines.append('')
        lines.append('[%s]' % section)
        for rel in sorted(per_file[counter]):
            lines.append('%s = %d' % (rel, per_file[counter][rel]))
    lines.append('')
    path.write_text('\n'.join(lines))


# ---------------------------------------------------------------------------
# THE CHECK
# ---------------------------------------------------------------------------

def _new_names(base_names, tree_names):
    """-> sorted list of identifiers present in the tree but not the baseline."""
    return sorted(set(tree_names) - set(base_names))


def _file_deltas(base_files, tree_files):
    """-> sorted [(path, delta)] for every file whose count moved."""
    out = []
    for rel in sorted(set(base_files) | set(tree_files)):
        b = base_files.get(rel, 0)
        t = tree_files.get(rel, 0)
        if b != t:
            out.append((rel, t - b))
    return out


def check(root, baseline_path=BASELINE, allowlist=None):
    """-> (problems, notes, counts, base_counts, names, per_file).

    `problems` are the REDs - a RISE that is not allowed.  `notes` are the
    informational lines: a FALL that is not banked yet, and the one allowed
    rise (`legacy_guards` with a fall in `wrapper_sites`).
    """
    bad_allow = validate_allowlist(allowlist)
    if bad_allow:
        for msg in bad_allow:
            sys.stderr.write('check_ownership_machinery: %s\n' % msg)
        raise SystemExit(2)
    base, base_sections = read_baseline(baseline_path)
    counts, names, per_file = measure(root, allowlist=allowlist)
    problems = []
    notes = []
    wrapper_fell = counts['wrapper_sites'] < base['wrapper_sites']
    for key in COUNTERS:
        b = base[key]
        m = counts[key]
        if m > b:
            if key == 'legacy_guards' and wrapper_fell:
                # The ONE allowed rise: the campaign installs a guard while
                # it moves a consumer off the raw wrapper (design note §4
                # step P0.4), so the two counts move in opposite directions
                # for as long as the migration runs.
                notes.append(
                    '%s ROSE %d -> %d, which the campaign\'s migration allows '
                    'because wrapper_sites FELL %d -> %d in the same tree: a '
                    'LegacyOwnership guard is installed while a consumer is '
                    'moved off the raw wrapper (design note §4 step P0.4). '
                    'Bank both with --update.' % (
                        key, b, m, base['wrapper_sites'],
                        counts['wrapper_sites']))
                continue
            detail = _rise_detail(key, b, m, base_sections, names, per_file)
            problems.append('%s ROSE: baseline %d, tree has %d (+%d). %s'
                            % (key, b, m, m - b, detail))
        elif m < b:
            notes.append(
                '%s FELL %d -> %d and is not banked yet. Bank it with: '
                'python3 scripts/check_ownership_machinery.py --update'
                % (key, b, m))
    return problems, notes, counts, base, names, per_file


def update_baseline(root, baseline_path=BASELINE, force=False, allowlist=None):
    """Re-bank the baseline from the tree.  -> (rc, lines).

    rc 0 = banked, rc 1 = REFUSED because a count would RISE.

    The refusal is the repo's ratchet convention (`check_deprecated_jit_oracle.py`
    does the same): `--update` may lower a count, and raising one takes a
    deliberate `--force` plus a reason in the commit body.  The first baseline
    is bootstrapped - there is nothing to raise above.
    """
    counts, names, per_file = measure(root, allowlist=allowlist)
    lines = []
    if not pathlib.Path(baseline_path).exists():
        write_baseline(counts, names, per_file, pathlib.Path(baseline_path))
        return 0, ['created baseline: %s' % _counts_line(counts)]
    if not force:
        problems, _notes, _c, _b, _n, _p = check(root, baseline_path,
                                                 allowlist=allowlist)
        if problems:
            lines.append('REFUSES to raise a count:')
            lines.extend('  ' + m for m in problems)
            lines.append(
                '  A rise means the ownership machinery GREW. The campaign '
                '(#9543) replaces it with one uniform mechanism, so the '
                'counts may only go DOWN. If the rise is genuinely intended, '
                're-run with --force and say why in the commit.')
            return 1, lines
    write_baseline(counts, names, per_file, pathlib.Path(baseline_path))
    return 0, ['re-baselined: %s' % _counts_line(counts)]


def _rise_detail(key, b, m, base_sections, names, per_file):
    """The SPECIFIC part of a rise: what caused it."""
    if key in ('predicates', 'walkers', 'eligible_sets'):
        section, singular = {
            'predicates': ('predicate_names', 'predicate'),
            'walkers': ('walker_names', 'walker'),
            'eligible_sets': ('eligible_set_names', 'eligible set'),
        }[key]
        new = _new_names(base_sections[section], names[key])
        if new:
            return ('New %s: %s. Each one is a new DECISION about ownership; '
                    'the campaign replaces them with one uniform answer, so '
                    'they may only go away.' % (singular, ', '.join(new)))
        return ('No NEW name appears - a name that was already counted now '
                'appears in more places. The identity is unchanged but the '
                'machinery grew.')
    if key in ('raw_sites', 'wrapper_sites'):
        section = 'raw_site_files' if key == 'raw_sites' else 'wrapper_site_files'
        deltas = _file_deltas(base_sections[section], per_file[key])
        if deltas:
            return ('Per-file delta: %s.'
                    % '; '.join('%s %+d' % (rel, d) for rel, d in deltas))
        return 'No per-file count moved - check the allowlist.'
    if key == 'disposal_rc_registrations':
        return ('A new `Disposal` rc flag was registered: a scope-end or '
                'unwind release is now requested somewhere new. The '
                'campaign has to migrate those too.')
    if key == 'legacy_guards':
        return ('A LegacyOwnership guard appeared with NO wrapper site '
                'removed. A guard is installed while a consumer is moved '
                'off the raw wrapper (design note §4 step P0.4), so this '
                'is a new mechanism growing next to the old one.')
    return ''


# ---------------------------------------------------------------------------
# SELF-TEST
# ---------------------------------------------------------------------------

def self_test():
    """Run scripts/check_ownership_machinery_test.py and report PASS/FAIL."""
    import unittest
    here = pathlib.Path(__file__).resolve().parent
    if str(here) not in sys.path:
        sys.path.insert(0, str(here))
    try:
        import check_ownership_machinery_test as t
    except ImportError as exc:
        sys.stderr.write(
            'check_ownership_machinery: cannot import '
            'scripts/check_ownership_machinery_test.py (%s)\n' % exc)
        return 1
    loader = unittest.TestLoader()
    suite = loader.loadTestsFromModule(t)
    result = unittest.TextTestRunner(verbosity=2, stream=sys.stdout).run(suite)
    ok = result.wasSuccessful()
    print('check_ownership_machinery --self-test: ' + ('PASS' if ok else 'FAIL'))
    return 0 if ok else 1


# ---------------------------------------------------------------------------
# MAIN
# ---------------------------------------------------------------------------

def _counts_line(counts):
    return ' '.join('%s=%d' % (k, counts[k]) for k in COUNTERS)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--strict', action='store_true',
                    help='gate mode: a RISE is a failure')
    ap.add_argument('--self-test', action='store_true',
                    help='prove the detector still detects')
    ap.add_argument('--update', action='store_true',
                    help='re-baseline after the machinery shrank (refuses '
                         'to raise a count)')
    ap.add_argument('--force', action='store_true',
                    help='with --update, bank a rise anyway (deliberate)')
    ap.add_argument('--list', action='store_true',
                    help='list every predicate, walker, set and raw site')
    a = ap.parse_args()

    if a.self_test:
        return self_test()

    if a.list:
        counts, names, per_file = measure(ROOT)
        fns, sites = wrapper_function_census(ROOT)
        for key in COUNTERS:
            print('%s = %d' % (key, counts[key]))
        print('--- predicates (%d):' % len(names['predicates']))
        for name in sorted(names['predicates']):
            print('    %-56s %d' % (name, names['predicates'][name]))
        print('--- walkers (%d):' % len(names['walkers']))
        for name in sorted(names['walkers']):
            print('    %-56s %d' % (name, names['walkers'][name]))
        print('--- eligible sets (%d):' % len(names['eligible_sets']))
        for name in sorted(names['eligible_sets']):
            print('    %-56s %d' % (name, names['eligible_sets'][name]))
        print('--- raw sites, per file (%d):' % counts['raw_sites'])
        for rel in sorted(per_file['raw_sites']):
            print('    %-56s %d' % (rel, per_file['raw_sites'][rel]))
        print('--- wrapper call sites, per file (%d):' % counts['wrapper_sites'])
        for rel in sorted(per_file['wrapper_sites']):
            print('    %-56s %d' % (rel, per_file['wrapper_sites'][rel]))
        print('--- informational: %d wrapper call sites in %d functions '
              '(design note §1.1 method; not ratcheted)' % (sites, fns))
        return 0

    if a.update:
        rc, lines = update_baseline(ROOT, BASELINE, force=a.force)
        for line in lines:
            if line.startswith('REFUSES'):
                sys.stderr.write('check_ownership_machinery --update '
                                 + line + _ratchet_suffix(ROOT) + '\n')
            else:
                sys.stderr.write('check_ownership_machinery --update: '
                                 + line + '\n')
        return rc

    problems, notes, counts, _base, _names, _per_file = check(ROOT)
    for note in notes:
        print('check_ownership_machinery: NOTE: %s' % note)
    if problems:
        for i, m in enumerate(problems):
            sys.stderr.write('check_ownership_machinery: ' + m
                             + (_ratchet_suffix(ROOT) if i == 0 else '') + '\n')
        sys.stderr.write(
            'The ownership machinery of src/codegen may only go DOWN: every '
            'one of these counts is a decision to retain, release or escape, '
            'and the campaign (#9543) replaces them with one uniform '
            'mechanism. A count that FELL is the desired direction - bank it '
            'with --update.\n')
        return 1 if a.strict else 0
    print('check_ownership_machinery: OK (%s)' % _counts_line(counts)
          + _ratchet_suffix(ROOT))
    return 0


if __name__ == '__main__':
    sys.exit(main())
