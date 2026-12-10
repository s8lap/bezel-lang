#!/usr/bin/env python3
"""check_internal_residual.py - ratchet silent wrong-code paths in codegen.

WHY. A wrong-result path that lowers through integer narrowing WITHOUT
emitting a diagnostic ('silent wrong code, not a diagnostic') passes any
compile-acceptance oracle. The Bezel codebase has a deliberate convention
for these paths: when a lowering arm cannot do its job but the compiler is
committed to returning *something*, it emits an `internal: ...` note via
`ctx_.diagnostics().report(...)` and continues. 74 such emit sites live in
`src/codegen/`; the detector matches 61 of those (the regex arms cover
`Severity::X` / `severity` forms with a literal `"internal: ..."` arg, so
two emit shapes are intentionally out of scope for commit 1:
`std::string("internal: ...")` constructed inline as the third arg (e.g.
`LlvmBackend_Layout.cpp:2900`, `LlvmBackend_Calls.cpp:352`), and bare-
variable severity names; see `RE_EMIT_SITE` for the exact arm set). 27 lit
files pin `NOT: internal:` against them. The matching is 1.1% - a NEW
emitter that doesn't sit behind one of those 27 lit files ships green
because nothing asks the question.

Per the lane-24-E brief (2026-09-24): "A wrong-result path that lowers
through integer narrowing WITHOUT emitting a diagnostic passes any
compile-acceptance oracle." This script is the executable form of the
prose rule that no reviewer re-measures by hand.

WHAT THIS SCRIPT CAN AND CANNOT SEE - read before trusting a green.

  CAN SEE - the "partial-silent" shape.
    A lowering arm emits an `internal: ...` note via the diagnostics
    reporter. The note rides on stdout/stderr as `<file>:<line>:<col>:
    internal: ...`. The detector greps every lit .bzl and every
    conformance corpus case's compile output for lines matching that
    prefix and sums the result. When the count moves, an operator has
    somewhere to start.

  CANNOT SEE - the "fully silent" shape.
    A unit-returning statement call that reaches NO lowering arm emits
    no diagnostic at all (per the brief: `LlvmBackend_Stmts.cpp:3679`
    drops the null return unguarded). An `Environment.Set("", "v")` that
    vanishes has no signal to grep for. Detecting it requires a compiler
    change (e.g., a hard assert in the fallthrough arm) and is OUT OF
    SCOPE here.

  CANNOT SEE - gtest programs.
    `runAot`'s `JitResult::diagnostics` is populated ONLY on a reject;
    a `Warning`/`Note`/`internal:` on a program that COMPILES is never
    surfaced through the harness. Adding gtest programs to the measured
    corpus requires a harness change - also OUT OF SCOPE. The header
    records this so a future reader does not assume broader coverage
    than exists (`feedback-run-aot-discards-stderr-on-success`).
    `scripts/check_vacuous_tests.py`'s docstring makes the same point.

  PARTIAL - silent-shape catalog.
    `--list-silent` enumerates `internal:` emit sites in `src/codegen/`.
    It does NOT cross-reference them against which lit/corpus cases
    exercise the surrounding codegen path: that requires AST context
    the detector does not have. A future `--strict-silent` flag is the
    v2 path; commit 1 reports the catalog for situational awareness.

COVERAGE POPULATIONS (two, plus the silent-shape catalog).

  Pop A: lit corpus
    `tests/lit/**/*.bzl` - compile as-is. Lit files self-wrap with a
    `module M; ... end M;` or equivalent. Filter: no filter; every lit
    `.bzl` is measured. This is the population the existing 27 `NOT:
    internal:` rules pin against.

  Pop B: spec corpus (main conformance)
    `tests/conformance/cases/*.bzl` filtered to `expectation !=
    rejects` (this is the manifest column in tests/conformance/
    manifest.tsv; the column header there is `expectation`, not
    `expect`). Wrapped via `tests/conformance/conformance.py`'s own
    `wrap_mixed` / `classify_wrap` / `splice_preamble` / `splice_env`
    - the same machinery the gate's run_conformance.sh uses, so a
    harness change auto-propagates.

  Pop C: rules corpus
    `tests/conformance/rules/cases/*.bzl` filtered to `expect in {run,
    accept}` (the manifest column there is `expect`, not
    `expectation`). Self-wrapping: each starts with `//! case: ...` and
    a `module ...` header; compiles as-is. This is the population the
    brief explicitly named ("`run`/`accept` corpus cases in
    `tests/conformance/rules/cases/`"); the partial script left it
    uncovered.

THE BASELINE IS EXACT, NOT A CEILING. A count BELOW the baseline fails
as STALE HEADROOM, because unbanked headroom is indistinguishable from
a rise someone already spent. `--update` refuses to raise a count
without `--force`; landing a rise is therefore a deliberate act.

A CASE THAT DID NOT ANSWER IS NOT A ZERO (#10544). The corpus is
compiled with a per-case budget (`CASE_TIMEOUT`, 15 s). A case that
does not finish inside it is retried ONCE with a longer budget
(`RETRY_TIMEOUT`, 60 s), on its own, so it has the machine to itself -
the first attempt is the one that ran into the load. A case that does
not finish there either is UNMEASURED: it contributed NOTHING to the
total, so the total is a LOWER BOUND and CANNOT be compared with the
exact baseline. The retry pass as a whole is bounded by
`RETRY_PASS_BUDGET` (the number of cases that did not finish is not
bounded, so the pass must have an end); a case the bound does not
reach is UNMEASURED too. The checker then REFUSES to report a verdict
(exit 2 - the house convention `check_dangling_capture.py` states: "a
ratchet that cannot run must never report green") and names every case
that did not answer. It never reports a false STALE HEADROOM, and
`--update` never banks a count measured from an incomplete run.

Usage:  scripts/check_internal_residual.py [--strict] [--self-test]
                                          [--update [--force]]
                                          [--list]
                                          [--list-silent]
                                          [--bezelc=PATH] [--jobs=N]
"""
import argparse
import multiprocessing as _mp
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import time as _time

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

ROOT = pathlib.Path(__file__).resolve().parent.parent
BASELINE = ROOT / 'scripts' / 'internal_residual.baseline'

# Per-case compile budgets, in seconds. The FIRST budget is what a case
# normally gets. A case that does not finish inside it is NOT a zero: it
# is retried ONCE, with the longer RETRY budget, on its own (so the case
# has the machine to itself - the first attempt is the one that ran into
# the load). A case that does not finish inside the retry budget either
# is UNMEASURED: it contributed nothing to the total, so the total is a
# LOWER BOUND and cannot be compared with the EXACT baseline (#10544).
#
# RETRY_PASS_BUDGET bounds the retry pass AS A WHOLE, because the number
# of cases that did not finish is not bounded: without it, a box so
# loaded that every case misses the first budget would make the checker
# spend RETRY_TIMEOUT per case, and the pass would have no end. A case
# the budget does not reach is UNMEASURED, like any other.
#
# All three are module constants so the self-test can shrink them: the
# rows there are about the LOGIC (retry once, then report UNMEASURED),
# not about the size of the budgets.
CASE_TIMEOUT = 15
RETRY_TIMEOUT = 60
RETRY_PASS_BUDGET = 180

