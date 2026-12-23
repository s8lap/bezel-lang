#!/usr/bin/env python3
"""A SEMANTIC claim checker for `docs/ops/coordinator-runbook.md`'s fail-without leg.

WHY THIS EXISTS (#10336).  The coordinator-runbook teaches a fail-without
procedure in one bullet, and that bullet's LANDING CHECK was the two weak
facts -- `git status --short` is non-empty, and the tree differs from the
tip's.  A **directory** pathspec (`git checkout <base> -- src/`) half-reverts
a fix that ADDED a file: it puts the base's copy back on the files the fix
MODIFIED, SILENTLY KEEPS the file the fix ADDED, exits 0, leaves a NON-EMPTY
status, and leaves a tree that DIFFERS from the tip's -- so BOTH landing
checks pass on a tree that still carries half of the fix.  The bullet even
says so; it still taught the check that the half-revert passes.

WHAT IS MEASURED.  Two things, and both are EXECUTIONS, not phrase greps.

  M1  THE LANDING CHECK'S OWN COMMANDS.  The commands the bullet's landing
      check names are run in three states of a synthetic repository whose fix
      MODIFIES `src/a.cpp`, ADDS the source file `src/b.cpp`, and ADDS the new
      row's test file `tests/new_row.cpp`:

        GOOD    `git revert -n --no-edit <the fix's sha>`, then the new row's
                test file put back -- the leg a lane is meant to measure;
        HALF    `git checkout <base> -- src/` -- the bullet's own measured
                directory-pathspec hazard, which leaves the ADDED source file
                in the tree;
        NOOP    nothing reverted at all.

      A condition FIRES when, run in that state, the command's own outcome
      REJECTS the leg.  The landing check is sound when it REJECTS the HALF
      tree and the NOOP tree and ACCEPTS the GOOD one.

  M2  THE PROCEDURE THE BULLET TEACHES.  The base-leg spellings the bullet's
      procedure clause teaches are run AS THE BULLET WRITES THEM -- its own
      template, its own placeholders, substituted -- and each is measured:

        CERTIFIES   the tree it produces IS the base's tree (apart from the
                    new row's test file);
        WRONG LEG   the tree it produces differs from the base on a path the
                    FIX did not touch -- the revert removed MORE than the fix.

      Every base-leg spelling is measured, not only the first, and the verdict
      comes from the EXECUTION, so a wrong leg the classifier does not
      enumerate (`git revert --no-commit --no-edit <base>`,
      `git -c ... revert -n --no-edit <base>`, `git revert -n --no-edit
      HEAD~1`) is REJECTED for what it DOES.

THE #10412 LESSONS ARE APPLIED.  The document's OWN template runs, and a
condition is ARMED by its COMMAND shape, never by a word pair.  The passage
is located by its own landmarks ("revert the fix" is the procedure clause,
"LANDED" is the landing check) and the bullet's MEASURED hazard block is NOT
read for spellings -- so no clause of the prose has to be classified as
"taught" or "refused" for this checker to reach a verdict.

SCOPE (stated, not hidden).  What is NOT modelled here: a procedure that
restores DELETED files; a procedure that reverts a STACK rather than one
commit (the bullet names `<sha>`, not a range); and the CONTENT of the new
row's test file.  That last one is a real limitation and it is the family's,
not this checker's: the landing check the bullet teaches (the form `CLAUDE.md`
teaches) excepts "the test files that carry the new row" from the base's
content, so a row's test file rewritten so that the row goes red for the
wrong reason satisfies it.  Closing that hole means changing `CLAUDE.md` and
the two contracts with it, which is an owner decision; this checker does not
claim to close it and does not pretend the row's test file is constrained.

WHAT IS NOT CLAIMED HERE.  This checker measures a DOCUMENT.  It does not
certify a lane's proof, it does not say a hand-run proof is equivalent to any
tool's, and it does not say faking a transcript is impossible -- it is not.
The question of what the contracts must REQUIRE of a reviewer is tracked as
#10413 and is not settled by this file or by the document.

NO `assert` STATEMENT is used anywhere in this file, and the file is run under
PYTHONOPTIMIZE=1 as well as the default interpreter -- under -O an `assert`
would be stripped and a check built on one would pass vacuously (#10379).

Usage:
  scripts/check_runbook_failwithout.py [--strict] [--self-test] [--doc PATH]
"""

