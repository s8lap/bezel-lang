#!/usr/bin/env python3
"""review_base_leg.py - the mechanical form of check 12's base-leg certification.

WHY (issue #10335).  `docs/ops/review-contract.md` check 12 certifies the base
leg of a stack under review with THREE facts:

    `git write-tree` == `git rev-parse <base>^{tree}`, `git diff --quiet`
    exits 0, and `git status --short` shows no `??` path.

An IGNORED file satisfies all three.  It is in neither the index nor
`git diff --quiet`, and `git status --short` does not list it at all - yet the
sweep reads it, because the sweep discovers its files by WALKING THE
FILESYSTEM (`tests_dir.rglob('*_test.cpp')` in
`scripts/check_ambiguous_ran_false.py`).  So a base leg holding an ignored
`*_test.cpp` reads a count that differs from the tree the certification
vouches for, and check 12's "the same count on a MEASURED base => the RED is
pre-existing" fires on a base leg that never measured the base: a genuinely
raised ratchet is excused.  MEASURED on r30-c1 - see the commit body.

So this script states the SAME condition set as FOUR facts and checks all
four, so a reviewer cannot apply it incompletely:

  F1  the INDEX is the base's tree
       `git write-tree` == `git rev-parse <base>^{tree}`
  F2  the WORKING TREE agrees with the index
       `git diff --quiet` exits 0, AND no index entry carries
       `assume-unchanged` or `skip-worktree`
  F3  there is no UNTRACKED file anywhere
       `git ls-files --others --exclude-standard` is empty
       (this is what `git status --short`'s `??` lines report; `ls-files` is
       used because `git status` honours `status.showUntrackedFiles`, which
       can switch the `??` listing off and make the condition vacuous)
  F4  there is no IGNORED file under the four roots
       `git ls-files --others --ignored --exclude-standard -- src tests docs
       scripts` is empty

F2 is what catches a stray UNSTAGED EDIT to a tracked file; F3 catches an
UNTRACKED file; F4 catches an IGNORED file.  All three shapes leave the
index and `git diff --quiet` untouched, which is why they need three
different facts rather than one.

WHY F2 ALSO READS THE INDEX FLAGS.  `git diff --quiet` compares the working
tree with the index, and git SKIPS a file whose index entry is marked
`assume-unchanged` or `skip-worktree` - the flag tells git to pretend the
file has not changed.  So the comparison is not merely incomplete for that
file: it is SUPPRESSED, and `git status --short` is blind to it as well.
MEASURED: a tracked file edited in place and then marked
`assume-unchanged` reads as CLEAN - `git diff --quiet` exits 0,
`git status --short` is EMPTY, and `git write-tree` still equals the base's
tree - while the file on disk differs from the index, so F2 certified a leg
whose working-tree content differs from the base tree: the false accept
#10335 exists to close, reached by a different road (#10349).  The flag is
deliberate and is NOT carried by `clone`, `fetch` or `git worktree add`, so
it is reachable in practice rather than only in theory: a producer sets it
in its own worktree, and a reviewer certifying another worktree never sees
it.  `skip-worktree` is the sibling flag and suppresses the same
comparison (MEASURED: a tracked file edited in place and marked
`skip-worktree` also reads as clean).

While such a flag stands the comparison is NOT MEASURED, so F2 reports
CANNOT MEASURE - the existing exit-2 path - and not a FAIL (which would
claim the tree differs) and not a PASS.  `git ls-files -v` prints the tag
of every index entry: `H` for a plain cached file, a LOWERCASE tag for
`assume-unchanged`, and `S` for `skip-worktree` (the two together print
`s`).  MEASURED on a throwaway repo, git 2.56.1; a symlink and an
intent-to-add entry both read `H`, so neither is a false positive.

WHY THE CERTIFIED PATH MUST BE THE WORKTREE'S TOP LEVEL.  Every listing
and every pathspec is resolved against the CURRENT DIRECTORY, so a
subdirectory narrows the measurement SILENTLY, and each command narrows it
differently: MEASURED, from a subdirectory `git ls-files --others
--exclude-standard` reports only the files UNDER it (an untracked file at
the top level is not listed), the four roots' pathspecs match NOTHING (so
F4 reads PASS on a tree that has an ignored file), and `git diff --quiet`
narrows too under `diff.relative=true` (MEASURED: an edit at the top level
then reads as no difference).  Each of those is a command that SUCCEEDS and
returns an answer the fact then misreads as a whole-tree answer - the same
class as the index flags above.  So the certified path must be the top
level, checked with `git rev-parse --show-prefix` (empty exactly at the top
level), and a subdirectory is CANNOT MEASURE - the existing exit-2 path -
and never a PASS.

WHY F4 ADMITS NO KIND FILTER AND NO EXCLUSION LIST.  An earlier revision of
this script filtered F4 through a hand-written list of eleven file kinds, and
said so in the contract.  That is unsound, and it was MEASURED to be unsound:
`scripts/check_deprecated_jit_oracle.py`'s `bare_grep` control walks `tests/`
with `_iter_files(tests_dir, cpp_only=False, skip_support=False)` and counts
`runJit(` in EVERY file it finds, of ANY kind - the check's own diagnosis
says "or in a non-.cpp file".  So an ignored `tests/lit/parser/Output/*.txt`
holding `runJit(` moves that baselined count, and `scripts/ratchet_sweep.sh`
runs the check with `--strict`, so the sweep goes RED on a tree the
kind-filtered F4 certified as "the working tree IS the base leg".

An EXCLUSION LIST does not close it either, and that too is MEASURED rather
than argued: an ignored `tests/parser/__pycache__/zzz.cpython-315.pyc` holding
`runJit(` moves the same count (`bare_grep ROSE: baseline 16, tree has 17
(+1)`, `--strict` rc=1), so excluding `__pycache__/` or `*.pyc` - the shapes
that look most obviously benign - would re-open the hole under `tests/`.

A kind list is a completeness claim about 26 checks that nobody re-derives,
and an exclusion list is the same claim inverted - a future check reading a
new kind slips past a whitelist, and a future artifact shape slips past an
exclusion list.  F4 therefore states the one condition that needs neither:
NOTHING under the four roots is ignored.  An ignored file that is not there
cannot be read by any walk, so the condition holds for every kind, every
check and every artifact shape, present or future.

THE FOUR ROOTS.  Every path the sweep's 26 checks read is either a fixed path
under one of them or found by a walk rooted at one of them: `src`
(check_internal_residual, check_enumerable_grid_spellings,
check_imported_symbol_reads, check_localdecl_only_walkers,
check_nested_body_scope_coverage, check_src_citations,
check_stdlib_citation_sections, check_string_view_ownership, and the fixed
`src/common/BuiltinRegistry.*` paths), `tests` (every check above that walks
tests, plus check_deprecated_jit_oracle's UNFILTERED control, which is why no
kind filter is sound there), `docs` (check_src_citations'
`docs/Bezel_Guide_*.md` glob and the fixed `docs/Bezel_*.md` paths) and
`scripts` (the fixed paths check_leak_exempt_status and check_dangling_capture
read, and the gate's own `scripts/gate/tests` discovery, which is a gate
verdict input even though no sweep check walks it).
`scripts/gate/tests/test_review_base_leg.py` re-derives the root set from the
26 checks and FAILS if a check names a top-level directory outside it, so the
one list this script still carries cannot rot silently.

MEASURED for that derivation: the 26 checks name exactly five top-level
directories - `build`, `docs`, `scripts`, `src`, `tests` - so the four roots
plus the documented `build` exception are the whole set.  The guard's own
limit, stated rather than implied: it reads the paths the checks QUOTE, so a
path a check builds at run time with no quoted top-level directory would not
be seen by it.  A check that starts naming a new root is a reason to extend
SCAN_ROOTS, and the guard makes that visible.

WHAT F4 DOES NOT COVER, stated rather than implied: `build/` is not a root.
`check_dangling_capture.py` reads `build/compile_commands.json` and
`check_internal_residual.py` resolves `<root>/build/bezelc`, both by fixed
path; `build/` is ignored in its entirety by design, so no certification
could require it empty.  F4 says nothing about those two paths.

A CONSEQUENCE, not a bug: the certification requires a base leg with no
ignored file under the roots, and running the sweep leaves ignored
`__pycache__` entries under `scripts/`.  MEASURED:
`check_timeout_satisfiable_negatives.py`, `check_toolchain_skip_surface.py`
and `check_uninstrumented_emit_runners.py` each import
`check_ambiguous_ran_false`, so one sweep run leaves
`scripts/__pycache__/check_ambiguous_ran_false.cpython-*.pyc`, and F4 then
FAILs on a leg that was clean a moment earlier.  So certify BEFORE running the
sweep on the base leg, or clean first - the remedy (`git clean -Xdf`, ignored
files only) is printed on a FAIL, and MEASURED to remove the ignored paths and
no tracked file.

REVIEWER-SIDE ONLY.  This script runs no gate script, reads no verdict file
and changes no gate state.  It does NOT revert anything and does NOT run the
sweep: check 12's revert procedure and its sweep step stay in the prose,
unchanged.  It only reads the worktree it is pointed at.

WHO INVOKES IT.  The reviewer, by hand, as the one-command form of check 12's
four facts; no sweep check and no gate script calls it (it is deliberately not
named `scripts/check_*.py`, so `scripts/ratchet_sweep.sh`, which derives its
list from `scripts/gate_full_cycle.sh`, does not pick it up and no gate
verdict moves).  What keeps it honest is
`scripts/gate/tests/test_review_base_leg.py`, which the gate's
`python3 -m unittest discover -s scripts/gate/tests` runs: it drives this
script's `--self-test`, re-checks the shapes a kind whitelist missed
(including an ignored `.txt` and an ignored `.pyc` under `tests/`), re-checks
that a failed git listing is CANNOT MEASURE rather than a PASS, and re-derives
the root set from the checks.

Usage:
  scripts/review_base_leg.py <base-ref>          # certify THIS worktree
  scripts/review_base_leg.py --repo DIR <base-ref>
  scripts/review_base_leg.py --self-test         # prove the detector fires

Exit 0 = every fact holds.  Exit 1 = at least one fact FAILS (the base leg
is NOT CERTIFIED - check 12 has no verdict for this leg, so do not quote a
count).  Exit 2 = a fact COULD NOT BE MEASURED (an unusable <base-ref>, an
unmerged index, an index entry flagged `assume-unchanged`/`skip-worktree`, a
certified path that is not the worktree's top level, a git command that
FAILED, or a git command that could not be RUN AT ALL): that is neither a
PASS nor a FAIL, and check 12's NO VERDICT consequence applies.

WHY AN UNRUNNABLE GIT IS CANNOT MEASURE.  `git()` runs git as a child
process, and a child process can fail to START: `git` is absent from PATH, or
the working directory does not exist or is not a directory, so
`subprocess.run` raises OSError before git ever runs.  That is not a
measurement of the leg and not a difference in it - it is the ABSENCE of a
measurement - so it is CANNOT MEASURE, the existing exit-2 path, and never a
FAIL (which would claim the tree differs).  MEASURED: with `git` absent from
PATH the script used to raise FileNotFoundError and exit 1, so an inability
to measure read as a failure of the leg (issue #10353).  The same reasoning
covers a `--repo` path that cannot be entered.  No new state and no new exit
code: the one CANNOT MEASURE path above is the one this uses.

NO FACT IS EVER A PASS BY DEFAULT.  F3 and F4 read a git listing, and a git
command that fails returns no lines; an empty list from a failed command is
not an empty filesystem.  Both facts therefore report CANNOT MEASURE on a
non-zero exit instead of PASS, and F2 separates `git diff --quiet`'s exit 1
(a difference) from any other non-zero exit (git failing).  This is MEASURED,
not assumed: with a pathspec git rejects (rc=128), F4 reports CANNOT MEASURE
and the script exits 2.  The same discipline covers the two shapes that
SUCCEED and report something the fact then misreads: an index entry flagged
`assume-unchanged`/`skip-worktree` (F2), and a certified path that is not
the worktree's top level (the whole run).  Both are CANNOT MEASURE, which
is this script's existing exit-2 path - no new state and no new exit code.
"""