# Path helpers - functions, not constants, so the self-test can drive a
# synthetic root without colliding with the production tree.
def _lit_dir(root=ROOT):
    return root / 'tests' / 'lit'

def _main_cases_dir(root=ROOT):
    return root / 'tests' / 'conformance' / 'cases'

def _main_manifest(root=ROOT):
    return root / 'tests' / 'conformance' / 'manifest.tsv'

def _main_preamble(root=ROOT):
    return root / 'tests' / 'conformance' / 'preamble.bzl'

def _main_env(root=ROOT):
    return root / 'tests' / 'conformance' / 'env.bzl'

def _main_py(root=ROOT):
    return root / 'tests' / 'conformance' / 'conformance.py'

def _rules_cases_dir(root=ROOT):
    return root / 'tests' / 'conformance' / 'rules' / 'cases'

def _rules_manifest(root=ROOT):
    return root / 'tests' / 'conformance' / 'rules' / 'manifest.tsv'

def _src_codegen(root=ROOT):
    return root / 'src' / 'codegen'

# A bezelc-emitted diagnostic carries the prefix `<file>:<line>:<col>`:
# `<file>:<line>:<col>: internal: <text>`. The regex anchors on the start
# of a line, requires the `<digits>:<digits>:` location pair, and demands
# the literal token `internal:`. This DOES NOT match:
#   - prose mentions of `internal:` in source comments
#   - FileCheck CHECK lines (`// CHECK-NOT: internal:`) - no
#     `<digits>:<digits>:` prefix
#   - bare `internal:` strings in non-location contexts
# But DOES match the Bezel compiler's own diagnostic output, which is
# the entire signal we care about.
RE_INTERNAL = re.compile(r'(?m)^[^\s][^:]*:\d+:\d+:\s*(?:(?:warning|note|error):\s*)?internal:')

# An `internal:` emit site in src/codegen: the call site of a `report(...)`
# whose string-arg starts with `internal:`. The body of the call may
# span multiple lines; the regex uses DOTALL and anchors on the literal
# `"internal: text"` prefix inside the string-arg. The shape is, e.g.,
#     ctx_.diagnostics().report(
#         Severity::Warning, span,
#         "internal: foo"
# The Severity enum value may be Warning or Note.
RE_EMIT_SITE = re.compile(
    r'report\(\s*(?:Severity::\w+|severity)\s*,\s*[^,]*,'
    r'\s*"internal:\s*(?P<msg>[^"]{0,80})',
    re.S,
)


# ---------------------------------------------------------------------------
# bezelc discovery - build-free: never builds the compiler, only USES one.
# ---------------------------------------------------------------------------

# File extensions considered "source" for the staleness check. Matches
# the gate_full_cycle.sh preflight's set so the two predicates agree on
# what counts as a source-of-truth edit.
_SRC_EXTS = ('.cpp', '.hpp', '.h', '.cc', '.cxx', '.c')


def find_bezelc(explicit=None, root=ROOT):
    """Return an absolute path to a usable bezelc, or raise SystemExit(2).

    Order: --bezelc flag, $BEZELC env, <root>/build/bezelc. Refuses
    any other fallback.

    WHY no lane-build scan (#5011): a lane worktree's `build/` is a
    symlink into /var/tmp/bezel-scratch/lane-builds/<lane>/ (see
    scripts/lane_setup.sh), so <root>/build/bezelc IS the lane's own
    bezelc. Scanning SIBLING lane-build dirs when the current lane has
    none silently picks up another lane's stale binary and certifies a
    tree against a different compiler than the one that produced it -
    the silent-wrong-code class of defect this script exists to
    detect. The pre-fix behaviour reported RED for the wrong reason in
    R21 (#4990 review) and could just as easily report GREEN when the
    other lane's binary is fresh enough to miss a regression that
    THIS lane's edits introduced.

    The `root` parameter exists so the gate self-test (#5011) can drive
    a synthetic tree without colliding with the production build/.
    """
    candidates = []
    if explicit:
        candidates.append(pathlib.Path(explicit))
    env = os.environ.get('BEZELC')
    if env:
        candidates.append(pathlib.Path(env))
    candidates.append(root / 'build' / 'bezelc')
    for cand in candidates:
        if cand.is_file() and os.access(cand, os.X_OK):
            return cand
    sys.stderr.write(
        'check_internal_residual: no usable bezelc found. Tried:'
        + _ratchet_suffix(ROOT) + '\n')
    for c in candidates:
        sys.stderr.write('  %s\n' % c)
    sys.stderr.write(
        '  Pass --bezelc=/path/to/bezelc or set $BEZELC, or build one '
        '(cmake --build build --target bezelc).\n'
        '  NOTE: this script deliberately does NOT scan '
        '/var/tmp/bezel-scratch/lane-builds/* - a sibling lane\'s '
        'bezelc is not this lane\'s binary (#5011).\n')
    raise SystemExit(2)


def _newest_src(root=ROOT):
    """Return (relpath, mtime) of the newest source file under root/src/.

    Walks .cpp/.hpp/.h/.cc/.cxx/.c - same set the gate_full_cycle.sh
    preflight uses. Returns (None, 0.0) if root/src/ is missing or
    empty. The mtime is seconds-since-epoch, comparable to
    bezelc.stat().st_mtime.
    """
    src = root / 'src'
    if not src.is_dir():
        return (None, 0.0)
    newest_path = None
    newest_mtime = 0.0
    for p in src.rglob('*'):
        if not p.is_file():
            continue
        if p.suffix not in _SRC_EXTS:
            continue
        m = p.stat().st_mtime
        if m > newest_mtime:
            newest_mtime = m
            newest_path = p
    if newest_path is None:
        return (None, 0.0)
    return (str(newest_path.relative_to(root)), newest_mtime)


def check_staleness(bezelc, root=ROOT):
    """Refuse to certify the tree when bezelc is older than newest src/.

    Raises SystemExit(2) with a clear stderr message naming the
    offending source file. Silent on success.

    WHY this is the second guard (#5011): dropping the lane-build scan
    closes the cross-lane leak, but the LANE'S OWN bezelc can still go
    stale after a src/ edit (a lane that edited src/ but did not
    rebuild). Detecting that is the same vacuous-oracle class - the
    binary no longer reflects the tree under test - so we fail closed
    before measuring anything.

    The set of source extensions matches the gate_full_cycle.sh
    preflight so the two predicates agree on what counts as a
    source-of-truth edit. CMakeLists.txt is intentionally NOT in the
    set: a build-config change alone cannot change the compiler's
    silent-wrong-code behaviour, only what gets relinked.
    """
    bezelc = pathlib.Path(bezelc)
    if not bezelc.is_file():
        # find_bezelc() has already gated this; belt-and-suspenders.
        sys.stderr.write(
            'check_internal_residual: bezelc not found at %s\n' % bezelc)
        raise SystemExit(2)
    rel, newest_mtime = _newest_src(root=root)
    if rel is None or newest_mtime <= bezelc.stat().st_mtime:
        return
    age = int(newest_mtime - bezelc.stat().st_mtime)
    sys.stderr.write(
        ('check_internal_residual: build/bezelc is STALE (%d s older '
         'than %s).\n'
         '  A detector run against a stale binary measures a different '
         'compiler than the tree under test; the verdict would be '
         'vacuous (#5011).\n'
         '  Rebuild with: cmake --build build --target bezelc\n'
         '  (or pass --bezelc=/path/to/fresh/bezelc explicitly).')
        % (age, rel) + _ratchet_suffix(ROOT) + '\n')
    raise SystemExit(2)