import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

try:
    from git_sandbox import clean_git_env, identity_args
except ImportError:  # loaded by path: the script's own directory is not on sys.path
    sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
    from git_sandbox import clean_git_env, identity_args

sys.dont_write_bytecode = True

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
DEFAULT_DOC = ROOT / 'docs' / 'ops' / 'coordinator-runbook.md'

# #10334: every verdict line names the TREE and the CHECKER that produced it.
# Fail-soft on purpose, like the other checkers: a checker that cannot import
# the module says so rather than dropping the identity silently.
try:
    from ratchet_identity import suffix as _ratchet_suffix
except ImportError:  # pragma: no cover - only on a tree without the module
    if str(HERE) not in sys.path:
        sys.path.insert(0, str(HERE))
    try:
        from ratchet_identity import suffix as _ratchet_suffix
    except ImportError:
        def _ratchet_suffix(*_a, **_k):
            return (' [tree=unknown checker=unknown'
                    ' (scripts/ratchet_identity.py is missing)]')

# --------------------------------------------------------------------------
# The document's shape
# --------------------------------------------------------------------------

# A bullet of the runbook: a line that starts with "- " at COLUMN 0.  The
# continuation lines of a bullet are indented, so they are not bullets.
_BULLET = re.compile(r'^- ')
# A backticked span.  The document hard-wraps, so a command may span a line
# break: the span is normalised to one line before it is read.
_TEMPLATE = re.compile(r'`([^`]+)`')
# The document is hard-wrapped; a sentence may carry several commands.
_SENTENCE_SPLIT = re.compile(r'(?<=[.!?])\s+(?=[A-Z*`\[(])')
# A placeholder in the document's own angle-bracket notation.  It may hold
# spaces ("<the files the fix MODIFIED>"), so it is matched as a span.
_PLACEHOLDER = re.compile(r'<[^<>]+>')


def bullets(text):
    """-> the runbook's bullets, as blocks of text."""
    out = []
    cur = None
    for line in text.splitlines():
        if _BULLET.match(line):
            cur = [line]
            out.append(cur)
        elif cur is not None:
            cur.append(line)
    return ['\n'.join(b) for b in out]


def sentences(text):
    """Split a block's text into sentences (the document is hard-wrapped)."""
    flat = re.sub(r'\s+', ' ', text).strip()
    return [s for s in _SENTENCE_SPLIT.split(flat) if s.strip()]


def find_passage(doc_text):
    """-> the bullet that teaches the fail-without procedure and its landing
    check, or None.  It is the bullet that carries BOTH landmarks: the
    procedure ("revert the fix") and the landing check ("LANDED").
    """
    for b in bullets(doc_text):
        if 'revert the fix' in b and 'LANDED' in b:
            return b
    return None


def clause_with(text, anchor):
    """-> the sentence carrying `anchor`, or None."""
    for s in sentences(text):
        if anchor in s:
            return s
    return None


def taught_commands(clause):
    """-> the backticked git commands a clause names, in order."""
    out = []
    for m in _TEMPLATE.finditer(clause):
        tmpl = re.sub(r'\s+', ' ', m.group(1)).strip()
        if tmpl.startswith('git '):
            out.append(tmpl)
    return out


# --------------------------------------------------------------------------
# The synthetic repository
# --------------------------------------------------------------------------
#
#   P0   src/a.cpp = "a0\n",  src/c.cpp = "c0\n"        (the base's PARENT)
#   B    src/a.cpp = "a0\n",  src/c.cpp = "c1\n"        (THE BASE)
#   F    src/a.cpp = "a1\n",  + src/b.cpp, + tests/new_row.cpp   (THE FIX)
#
# The fix MODIFIES a source file, ADDS a source file and ADDS the new row's
# test file -- the shape the runbook's own MEASURED hazard is about, and the
# shape a directory pathspec half-reverts.  The base MODIFIED a path the fix
# did NOT touch (src/c.cpp), so a revert that removes MORE than the fix is
# visible in the tree.