import argparse
import os
import subprocess
import sys
import tempfile

try:
    from git_sandbox import clean_git_env, identity_args
except ImportError:  # loaded by path: the script's own directory is not on sys.path
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from git_sandbox import clean_git_env, identity_args

# The roots F4 scans.  See THE FOUR ROOTS in the docstring: the union of the
# roots the sweep's 26 checks walk or read a fixed path under, plus `scripts`
# for the gate's own unittest discovery.  Deliberately NOT a kind list and
# deliberately NOT an exclusion list - see WHY F4 ADMITS NO KIND FILTER.
# `scripts/gate/tests/test_review_base_leg.py` guards this tuple against the
# 26 checks.
SCAN_ROOTS = ('src', 'tests', 'docs', 'scripts')

# The index flags that make git IGNORE a file when it compares the working
# tree with the index.  `git ls-files -v` prints a tag for every index
# entry: `H` for a plain cached file, a LOWERCASE tag for an entry marked
# `assume-unchanged`, and `S` for an entry marked `skip-worktree` (the two
# together print `s`).  MEASURED on a throwaway repo, git 2.56.1.  These are
# the two flags that SUPPRESS the comparison `git diff --quiet` makes; the
# other tags git can print (`M` unmerged, `R` removed, `C` update, `K` to be
# killed, `?` other) do not suppress it - `git diff --quiet` still sees
# those entries, and it reports a difference (exit 1), which is F2's FAIL.
SUPPRESSING_TAGS = {
    'h': 'assume-unchanged',
    's': 'assume-unchanged + skip-worktree',
    'S': 'skip-worktree',
}