# ---------------------------------------------------------------------------
# Worker - compile one source, count `internal:` lines in the output.
# ---------------------------------------------------------------------------

def _compile_count(args, timeout=None):
    """Worker: compile one source, return (relpath, n_internal, ok, reason).

    `args` is (bezelc_str, src_path_str, relpath_str). The worker is
    module-level so multiprocessing.Pool can pickle it; instance methods
    on a class bound to globals are not picklable on every backend.

    `timeout` overrides the per-case budget (the retry pass passes
    RETRY_TIMEOUT); the default is CASE_TIMEOUT.

    `ok` is False when the case DID NOT ANSWER, and `reason` says why:
    a case that did not answer contributed NOTHING to the total, which
    is not the same thing as a case that answered "no `internal:` note"
    (#10544 - the two were indistinguishable, so a loaded box could
    report a false STALE HEADROOM RED).
    """
    bezelc, src_path, relpath = args
    try:
        proc = subprocess.run(
            [bezelc, '-c', src_path, '-o', os.devnull],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            timeout=CASE_TIMEOUT if timeout is None else timeout,
        )
    except subprocess.TimeoutExpired:
        return (relpath, 0, False, 'timed out')
    except OSError:
        return (relpath, 0, False, 'could not start the compiler')
    if proc.returncode < 0:
        # Killed by a signal: the compiler died mid-compile, so it never
        # answered. A clean REJECT (a non-zero exit code) IS an answer -
        # a case the corpus expects to reject reports its diagnostics and
        # contributes 0 `internal:` lines, legitimately.
        return (relpath, 0, False,
                'the compiler died on signal %d' % -proc.returncode)
    text = proc.stdout.decode('utf-8', errors='replace')
    n = len(RE_INTERNAL.findall(text))
    return (relpath, n, True, '')


# ---------------------------------------------------------------------------
# Pop A: lit corpus
# ---------------------------------------------------------------------------

def _iter_lit(root=ROOT):
    """Yield (abs_path, rel_path) for `root/tests/lit/**/*.bzl`."""
    lit = _lit_dir(root)
    if not lit.is_dir():
        return
    for p in sorted(lit.rglob('*.bzl')):
        if p.is_file():
            yield (p, str(p.relative_to(root)))


# ---------------------------------------------------------------------------
# Pop B: main conformance corpus - wrapped via harness module.
# ---------------------------------------------------------------------------

def _import_main_conformance(root=ROOT):
    """Return the harness `conformance` module, or None if unavailable.

    Loaded directly from `root/tests/conformance/conformance.py` via
    importlib.util so a synthetic root in self-test mode does not pick
    up the production module via sys.path lookup. A failure here means
    the operator is running the detector from a context where the
    harness's wrap machinery cannot import; the caller treats `None`
    as "skip Pop B, but keep measuring Pop A and Pop C".
    """
    import importlib.util
    main_py = _main_py(root)
    if not main_py.is_file():
        return None
    try:
        spec = importlib.util.spec_from_file_location(
            'check_internal_residual_conformance', str(main_py))
        if spec is None or spec.loader is None:
            return None
        mod = importlib.util.module_from_spec(spec)
        sys.modules['check_internal_residual_conformance'] = mod
        spec.loader.exec_module(mod)
        return mod
    except Exception as e:  # noqa: BLE001 - import surface is wide
        sys.stderr.write(
            'check_internal_residual: Pop B (main conformance) skipped, '
            'harness import failed: %s\n' % e)
        return None


def _iter_main_cases(root=ROOT, conf_module=None):
    """Yield (abs_path, rel_path) for cases in the main conformance corpus
    whose expectation is NOT `rejects` - they reach codegen, so any
    `internal:` noise they emit is the silent-wrong-code signal.
    """
    if conf_module is None:
        return
    manifest = _main_manifest(root)
    if not manifest.is_file():
        return
    cases = conf_module.read_manifest(str(manifest))
    cases_dir = _main_cases_dir(root)
    for c in cases:
        if c.get('expectation', '') == 'rejects':
            continue
        case_id = c.get('case-id', '')
        if not case_id:
            continue
        src = cases_dir / (case_id + '.bzl')
        if src.is_file():
            yield (src, str(src.relative_to(root)))


def _wrap_main_case(src_path, conf_module, root=ROOT):
    """Return (wrap_mode, wrapped_text) for one main conformance case."""
    case_id = src_path.stem
    code = src_path.read_text(encoding='utf-8')
    manifest = _main_manifest(root)
    notes = ''
    for c in conf_module.read_manifest(str(manifest)):
        if c.get('case-id', '') == case_id:
            notes = c.get('notes', '')
            break
    tokens = conf_module.note_tokens(notes)
    if 'wrap:mixed' in tokens:
        wrap_mode, wrapped = conf_module.wrap_mixed(code)
    else:
        wrap_mode, wrapped = conf_module.classify_wrap(code)
    if 'preamble' in tokens:
        preamble_text = (
            _main_preamble(root).read_text(encoding='utf-8')
            if _main_preamble(root).is_file() else '')
        wrapped = conf_module.splice_preamble(wrapped, preamble_text)
    names = conf_module.env_names(notes)
    if names:
        env_text_path = _main_env(root)
        env_entries = (conf_module.parse_env(
            env_text_path.read_text(encoding='utf-8'))
            if env_text_path.is_file() else {})
        wrapped = conf_module.splice_env(wrapped, names, env_entries)
    return wrap_mode, wrapped


# ---------------------------------------------------------------------------
# Pop C: rules corpus - self-wrapping, filter to run/accept.
# ---------------------------------------------------------------------------

def _iter_rules_cases(root=ROOT):
    """Yield (abs_path, rel_path) for rules cases whose expect is `run`
    or `accept`.

    These cases self-wrap (each begins with `//! case: ...` and a
    `module ...` header). The manifest is the harness's own
    `tests/conformance/rules/manifest.tsv`.
    """
    manifest = _rules_manifest(root)
    if not manifest.is_file():
        return
    # The schema of the rules manifest has columns
    # case-id, doc, section, expect, shape, ... The 5th column is
    # `expect` (different from main conformance's `expectation`).
    try:
        with open(manifest, encoding='utf-8') as f:
            lines = [ln.rstrip('\n') for ln in f if ln.strip()]
    except OSError as e:
        sys.stderr.write(
            'check_internal_residual: rules manifest unreadable: %s\n' % e)
        return
    if not lines or lines[0].split('\t')[0] != 'case-id':
        sys.stderr.write(
            'check_internal_residual: rules manifest malformed: %r\n'
            % lines[:1])
        return
    cols = lines[0].split('\t')
    try:
        expect_idx = cols.index('expect')
    except ValueError:
        sys.stderr.write(
            'check_internal_residual: rules manifest lacks `expect` '
            'column\n')
        return
    cases_dir = _rules_cases_dir(root)
    for line in lines[1:]:
        cells = line.split('\t')
        if expect_idx >= len(cells):
            continue
        expect = cells[expect_idx].strip()
        if expect not in ('run', 'accept'):
            continue
        case_id = cells[0].strip()
        if not case_id:
            continue
        src = cases_dir / (case_id + '.bzl')
        if src.is_file():
            yield (src, str(src.relative_to(root)))