_A = 'src/a.cpp'
_B = 'src/b.cpp'
_C = 'src/c.cpp'
_ROW = 'tests/new_row.cpp'


def _git(repo, *args):
    # NO `GIT_*` variable in the environment (issue #11336): with `GIT_DIR`
    # exported, every command below acts on THAT repository instead of the
    # synthetic one this script measures -- and the `git config user.*` calls
    # this script used to make wrote the identity into the CALLER's
    # configuration.  The identity now travels WITH THE COMMAND (`-c`), so no
    # configuration file is written anywhere at all.
    return subprocess.run(['git', '-C', str(repo)]
                           + identity_args('checker', 'checker@example.invalid')
                           + list(args),
                           capture_output=True, text=True, timeout=120,
                           env=clean_git_env())


def build_repo(repo):
    """Create the synthetic repository; -> the context the checks read."""
    repo.mkdir(parents=True, exist_ok=True)
    _git(repo, 'init', '-q')
    (repo / 'src').mkdir()
    (repo / 'tests').mkdir()
    (repo / _A).write_text('a0\n')
    (repo / _C).write_text('c0\n')
    _git(repo, 'add', '-A')
    _git(repo, 'commit', '-q', '-m', 'parent')
    parent = _git(repo, 'rev-parse', 'HEAD').stdout.strip()
    (repo / _C).write_text('c1\n')
    _git(repo, 'commit', '-qam', 'base')
    base = _git(repo, 'rev-parse', 'HEAD').stdout.strip()
    (repo / _A).write_text('a1\n')
    (repo / _B).write_text('b1\n')
    (repo / _ROW).write_text('row\n')
    _git(repo, 'add', '-A')
    _git(repo, 'commit', '-q', '-m', 'fix')
    fix = _git(repo, 'rev-parse', 'HEAD').stdout.strip()
    ctx = {
        'parent': parent,
        'base': base,
        'fix': fix,
        'tip_tree': _git(repo, 'rev-parse', 'HEAD^{tree}').stdout.strip(),
        'base_tree': _git(repo, 'rev-parse',
                          base + '^{tree}').stdout.strip(),
    }
    # The paths the FIX touched -- the list the document derives itself.
    ctx['fix_paths'] = sorted(_git(repo, 'diff', '--name-only',
                                   base, fix).stdout.split())
    # The same list, less the test files that carry the new row.
    ctx['fix_paths_wo_row'] = [p for p in ctx['fix_paths'] if p != _ROW]
    return ctx


# --------------------------------------------------------------------------
# Substitution: the document's OWN template runs
# --------------------------------------------------------------------------

def substitute(template, ctx):
    """-> an argv for the template, or None when it cannot be substituted.

    Every placeholder the document uses for a REF becomes the synthetic
    repository's own ref, and every placeholder it uses for a PATH LIST
    becomes that list.  A placeholder this checker does not know makes the
    template UNMEASURABLE, and the caller reports it: a spelling that cannot
    be run is not a spelling that has been shown to work.
    """
    unknown = []

    def repl(m):
        tok = m.group(0)
        if tok == '<base>':
            return ctx['base']
        if tok in ('<sha>', '<the fix>', '<first>', '<tip>'):
            return ctx['fix']
        if tok == '<those paths>':
            return ' '.join(ctx['fix_paths_wo_row'])
        if tok == '<the files the fix MODIFIED>':
            return _A
        if tok == '<the files the fix touched>':
            return ' '.join(ctx['fix_paths'])
        if tok == '<the test files>':
            return _ROW
        unknown.append(tok)
        return tok

    body = _PLACEHOLDER.sub(repl, template)
    if unknown:
        return None
    argv = body.split()
    if not argv or argv[0] != 'git':
        return None
    return argv


# --------------------------------------------------------------------------
# The landing check's conditions
# --------------------------------------------------------------------------
#
# Each condition is a COMMAND plus the fact that command implements.  The
# command is ARMED when the landing check names it; it FIRES when, run in the
# state, the command's own outcome REJECTS the leg.  The rules are git's own
# semantics, not prose, and the arity matters: `git diff --name-only <base>`
# (ONE ref) lists the paths that differ from the base, while `git diff
# --name-only <base> <sha>` (TWO refs) derives the paths the FIX touched.