# The rc `git()` reports when the command could not be RUN AT ALL: `git` is
# absent from PATH, or the working directory does not exist or is not a
# directory, so `subprocess.run` raises OSError before git ever starts.  It is
# an INTERNAL rc, not one of this script's exit codes - those stay 0, 1 and 2,
# and the script's exit code does not depend on this value.  127 is the
# shell's conventional "command not found" code; git does not use it for any
# command this script runs, and even if it did the consequence would be a
# different CANNOT MEASURE message, never a different exit code.
GIT_UNRUNNABLE = 127


def git(repo, *args):
    """-> (rc, stdout+stderr text).  Never raises `OSError`.

    `rc` is 0 when the command SUCCEEDED, git's own exit code when it RAN and
    failed, and GIT_UNRUNNABLE when it could not be RUN AT ALL: `git` is
    absent from PATH, or `repo` is not a directory the process can enter.
    `subprocess.run` raises OSError in those cases, and it is caught here, so
    the function never raises `OSError` - the docstring used to say "Never
    raises" while it raised FileNotFoundError (issue #10353).  An inability
    to run git is an inability to MEASURE, never a measurement, so it is
    reported the way a git command that FAILED is reported: a non-zero rc.
    Every caller already reads a non-zero rc as CANNOT MEASURE - the existing
    exit-2 path - so this needs no new state and no new exit code.

    AT LEAST THREE SHAPES STILL RAISE, and NONE is reachable from this script
    (MEASURED, issue #10366; re-measured for issue #10371).  Each is named with
    a value that raised it here: `repo=None` raised TypeError from
    `os.path.isdir`; an ARGUMENT carrying a NUL byte raised ValueError from
    `subprocess.run` for both a `str` and a `bytes` argument; and
    `git(dir, 123)` - an ARGUMENT that is not path-like - raised TypeError out
    of `subprocess.run`.  The count is a FLOOR, not a closed set, because the
    raising set is not a function of the input's type alone: an `int` `repo` is
    read as a FILE DESCRIPTOR, and `os.path.isdir(123)` returned `False` and
    raised nothing, yet an integer naming an OPEN DIRECTORY fd passes that
    guard and then raises TypeError out of `subprocess.run`, while an
    OUT-OF-RANGE integer (`2**70`) raises OverflowError from `os.path.isdir`.
    `main()` passes an absolute path, and every argument is a `str` that is
    path-like and carries no NUL byte - a literal in this file, a module
    constant (`SCAN_ROOTS`), an argv string or git's own `rev-parse` sha
    (`base_ref`, `base`), or a path (`repo`, `td`, `sub`).
    """
    if not os.path.isdir(repo):
        if os.path.exists(repo):
            why = 'the working directory %s is not a directory' % repo
        else:
            why = 'the working directory %s does not exist' % repo
        return GIT_UNRUNNABLE, why
    try:
        # NO `GIT_*` variable in the environment (issue #11336): with
        # `GIT_DIR` exported, every command below acts on THAT repository
        # instead of the one `repo` names -- so the certification would
        # measure the caller's tree, and the `git config user.*` calls the
        # self-test used to make wrote the identity into the caller's
        # configuration.
        p = subprocess.run(('git',) + args, cwd=repo, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True, errors='replace',
                           env=clean_git_env())
    except OSError as exc:
        # MEASURED (issue #10366): the OSError names the path that FAILED -
        # the WORKING DIRECTORY when the child could not enter it, and the
        # PROGRAM (`git`) when the exec itself failed.  The errno NUMBER
        # cannot tell the two apart (EACCES is "git is not executable" AND
        # "the directory is not searchable"; ENOENT is "git is absent" AND
        # "the directory is gone"), so the FILENAME is what discriminates.
        # Naming git when the DIRECTORY is what failed sends an operator
        # looking for a missing binary instead of for permissions on a path.
        if exc.filename is not None and exc.filename == repo:
            return GIT_UNRUNNABLE, ('the working directory %s could not be '
                                    'entered: %s' % (repo, exc))
        return GIT_UNRUNNABLE, 'git could not be executed: %s' % exc
    return p.returncode, p.stdout