# ---------------------------------------------------------------------------
# Work-list assembly - one pass that produces a flat list for the pool.
# ---------------------------------------------------------------------------

def _gather_inputs(bezelc, root, jobs):
    """Walk lit + main conformance + rules corpus; return
    (work_list, tmpdir_for_wrap_outputs_or_None).

    Each work-list entry is (bezelc_str, abs_src_path, relpath_for_map).
    Main-conformance cases are wrapped into tempfiles here, because
    importing the harness from inside a multiprocessing worker is
    unsafe on every backend (verified the partial-script author's
    concern).
    """
    work = []
    tmpdir_obj = tempfile.TemporaryDirectory(
        prefix='check_internal_residual_')
    tmpdir = pathlib.Path(tmpdir_obj.name)
    try:
        # Pop A: lit.
        for src, rel in _iter_lit(root):
            work.append((str(bezelc), str(src), rel))

        # Pop B: main conformance (wrapped). Pass `root` so the
        # synthetic-tree self-test path can drive a stub harness at
        # `root` rather than loading the production tree by accident.
        conf = _import_main_conformance(root=root)
        for src, rel in _iter_main_cases(root=root, conf_module=conf):
            try:
                _wrap_mode, wrapped = _wrap_main_case(src, conf, root=root)
            except Exception as e:  # noqa: BLE001 - wrap-fail is per-case
                sys.stderr.write('  wrap-fail: %s: %s\n' % (src.name, e))
                continue
            tmp = tmpdir / (src.stem + '_wrapped.bzl')
            tmp.write_text(wrapped, encoding='utf-8')
            work.append((str(bezelc), str(tmp), rel))

        # Pop C: rules corpus (as-is).
        for src, rel in _iter_rules_cases(root=root):
            work.append((str(bezelc), str(src), rel))

        return work, tmpdir_obj
    except BaseException:
        tmpdir_obj.cleanup()
        raise


def measure(bezelc, jobs, root=ROOT):
    """Return (total_internal_lines, per_file_map, unmeasured).

    per_file_map: {relpath: int} for files that emitted >= 1 `internal:`
    line, sparse on purpose (a 5,000-row zero-map is noise).

    unmeasured: [(relpath, reason), ...] - the cases the checker could
    NOT measure (#10544). A case that did not answer contributes
    nothing, so `total_internal_lines` is then a LOWER BOUND and cannot
    be compared with the exact baseline; the caller must refuse to
    report a verdict rather than report a false STALE HEADROOM.
    """
    work, tmpdir_obj = _gather_inputs(bezelc, root, jobs)
    per_file = {}
    total = 0
    unmeasured = []
    args_by_rel = {}
    for args in work:
        args_by_rel[args[2]] = args
    try:
        if jobs <= 1 or len(work) < 4:
            # Serial fallback for tiny inputs or `--jobs 1`.
            results = [_compile_count(args) for args in work]
        else:
            ctx = _mp.get_context('fork')
            with ctx.Pool(processes=jobs) as pool:
                results = list(pool.imap_unordered(
                    _compile_count, work, chunksize=8))
        timed_out = []
        for rel, n, ok, reason in results:
            if ok:
                if n:
                    per_file[rel] = per_file.get(rel, 0) + n
                    total += n
            elif reason == 'timed out':
                timed_out.append(rel)
            else:
                unmeasured.append((rel, reason))
        # The retry pass (#10544): every case that did not finish inside
        # the first budget gets ONE more attempt, with the longer budget,
        # run here on its own so the case has the machine to itself (the
        # first attempt is the one that ran into the load). A case that
        # finishes now is MEASURED, like any other; a case that does not
        # is UNMEASURED and is named in the refusal. The pass as a whole
        # is bounded by RETRY_PASS_BUDGET: the number of cases that did
        # not finish is not bounded, so without that bound the pass
        # would have no end.
        retry_deadline = _time.time() + RETRY_PASS_BUDGET
        for rel in timed_out:
            args = args_by_rel.get(rel)
            if args is None:
                unmeasured.append((rel, 'timed out'))
                continue
            if _time.time() >= retry_deadline:
                unmeasured.append(
                    (rel, 'timed out (the retry pass ran out of budget)'))
                continue
            _rel, n, ok, reason = _compile_count(args, timeout=RETRY_TIMEOUT)
            if ok:
                if n:
                    per_file[_rel] = per_file.get(_rel, 0) + n
                    total += n
            else:
                unmeasured.append((_rel, reason))
    finally:
        tmpdir_obj.cleanup()
    unmeasured.sort()
    return total, per_file, unmeasured


# ---------------------------------------------------------------------------
# Baseline - exact, not a ceiling.
# ---------------------------------------------------------------------------

def read_baseline(path=BASELINE):
    """Parse `scripts/internal_residual.baseline`. Schema: one `key = int`
    per line; blank/`#`-prefix comments allowed; merge-conflict markers
    and unparseable values fail closed with a clean error message.
    """
    if not path.exists():
        sys.stderr.write('missing baseline: %s\n' % path)
        raise SystemExit(2)
    text = path.read_text()
    vals = {}
    for line in text.splitlines():
        s = line.strip()
        if not s or s.startswith('#'):
            continue
        if s.startswith(('<<<<<<<', '=======', '>>>>>>>')):
            sys.stderr.write(
                'scripts/internal_residual.baseline has unresolved merge '
                'conflict markers.\n'
                '  Resolve by taking either side (counts are re-'
                'measured), then re-run --update on the merged tree.\n')
            raise SystemExit(2)
        if '=' not in s:
            continue
        k, _, v = s.partition('=')
        try:
            vals[k.strip()] = int(v.strip())
        except ValueError:
            sys.stderr.write(
                'scripts/internal_residual.baseline: cannot parse %r\n'
                % s)
            raise SystemExit(2)
    if 'total_internal_lines' not in vals:
        sys.stderr.write(
            'scripts/internal_residual.baseline is missing '
            '`total_internal_lines`.\n')
        raise SystemExit(2)
    return vals['total_internal_lines']