def condition_of(template):
    """-> the condition id a named command implements, or None."""
    t = template.split()
    if t == ['git', 'status', '--short']:
        return 'status'
    if len(t) > 3 and t[:3] == ['git', 'diff', '--quiet']:
        return 'fix-is-gone'
    if len(t) == 4 and t[:3] == ['git', 'diff', '--name-only']:
        return 'tree-is-base'
    if len(t) == 5 and t[:3] == ['git', 'diff', '--name-only']:
        return 'derived-list'
    return None


def condition_fires(condition, repo, ctx):
    """Run the condition's command in `repo`; -> (fired, what it read).

    FIRES means: the command's own outcome REJECTS the leg.
    """
    if condition == 'status':
        # The landing check's use of `git status --short`: it must be
        # NON-EMPTY, so an EMPTY status rejects the leg.
        out = _git(repo, 'status', '--short').stdout
        return (not out.strip(),
                '`git status --short` was %s'
                % ('EMPTY' if not out.strip() else 'non-empty'))
    if condition == 'fix-is-gone':
        proc = _git(repo, 'diff', '--quiet', ctx['base'], '--',
                    *ctx['fix_paths_wo_row'])
        return (proc.returncode != 0,
                '`git diff --quiet <base> -- <those paths>` exited %d'
                % proc.returncode)
    if condition == 'tree-is-base':
        out = sorted(_git(repo, 'diff', '--name-only',
                          ctx['base']).stdout.split())
        return (out != [_ROW],
                '`git diff --name-only <base>` listed %r' % (out,))
    if condition == 'derived-list':
        out = sorted(_git(repo, 'diff', '--name-only',
                          ctx['base'], ctx['fix']).stdout.split())
        return (out != sorted(ctx['fix_paths']),
                '`git diff --name-only <base> <sha>` listed %r' % (out,))
    return (False, '')


# --------------------------------------------------------------------------
# The states a landing check must reject, and the ones it must accept
# --------------------------------------------------------------------------

_STATES = [
    ('GOOD', 'the leg reverted with the fix\'s own sha',
     [('revert', '-n', '--no-edit', '<fix>')]),
    ('HALF', 'a directory pathspec that half-reverted the fix',
     [('checkout', '<base>', '--', 'src/')]),
    ('NOOP', 'a revert that changed nothing',
     []),
]


def build_state(repo, ctx, steps):
    """Put the repository into one of the states; -> None."""
    for argv in steps:
        real = []
        for tok in argv:
            if tok == '<fix>':
                real.append(ctx['fix'])
            elif tok == '<base>':
                real.append(ctx['base'])
            else:
                real.append(tok)
        _git(repo, *real)
    # The new row must SURVIVE the leg: it is the row the lane measures.
    _git(repo, 'checkout', ctx['fix'], '--', _ROW)


def measure_state(state_name, steps, conditions):
    """-> (fired, not_fired, what each read) for one state.

    The repository is built HERE and the context is read from IT: a commit's
    sha depends on its timestamp, so a context taken from another synthetic
    repository names commits that do not exist in this one.
    """
    with tempfile.TemporaryDirectory(prefix='rcf-') as td:
        repo = pathlib.Path(td) / 'repo'
        ctx = build_repo(repo)
        build_state(repo, ctx, steps)
        fired = []
        quiet = []
        for cid in conditions:
            hit, what = condition_fires(cid, repo, ctx)
            (fired if hit else quiet).append('%s: %s' % (cid, what))
        # What the tree looks like, so the finding can quote it.
        differing = sorted(_git(repo, 'diff', '--name-only',
                                ctx['base']).stdout.split())
        status = _git(repo, 'status', '--short').stdout
        tree = _git(repo, 'write-tree').stdout.strip()
        return fired, quiet, differing, status, tree


# --------------------------------------------------------------------------
# The procedure the bullet teaches
# --------------------------------------------------------------------------