def git_lines(repo, *args):
    """-> (rc, list of non-empty output lines, raw output).

    `rc` is returned so a fact can tell "git listed NOTHING" from "git
    FAILED".  An empty list from a failed command is not an empty filesystem,
    and treating it as one would certify a base leg that was never measured -
    the same false accept #10335 exists to close.  So F3 and F4 report
    CANNOT MEASURE on rc != 0 instead of PASS.
    """
    rc, out = git(repo, *args)
    if rc != 0:
        return rc, [], out
    return rc, [ln for ln in out.splitlines() if ln.strip()], out


def git_zlines(repo, *args):
    """-> (rc, list of NUL-separated entries, raw output).

    The NUL-separated form is for `git ls-files -v -z`, whose entries carry
    a TAG character and a path, and a path may contain a newline or a space
    - so the entries are split on NUL and never on a line.  As with
    `git_lines`, a non-zero exit returns NO entries, so a fact can tell
    "git listed NOTHING" from "git FAILED".
    """
    rc, out = git(repo, *args)
    if rc != 0:
        return rc, [], out
    return rc, [e for e in out.split('\0') if e], out


def top_level_problem(repo):
    """-> None when `repo` IS the worktree's top level, else the reason.

    `git rev-parse --show-prefix` prints the path of the CURRENT DIRECTORY
    relative to the worktree's top level, and it is EMPTY exactly at the
    top level (MEASURED).  It is used instead of comparing paths because
    every listing and every pathspec is resolved against the current
    directory, and a subdirectory narrows them all - see the docstring.
    """
    rc, out = git(repo, 'rev-parse', '--show-prefix')
    if rc != 0:
        return ('git rev-parse --show-prefix exited %d: %s'
                % (rc, out.strip().splitlines()[:1]))
    prefix = out.strip()
    if prefix:
        return ('%s is %s inside the worktree, not its top level; the facts '
                'are measured over a WHOLE worktree, and a subdirectory '
                'narrows every listing and every pathspec - point --repo at '
                'the top level' % (repo, prefix))
    return None