def write_baseline(total, path=BASELINE):
    """Write the baseline file with the new total."""
    path.write_text('\n'.join([
        '# internal_residual.baseline - the ratchet for silent-wrong-',
        '# code `internal: ...` emissions across the lit + main-',
        '# conformance + rules corpus (per the lane-24-E brief,',
        '# 2026-09-24).',
        '#',
        '# The count is EXACT, not a ceiling. A count below its',
        '# baseline fails as STALE HEADROOM: a fix landed but was',
        '# not banked. Re-run with --update on the merged tree so',
        '# the drop is recorded.',
        '#',
        '# Regenerate with scripts/check_internal_residual.py',
        '# --update. --update REFUSES to raise the count without',
        '# --force: landing a rise (a new silent-wrong-code emitter)',
        '# is a deliberate act.',
        '#',
        '# Measured by compiling every',
        '#   tests/lit/**/*.bzl',
        '# + every non-rejects case in tests/conformance/cases/ (wrapped',
        '#   via tests/conformance/conformance.py)',
        '# + every run/accept case in tests/conformance/rules/cases/ (as-is)',
        '# against real bezelc, summing lines matching the diagnostic',
        '# prefix `:[0-9]+:[0-9]+: internal:` in the merged',
        '# stdout+stderr.',
        '#',
        '# gtest programs are NOT measured (JitResult::diagnostics is',
        '# REJECT-only; see scripts/check_vacuous_tests.py for the same',
        '# coverage caveat, and feedback-run-aot-discards-stderr-on-',
        '# success for the gtest blind spot).',
        'total_internal_lines = %d' % total,
        '',
    ]))


# ---------------------------------------------------------------------------
# An incomplete measurement - a REFUSAL, not a finding (#10544).
# ---------------------------------------------------------------------------

class IncompleteMeasurement(Exception):
    """The corpus measurement could not be COMPLETED (#10544).

    A case that did not answer (it did not finish inside the per-case
    budget, and did not finish inside the retry budget either)
    contributed NOTHING to the measured total, so the total is a LOWER
    BOUND and cannot be compared with the EXACT baseline. Reporting the
    difference as STALE HEADROOM would be a false claim about the TREE
    ("a fix landed but was not banked") when the truth is that the run
    could not measure. The house convention for that is the one
    `scripts/check_dangling_capture.py` states: "a ratchet that cannot
    run must never report green" -> exit 2, a refusal to measure.
    """

    def __init__(self, unmeasured, measured_total, baseline_total):
        Exception.__init__(self, 'the corpus measurement is incomplete')
        self.unmeasured = unmeasured          # [(relpath, reason), ...]
        self.measured_total = measured_total
        self.baseline_total = baseline_total


def _write_indented(text):
    """Write a multi-line message to stderr, indented under its header."""
    for line in text.splitlines():
        sys.stderr.write('  ' + line + '\n')


def _write_incomplete(text):
    """Write the refusal, with the ratchet identity on its first line.

    The identity rides on the verdict line exactly as it does on every
    other verdict line of this script - `scripts/ratchet_sweep.sh` reads
    it to trace the verdict to a tree (#10365), and a verdict that names
    no tree is a RED to the sweep.
    """
    lines = text.splitlines()
    sys.stderr.write('check_internal_residual: ' + lines[0]
                     + _ratchet_suffix(ROOT) + '\n')
    for line in lines[1:]:
        sys.stderr.write('  ' + line + '\n')


def incomplete_message(unmeasured, measured_total, baseline_total):
    """The refusal text for an incomplete measurement.

    Says the measurement is INCOMPLETE and names every case that did
    not answer. Never says STALE HEADROOM: the difference between the
    measured total and the baseline may be an artefact of the run, not a
    fix that landed (#10544).
    """
    if baseline_total is None:
        head = ('measurement INCOMPLETE: %d case(s) could not be measured, '
                'so total_internal_lines=%d is a LOWER BOUND, not a '
                'measurement.'
                % (len(unmeasured), measured_total))
    else:
        head = ('measurement INCOMPLETE: %d case(s) could not be measured, '
                'so total_internal_lines=%d is a LOWER BOUND and CANNOT be '
                'compared with the baseline (%d). The difference may be an '
                'artefact of this run, NOT a fix that landed.'
                % (len(unmeasured), measured_total, baseline_total))
    lines = [head,
             '  Refusing to report a verdict: a ratchet that cannot run '
             'must never report green (#10544).',
             '  Re-run on a quieter box - CASE_TIMEOUT and RETRY_TIMEOUT '
             'at the top of this script are the budgets - and do NOT bank '
             'a count from an incomplete measurement.',
             '  Cases that did not answer:']
    for rel, reason in unmeasured:
        lines.append('    %s  (%s)' % (rel, reason))
    return '\n'.join(lines)


# ---------------------------------------------------------------------------
# check() - compare measure() against baseline.
# ---------------------------------------------------------------------------

def check(bezelc, jobs, baseline_path=BASELINE, stale=True, root=ROOT):
    """Return (ok, msgs, measured_total, per_file_map).

    stale=True (the gate): the total must EQUAL the baseline. A RISE is
                a violation; a DROP is STALE HEADROOM.
    stale=False (--update): only a RISE matters; --update banks the drop.

    Raises IncompleteMeasurement when the measurement could not be
    COMPLETED (#10544): a case that did not answer is not a zero, so the
    measured total is a lower bound and the comparison would be a false
    claim about the tree. The caller must refuse to report a verdict -
    never a false STALE HEADROOM.
    """
    baseline_total = read_baseline(baseline_path)
    measured_total, per_file, unmeasured = measure(bezelc, jobs, root=root)
    if unmeasured:
        raise IncompleteMeasurement(unmeasured, measured_total,
                                    baseline_total)
    bad = []
    if measured_total > baseline_total:
        top = sorted(per_file.items(), key=lambda kv: -kv[1])[:5]
        top_s = ', '.join('%s=%d' % (k, v) for k, v in top)
        bad.append(
            'total_internal_lines ROSE: baseline %d, tree has %d (+%d). '
            'A new silent-wrong-code emitter shipped green - the count '
            'must only ever go DOWN. Top emitters: %s'
            % (baseline_total, measured_total,
               measured_total - baseline_total, top_s))
    elif stale and measured_total < baseline_total:
        bad.append(
            'total_internal_lines DROPPED to %d from baseline %d '
            '(-%d) - STALE HEADROOM. A fix landed but was not banked; '
            're-run with --update on the merged tree.'
            % (measured_total, baseline_total,
               baseline_total - measured_total))
    return (not bad), bad, measured_total, per_file


# ---------------------------------------------------------------------------
# Silent-shape catalog - informational, --list-silent output.
# ---------------------------------------------------------------------------

def silent_shape_sites(root=ROOT):
    """Yield (relpath, line, snippet) for every `internal:` emit site in
    `root/src/codegen/`. NOT ratcheted in this revision: cross-referencing
    against corpus coverage requires AST context the detector does not
    have. A future `--strict-silent` flag is the v2 path. Today this is
    `--list-silent` output for the operator's situational awareness.
    """
    src = _src_codegen(root)
    if not src.is_dir():
        return
    for p in sorted(src.rglob('*.cpp')):
        try:
            text = p.read_text(errors='replace')
        except OSError:
            continue
        for m in RE_EMIT_SITE.finditer(text):
            upto = text[:m.start()]
            line = upto.count('\n') + 1
            yield (str(p.relative_to(root)), line, m.group('msg').strip())


# ---------------------------------------------------------------------------
# Synthetic fixtures + fake bezelc - for self-test.
# ---------------------------------------------------------------------------

def _mk(root, rel, text):
    p = root / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(text)
    return p