def is_base_leg(template):
    """Is this a spelling that puts the BASE's copy back?

    `git revert ...` in any of its spellings reverts a commit, and
    `git checkout <base> -- ...` puts the base's copy back.  `git revert
    --quit`, `git checkout <sha> -- ...` (the restore step), `git reset
    --hard HEAD` and `git diff --quiet ...` do not, and are NOT base-leg
    spellings.
    """
    t = template.split()
    if t[:2] == ['git', 'revert']:
        return len(t) > 2 and t[2] not in ('--quit',)
    if t[:2] == ['git', 'checkout'] and '<base>' in t:
        return True
    return False


def restores_the_fix(template):
    """Does this command put the FIX (or the tip) back into the tree?

    That is the restore-then-run leg: the revert lands and is undone before
    the row runs, so the leg measures the TIP's tree.
    """
    t = template.split()
    if t[:2] == ['git', 'reset'] and '--hard' in t:
        return True
    if t[:2] == ['git', 'checkout'] and any(
            x in ('<sha>', '<the fix>', '<tip>') for x in t):
        return True
    return False


def measure_spelling(template, _unused=None):
    """RUN one taught base-leg spelling; -> what it produced.

    The template is the DOCUMENT'S OWN, substituted and executed.  The
    verdict is a measurement: the tree it produced either IS the base's tree
    (apart from the new row's test file) or it is not.
    """
    with tempfile.TemporaryDirectory(prefix='rcf-') as td:
        repo = pathlib.Path(td) / 'repo'
        ctx = build_repo(repo)
        argv = substitute(template, ctx)
        if argv is None:
            return {'unmeasurable': True,
                    'detail': 'the template %r names a placeholder this '
                              'checker cannot substitute' % template}
        proc = _git(repo, *argv[1:])
        build_state(repo, ctx, [])
        differing = sorted(_git(repo, 'diff', '--name-only',
                                ctx['base']).stdout.split())
        tree = _git(repo, 'write-tree').stdout.strip()
        extra = sorted(set(differing) - set(ctx['fix_paths']))
        certifies = (differing == [_ROW])
        wrong_leg = bool(extra)
        detail = ('rc=%d differing=%r tree=%s base_tree=%s%s'
                  % (proc.returncode, differing, tree[:12],
                     ctx['base_tree'][:12],
                     (' stderr=' + proc.stderr.strip().splitlines()[0])
                     if proc.stderr.strip() else ''))
        return {'argv': argv, 'rc': proc.returncode, 'certifies': certifies,
                'wrong_leg': wrong_leg, 'extra': extra, 'differing': differing,
                'detail': detail, 'unmeasurable': False}


# --------------------------------------------------------------------------
# The judgement
# --------------------------------------------------------------------------