def certify(repo, base_ref):
    """-> (ok, facts).  `facts` is a list of (name, state, detail)."""
    facts = []

    # ---- F1: the index IS the base's tree.
    rc, out = git(repo, 'rev-parse', '--verify', '%s^{tree}' % base_ref)
    if rc != 0:
        facts.append(('F1 index == base tree', 'CANNOT MEASURE',
                      'git rev-parse %s^{tree} failed: %s'
                      % (base_ref, out.strip().splitlines()[:1])))
    else:
        base_tree = out.strip()
        rc, out = git(repo, 'write-tree')
        if rc != 0:
            facts.append(('F1 index == base tree', 'CANNOT MEASURE',
                          'git write-tree failed: %s'
                          % out.strip().splitlines()[:1]))
        else:
            wt = out.strip()
            state = 'PASS' if wt == base_tree else 'FAIL'
            facts.append(('F1 index == base tree', state,
                          'git write-tree = %s; %s^{tree} = %s'
                          % (wt, base_ref, base_tree)))

    # ---- F2: the working tree agrees with the index.
    # `git diff --quiet` exits 0 with no difference and 1 with one; anything
    # else is git FAILING, which is CANNOT MEASURE, not a FAIL and not a PASS.
    rc, out = git(repo, 'diff', '--quiet')
    if rc == 0:
        diff_state, diff_detail = 'PASS', 'git diff --quiet exited 0'
    elif rc == 1:
        diff_state, diff_detail = ('FAIL',
                                   'git diff --quiet exited 1 (a tracked file is '
                                   'edited in place)')
    else:
        diff_state, diff_detail = ('CANNOT MEASURE',
                                   'git diff --quiet exited %d: %s'
                                   % (rc, out.strip().splitlines()[:1]))

    # ... AND the index must carry no flag that SUPPRESSES that comparison:
    # `assume-unchanged` and `skip-worktree` tell git to pretend the file
    # has not changed, so `git diff --quiet` - and `git status --short` -
    # cannot see it (MEASURED: a tracked file edited in place and then
    # marked `assume-unchanged` reads as CLEAN, and the certification would
    # certify a leg whose working-tree content differs from the base tree).
    # While such a flag stands the comparison is NOT MEASURED, so this is
    # CANNOT MEASURE - the existing exit-2 path - and not a FAIL (which
    # would claim the tree differs) and not a PASS.
    rc, entries, out = git_zlines(repo, 'ls-files', '-v', '-z')
    if rc != 0:
        flag_state, flag_detail = ('CANNOT MEASURE',
                                   'git ls-files -v -z exited %d: %s'
                                   % (rc, out.strip().splitlines()[:1]))
    else:
        flagged = []
        for entry in entries:
            tag = entry[:1]
            if tag in SUPPRESSING_TAGS:
                path = entry[2:] if entry[1:2] == ' ' else entry[1:]
                flagged.append('%s (%s) %s' % (tag, SUPPRESSING_TAGS[tag], path))
        if flagged:
            flag_state = 'CANNOT MEASURE'
            flag_detail = ('the index carries %d flagged entr%s: %s - git does '
                           'not compare those files with the working tree, so '
                           'the comparison above is not a measurement of the '
                           'whole tree; clear the flags (e.g. `git update-index '
                           '--no-assume-unchanged --no-skip-worktree -- <paths>`) '
                           'and certify again'
                           % (len(flagged),
                              'y' if len(flagged) == 1 else 'ies',
                              ', '.join(flagged[:10])))
        else:
            flag_state, flag_detail = None, None

    # A MEASURED difference wins: the leg is not certified either way.
    details = [diff_detail]
    if flag_state is not None:
        details.append(flag_detail)
    if diff_state == 'FAIL':
        state = 'FAIL'
    elif flag_state is not None:
        state = 'CANNOT MEASURE'
    else:
        state = diff_state
    facts.append(('F2 worktree == index', state, '; and '.join(details)))

    # ---- F3: no untracked file anywhere.
    rc, untracked, out = git_lines(repo, 'ls-files', '--others',
                                   '--exclude-standard')
    if rc != 0:
        facts.append(('F3 no untracked file', 'CANNOT MEASURE',
                      'git ls-files --others --exclude-standard exited %d: %s'
                      % (rc, out.strip().splitlines()[:1])))
    else:
        facts.append(('F3 no untracked file', 'PASS' if not untracked else 'FAIL',
                      '%d untracked path(s)%s'
                      % (len(untracked),
                         '' if not untracked else ': ' + ', '.join(untracked[:10]))))

    # ---- F4: no ignored file under the four roots, of ANY kind.
    rc, ignored, out = git_lines(repo, 'ls-files', '--others', '--ignored',
                                 '--exclude-standard', '--', *SCAN_ROOTS)
    if rc != 0:
        facts.append(('F4 no ignored file under the roots', 'CANNOT MEASURE',
                      'git ls-files --others --ignored --exclude-standard '
                      'exited %d: %s' % (rc, out.strip().splitlines()[:1])))
    else:
        detail = '%d ignored path(s) under %s' % (len(ignored),
                                                  '/'.join(SCAN_ROOTS))
        if ignored:
            detail += (': %s%s - remove them and certify again, e.g. '
                       '`git clean -Xdf -- %s` (ignored files only; no tracked '
                       'file is touched)'
                       % (', '.join(ignored[:10]),
                          '' if len(ignored) <= 10 else ', ...',
                          ' '.join(SCAN_ROOTS)))
        facts.append(('F4 no ignored file under the roots',
                      'PASS' if not ignored else 'FAIL', detail))

    ok = all(state == 'PASS' for _, state, _ in facts)
    return ok, facts