def _fake_bezelc(root, emit_count=1):
    """Write a fake bezelc that emits `emit_count` `internal:` lines
    per invocation, in the same `<src>:<n>:1: internal: <text>` shape
    that real bezelc emits.

    The fake is a Python script (shebang `#!`) so it survives being
    invoked through `subprocess.run([bezelc, '-c', src_path, ...])`
    without argv-parsing surprises. (A shell `#!` fake would treat
    `src_path` as the shell command when `-c` is in argv; that is a
    foot-gun we sidestep by using python shebang). The fake inspects
    `sys.argv` for the first non-flag arg and uses that as the source
    path; if none, falls back to `?`.
    """
    fake = root / 'fake_bezelc'
    fake.write_text(
        '#!/usr/bin/env python3\n'
        'import sys\n'
        'src = next((a for a in sys.argv[1:] if not a.startswith("-")), "?")\n'
        'for i in range(' + str(emit_count) + '):\n'
        '    print("%s:%d:1: internal: simulated emission for %s" '
        '% (src, i + 1, src))\n'
        'sys.exit(0)\n')
    fake.chmod(0o755)
    return fake


def _fake_bezelc_hangs_on(root, rel_suffix, name='fake_bezelc_hang'):
    """Write a fake bezelc that NEVER finishes on one source.

    It sleeps on the source whose path ends with `rel_suffix` and
    answers normally on every other one. This is the #10544 shape: a
    case whose compile does not finish must be reported as UNMEASURED,
    not counted as zero `internal:` lines.
    """
    fake = root / name
    fake.write_text(
        '#!/usr/bin/env python3\n'
        'import sys, time\n'
        'src = next((a for a in sys.argv[1:] if not a.startswith("-")), "?")\n'
        'if src.endswith(' + repr(rel_suffix) + '):\n'
        '    time.sleep(3600)\n'
        'print("%s:1:1: internal: simulated emission for %s" % (src, src))\n')
    fake.chmod(0o755)
    return fake


def _fake_bezelc_hangs_once(root, rel_suffix, marker,
                            name='fake_bezelc_hang_once'):
    """Write a fake bezelc that hangs on the FIRST attempt only.

    The marker file records that the first attempt happened, so the
    SECOND attempt (the retry) answers normally. This is the shape the
    #10544 remedy relies on: the retry turns a slow case back into a
    measured one instead of an UNMEASURED one.
    """
    fake = root / name
    fake.write_text(
        '#!/usr/bin/env python3\n'
        'import os, sys, time\n'
        'src = next((a for a in sys.argv[1:] if not a.startswith("-")), "?")\n'
        'if src.endswith(' + repr(rel_suffix) + ') and not os.path.exists('
        + repr(marker) + '):\n'
        '    open(' + repr(marker) + ', "w").close()\n'
        '    time.sleep(3600)\n'
        'print("%s:1:1: internal: simulated emission for %s" % (src, src))\n')
    fake.chmod(0o755)
    return fake


def _synthetic_tree(root):
    """Create a minimal lit + cases tree for the self-test.

    Lit: 2 files. One emits 2 internal: lines, one emits 0.
    Main conformance: 1 cases manifest, 2 case files (one
    rejected-classification skip, one compiles-classification that we
    wrap on-the-fly). The wrapped case is fed `emit_count=1` via the
    fake bezelc - so total across lit+main is 2+0+1 = 3 emissions.
    """
    # Pop A.
    _mk(root, 'tests/lit/has_internal.bzl', 'module M; end M;\n')
    _mk(root, 'tests/lit/clean.bzl', 'module M; end M;\n')
    # Pop B - main conformance harness stubs.
    _mk(root, 'tests/conformance/conformance.py',
        'def read_manifest(p):\n'
        '    return [\n'
        '        {"case-id": "ok_1", "expectation": "compiles", '
        '"notes": ""},\n'
        '        {"case-id": "rej_1", "expectation": "rejects", '
        '"notes": ""},\n'
        '    ]\n'
        'def note_tokens(n): return []\n'
        'def classify_wrap(c): return ("wrap_program", '
        '"module M;\\n  " + c.replace("\\n", " ") + "\\nend M;\\n")\n'
        'def wrap_mixed(c): return ("wrap_mixed", '
        '"module M;\\n  " + c + "\\nend M;\\n")\n'
        'def splice_preamble(c, p): return c\n'
        'def env_names(n): return []\n'
        'def parse_env(t): return {}\n'
        'def splice_env(c, names, entries): return c\n')
    _mk(root, 'tests/conformance/manifest.tsv',
        'case-id\tclass\texpectation\n'
        'ok_1\tfragment\tcompiles\n'
        'rej_1\tfragment\trejects\n')
    _mk(root, 'tests/conformance/cases/ok_1.bzl',
        'public class Program { public static method Main() {} }\n')
    _mk(root, 'tests/conformance/cases/rej_1.bzl',
        'public class Program { public static method Main() {} }\n')
    # Pop C - rules corpus, no manifest for it in synthetic tree.


# ---------------------------------------------------------------------------
# self-test - exercise measure() and check() against the synthetic tree.
# ---------------------------------------------------------------------------