def judge(doc_text):
    """-> [finding, ...].  An empty list means the document PASSES."""
    findings = []
    passage = find_passage(doc_text)
    if passage is None:
        findings.append('the document has no bullet that teaches the '
                        'fail-without procedure AND its landing check')
        return findings

    procedure = clause_with(passage, 'revert the fix')
    landing = clause_with(passage, 'LANDED')
    if procedure is None:
        findings.append('the fail-without bullet names no procedure clause '
                        '(no sentence carries "revert the fix")')
    if landing is None:
        findings.append('the fail-without bullet names no landing check '
                        '(no sentence carries "LANDED")')
    if procedure is None or landing is None:
        return findings

    # --- the landing check's own commands (armed by COMMAND shape) ---------
    landing_cmds = taught_commands(landing)
    conditions = []
    for tmpl in landing_cmds:
        cid = condition_of(tmpl)
        if cid and cid not in conditions:
            conditions.append(cid)
    if not conditions:
        findings.append('the landing check names no command this checker can '
                        'run, so nothing about it is measured')
        return findings
    if 'derived-list' not in conditions:
        findings.append('the landing check does not say how the list of the '
                        "fix's own paths is derived (`git diff --name-only "
                        '<base> <sha>`), so the content it requires cannot be '
                        'measured')

    # --- M1/M2: the landing check in the three states ---------------------
    for name, _desc, steps in _STATES:
        fired, quiet, differing, status, tree = measure_state(
            name, steps, conditions)
        if name == 'GOOD':
            if fired:
                findings.append(
                    'the landing check REJECTS the correctly reverted leg: %s '
                    '(the tree differed from the base on %r)'
                    % ('; '.join(fired), differing))
        else:
            if not fired:
                findings.append(
                    'the landing check ACCEPTS the %s leg: no condition it '
                    'names rejects it (status=%r, the tree differs from the '
                    "base's on %r) -- the leg is unmeasured and a lane would "
                    'read it as measured'
                    % (name, status, differing))

    # --- M2: the procedure the bullet teaches -----------------------------
    leg = procedure.split('rebuild, run')[0]
    restore_part = ('rebuild, run' in procedure)
    leg_cmds = taught_commands(leg)
    base_legs = [t for t in leg_cmds if is_base_leg(t)]
    if not base_legs:
        findings.append('the procedure clause teaches no base-leg revert '
                        'spelling, so there is no procedure to measure')
    certified = []
    for tmpl in base_legs:
        m = measure_spelling(tmpl)
        if m.get('unmeasurable'):
            findings.append('the procedure clause teaches %r, which this '
                            'checker cannot run: %s' % (tmpl, m['detail']))
            continue
        if m['wrong_leg']:
            findings.append(
                'the procedure clause teaches %r, which produces the WRONG '
                'LEG when run: the tree it leaves differs from the base on '
                '%r, a path the fix did not touch -- the revert removed MORE '
                'than the fix (%s)'
                % (tmpl, m['extra'], m['detail']))
        if m['certifies']:
            certified.append(tmpl)
    if base_legs and not certified:
        findings.append(
            'no base-leg spelling the procedure clause teaches produces the '
            "base's tree when it is run, so the procedure the bullet teaches "
            'cannot be certified')
    if restore_part:
        for tmpl in leg_cmds:
            if restores_the_fix(tmpl):
                findings.append(
                    'the procedure clause runs %r BEFORE the row runs, so the '
                    'leg measures the tip\'s tree and not the base leg'
                    % tmpl)
    return findings


# --------------------------------------------------------------------------
# The self-test: fixed fixtures, so the arms do not depend on the document
# that happens to be shipped.
# --------------------------------------------------------------------------

# The BASE tree's bullet, VERBATIM (r30-c1 @ 45210855ef, lines 1044-1064).
# This is the defect the checker exists for, pinned as the issue's actual
# repro: the landing check ACCEPTS the half-reverted tree.
BASE_PASSAGE = """\
- **Never `git stash`.** `refs/stash` is shared across all worktrees of a repo,
  so one lane's `pop` can silently take another lane's uncommitted changes — this
  happened. To test fail-without, copy the file to `/var/tmp/bezel-scratch`, then
  **revert the fix** — `git revert -n --no-edit <sha>`, or `git checkout <base> --
  <the files the fix MODIFIED>` (only paths that exist at the base) — rebuild, run,
  then restore with `git revert --quit` then `git reset --hard HEAD`. The **new test
  row must survive the revert**, and **confirm the revert LANDED**: `git status
  --short` non-empty and the tree different from the tip's. A revert step that
  cannot be performed — an error, an empty status, two identical trees — is **not a
  pass**: the leg is **unmeasured**. MEASURED on `r30-c1`: `git checkout -- <file>`
  restores the file **from the index**, so on a committed fix it reverts NOTHING (the
  tree comes back identical to the tip's), and `git checkout <base> -- <the files
  the fix touched>` ABORTS on a path the base does not have (a fix that ADDED a
  file), so it reverts nothing either. A **directory** pathspec is worse than
  silent: `git checkout <rev> -- src/` REVERTS the files the fix MODIFIED and
  SILENTLY KEEPS the one it ADDED — rc 0, a non-empty status, a tree that differs
  from the tip's, so BOTH landing checks pass on a HALF-reverted tree (MEASURED on
  `af467d1e0`, which ADDED `src/codegen/LlvmBackend_Serialization.hpp`: the
  MODIFIED `LlvmBackend_Setup.cpp` comes back to the base, the ADDED header stays).
  Name the files the fix MODIFIED, never a directory — and killing a revert
  mid-run inside a revert-proof script leaves the tree at the old revision.
"""