def report(facts):
    for name, state, detail in facts:
        print('  %-40s %s' % (name, state))
        if detail:
            print('      %s' % detail)


# --------------------------------------------------------------------------
# Self-test: the detector must FAIL on every shape that leaves the certified
# tree, and PASS on the shape that does not.  A green that matched nothing
# would certify a base leg that was never measured.
# --------------------------------------------------------------------------

PROBE_SRC = 'int main() { return 0; }\n'
PROBE_TEST = 'BEZEL_TEST(suite, name) {\n}\n'
# What the rev-n62 residual probe carries: `check_deprecated_jit_oracle.py`'s
# bare_grep control counts `runJit(` in EVERY file under tests/.
PROBE_TXT = 'void f() { runJit(src); }\n'


def _seed_repo(td):
    # The identity travels WITH THE COMMAND (`-c`) and the environment
    # carries no `GIT_*` variable (issue #11336): a `git config user.*` here
    # writes into whatever repository the ambient environment names, and the
    # self-test's commits land in it too.
    ident = identity_args('probe', 'probe@test')

    def run(*args):
        return subprocess.run(args, cwd=td, stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL, env=clean_git_env())
    run('git', 'init', '-q')
    for d in ('src', 'tests', 'docs'):
        os.makedirs(os.path.join(td, d), exist_ok=True)
    with open(os.path.join(td, 'src', 'a.cpp'), 'w') as f:
        f.write(PROBE_SRC)
    with open(os.path.join(td, 'tests', 'a_test.cpp'), 'w') as f:
        f.write(PROBE_TEST)
    # The ignore rules are COMMITTED, so the probes below differ from the base
    # leg in exactly one way each.  An untracked .gitignore would itself be an
    # untracked file (F3), and every shape would then fail for the wrong
    # reason.  `build/` is here so the self-test can prove that a root OUTSIDE
    # SCAN_ROOTS does not make the detector fire.
    with open(os.path.join(td, '.gitignore'), 'w') as f:
        f.write('tests/ignored/\nsrc/ignored/\nbuild/\n')
    run('git', *ident, 'add', '-A')
    run('git', *ident, 'commit', '-q', '-m', 'base')
    return subprocess.run(('git', 'rev-parse', 'HEAD'), cwd=td,
                          stdout=subprocess.PIPE, text=True,
                          env=clean_git_env()).stdout.strip()


def _write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w') as f:
        f.write(text)