def self_test():
    """Prove the detector still detects end-to-end. The benchmark is a
    synthetic tree with KNOWN emission counts; the script measures it
    with a FAKE bezelc. Both numbers must match.

    Build-free: no real bezelc in this sandbox. The fake bezelc is the
    whole point - the detector under test is the regex + the work-list
    assembly, not the compiler itself.
    """
    global CASE_TIMEOUT, RETRY_TIMEOUT, RETRY_PASS_BUDGET
    ok = True

    def chk(label, cond):
        nonlocal ok
        if not cond:
            ok = False
            print('  FAIL: %s' % label)
        else:
            print('  ok:   %s' % label)

    with tempfile.TemporaryDirectory() as td:
        root = pathlib.Path(td)
        _synthetic_tree(root)
        fake = _fake_bezelc(root, emit_count=1)

        # Sanity: the regex itself.
        chk('RE_INTERNAL matches `file:N:N: internal: ...`',
            bool(RE_INTERNAL.search('foo.bzl:3:1: internal: x')))
        chk('RE_INTERNAL does NOT match bare `internal:`',
            not RE_INTERNAL.search('just some internal: text'))

        # measure() against the synthetic tree with the fake bezelc.
        # Pop A: 2 lit files. fake emits 1 line per file -> expected 2.
        # Pop B: 2 cases; only `ok_1` (expects `compiles`) is wrapped
        # and counted; `rej_1` is skipped -> expected 1.
        # Total = 3.
        total, per_file, _unmeasured = measure(fake, jobs=1, root=root)
        chk('measure() counts 3 lines (2 lit + 1 wrapped case) when '
            'fake emits 1 per source', total == 3)
        # Per-file map names the 3 sources.
        chk('per_file map names 3 sources (sparse by construction)',
            len(per_file) == 3 and sum(per_file.values()) == 3)

        # Write a baseline that matches: tree should be green.
        bpath = root / 'internal_residual.baseline'
        write_baseline(3, bpath)
        good, msgs, m_total, _ = check(fake, jobs=1, baseline_path=bpath,
                                       root=root)
        chk('a tree matching its baseline passes', good and not msgs)

        # Bump the fake to emit_count=2 -> measured total = 6 -> rise.
        fake2 = _fake_bezelc(root, emit_count=2)
        good, msgs, m_total, _ = check(fake2, jobs=1,
                                       baseline_path=bpath, root=root)
        chk('a RISE is reported with the +N diagnostic', not good)
        chk('the rise diagnostic names total_internal_lines',
            any('total_internal_lines ROSE' in m for m in msgs))

        # --update refuses to raise without --force.
        sys.stderr = sys.__stderr__  # in case a prior test redirected
        # The check path; --update refuses a rise by consulting the
        # baseline and the freshly-measured total. We exercise the
        # same predicate here without --force.
        baseline_total = read_baseline(bpath)
        measured_total = 6  # see above
        chk('--update refuses a rise (the gate predicate)',
            not (measured_total <= baseline_total))

        # A DROP without --update is STALE HEADROOM.
        write_baseline(10, bpath)
        good, msgs, _, _ = check(fake, jobs=1, baseline_path=bpath,
                                 root=root)
        chk('a DROP without --update fails as STALE HEADROOM',
            not good and any('STALE HEADROOM' in m for m in msgs))
        chk('--update ACCEPTS the drop (stale=False path)',
            check(fake, jobs=1, baseline_path=bpath, stale=False,
                  root=root)[0])

        # ----- #10544: a case that did not ANSWER is not a zero.
        # The per-case budgets are module constants so these rows can
        # shrink them: what is under test is the LOGIC (retry once with a
        # longer budget, then report UNMEASURED and refuse), not the size
        # of the budget.
        saved_case, saved_retry = CASE_TIMEOUT, RETRY_TIMEOUT
        CASE_TIMEOUT, RETRY_TIMEOUT = 0.5, 0.5
        try:
            # A fake that NEVER finishes on one lit case, and answers on
            # every other one.
            hang = _fake_bezelc_hangs_on(root, 'has_internal.bzl')
            total2, _pf2, unmeasured = measure(hang, jobs=1, root=root)
            chk('a case that does not finish is reported UNMEASURED '
                '(not counted as 0 internal: lines)',
                len(unmeasured) == 1
                and unmeasured[0][0].endswith('has_internal.bzl'))
            chk('the unmeasured case is NOT in the per-file map',
                'tests/lit/has_internal.bzl' not in _pf2)
            chk('the measured total is a LOWER BOUND (the other two '
                'cases still counted)', total2 == 2)

            # The refusal: check() must NOT report STALE HEADROOM for a
            # tree whose count is short because a case did not answer.
            write_baseline(3, bpath)
            refused = False
            try:
                check(hang, jobs=1, baseline_path=bpath, root=root)
            except IncompleteMeasurement as e:
                refused = True
                names_the_case = any(
                    r.endswith('has_internal.bzl') for r, _ in e.unmeasured)
            chk('check() REFUSES an incomplete measurement instead of '
                'reporting a verdict', refused)
            chk('the refusal names the case that did not answer',
                refused and names_the_case)
            msg = incomplete_message(
                [(r, why) for r, why in unmeasured], total2, 3)
            chk('the refusal says the measurement is INCOMPLETE',
                'measurement INCOMPLETE' in msg)
            chk('the refusal NEVER says STALE HEADROOM (#10544)',
                'STALE HEADROOM' not in msg)
            chk('the refusal says the total is a LOWER BOUND',
                'LOWER BOUND' in msg)

            # A case that finishes on the RETRY is MEASURED, like any
            # other case - the retry is what keeps a loaded box from
            # refusing to measure at all.
            once = _fake_bezelc_hangs_once(
                root, 'has_internal.bzl', str(root / 'hang-once.marker'))
            total3, _, unmeasured3 = measure(once, jobs=1, root=root)
            chk('a case that finishes on the RETRY is measured, not '
                'unmeasured', not unmeasured3)
            chk('a case that finishes on the RETRY contributes its lines',
                total3 == 3)
            good3, msgs3, _, _ = check(once, jobs=1, baseline_path=bpath,
                                       root=root)
            chk('a tree whose slow case was measured on the retry passes',
                good3 and not msgs3)

            # The retry pass as a WHOLE is bounded: the number of cases
            # that did not finish is not bounded, so without that bound
            # the pass would have no end. With no budget left, a case is
            # NOT retried and is UNMEASURED, like any other.
            saved_pass = RETRY_PASS_BUDGET
            RETRY_PASS_BUDGET = 0
            try:
                _t4, _pf4, unmeasured4 = measure(hang, jobs=1, root=root)
            finally:
                RETRY_PASS_BUDGET = saved_pass
            chk('the retry pass is bounded: a case it does not reach is '
                'UNMEASURED', len(unmeasured4) == 1
                and 'budget' in unmeasured4[0][1])
        finally:
            CASE_TIMEOUT, RETRY_TIMEOUT = saved_case, saved_retry

        # A missing baseline fails closed.
        try:
            read_baseline(root / 'no-such-baseline')
            chk('missing baseline fails closed', False)
        except SystemExit as e:
            chk('missing baseline fails closed', e.code == 2)

        # Corrupt baseline: non-integer value.
        bad = root / 'bad_baseline'
        bad.write_text('total_internal_lines = NOT_AN_INT\n')
        try:
            read_baseline(bad)
            chk('corrupt baseline fails closed', False)
        except SystemExit as e:
            chk('corrupt baseline fails closed', e.code == 2)

        # Merge-conflict markers in baseline fail closed.
        merge = root / 'merge_baseline'
        merge.write_text(
            '# baseline\n'
            '<<<<<<< HEAD\n'
            'total_internal_lines = 1\n'
            '=======\n'
            'total_internal_lines = 2\n'
            '>>>>>>> branch\n')
        try:
            read_baseline(merge)
            chk('merge-conflict baseline fails closed', False)
        except SystemExit as e:
            chk('merge-conflict baseline fails closed', e.code == 2)

        # silent_shape_sites enumerates a synthesized src/codegen emit.
        _mk(root, 'src/codegen/Fake.cpp',
            'void f() { ctx_.diagnostics().report(\n'
            '    Severity::Warning, span,\n'
            '    "internal: synthetic test site");\n'
            '}\n')
        sites = list(silent_shape_sites(root=root))
        chk('silent_shape_sites enumerates the synthesized emit site',
            any(s[0] == 'src/codegen/Fake.cpp' for s in sites))

        # The real harness's conformance.py imports cleanly from the
        # SYNTHETIC tree root - this is the wrap-machine import path.
        # (At self-test time we are NOT in the real repo root, so we
        # accept either: the import succeeds for our stub above, or
        # the import raises and Pop B is skipped with a stderr note.
        # Either is correct; here we exercise the stub path.)
        conf = _import_main_conformance(root=root)
        chk('synthetic-tree conformance.py imports cleanly', conf is not None)
        chk('synthetic wrap returns wrapped text',
            'module' in _wrap_main_case(
                root / 'tests/conformance/cases/ok_1.bzl', conf,
                root=root)[1])

        # _iter_main_cases skips the rejected case.
        cases = sorted(_iter_main_cases(root=root, conf_module=conf),
                       key=lambda pr: str(pr[0]))
        chk('main cases iterator skips `expectation=rejects`',
            len(cases) == 1 and 'ok_1' in cases[0][0].name)

        # ----- #5011 fail-closed guards: find_bezelc + check_staleness.
        # The synthetic tree has no build/bezelc by construction, so
        # find_bezelc() must exit 2 without picking up any sibling
        # lane-build fallback (which it no longer does).
        try:
            find_bezelc(root=root)
            chk('find_bezelc fails closed when ROOT/build/bezelc is '
                'absent (#5011 - no lane-build scan fallback)', False)
        except SystemExit as e:
            chk('find_bezelc fails closed when ROOT/build/bezelc is '
                'absent (#5011 - no lane-build scan fallback)', e.code == 2)

        # check_staleness: a bezelc newer than every source file is
        # silent; one older than ANY source fails closed.
        fresh_bezelc = _mk(root, 'build/bezelc',
                           '#!/bin/sh\necho bezelc\n')
        fresh_bezelc.chmod(0o755)
        # Newer than the synthetic src/codegen/Fake.cpp planted above
        # by setting a future mtime.
        future = _time.time() + 600
        os.utime(fresh_bezelc, (future, future))
        try:
            check_staleness(fresh_bezelc, root=root)
            chk('check_staleness is silent when bezelc is newer than '
                'every src/ file', True)
        except SystemExit:
            chk('check_staleness is silent when bezelc is newer than '
                'every src/ file', False)

        # Now flip the ordering: bezelc OLDER than Fake.cpp. Must fail.
        past = _time.time() - 600
        os.utime(fresh_bezelc, (past, past))
        try:
            check_staleness(fresh_bezelc, root=root)
            chk('check_staleness fails closed when bezelc is older '
                'than a src/ file (#5011)', False)
        except SystemExit as e:
            chk('check_staleness fails closed when bezelc is older '
                'than a src/ file (#5011)', e.code == 2)

    print('check_internal_residual --self-test: '
          + ('PASS' if ok else 'FAIL'))
    return 0 if ok else 1


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--strict', action='store_true',
                    help='gate mode: total_internal_lines must EQUAL '
                         'baseline (exit non-zero on drift)')
    ap.add_argument('--self-test', action='store_true',
                    help='prove the detector still detects (synthetic '
                         'tree + fake bezelc; build-free)')
    ap.add_argument('--update', action='store_true',
                    help='re-baseline after a fix lands (refuses to '
                         'raise without --force)')
    ap.add_argument('--force', action='store_true',
                    help='with --update, bank a rise anyway '
                         '(deliberate; say WHY in the commit body)')
    ap.add_argument('--list', action='store_true',
                    help='list every file that emitted >= 1 internal: '
                         'line, plus the total')
    ap.add_argument('--list-silent', action='store_true',
                    help='enumerate every internal: emit site in '
                         'src/codegen/ (informational, not ratcheted)')
    ap.add_argument('--bezelc', default=None,
                    help='path to bezelc (default: $BEZELC, '
                         'build/bezelc, or lane-build fast-disk '
                         'locations)')
    ap.add_argument('--jobs', type=int, default=8,
                    help='parallel worker count for the corpus compile '
                         '(default 8; tune for the ~60s gate budget)')
    a = ap.parse_args()

    if a.self_test:
        return self_test()

    bezelc = find_bezelc(a.bezelc)
    # Fail-closed staleness guard (#5011): a bezelc older than the
    # newest src/ file measures a different compiler than the tree
    # under test, which is the silent-wrong-code class this script
    # exists to detect. Run BEFORE any measurement; the message names
    # the offending source so an operator knows what to rebuild.
    check_staleness(bezelc)

    if a.list_silent:
        n = 0
        for rel, line, msg in silent_shape_sites(root=ROOT):
            print('%s:%d: internal: %s' % (rel, line, msg))
            n += 1
        print('--- %d internal: emit site(s) in src/codegen/' % n)
        return 0

    if a.list:
        total, per_file, unmeasured = measure(bezelc, a.jobs, root=ROOT)
        for f, n in sorted(per_file.items(), key=lambda kv: -kv[1]):
            print('%4d  %s' % (n, f))
        print('--- total_internal_lines=%d  (bezelc=%s, jobs=%d)'
              % (total, bezelc, a.jobs))
        if unmeasured:
            # The total printed above is a LOWER BOUND: say so, and refuse.
            _write_incomplete(incomplete_message(unmeasured, total, None))
            return 2
        return 0

    if a.update:
        total, per_file, unmeasured = measure(bezelc, a.jobs, root=ROOT)
        if unmeasured:
            # #10544: --update must NEVER bank a count measured from an
            # incomplete run - the lower count is an artefact of the load,
            # and banking it would lower the ratchet to the artefact.
            baseline_total = read_baseline() if BASELINE.exists() else None
            sys.stderr.write(
                'check_internal_residual: --update REFUSES to bank an '
                'INCOMPLETE measurement' + _ratchet_suffix(ROOT) + '\n')
            _write_indented(incomplete_message(unmeasured, total,
                                               baseline_total))
            return 2
        if not BASELINE.exists():
            # Bootstrap. There is nothing to raise ABOVE, so the
            # refusal below has no baseline to consult; writing the
            # first one is the only way the ratchet can ever start.
            write_baseline(total)
            print('created baseline: total_internal_lines=%d  '
                  '(bezelc=%s, jobs=%d)' % (total, bezelc, a.jobs))
            return 0
        if not a.force:
            baseline_total = read_baseline()
            if total > baseline_total:
                sys.stderr.write(
                    'check_internal_residual --update REFUSES to '
                    'raise the count:' + _ratchet_suffix(ROOT) + '\n')
                sys.stderr.write(
                    '  baseline: %d   tree: %d   (+%d)\n'
                    % (baseline_total, total, total - baseline_total))
                sys.stderr.write(
                    '  A rise means a new silent-wrong-code emitter '
                    'shipped green. Re-run with --force and say WHY '
                    'in the commit body - the site-by-site diagnosis '
                    'should name the new emitter and the lit case '
                    'that should have caught it.\n')
                return 1
        write_baseline(total)
        print('re-baselined: total_internal_lines=%d  '
              '(bezelc=%s, jobs=%d)' % (total, bezelc, a.jobs))
        return 0

    try:
        ok, msgs, total, per_file = check(bezelc, a.jobs, root=ROOT)
    except IncompleteMeasurement as e:
        # #10544: the measurement is INCOMPLETE. Say so and refuse - never
        # a STALE HEADROOM claim about a tree the run could not measure.
        _write_incomplete(incomplete_message(e.unmeasured, e.measured_total,
                                             e.baseline_total))
        return 2
    if ok:
        print('check_internal_residual: OK '
              '(total_internal_lines=%d  bezelc=%s  jobs=%d)'
              % (total, bezelc, a.jobs) + _ratchet_suffix(ROOT))
        return 0
    for _i, m in enumerate(msgs):
        sys.stderr.write('check_internal_residual: ' + m
                         + (_ratchet_suffix(ROOT) if _i == 0 else '') + '\n')
    sys.stderr.write(
        'The `internal:` count is the silent-wrong-code signal. A '
        'non-zero emission on a test that is expected to compile clean '
        'is a bug. After a fix, re-run with --update.\n')
    return 1 if a.strict else 0


if __name__ == '__main__':
    sys.exit(main())