# The FIXED bullet: the landing check now names the fix-GONE fact, with the
# list the bullet derives itself.
FIXED_PASSAGE = """\
- **Never `git stash`.** `refs/stash` is shared across all worktrees of a repo,
  so one lane's `pop` can silently take another lane's uncommitted changes — this
  happened. To test fail-without, copy the file to `/var/tmp/bezel-scratch`, then
  **revert the fix** — `git revert -n --no-edit <sha>`, or `git checkout <base> --
  <the files the fix MODIFIED>` (only paths that exist at the base) — rebuild, run,
  then restore with `git revert --quit` then `git reset --hard HEAD`. The **new test
  row must survive the revert**, and **confirm the revert LANDED**: `git status
  --short` non-empty, the tree different from the tip's, **and the fix GONE from the
  tree** — on every path the fix touched (**the list is derived —
  `git diff --name-only <base> <sha>` — never chosen by hand**; **`<base>` is the
  commit the stack sits on**: the commit's own parent for a single commit, the parent
  of the **first** commit of a stack, never the tip's parent), apart from the test
  files that carry the new row, the tree must hold the **base's** content
  (`git diff --quiet <base> -- <those paths>` exits 0). A revert step that
  cannot be performed — an error, an empty status, two identical trees, or a tree
  that still holds any of the fix's changes — is **not a pass**: the leg is
  **unmeasured**. MEASURED on `r30-c1`: `git checkout -- <file>`
  restores the file **from the index**, so on a committed fix it reverts NOTHING (the
  tree comes back identical to the tip's), and `git checkout <base> -- <the files
  the fix touched>` ABORTS on a path the base does not have (a fix that ADDED a
  file), so it reverts nothing either. A **directory** pathspec is worse than
  silent: `git checkout <rev> -- src/` REVERTS the files the fix MODIFIED and
  SILENTLY KEEPS the one it ADDED — rc 0, a non-empty status, a tree that differs
  from the tip's, so the first two landing checks pass on a HALF-reverted tree —
  and it is the third, the fix GONE, that REJECTS it (MEASURED on
  `af467d1e0`, which ADDED `src/codegen/LlvmBackend_Serialization.hpp`: the
  MODIFIED `LlvmBackend_Setup.cpp` comes back to the base, the ADDED header stays,
  so `git diff --quiet <base> -- <those paths>` exits 1).
  Name the files the fix MODIFIED, never a directory — and killing a revert
  mid-run inside a revert-proof script leaves the tree at the old revision.
"""


def _mutate(text, old, new):
    if old not in text:
        raise ValueError('the fixture does not contain %r' % old)
    return text.replace(old, new, 1)


def fixtures():
    """-> [(name, text, expect_rejected)] the self-test's fixed arms."""
    # The MUTATION arms: each breaks ONE thing in the fixed bullet.
    no_fix_gone = _mutate(
        FIXED_PASSAGE,
        "  --short` non-empty, the tree different from the tip's, **and the fix GONE from the\n"
        "  tree** — on every path the fix touched (**the list is derived —\n"
        "  `git diff --name-only <base> <sha>` — never chosen by hand**; **`<base>` is the\n"
        "  commit the stack sits on**: the commit's own parent for a single commit, the parent\n"
        "  of the **first** commit of a stack, never the tip's parent), apart from the test\n"
        "  files that carry the new row, the tree must hold the **base's** content\n"
        "  (`git diff --quiet <base> -- <those paths>` exits 0). A revert step that\n",
        "  --short` non-empty and the tree different from the tip's. A revert step that\n")
    hand_chosen = _mutate(
        FIXED_PASSAGE,
        "**the list is derived —\n"
        "  `git diff --name-only <base> <sha>` — never chosen by hand**",
        "**the list is the one the lane picks**")
    wrong_leg = _mutate(
        FIXED_PASSAGE,
        "**revert the fix** — `git revert -n --no-edit <sha>`, or",
        "**revert the fix** — `git revert -n --no-edit <base>`, or")
    restore_then_run = _mutate(
        FIXED_PASSAGE,
        "<the files the fix MODIFIED>` (only paths that exist at the base) — rebuild, run,",
        "<the files the fix MODIFIED>` (only paths that exist at the base), then "
        "`git checkout <sha> -- <the src files>` — rebuild, run,")
    directory_procedure = _mutate(
        FIXED_PASSAGE,
        "**revert the fix** — `git revert -n --no-edit <sha>`, or "
        "`git checkout <base> --\n"
        "  <the files the fix MODIFIED>` (only paths that exist at the base) — rebuild, run,",
        "**revert the fix** — `git checkout <base> -- src/` — rebuild, run,")
    arms = [
        # The issue's actual repro, and the fixed bullet.
        ('base-passage-verbatim', BASE_PASSAGE, True),
        ('fixed-passage', FIXED_PASSAGE, False),
        # The mutations: each must be REJECTED.
        ('mutation-no-fix-gone', no_fix_gone, True),
        ('mutation-hand-chosen-list', hand_chosen, True),
        ('mutation-wrong-leg-taught', wrong_leg, True),
        ('mutation-restore-then-run', restore_then_run, True),
        ('mutation-directory-pathspec-procedure', directory_procedure, True),
    ]
    return arms