def self_test():
    rc = 0

    def expect(label, want_ok, td, base, want_fact=None, want_unmeasured=None):
        """Assert certify() agrees with `want_ok`; return the facts."""
        nonlocal rc
        ok, facts = certify(td, base)
        failed = [n for n, s, _ in facts if s == 'FAIL']
        unmeasured = [n for n, s, _ in facts if s == 'CANNOT MEASURE']
        if ok != want_ok:
            print('review_base_leg: SELF-TEST FAILED - %s: certify() returned '
                  'ok=%s, wanted %s (%s)'
                  % (label, ok, want_ok,
                     '; '.join('%s=%s' % (n, s) for n, s, _ in facts)),
                  file=sys.stderr)
            rc = 1
            return facts
        if want_fact is not None and want_fact not in failed:
            print('review_base_leg: SELF-TEST FAILED - %s: expected %s to FAIL, '
                  'the failing facts were %s' % (label, want_fact, failed),
                  file=sys.stderr)
            rc = 1
            return facts
        if want_unmeasured is not None and want_unmeasured not in unmeasured:
            print('review_base_leg: SELF-TEST FAILED - %s: expected %s to be '
                  'CANNOT MEASURE, the unmeasured facts were %s'
                  % (label, want_unmeasured, unmeasured), file=sys.stderr)
            rc = 1
            return facts
        print('self-test: %s -> %s (as required)%s'
              % (label,
                 'PASS' if ok else
                 ('CANNOT MEASURE' if unmeasured and not failed else 'FAIL'),
                 '' if not (failed or unmeasured)
                 else ': ' + ', '.join(failed + unmeasured)))
        return facts

    with tempfile.TemporaryDirectory(prefix='review-base-leg-') as td:
        try:
            base = _seed_repo(td)
        except OSError as exc:
            # git could not be RUN at all (issue #10353), so no shape could be
            # exercised and nothing could be MEASURED.  That is the existing
            # exit-2 state, not the exit-1 "the detector is broken".
            print('review_base_leg: COULD NOT MEASURE - the self-test could '
                  'not run git: %s' % exc, file=sys.stderr)
            return 2

        # 1. The clean base leg PASSES.
        expect('clean base leg', True, td, base)

        # 2. The wrong tree FAILS (the index is not the base's tree).
        _write(os.path.join(td, 'src', 'b.cpp'), PROBE_SRC)
        subprocess.run(('git', 'add', 'src/b.cpp'), cwd=td,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       env=clean_git_env())
        expect('index != base tree', False, td, base,
               'F1 index == base tree')
        subprocess.run(('git', 'reset', '-q', '--hard', base), cwd=td,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       env=clean_git_env())

        # 3. A stray UNSTAGED EDIT to a tracked file FAILS.
        with open(os.path.join(td, 'src', 'a.cpp'), 'a') as f:
            f.write('// edited in place\n')
        expect('unstaged edit', False, td, base, 'F2 worktree == index')
        subprocess.run(('git', 'checkout', '-q', '--', 'src/a.cpp'), cwd=td,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       env=clean_git_env())

        # 4. An UNTRACKED file FAILS.
        _write(os.path.join(td, 'tests', 'u_test.cpp'), PROBE_TEST)
        expect('untracked file', False, td, base, 'F3 no untracked file')
        os.remove(os.path.join(td, 'tests', 'u_test.cpp'))

        # 5. An IGNORED *_test.cpp FAILS - the #10335 shape.
        _write(os.path.join(td, 'tests', 'ignored', 'i_test.cpp'), PROBE_TEST)
        expect('IGNORED *_test.cpp under tests/', False, td, base,
               'F4 no ignored file under the roots')
        os.remove(os.path.join(td, 'tests', 'ignored', 'i_test.cpp'))

        # 6. An IGNORED file under tests/ of a kind NO check filters on FAILS.
        #    This is the shape a kind whitelist certified as PASS while the
        #    sweep was RED: bare_grep walks tests/ with cpp_only=False.
        _write(os.path.join(td, 'tests', 'ignored', 'artifact.txt'), PROBE_TXT)
        expect('IGNORED *.txt under tests/', False, td, base,
               'F4 no ignored file under the roots')
        os.remove(os.path.join(td, 'tests', 'ignored', 'artifact.txt'))

        # 7. An IGNORED file under src/ of a kind no check reads FAILS: F4
        #    has no kind whitelist under ANY root, not only under tests/.
        _write(os.path.join(td, 'src', 'ignored', 'artifact.zzz'), PROBE_TXT)
        expect('IGNORED *.zzz under src/', False, td, base,
               'F4 no ignored file under the roots')
        os.remove(os.path.join(td, 'src', 'ignored', 'artifact.zzz'))

        # 8. An IGNORED file OUTSIDE the roots does NOT fire: the four roots
        #    are the only scoping, and `build/` is ignored in its entirety by
        #    design (it holds the compiler and the compile DB).
        _write(os.path.join(td, 'build', 'artifact.txt'), PROBE_TXT)
        expect('IGNORED file outside the roots (build/)', True, td, base)
        os.remove(os.path.join(td, 'build', 'artifact.txt'))

        # 9. Every probe removed -> PASS again.
        expect('probes removed', True, td, base)

        # 10. A git command that FAILS is CANNOT MEASURE, never a PASS.  An
        #     empty list from a failed `git ls-files` is not an empty
        #     filesystem: reading it as one certifies a leg that was never
        #     measured - the false accept #10335 is about, reached by a
        #     different road.  Induced with a pathspec git rejects (rc=128),
        #     which is what a corrupt index or an unreadable tree also produce.
        global SCAN_ROOTS
        saved_roots = SCAN_ROOTS
        try:
            SCAN_ROOTS = ('src', ':(bad')
            expect('a failed git command', False, td, base,
                   want_unmeasured='F4 no ignored file under the roots')
        finally:
            SCAN_ROOTS = saved_roots

        # 11. An index entry flagged `assume-unchanged` is CANNOT MEASURE,
        #     not a PASS.  The flag tells git to pretend the file has not
        #     changed, so `git diff --quiet` - and `git status --short` -
        #     cannot see an edit made in place (MEASURED: the file on disk
        #     differs from the index and the tree still reads as clean).
        #     While the flag stands the comparison is not MEASURED, so the
        #     certification refuses the leg instead of certifying it.
        with open(os.path.join(td, 'src', 'a.cpp'), 'a') as f:
            f.write('// edited in place\n')
        subprocess.run(('git', 'update-index', '--assume-unchanged', 'src/a.cpp'),
                       cwd=td, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, env=clean_git_env())
        expect('an assume-unchanged index entry', False, td, base,
               want_unmeasured='F2 worktree == index')
        subprocess.run(('git', 'update-index', '--no-assume-unchanged',
                        'src/a.cpp'), cwd=td, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, env=clean_git_env())

        # 12. The sibling flag, `skip-worktree`, suppresses the same
        #     comparison and is caught the same way.
        with open(os.path.join(td, 'src', 'a.cpp'), 'a') as f:
            f.write('// edited in place\n')
        subprocess.run(('git', 'update-index', '--skip-worktree', 'src/a.cpp'),
                       cwd=td, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, env=clean_git_env())
        expect('a skip-worktree index entry', False, td, base,
               want_unmeasured='F2 worktree == index')
        subprocess.run(('git', 'update-index', '--no-skip-worktree', 'src/a.cpp'),
                       cwd=td, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, env=clean_git_env())
        subprocess.run(('git', 'checkout', '-q', '--', 'src/a.cpp'), cwd=td,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       env=clean_git_env())

        # 13. The certified path must be the worktree's TOP LEVEL.  Every
        #     listing and every pathspec is resolved against the current
        #     directory, so a subdirectory narrows F3 and F4 silently (and
        #     F2 too under `diff.relative=true`).
        sub = os.path.join(td, 'src')
        if top_level_problem(td) is not None:
            print('review_base_leg: SELF-TEST FAILED - the worktree\'s top '
                  'level was refused', file=sys.stderr)
            rc = 1
        if top_level_problem(sub) is None:
            print('review_base_leg: SELF-TEST FAILED - a subdirectory was '
                  'accepted as the top level', file=sys.stderr)
            rc = 1
        print('self-test: a subdirectory is refused -> CANNOT MEASURE '
              '(as required)')
    return rc