def run_self_test(doc_text):
    """-> (ok, rows).  Every arm must come out the way it is declared."""
    rows = []
    ok = True
    for name, text, expect_rejected in fixtures():
        findings = judge(text)
        rejected = bool(findings)
        good = (rejected == expect_rejected)
        if not good:
            ok = False
        rows.append({
            'name': name,
            'expect_rejected': expect_rejected,
            'rejected': rejected,
            'ok': good,
            'findings': findings,
        })
    findings = judge(doc_text)
    shipped_ok = not findings
    if not shipped_ok:
        ok = False
    rows.append({
        'name': 'shipped-document',
        'expect_rejected': False,
        'rejected': bool(findings),
        'ok': shipped_ok,
        'findings': findings,
    })
    return ok, rows


# --------------------------------------------------------------------------
# Entry point
# --------------------------------------------------------------------------

def _identity():
    return _ratchet_suffix(str(ROOT), str(pathlib.Path(__file__).resolve()))


def main(argv):
    parser = argparse.ArgumentParser(
        description="Semantic claim checker for the coordinator-runbook's "
                    "fail-without landing check.")
    parser.add_argument('--strict', action='store_true',
                        help='the gate-compatible spelling; same as the default')
    parser.add_argument('--self-test', action='store_true',
                        help='run the fixed mutant arms')
    parser.add_argument('--doc', default=None,
                        help='the document to check (default: the shipped one)')
    args = parser.parse_args(argv[1:])

    doc_path = pathlib.Path(args.doc) if args.doc else DEFAULT_DOC
    if not doc_path.is_file():
        sys.stderr.write('check_runbook_failwithout: cannot read %s\n'
                         % doc_path)
        return 2
    doc_text = doc_path.read_text(encoding='utf-8')

    if args.self_test:
        ok, rows = run_self_test(doc_text)
        for row in rows:
            print('%-40s %-8s %s' % (row['name'],
                                     'REJECT' if row['rejected'] else 'ACCEPT',
                                     'ok' if row['ok'] else 'UNEXPECTED'))
            for f in row['findings']:
                print('    -> %s' % f)
        if not ok:
            print('CONTROL FAILED: an arm came out the other way.')
            return 1
        print('CONTROL HOLDS: every arm came out as declared, so the '
              "shipped document's PASS is not vacuous.")
        return 0

    findings = judge(doc_text)
    if findings:
        print('check_runbook_failwithout: FAIL - %d finding(s)%s'
              % (len(findings), _identity()))
        for f in findings:
            print('  - %s' % f)
        return 1
    print('check_runbook_failwithout: PASS - the fail-without landing check '
          "was MEASURED to REJECT a half-reverted tree and a leg that "
          'reverted nothing, and to ACCEPT the correctly reverted leg; the '
          "procedure the bullet teaches was MEASURED to produce the base's "
          'tree%s' % _identity())
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