def main(argv):
    ap = argparse.ArgumentParser(
        description=__doc__.splitlines()[0])
    ap.add_argument('base_ref', nargs='?', help='the base commit of the stack')
    ap.add_argument('--repo', default='.',
                    help='the worktree to certify (default: this one)')
    ap.add_argument('--self-test', action='store_true',
                    help='prove the detector fires on every shape')
    args = ap.parse_args(argv)

    if args.self_test:
        return self_test()

    if not args.base_ref:
        ap.error('a <base-ref> is required (the parent of the first reviewed '
                 'commit)')

    repo = os.path.abspath(args.repo)
    rc, out = git(repo, 'rev-parse', '--git-dir')
    if rc == GIT_UNRUNNABLE:
        # git could not be RUN at all (issue #10353).  The leg is UNMEASURED,
        # and the reason must say so: "is not a git worktree" would be a claim
        # about the tree that was never asked.
        print('review_base_leg: COULD NOT MEASURE - %s' % out.strip(),
              file=sys.stderr)
        return 2
    if rc != 0:
        print('review_base_leg: %s is not a git worktree' % repo,
              file=sys.stderr)
        return 2

    # The certified path must be the WORKTREE'S TOP LEVEL.  Every listing
    # and every pathspec is resolved against the current directory, so a
    # subdirectory narrows the measurement silently: MEASURED, from a
    # subdirectory `git ls-files --others --exclude-standard` reports only
    # the files under it, the four roots' pathspecs match nothing, and
    # `git diff --quiet` narrows too under `diff.relative=true`.  Each of
    # those is a command that SUCCEEDS and returns an answer the fact then
    # misreads as a whole-tree answer.  So a subdirectory is CANNOT MEASURE
    # - the existing exit-2 path - and never a PASS.
    problem = top_level_problem(repo)
    if problem is not None:
        print('review_base_leg: COULD NOT MEASURE - %s' % problem,
              file=sys.stderr)
        return 2

    ok, facts = certify(repo, args.base_ref)
    print('review_base_leg: certifying %s against %s' % (repo, args.base_ref))
    report(facts)
    if any(state == 'CANNOT MEASURE' for _, state, _ in facts):
        print('review_base_leg: COULD NOT MEASURE - the base leg is UNMEASURED')
        return 2
    if ok:
        print('review_base_leg: PASS - the working tree IS the base leg')
        return 0
    print('review_base_leg: FAIL - the base leg is NOT CERTIFIED; check 12 has '
          'no verdict for this leg - do not quote a count')
    return 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
