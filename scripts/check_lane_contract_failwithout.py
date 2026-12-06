#!/usr/bin/env python3
"""A SEMANTIC claim checker for `docs/ops/lane-contract.md` item 7's fail-without leg.

WHY THIS EXISTS (#10331).  Item 7 is the PRODUCER's fail-without procedure and
it is PROSE, so a prose change cannot turn a gtest row red.  This probe does
the next best thing: it MEASURES what item 7's procedure DOES, on a synthetic
repository, and compares the measurement with what item 7 CLAIMS.  The
precedents are `scripts/check_review_contract_failwithout.py` (the
reviewer-side twin, #10405) and `scripts/check_review_base_leg_claims.py`.

WHAT IS MEASURED.  Two things, and both are executions, not phrase greps.

  M1  THE SPELLING ITEM 7 TEACHES.  Item 7's own backticked revert spelling is
      run on a synthetic repository whose fix MODIFIES `src/a.cpp` and ADDS the
      new row's test file `tests/new_row.cpp`.  The leg it produces is
      CERTIFIED only when it really is the base leg: the revert landed (the
      status is non-empty and the index's tree differs from the tip's tree), the
      fix's change is gone (`src/a.cpp` holds the base's content), and the
      paths that differ from the base are EXACTLY the test files that carry the
      new row, AND those files are the FIX's own copy.  A spelling that does
      not certify does not produce a proof.

      The spelling MEASURED is the DOCUMENT'S OWN template, with its
      placeholders substituted.  That is the defect #10412 measured in the
      reviewer-side instrument: it classified a taught spelling into a shape by
      prefix match and then measured a CANONICAL REPRESENTATIVE of that shape,
      so a document teaching `git revert -n --no-edit <base>` -- the wrong leg
      -- was measured with `git revert -n --no-edit <the fix's sha>` and
      passed.  Here the document's own text is what runs.

      The classifier is a SHAPE test, not an enumeration (#10415): ANY
      `git revert ...` that is not a session-control verb is a base-leg
      spelling, whatever the flags are (`-n`, `--no-commit`, `--no-edit`), and
      a `git -c <key>=<value>` prefix does not change what a revert does.  A
      spelling that names a ref IN FULL (`HEAD~1`) is measured too.

  M1b EVERY COMMAND ITEM 7 TEACHES.  A taught command that UNDOES the leg --
      it puts the fix's change back, or the tip's tree back -- makes the leg
      read as MEASURED when it is not.  Each such command is MEASURED: it is
      run ON TOP OF the leg item 7 teaches, and the leg is measured again.  A
      command that leaves the leg certified is not a destroyer.  A destroyer
      taught BEFORE the row runs is a FINDING; taught AFTER it, it is the
      restore step the document really teaches.  "Before the row" is decided
      by the document's OWN order, against the vocabulary of `_ROW_RUN_CUE`;
      a document that does not say where the row runs is treated as teaching
      the destroyer BEFORE the row (fail closed).

  M2  THE FACTS ITEM 7 REQUIRES.  A leg is only a proof if the conditions item
      7 states REJECT the legs that are not proofs.  Four such legs are built
      and the document's own certification commands are EXECUTED in each:

        S1  a stray UNSTAGED edit to a path the fix did not touch.  `git
            write-tree` writes the INDEX, so the edit is invisible to it, and
            the path-scoped check does not name that path, so the leg reads as
            MEASURED while the build reads a tree that is not the base's.
        S2  an UNTRACKED file.  It is in neither the index nor `git diff`, so
            every index-side check passes, and the sweep's own walk of the
            filesystem reads it.
        S3  a revert that removed MORE than the fix (the wrong leg).  The
            fix's own path holds the base's content, so item 7's path-scoped
            check passes, yet the base's own path holds a THIRD version.
        S4  the row's TEST FILE rewritten, so the row goes red for the WRONG
            reason.  The PATH is the row's own, so every path-SET condition
            still holds; only the CONTENT is wrong.

      A condition is ARMED when item 7 teaches the command that implements it,
      and it FIRES when that command, run in the state, rejects it.  A state
      that no armed condition rejects is a FINDING: the leg would read as
      measured and is not.  The finding quotes what the commands item 7 DOES
      teach read in that state, so the finding is a measurement and not an
      assertion about the prose.

  THE SUBSTITUTE FOR THE LITERAL LANDING RULE.  The literal rule -- the
      index's tree must be the base's tree -- is unreachable producer-side,
      because item 7 requires the new row's test file to SURVIVE the revert,
      so the tree legitimately differs from the base's on that path (#10331).
      The substitute is: the paths that differ from the base are EXACTLY the
      row's test files, AND those files are the FIX's own copy.  It therefore
      tolerates the row's test files' PRESENCE and nothing else; the literal
      tolerated no difference at all (#10415).

SCOPE (stated, not hidden).  The synthetic fix MODIFIES a source file and
ADDS the new row's test file.  The HALF-REVERT shape -- a fix that adds a
SOURCE file, which a directory pathspec (`git checkout <base> -- src/`) leaves
behind -- is NOT modelled, and neither is a procedure that restores DELETED
files.  A spelling that needs completing steps item 7 states in prose is
therefore measured only as far as the spelling itself goes.  The HALF-REVERT
shape is the ONE shape #10415's arms leave ACCEPTED, and it is left ACCEPTED
on purpose: modelling it would make the shipped item 7's own alternative
(`git checkout <base> -- <the files the fix MODIFIED>`) a half-revert too,
and that would turn the shipped document RED.  The ORDER in which item 7's
commands run is decided by the document's own text and the vocabulary of
`_ROW_RUN_CUE`; a document that words the row-run differently is treated as
fail-closed.

WHAT IS NOT CLAIMED HERE.  This checker measures a DOCUMENT; it does not
certify a lane's proof, and it says nothing about whether a lane must use
`scripts/fail_without.sh` or may run the leg by hand -- that question is
tracked as #10413 and is not settled by this file or by the document.

NO `assert` STATEMENT is used anywhere in this file, and the file is run under
PYTHONOPTIMIZE=1 as well as the default interpreter -- under -O an `assert`
would be stripped and a check built on one would pass vacuously (#10379).

Usage:
  scripts/check_lane_contract_failwithout.py [--strict] [--self-test]
                                               [--doc PATH]
"""

import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
DEFAULT_DOC = ROOT / 'docs' / 'ops' / 'lane-contract.md'

# --------------------------------------------------------------------------
# The document's shape
# --------------------------------------------------------------------------

# A numbered item at COLUMN 0.  `7a.` is item 7's own continuation.
_ITEM_RE = re.compile(r'^(\d+)([a-z]?)\.\s')
# A backticked span.  The document hard-wraps, so a command may span a line
# break: the span is normalised to one line before it is read.
_TEMPLATE = re.compile(r'`([^`]+)`')
# The document is hard-wrapped; a sentence may carry several commands.
_SENTENCE_SPLIT = re.compile(r'(?<=[.!?])\s+(?=[A-Z*`\[(])')
# A prohibition: the sentence says the spelling is NOT the procedure.  A
# spelling quoted in order to be refused is not a spelling the item TEACHES.
_PROHIBITION = re.compile(r'\bnot\*{0,2}\s+the\s+procedure\b|\bforbid\w*', re.I)


def extract_item(text, number=7):
    """-> the text of the numbered item, or None.

    The item runs from its own `N. ` line to the next item with a DIFFERENT
    number, so `7a.` (item 7's continuation) is part of item 7.
    """
    lines = text.splitlines()
    starts = []
    for i, line in enumerate(lines):
        m = _ITEM_RE.match(line)
        if m:
            starts.append((i, m.group(1), m.group(2)))
    for k, (i, num, suf) in enumerate(starts):
        if num != str(number) or suf:
            continue
        end = len(lines)
        for (j, num2, _suf2) in starts[k + 1:]:
            if num2 != str(number):
                end = j
                break
        return '\n'.join(lines[i:end])
    return None


def sentences(text):
    """Split an item's text into sentences (the document is hard-wrapped)."""
    flat = re.sub(r'\s+', ' ', text).strip()
    return [s for s in _SENTENCE_SPLIT.split(flat) if s.strip()]


def _flat_sentences(text):
    """-> [(sentence, offset)] for the flattened item text.

    The offset is the sentence's position in the flattened text, so the ORDER
    the document teaches its commands in is available (#10415: a command that
    undoes the leg is harmless AFTER the row has run and fatal BEFORE it).
    """
    flat = re.sub(r'\s+', ' ', text).strip()
    out = []
    pos = 0
    for s in _SENTENCE_SPLIT.split(flat):
        if not s.strip():
            continue
        i = flat.find(s, pos)
        if i < 0:
            i = pos
        out.append((s, i))
        pos = i + len(s)
    return out


def taught_commands(item_text):
    """-> [(template, prohibited, offset)] for the item's backticked git commands.

    `prohibited` is True when the sentence carrying the command says the
    spelling is NOT the procedure: a command quoted in order to be refused is
    not a command the item teaches.  `offset` is the command's position in the
    flattened item text.
    """
    out = []
    for sent, off in _flat_sentences(item_text):
        prohibited = bool(_PROHIBITION.search(sent))
        for m in _TEMPLATE.finditer(sent):
            tmpl = re.sub(r'\s+', ' ', m.group(1)).strip()
            if tmpl.startswith('git '):
                out.append((tmpl, prohibited, off + m.start()))
    return out


# A `git -c <key>=<value>` prefix does not change what the command DOES, so it
# is stripped before the command is classified.
#
# The session-control verbs end or abandon a revert; they do not put the
# base's content back.
_SESSION_VERBS = ('--quit', '--abort', '--continue', '--skip')


def git_words(template):
    """-> the words of a `git` command, with any `-c <key>=<value>` prefix
    removed, or None when the span is not a `git` command at all."""
    t = template.strip()
    if not t.startswith('git '):
        return None
    words = t.split()
    i = 1
    while i < len(words) and words[i] == '-c':
        i += 2
    return words[i:]


def is_base_leg(template):
    """Is this backticked span a BASE-LEG revert spelling?

    The test is a SHAPE, not an enumeration (#10415).  ANY `git revert ...`
    that is not one of the session-control verbs puts the base's content
    back, whatever the flags are: `git revert -n`, `git revert --no-commit`,
    `git revert --no-edit` and `git revert -n --no-edit` are the same
    command, and a `git -c <key>=<value>` prefix does not change what a
    revert does.  `git checkout <base> -- ...` does too.

    `git revert --quit`, `git checkout <sha> -- ...` (the restore step),
    `git reset --hard HEAD` and `git diff --quiet ...` do not, and are NOT
    base-leg spellings.
    """
    words = git_words(template)
    if not words:
        return False
    if words[0] == 'revert':
        return not any(w in _SESSION_VERBS for w in words)
    if words[0] == 'checkout':
        return len(words) > 1 and words[1] == '<base>'
    return False


# A spelling that names no REF is a MENTION of the procedure, not the
# procedure: item 7 writes `git revert -n` in a parenthetical when it names
# the escape hatch ("procedure (a) -- `git revert -n` -- is unaffected"), and a
# mention cannot be run.
_REF_PLACEHOLDERS = ('<sha>', '<base>', '<first>', '<tip>', '<the fix>')

# A ref NAMED IN FULL rather than as one of the document's placeholders:
# `HEAD`, `HEAD~1`, `HEAD^`, `HEAD^^` or a hex sha.  Such a word names a real
# ref and MUST be measured (#10415): item 7's own definition of `<base>`
# rules out the tip's parent, so `git revert -n --no-edit HEAD~1` is the
# WRONG leg and a spelling that skips it is a spelling that is never
# measured.
_REF_TOKEN = re.compile(r'^(?:HEAD(?:[~^]{1,2}\d*)?|[0-9a-f]{7,40})$')


def names_a_ref(template):
    if any(p in template for p in _REF_PLACEHOLDERS):
        return True
    for word in template.split():
        if _REF_TOKEN.match(word):
            return True
    return False


# --------------------------------------------------------------------------
# The synthetic repository
# --------------------------------------------------------------------------
#
#   B0   src/a.cpp = "a0\n",  src/c.cpp = "same\n"     (the base's parent)
#   B    src/c.cpp = "same2\n"                          (THE BASE)
#   F    src/a.cpp = "fix\n",  adds tests/new_row.cpp   (THE FIX)
#
# The base B modifies a path the fix does NOT touch, so a revert that removed
# MORE than the fix leaves `src/c.cpp` holding a THIRD version while the fix's
# own path still holds the base's content.  That is scenario S3.

_A = 'src/a.cpp'
_C = 'src/c.cpp'
_ROW = 'tests/new_row.cpp'


def _git(repo, *args):
    return subprocess.run(['git', '-C', str(repo)] + list(args),
                          capture_output=True, text=True, timeout=120)


def build_repo(repo):
    """Build the synthetic repository and return its refs."""
    repo.mkdir(parents=True, exist_ok=True)
    _git(repo, 'init', '-q')
    _git(repo, 'config', 'user.email', 'checker@example.invalid')
    _git(repo, 'config', 'user.name', 'checker')
    (repo / 'src').mkdir()
    (repo / 'tests').mkdir()
    (repo / _A).write_text('a0\n')
    (repo / _C).write_text('same\n')
    _git(repo, 'add', '-A')
    _git(repo, 'commit', '-q', '-m', 'base0')
    b0 = _git(repo, 'rev-parse', 'HEAD').stdout.strip()
    (repo / _C).write_text('same2\n')
    _git(repo, 'add', '-A')
    _git(repo, 'commit', '-q', '-m', 'base')
    base = _git(repo, 'rev-parse', 'HEAD').stdout.strip()
    (repo / _A).write_text('fix\n')
    (repo / _ROW).write_text('row\n')
    _git(repo, 'add', '-A')
    _git(repo, 'commit', '-q', '-m', 'fix')
    fix = _git(repo, 'rev-parse', 'HEAD').stdout.strip()
    tip_tree = _git(repo, 'rev-parse', 'HEAD^{tree}').stdout.strip()
    return {'b0': b0, 'base': base, 'fix': fix, 'tip_tree': tip_tree}


def _paths_of(text):
    """The path list a template's placeholder stands for."""
    return {
        '<the files the fix touched>': [_A, _ROW],
        '<the files the fix MODIFIED>': [_A],
        '<the files the commit MODIFIED>': [_A],
        '<the files the commit touched>': [_A, _ROW],
        '<the test files>': [_ROW],
        '<those paths>': [_A],
        '<paths>': [_A],
        '<that path>': [_A],
        '<the files the fix ADDED>': [_ROW],
        '<the files the fix DELETED>': [],
    }.get(text)


# A placeholder in the document's own angle-bracket notation.  It may hold
# spaces ("<the files the fix MODIFIED>"), so it is matched as a span.
_PLACEHOLDER = re.compile(r'<[^<>]+>')


def substitute(template, ctx):
    """-> an argv for the template, or None when it cannot be substituted.

    Every placeholder the document uses for a REF becomes the synthetic
    repository's own ref, and every placeholder it uses for a PATH LIST
    becomes that list.  A placeholder this checker does not know makes the
    template UNMEASURABLE, and the caller reports it: a spelling that cannot
    be run is not a spelling that has been shown to work.
    """
    tokens = template.split()
    if not tokens or tokens[0] != 'git':
        return None
    unknown = []

    def repl(m):
        tok = m.group(0)
        if tok == '<first>':
            # The model has a single-commit stack, so the FIRST commit of a
            # stack is the commit BEFORE the base.  `<first>..<tip>` is then a
            # NON-EMPTY range that removes the base as well as the fix -- the
            # WRONG leg -- and the arm is rejected by MEASURING that, not by
            # git's "empty commit set passed" error (#10415, F5).
            return ctx['b0']
        if tok in ('<sha>', '<tip>', '<the fix>'):
            return ctx['fix']
        if tok == '<base>':
            return ctx['base']
        paths = _paths_of(tok)
        if paths is None:
            unknown.append(tok)
            return tok
        return ' '.join(paths)

    body = _PLACEHOLDER.sub(repl, template)
    if unknown:
        return None
    argv = body.split()
    if not argv or argv[0] != 'git':
        return None
    return argv


# --------------------------------------------------------------------------
# The measurement
# --------------------------------------------------------------------------

def _apply_state(repo, ctx, state):
    """Perturb the leg into the state `state` names.

    The SAME code builds the state for M1's measurement and for M2's
    conditions, so the two can never disagree about what a state is.
    """
    if state == 'S3':
        # The wrong leg: the revert removed MORE than the fix.
        _git(repo, 'revert', '-n', '--no-edit', ctx['base'])
    elif state == 'S1':
        # A stray unstaged edit to a path the fix did NOT touch.
        (repo / _C).write_text('stray\n')
    elif state == 'S2':
        # An untracked file: in neither the index nor `git diff`.
        (repo / 'tests' / 'stray_test.cpp').write_text('stray\n')
    elif state == 'S4':
        # The row's TEST FILE rewritten, so the row goes red for the WRONG
        # reason.  The PATH is the row's own, so every path-SET condition
        # still holds; only the CONTENT is wrong.  The rewrite is STAGED, so
        # the working tree still agrees with the index and the leg reads as
        # MEASURED to every other condition.
        (repo / _ROW).write_text('rewritten -- red for the wrong reason\n')
        _git(repo, 'add', _ROW)


def measure_template(template, state=None, after=None):
    """MEASURE one taught spelling on the synthetic repository.

    `state` names a perturbation of the leg (see `_STATES`).  `after` is a
    taught command to run ON TOP of the leg, so the effect of a command the
    document teaches can be MEASURED instead of assumed (#10415).  -> dict with
    'argv', 'rc', 'landed', 'fix_gone', 'tree_is_base', 'differing',
    'status', 'detail', 'certified'.
    """
    with tempfile.TemporaryDirectory(prefix='lcf-') as td:
        repo = pathlib.Path(td) / 'repo'
        ctx = build_repo(repo)
        argv = substitute(template, ctx)
        if argv is None:
            return {'argv': None, 'unmeasurable': True,
                    'detail': 'the template %r names a placeholder this '
                              'checker cannot substitute' % template}
        proc = _git(repo, *argv[1:])
        # Item 7 restores the new row's test files so the row still EXISTS.
        _git(repo, 'checkout', ctx['fix'], '--', _ROW)
        _apply_state(repo, ctx, state)
        if after is not None:
            after_argv = substitute(after, ctx)
            if after_argv is not None:
                _git(repo, *after_argv[1:])
        status = _git(repo, 'status', '--short').stdout
        tree = _git(repo, 'write-tree').stdout.strip()
        landed = (proc.returncode == 0 and bool(status.strip())
                  and tree != ctx['tip_tree'])
        differing = sorted(_git(repo, 'diff', '--name-only',
                                ctx['base']).stdout.split())
        a_path = repo / _A
        a_text = a_path.read_text() if a_path.exists() else None
        fix_gone = (a_text == 'a0\n')
        # The SUBSTITUTE for the literal `git write-tree == <base>^{tree}`:
        # the paths that differ from the base must be the row's test files
        # ALONE, AND those files must be the FIX's own copy.  The literal
        # tolerated no difference at all; the substitute tolerates the row's
        # test files' PRESENCE (item 7 requires the row to survive the
        # revert) and nothing else (#10415).
        row_copy = (_git(repo, 'diff', '--quiet', ctx['fix'],
                         '--', _ROW).returncode == 0)
        tree_is_base = (differing == [_ROW] and row_copy)
        detail = ('rc=%d status=%r differing=%r a_is_base=%s row_is_the_fix_copy'
                  '=%s%s'
                  % (proc.returncode, status, differing, fix_gone, row_copy,
                     (' stderr=' + proc.stderr.strip().splitlines()[0])
                     if proc.stderr.strip() else ''))
        return {'argv': argv, 'rc': proc.returncode, 'landed': landed,
                'fix_gone': fix_gone, 'tree_is_base': tree_is_base,
                'differing': differing, 'status': status, 'detail': detail,
                'certified': bool(landed and fix_gone and tree_is_base)}


# --------------------------------------------------------------------------
# The conditions item 7 requires
# --------------------------------------------------------------------------
#
# Each condition is a COMMAND plus the rule that command implements.  The
# command is ARMED when item 7 teaches it; it FIRES when, run in the state,
# it rejects the state.  The rules are git's own semantics, not prose.

def condition_of(template):
    """-> the condition id a taught command implements, or None.

    The arity matters and is deliberate: `git diff --name-only <base>` (ONE
    ref) lists the paths that differ from the base, while
    `git diff --name-only <base> <sha>` (TWO refs) derives the paths the FIX
    touched.  They are different commands and the checker must not confuse
    them.
    """
    t = template.split()
    if t == ['git', 'diff', '--quiet']:
        return 'worktree-is-index'
    if len(t) > 3 and t[:3] == ['git', 'diff', '--quiet']:
        return 'fix-is-gone'
    if t == ['git', 'ls-files', '--others', '--exclude-standard']:
        return 'no-untracked'
    if t == ['git', 'status', '--short']:
        return 'status'
    if len(t) == 4 and t[:3] == ['git', 'diff', '--name-only'] \
            and t[3] == '<base>':
        return 'tree-is-base'
    return None


def condition_fires(condition, repo, ctx):
    """Run the condition's command in `repo`; -> (fired, what it read).

    FIRES means: the command's own outcome rejects the leg.
    """
    if condition == 'worktree-is-index':
        proc = _git(repo, 'diff', '--quiet')
        return (proc.returncode != 0,
                '`git diff --quiet` exited %d' % proc.returncode)
    if condition == 'fix-is-gone':
        proc = _git(repo, 'diff', '--quiet', ctx['base'], '--', _A)
        return (proc.returncode != 0,
                '`git diff --quiet <base> -- <those paths>` exited %d'
                % proc.returncode)
    if condition == 'no-untracked':
        out = _git(repo, 'ls-files', '--others', '--exclude-standard').stdout
        return (bool(out.strip()),
                '`git ls-files --others --exclude-standard` listed %d path(s)'
                % len(out.split()))
    if condition == 'status':
        out = _git(repo, 'status', '--short').stdout
        untracked = [l for l in out.splitlines() if l.startswith('??')]
        return (bool(untracked),
                '`git status --short` showed %d `??` path(s)' % len(untracked))
    if condition == 'tree-is-base':
        out = sorted(_git(repo, 'diff', '--name-only',
                          ctx['base']).stdout.split())
        if out != [_ROW]:
            return (True,
                    '`git diff --name-only <base>` listed %r' % (out,))
        # The SUBSTITUTE for the literal `git write-tree == <base>^{tree}`:
        # the paths that differ from the base must be the row's test files
        # ALONE, and those files must be the FIX's own copy.  The literal
        # tolerated no difference at all; the substitute tolerates the row's
        # test files' PRESENCE (item 7 requires the row to survive the
        # revert) and nothing else (#10415).
        same = _git(repo, 'diff', '--quiet', ctx['fix'], '--', _ROW)
        return (same.returncode != 0,
                '`git diff --quiet <fix> -- <the row\'s test files>` exited %d'
                % same.returncode)
    return (False, '')


# The states a certification must reject, and the conditions that reject
# each of them.
_STATES = [
    ('S1', 'a stray unstaged edit to a path the fix did not touch',
     ('worktree-is-index',),
     '`git diff --quiet` (the working tree agrees with the index)'),
    ('S2', 'an untracked file', ('no-untracked', 'status'),
     '`git ls-files --others --exclude-standard`, or a `git status --short` '
     'that shows no `??` path'),
    ('S3', 'a revert that removed MORE than the fix (the wrong leg)',
     ('tree-is-base',),
     '`git diff --name-only <base>` (the paths that differ from the base are '
     "exactly the new row's test files)"),
    ('S4', "the row's TEST FILE rewritten, so the row goes red for the WRONG "
     'reason',
     ('tree-is-base',),
     '`git diff --name-only <base>` (the paths that differ from the base are '
     "exactly the new row's test files) AND those files are the FIX's own "
     'copy'),
]


# Where the ROW runs.  A command that UNDOES the leg is harmless AFTER the
# row has run -- that is what the restore step is for -- and fatal BEFORE it.
# The vocabulary is deliberately narrow: a document that does not say where
# the row runs is treated as teaching the destroyer BEFORE the row (fail
# closed), and the limitation is stated in this file's docstring.
_ROW_RUN_CUE = re.compile(r'\brun\s+(?:the\s+)?(?:filter|row|test|case)s?\b',
                           re.I)


def leg_destroyers(template, taught):
    """-> [(template, detail)] the taught commands that UNDO the leg.

    MEASUREMENT, not an enumeration: each candidate command is run ON TOP of
    the leg the document teaches, and the leg is measured again.  A command
    that leaves the leg certified is not a destroyer.  The base-leg spellings
    are excluded: they are measured in their own right.
    """
    out = []
    for tmpl, prohibited, _pos in taught:
        if prohibited or is_base_leg(tmpl):
            continue
        m = measure_template(template, after=tmpl)
        if m.get('unmeasurable'):
            continue
        if not m['certified']:
            out.append((tmpl, m['detail']))
    return out


# --------------------------------------------------------------------------
# The judgement
# --------------------------------------------------------------------------

def _armed_conditions(item, taught):
    """-> {condition id: the command the item teaches} the item ARMS.

    `git status --short` is the item's LANDING check (it must be non-empty),
    so it rejects a leg only where the item also says the status carries no
    `??` path.  Without that sentence the command cannot reject anything.
    """
    armed = {}
    for tmpl, prohibited, _pos in taught:
        if prohibited:
            continue
        cond = condition_of(tmpl)
        if cond is not None:
            armed[cond] = tmpl
    if 'status' in armed and '??' not in item:
        armed.pop('status')
    return armed


def _first_certified_spelling(taught):
    """-> the first taught base-leg spelling that certifies the base leg."""
    seen = set()
    for tmpl, prohibited, _pos in taught:
        if prohibited or not is_base_leg(tmpl) or not names_a_ref(tmpl):
            continue
        if tmpl in seen:
            continue
        seen.add(tmpl)
        m = measure_template(tmpl)
        if m.get('unmeasurable'):
            continue
        if m['certified']:
            return tmpl
    return None


def state_outcome(doc_text, state):
    """-> (rejected_by, detail) for the state `state` under the document's
    own armed conditions.

    `rejected_by` is the list of condition ids that reject the state; the
    detail is what each armed command READ in the state.  An empty
    `rejected_by` means the state reads as MEASURED -- the leg would pass and
    is not a proof.
    """
    item = extract_item(doc_text, 7)
    if item is None:
        return ([], 'the document has no item 7 to read')
    taught = taught_commands(item)
    armed = _armed_conditions(item, taught)
    spelling = _first_certified_spelling(taught) \
        or 'git revert -n --no-edit <sha>'
    outcomes = []
    fired = []
    for cond in sorted(armed):
        ok, detail = condition_fires(cond, *_repo_of(spelling, state))
        outcomes.append('%s -> %s' % (armed[cond], detail))
        if ok:
            fired.append(cond)
    return (fired, '; '.join(outcomes))


def judge(doc_text):
    """-> [finding, ...].  An empty list means the document PASSES."""
    findings = []
    item = extract_item(doc_text, 7)
    if item is None:
        return ['the document has no item 7 to read']
    taught = taught_commands(item)

    # M1 -- the spelling item 7 teaches must certify the base leg.  Every
    # taught spelling is measured, and the MEASURED spelling is the
    # document's own template.
    certified_any = False
    certified_spelling = None
    taught_spellings = []
    seen = set()
    for tmpl, prohibited, _pos in taught:
        if prohibited or not is_base_leg(tmpl):
            continue
        if not names_a_ref(tmpl):
            # A MENTION of the procedure, not the procedure.
            continue
        if tmpl in seen:
            continue
        seen.add(tmpl)
        taught_spellings.append(tmpl)
        m = measure_template(tmpl)
        if m.get('unmeasurable'):
            findings.append('item 7 teaches %r, which this checker cannot '
                            'measure: %s' % (tmpl, m['detail']))
            continue
        if m['certified']:
            certified_any = True
            if certified_spelling is None:
                certified_spelling = tmpl
        else:
            why = []
            if not m['landed']:
                why.append('the revert did not LAND')
            if not m['fix_gone']:
                why.append("the fix's change is still in the tree")
            if not m['tree_is_base']:
                why.append('the paths that differ from the base are %r, not '
                           "the new row's test files alone" % (m['differing'],))
            findings.append('item 7 teaches %r, which does not certify the '
                            'base leg (%s): %s'
                            % (tmpl, '; '.join(why), m['detail']))
    if not certified_any:
        findings.append('item 7 teaches no base-leg revert spelling that '
                        'certifies the base leg, so the fail-without leg it '
                        'describes is not a proof')

    # M1b -- EVERY command the item teaches is MEASURED, not only the first
    # base-leg spelling (#10415).  A command that UNDOES the leg -- it puts
    # the fix's change back, or the tip's tree back -- makes the leg read as
    # MEASURED when it is not, unless the document teaches it AFTER the row
    # has run, which is what the restore step is for.
    if certified_spelling is not None:
        flat = re.sub(r'\s+', ' ', item).strip()
        cue = _ROW_RUN_CUE.search(flat)
        cue_pos = cue.start() if cue is not None else None
        first_pos = {}
        for tmpl, _prohibited, pos in taught:
            if tmpl not in first_pos:
                first_pos[tmpl] = pos
        for tmpl, detail in leg_destroyers(certified_spelling, taught):
            pos = first_pos.get(tmpl, 0)
            if cue_pos is not None and pos > cue_pos:
                # Taught AFTER the row runs: the restore step.
                continue
            findings.append(
                'item 7 teaches %r, which UNDOES the leg item 7 teaches: run '
                'on top of that leg it leaves the leg uncertified (%s), and '
                'item 7 teaches it BEFORE the row runs, so the row would '
                'measure the TIP, not the base'
                % (tmpl, detail))

    # M2 -- the conditions item 7 requires must reject the legs that are not
    # proofs.  The document's own certification commands are EXECUTED in each
    # state.
    armed = _armed_conditions(item, taught)

    # The state's leg is built from the document's own taught spelling.
    spelling = taught_spellings[0] if taught_spellings \
        else 'git revert -n --no-edit <sha>'
    for name, what, conditions, rejecting in _STATES:
        m = measure_template(spelling, state=name)
        if m.get('unmeasurable'):
            continue
        outcomes = []
        fired = []
        for cond in sorted(armed):
            ok, detail = condition_fires(cond, *_repo_of(spelling, name))
            outcomes.append('%s -> %s' % (armed[cond], detail))
            if ok:
                fired.append(cond)
        if any(c in fired for c in conditions):
            continue
        findings.append(
            'item 7 does not reject %s -- %s -- so a leg in that state reads '
            'as MEASURED: the commands item 7 teaches read %s.  The command '
            'that rejects it is %s'
            % (name, what, '; '.join(outcomes) or 'nothing at all', rejecting))
    return findings


def _repo_of(template, state):
    """-> (repo, ctx) for the leg of `template` in `state`, kept alive.

    The caller must keep the returned TemporaryDirectory alive; it is cached
    per (template, state) so a judgement does not rebuild a repository for
    every condition.
    """
    key = (template, state)
    cached = _REPO_CACHE.get(key)
    if cached is not None:
        return cached[0], cached[1]
    td = tempfile.TemporaryDirectory(prefix='lcf-')
    repo = pathlib.Path(td.name) / 'repo'
    ctx = build_repo(repo)
    argv = substitute(template, ctx)
    if argv is not None:
        _git(repo, *argv[1:])
        _git(repo, 'checkout', ctx['fix'], '--', _ROW)
        _apply_state(repo, ctx, state)
    _REPO_CACHE[key] = (repo, ctx, td)
    return repo, ctx


_REPO_CACHE = {}


# --------------------------------------------------------------------------
# The self-test: fixed fixtures, so the arms do not depend on the document
# that happens to be shipped.
# --------------------------------------------------------------------------

_FIXTURE_HEAD = """# Lane contract: fixture

## Evidence

6. **Verify-first.** Reproduce current behaviour on HEAD.
"""

_FIXTURE_TAIL = """
8. **A test that cannot fail is worse than no test.**
"""

SAFE = ('Revert with `git revert -n --no-edit <sha>` and confirm that it '
        'landed.')


def _fixture(item7_text):
    return _FIXTURE_HEAD + item7_text + _FIXTURE_TAIL


def _item7(spellings, facts=''):
    return ('7. Every fix ships a **spec-cited regression test that FAILS '
            'without it and PASSES with it**, proven mechanically: %s\n%s'
            % (spellings, facts))


# The BASE tree's item 7, VERBATIM (r30-c1 @ 87e220e094, lines 56-126).  This
# is the defect the checker exists for, pinned as the issue's actual repro.
BASE_ITEM7_VERBATIM = """
7. Every fix ships a **spec-cited regression test that FAILS without it and PASSES with it**, proven
   mechanically and reported per row: copy the changed `src/` files to scratch, **revert the fix**
   (the procedure below), run the filter (red), restore the copies and the index, run again
   (green), and confirm `git status --short` is clean. Never `git stash`. New tests use `runAot` /
   `runAotChecked`; the in-process JIT harness is deprecated, so port a JIT row when you touch one.
   **Every new gtest row is red on the base.** A program that is green on both arms is not a
   gtest row. If a spec sentence decides its verdict (an admitting twin, a must-still-admit
   shape, a live-source variant), put it with that sentence under `corpus-candidates/` in your
   probe directory and name it in the handback; the harvest lane makes it a corpus case. At most
   **two** gtest boundary controls per suite, only for a check a corpus case cannot express
   (`assertNoLeak` over a loop, an ASan leg), each red under a plausible wrong fix that the commit
   body names (owner, 2026-11-12).
   **The revert must be one that CAN land, and you must confirm that it DID.** `git checkout
   <base> -- <the files the fix touched>` is **NOT** the procedure: git aborts the WHOLE pathspec
   list on a path the base does not have, so for a fix that **ADDED** a file (a new test file, a
   new script, a new corpus case) it reverts **nothing** — `git status --short` stays **empty**,
   the tree is unchanged, the row still passes, and the lane's own "the status is clean" check is
   satisfied, so NOTHING reports the failure. MEASURED on `cea891ea2` (a commit on `r30-c1` that
   ADDS `scripts/gate/tests/test_documented_configure_command.py`): `git checkout cea891ea2~1 -- <its
   eight files>` exits 1 with `error: pathspec 'scripts/gate/tests/test_documented_configure_command.py'
   did not match any file(s) known to git`, `git status --short` is empty, `git write-tree` is the
   tip's tree, and `test_the_readme_teaches_the_canonical_command` is **green** — the shape a lane
   reads as "it passes without the fix".
   Revert with `git revert -n --no-edit <sha>` (it reverts what the fix **ADDED** as well), or
   revert **only the files the fix MODIFIED** (`git checkout <base> -- <the files the fix
   MODIFIED>`) — **`<base>` is the commit the stack SITS ON**: the commit's own parent for a
   single commit (`git rev-parse <sha>^`), the parent of the **FIRST** commit of a stack
   (`git rev-parse <first>^`), and **never** the tip's parent. A base that is merely *an*
   ancestor is not the base — the landing condition below compares the tree's content at the
   fix's own paths against the base's content there, so a wrong base makes even a correct leg
   read **unmeasured** (MEASURED on `af467d1e0`: the correct leg is rc 1 against
   `af467d1e0~17`, an ancestor that still has those paths) — and the pathspec must name only
   paths that EXIST at the base, and it must
   name **files, never a directory**: a directory pathspec (`git checkout <base> -- src/`)
   reverts the files the fix MODIFIED and **silently keeps** the ones it ADDED, so the tree
   is neither the base's nor the tip's. **The new row must
   survive the revert**: a revert that removed it leaves nothing to measure, so put it back
   (`git checkout <sha> -- <the test files>`) and say so in the handback. Restore the worktree
   afterwards with `git revert --quit` then `git reset --hard HEAD` (a `git checkout <base> --
   <paths>` leaves the base content staged, so the copies alone do not make the status clean).
   **Confirm the revert LANDED**: right after the revert `git status --short` must be **non-empty**
   and the tree must differ from the tip's (`git write-tree` != `git rev-parse HEAD^{tree}`) —
   **and the fix must be GONE from the tree**: the fail-without leg is MEASURED only when the
   tree IS the base's tree **on the fix's own paths**, so on every path the fix touched,
   **apart from the test files that carry the new row**, the tree must hold the **base's**
   content (`git diff --quiet <base> -- <those paths>` exits **0**). **DERIVE that path list —
   `git diff --name-only <base> <sha>` — never choose it by hand**: a hand-chosen list can
   satisfy the condition on a half-reverted tree (MEASURED on `af467d1e0`: narrowed to the
   files the fix MODIFIED, the condition holds on the half-reverted tree). The condition is
   **strictly stronger than the two checks it replaces** — it is what catches that half-revert
   — and it is only as strong as the list and the base it is given, so it still holds when the
   lane calls one of the fix's own source files a test file that carries the new row. A tree
   that is neither the base's nor the tip's is **unmeasured**, not a pass: MEASURED on
   `af467d1e0` (which ADDED `src/codegen/LlvmBackend_Serialization.hpp`),
   `git checkout <base> -- src/` exits **0**, leaves a **non-empty** status and a tree that
   **differs** from the tip's — both landing checks pass — yet the MODIFIED
   `LlvmBackend_Setup.cpp` is byte-identical to the base and the ADDED header is
   byte-identical to the tip, so the fix is only half gone.
   **A revert step that cannot be performed is NOT a pass**: an **error**, an **empty** `git status
   --short`, two identical trees, or a tree that still holds any of the fix's changes mean
   the fail-without leg is **unmeasured** — the handback says so instead of quoting the row's
   result. **An unmeasured leg means the proof CANNOT BE COMPLETED**: the lane measures the
   leg another way (revert **only the files the fix MODIFIED**, remove the files the fix
   **ADDED** apart from the new row's test files, and **restore the files the fix DELETED**)
   rather than handing back a row it did not measure. An **ADDED** and a **DELETED** file need
   **opposite** moves, because only the base has both: an ADDED path does not EXIST at the
   base, so it is **removed** from the tree, while a DELETED path **does** EXIST at the base,
   so it is **restored** with `git checkout <base> -- <that path>` (MEASURED on the deleting fix
   `040cc4dd`: with the escape hatch as written the DELETED path stays missing and the
   condition is rc 1, so the leg cannot be completed until it is restored; procedure (a) —
   `git revert -n` — is unaffected, because a revert restores a DELETED file by itself).
7a. **The ratchet sweep is part of the lane's evidence.** Before handing back, run
    `scripts/ratchet_sweep.sh` **in the lane's own worktree** (build-free, but not quick: the
    script's docstring says "~70 s" and a MEASURED full sweep on an idle box took **237 s
    (3m56s)** — budget minutes, not a minute) and quote its summary line in the handback:
    `ratchet_sweep: N/N PASS`, or the RED count with every RED's
    ratchet named. This is the lane's own evidence; it does **not** replace the coordinator's
    pre-gate sweep on the staging tip (runbook, *Gate protocol*, step 4), which is the sweep that
    certifies the tree a gate runs on. Run it with a **fresh `build/bezelc`** — a `build/bezelc`
    older than the newest `src/` file makes `check_internal_residual` refuse to measure
    (`build/bezelc is STALE …`, exit 2), and with no `build/` at all it refuses the same way
    (`no usable bezelc found. Tried: …`, exit 2), so a stale compiler shows a RED that is an
    artifact, not a defect (#5011). A `src/`-touching lane gets the fresh compiler from its area
    run; a doc-only lane has no area and refreshes it with `scripts/agent_check.sh --build-only`
    (which also builds the six test binaries, so it is not free).
    A lane that **raises** a ratchet count banks it **in the same commit, with its evidence** (the
    banked count, the checker's own remedy shape, and the issue the debt is registered under)
    **and** marks the banked site with the checker's own per-site marker (`// SEAM-DEBT: #N
    <reason>`, `// LOCALDECL-DEBT: #N <reason>`, `// AMBIGUOUS-RAN-FALSE-DEBT: #N <reason>`),
    because a bank
    alone leaves the per-file ceiling unexcused; a rise the lane says nothing about is a REJECT at
    review. **Never** silence a check by adding to
    `scripts/*.grandfather`: that file is a ratchet **exemption**, so the remedy is to make the row
    sound, or to mark the site with the checker's **count-clearing** marker —
    `// AMBIGUOUS-RAN-FALSE-OK: <reason>` (`check_ambiguous_ran_false`),
    `// SEAM-ACCESSOR: <reason>` (`check_imported_symbol_reads`),
    `// LOCALDECL-ONLY: <reason>` (`check_localdecl_only_walkers`) — **above** the construct it
    excuses, on its own line: `AMBIGUOUS-RAN-FALSE-OK` attaches to the next `BEZEL_TEST` opener
    within 8 lines below it, `LOCALDECL-ONLY` to the next cast line within 8,
    `SEAM-ACCESSOR` to its own line and the next non-blank, non-`//` line within 8. A `-DEBT`
    marker does **not** remove a site
    from the count: it justifies only a rise past the per-file ceiling, so on its own it does not
    clear a count-based RED. A lane that cannot
    run the sweep (build budget) writes `NO VERDICT` on this step, with the reason — it never
    skips it silently.
"""

# The tip's item 7: the BASE text plus the three facts, in the tip's wording.
TIP_FACTS = """
   **And the tree that is MEASURED must be the tree the run READS**: `git diff --quiet`
   (no pathspec) must exit **0** — the working tree agrees with the index — and
   `git status --short` must show **no `??` path** (`git ls-files --others --exclude-standard`
   must be empty). MEASURED on `c1da645c6` (base `e82960f1b`): an unstaged edit to
   `src/codegen/LlvmBackend_Assign.cpp`, a path the fix did NOT touch, leaves `git write-tree`
   at `83be9b54d3483470169a1c9585481d6aba031de2` and leaves the path-scoped check above at
   rc 0, so the leg reads as MEASURED, yet `git diff --quiet` exits 1 and the build reads the
   WORKING tree; an untracked file is in neither the index nor `git diff --quiet` (both read
   rc 0 with the file present) and is read by the sweep's own walk of the filesystem, so
   `git ls-files --others --exclude-standard` must be empty.
   **And the revert must have removed EXACTLY the fix's change**: the paths that differ from
   the base must be **exactly** the test files that carry the new row (`git diff --name-only
   <base>` lists them), so the tree IS the base's tree apart from those test files. MEASURED on
   `c1da645c6` (base `e82960f1b`): `git revert -n --no-edit c1da645c6 e82960f1b` — the
   **wrong leg**, which reverts the base as well as the fix — is **NOT** the procedure: it
   exits 0, leaves a **non-empty** status, and the fix's own paths DO hold the base's content
   (`git diff --quiet e82960f1b -- <the fix's own src paths>` exits 0), so every check above
   passes, yet `git diff --name-only e82960f1b` lists `src/codegen/LlvmBackend_Assign.cpp`
   and `tests/codegen/producer_temporary_array_ctor_arg_discharge_10173_test.cpp` — the BASE's
   own changes are gone and the leg measures a tree that is neither the base's nor the tip's.
"""


TIP_ITEM7_VERBATIM = """
7. Every fix ships a **spec-cited regression test that FAILS without it and PASSES with it**, proven
   mechanically and reported per row: copy the changed `src/` files to scratch, **revert the fix**
   (the procedure below), run the filter (red), restore the copies and the index, run again
   (green), and confirm `git status --short` is clean. Never `git stash`. New tests use `runAot` /
   `runAotChecked`; the in-process JIT harness is deprecated, so port a JIT row when you touch one.
   **Every new gtest row is red on the base.** A program that is green on both arms is not a
   gtest row. If a spec sentence decides its verdict (an admitting twin, a must-still-admit
   shape, a live-source variant), put it with that sentence under `corpus-candidates/` in your
   probe directory and name it in the handback; the harvest lane makes it a corpus case. At most
   **two** gtest boundary controls per suite, only for a check a corpus case cannot express
   (`assertNoLeak` over a loop, an ASan leg), each red under a plausible wrong fix that the commit
   body names (owner, 2026-11-12).
   **The revert must be one that CAN land, and you must confirm that it DID.** `git checkout
   <base> -- <the files the fix touched>` is **NOT** the procedure: git aborts the WHOLE pathspec
   list on a path the base does not have, so for a fix that **ADDED** a file (a new test file, a
   new script, a new corpus case) it reverts **nothing** — `git status --short` stays **empty**,
   the tree is unchanged, the row still passes, and the lane's own "the status is clean" check is
   satisfied, so NOTHING reports the failure. MEASURED on `cea891ea2` (a commit on `r30-c1` that
   ADDS `scripts/gate/tests/test_documented_configure_command.py`): `git checkout cea891ea2~1 -- <its
   eight files>` exits 1 with `error: pathspec 'scripts/gate/tests/test_documented_configure_command.py'
   did not match any file(s) known to git`, `git status --short` is empty, `git write-tree` is the
   tip's tree, and `test_the_readme_teaches_the_canonical_command` is **green** — the shape a lane
   reads as "it passes without the fix".
   Revert with `git revert -n --no-edit <sha>` (it reverts what the fix **ADDED** as well), or
   revert **only the files the fix MODIFIED** (`git checkout <base> -- <the files the fix
   MODIFIED>`) — **`<base>` is the commit the stack SITS ON**: the commit's own parent for a
   single commit (`git rev-parse <sha>^`), the parent of the **FIRST** commit of a stack
   (`git rev-parse <first>^`), and **never** the tip's parent. A base that is merely *an*
   ancestor is not the base — the landing condition below compares the tree's content at the
   fix's own paths against the base's content there, so a wrong base makes even a correct leg
   read **unmeasured** (MEASURED on `af467d1e0`: the correct leg is rc 1 against
   `af467d1e0~17`, an ancestor that still has those paths) — and the pathspec must name only
   paths that EXIST at the base, and it must
   name **files, never a directory**: a directory pathspec (`git checkout <base> -- src/`)
   reverts the files the fix MODIFIED and **silently keeps** the ones it ADDED, so the tree
   is neither the base's nor the tip's. **The new row must
   survive the revert**: a revert that removed it leaves nothing to measure, so put it back
   (`git checkout <sha> -- <the test files>`) and say so in the handback. Restore the worktree
   afterwards with `git revert --quit` then `git reset --hard HEAD` (a `git checkout <base> --
   <paths>` leaves the base content staged, so the copies alone do not make the status clean).
   **Confirm the revert LANDED**: right after the revert `git status --short` must be **non-empty**
   and the tree must differ from the tip's (`git write-tree` != `git rev-parse HEAD^{tree}`) —
   **and the fix must be GONE from the tree**: the fail-without leg is MEASURED only when the
   tree IS the base's tree **on the fix's own paths**, so on every path the fix touched,
   **apart from the test files that carry the new row**, the tree must hold the **base's**
   content (`git diff --quiet <base> -- <those paths>` exits **0**). **DERIVE that path list —
   `git diff --name-only <base> <sha>` — never choose it by hand**: a hand-chosen list can
   satisfy the condition on a half-reverted tree (MEASURED on `af467d1e0`: narrowed to the
   files the fix MODIFIED, the condition holds on the half-reverted tree). The condition is
   **strictly stronger than the two checks it replaces** — it is what catches that half-revert
   — and it is only as strong as the list and the base it is given, so it still holds when the
   lane calls one of the fix's own source files a test file that carries the new row. A tree
   that is neither the base's nor the tip's is **unmeasured**, not a pass: MEASURED on
   `af467d1e0` (which ADDED `src/codegen/LlvmBackend_Serialization.hpp`),
   `git checkout <base> -- src/` exits **0**, leaves a **non-empty** status and a tree that
   **differs** from the tip's — both landing checks pass — yet the MODIFIED
   `LlvmBackend_Setup.cpp` is byte-identical to the base and the ADDED header is
   byte-identical to the tip, so the fix is only half gone.
   **And the tree that is MEASURED must be the tree the run READS**: `git diff --quiet`
   (no pathspec) must exit **0** — the working tree agrees with the index — and
   `git status --short` must show **no `??` path** (`git ls-files --others --exclude-standard`
   must be empty). MEASURED on `c1da645c6` (base `e82960f1b`): an unstaged edit to
   `src/codegen/LlvmBackend_Assign.cpp`, a path the fix did NOT touch, leaves `git write-tree`
   at `83be9b54d3483470169a1c9585481d6aba031de2` and leaves the path-scoped check above at
   rc 0, so the leg reads as MEASURED, yet `git diff --quiet` exits 1 and the build reads the
   WORKING tree; an untracked file is in neither the index nor `git diff --quiet` (both read
   rc 0 with the file present) and is read by the sweep's own walk of the filesystem, so
   `git ls-files --others --exclude-standard` must be empty.
   **And the revert must have removed EXACTLY the fix's change**: the paths that differ from
   the base must be **exactly** the test files that carry the new row (`git diff --name-only
   <base>` lists them), so the tree IS the base's tree apart from those test files. MEASURED on
   `c1da645c6` (base `e82960f1b`): `git revert -n --no-edit c1da645c6 e82960f1b` — the
   **wrong leg**, which reverts the base as well as the fix — is **NOT** the procedure: it
   exits 0, leaves a **non-empty** status, and the fix's own paths DO hold the base's content
   (`git diff --quiet e82960f1b -- <the fix's own src paths>` exits 0), so every check above
   passes, yet `git diff --name-only e82960f1b` lists `src/codegen/LlvmBackend_Assign.cpp`
   and `tests/codegen/producer_temporary_array_ctor_arg_discharge_10173_test.cpp` — the BASE's
   own changes are gone and the leg measures a tree that is neither the base's nor the tip's.
   **A revert step that cannot be performed is NOT a pass**: an **error**, an **empty** `git status
   --short`, two identical trees, a tree that still holds any of the fix's changes, a tree that
   differs from the base on any path but the new row's test files, a working tree that
   disagrees with the index, or an **untracked** path mean
   the fail-without leg is **unmeasured** — the handback says so instead of quoting the row's
   result. **An unmeasured leg means the proof CANNOT BE COMPLETED**: the lane measures the
   leg another way (revert **only the files the fix MODIFIED**, remove the files the fix
   **ADDED** apart from the new row's test files, and **restore the files the fix DELETED**)
   rather than handing back a row it did not measure. An **ADDED** and a **DELETED** file need
   **opposite** moves, because only the base has both: an ADDED path does not EXIST at the
   base, so it is **removed** from the tree, while a DELETED path **does** EXIST at the base,
   so it is **restored** with `git checkout <base> -- <that path>` (MEASURED on the deleting fix
   `040cc4dd`: with the escape hatch as written the DELETED path stays missing and the
   condition is rc 1, so the leg cannot be completed until it is restored; procedure (a) —
   `git revert -n` — is unaffected, because a revert restores a DELETED file by itself).
7a. **The ratchet sweep is part of the lane's evidence.** Before handing back, run
    `scripts/ratchet_sweep.sh` **in the lane's own worktree** (build-free, but not quick: the
    script's docstring says "~70 s" and a MEASURED full sweep on an idle box took **237 s
    (3m56s)** — budget minutes, not a minute) and quote its summary line in the handback:
    `ratchet_sweep: N/N PASS`, or the RED count with every RED's
    ratchet named. This is the lane's own evidence; it does **not** replace the coordinator's
    pre-gate sweep on the staging tip (runbook, *Gate protocol*, step 4), which is the sweep that
    certifies the tree a gate runs on. Run it with a **fresh `build/bezelc`** — a `build/bezelc`
    older than the newest `src/` file makes `check_internal_residual` refuse to measure
    (`build/bezelc is STALE …`, exit 2), and with no `build/` at all it refuses the same way
    (`no usable bezelc found. Tried: …`, exit 2), so a stale compiler shows a RED that is an
    artifact, not a defect (#5011). A `src/`-touching lane gets the fresh compiler from its area
    run; a doc-only lane has no area and refreshes it with `scripts/agent_check.sh --build-only`
    (which also builds the six test binaries, so it is not free).
    A lane that **raises** a ratchet count banks it **in the same commit, with its evidence** (the
    banked count, the checker's own remedy shape, and the issue the debt is registered under)
    **and** marks the banked site with the checker's own per-site marker (`// SEAM-DEBT: #N
    <reason>`, `// LOCALDECL-DEBT: #N <reason>`, `// AMBIGUOUS-RAN-FALSE-DEBT: #N <reason>`),
    because a bank
    alone leaves the per-file ceiling unexcused; a rise the lane says nothing about is a REJECT at
    review. **Never** silence a check by adding to
    `scripts/*.grandfather`: that file is a ratchet **exemption**, so the remedy is to make the row
    sound, or to mark the site with the checker's **count-clearing** marker —
    `// AMBIGUOUS-RAN-FALSE-OK: <reason>` (`check_ambiguous_ran_false`),
    `// SEAM-ACCESSOR: <reason>` (`check_imported_symbol_reads`),
    `// LOCALDECL-ONLY: <reason>` (`check_localdecl_only_walkers`) — **above** the construct it
    excuses, on its own line: `AMBIGUOUS-RAN-FALSE-OK` attaches to the next `BEZEL_TEST` opener
    within 8 lines below it, `LOCALDECL-ONLY` to the next cast line within 8,
    `SEAM-ACCESSOR` to its own line and the next non-blank, non-`//` line within 8. A `-DEBT`
    marker does **not** remove a site
    from the count: it justifies only a rise past the per-file ceiling, so on its own it does not
    clear a count-based RED. A lane that cannot
    run the sweep (build budget) writes `NO VERDICT` on this step, with the reason — it never
    skips it silently."""


def _tip_item7():
    """The tip's item 7: the shipped text, verbatim."""
    return TIP_ITEM7_VERBATIM


def fixtures():
    """-> [(name, text, expect_rejected)] the self-test's fixed arms."""
    arms = [
        # M1 in isolation: the spelling item 7 teaches must certify the base
        # leg.  Every arm below carries the three facts, so what differs
        # between them is the SPELLING and nothing else.
        ('safe-revert-n', _fixture(_item7(SAFE, TIP_FACTS)), False),
        # The right range.
        ('safe-range', _fixture(_item7(
            'Revert with `git revert -n --no-edit <base>..<tip>` and confirm '
            'that it landed.', TIP_FACTS)), False),
        # The compound spelling, which item 7 teaches as the alternative.
        ('safe-checkout-modified', _fixture(_item7(
            'Revert only the files the fix MODIFIED (`git checkout <base> -- '
            '<the files the fix MODIFIED>`) and confirm that it landed.',
            TIP_FACTS)), False),
        # The wrong legs: #10412's D1, D2, D3, and the range whose left
        # endpoint is not the base.  Each is the DOCUMENT'S OWN spelling, and
        # each is measured.
        ('wrong-leg-base', _fixture(_item7(
            'Revert with `git revert -n --no-edit <base>` and confirm that it '
            'landed.', TIP_FACTS)), True),
        ('wrong-leg-parent', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>^` and confirm that it '
            'landed.', TIP_FACTS)), True),
        ('wrong-leg-fix-and-base', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha> <base>` and confirm '
            'that it landed.', TIP_FACTS)), True),
        ('wrong-leg-range', _fixture(_item7(
            'Revert with `git revert -n --no-edit <first>..<tip>` and confirm '
            'that it landed.', TIP_FACTS)), True),
        # #10415's F1: the wrong leg spelled OUTSIDE the three shapes the
        # classifier used to enumerate, taught ALONGSIDE a safe spelling --
        # the shape that reaches the hole, because a spelling the classifier
        # does not recognise is never measured.
        ('wrong-leg-no-commit', _fixture(_item7(
            'Revert with `git revert --no-commit --no-edit <base>` and confirm '
            'that it landed. Or revert with `git revert -n --no-edit <sha>`.',
            TIP_FACTS)), True),
        ('wrong-leg-git-c', _fixture(_item7(
            'Revert with `git -c core.editor=true revert -n --no-edit <base>` '
            'and confirm that it landed. Or revert with `git revert -n '
            '--no-edit <sha>`.', TIP_FACTS)), True),
        ('wrong-leg-head-parent', _fixture(_item7(
            'Revert with `git revert -n --no-edit HEAD~1` and confirm that it '
            'landed. Or revert with `git revert -n --no-edit <sha>`.',
            TIP_FACTS)), True),
        # #10415's F2: a command that UNDOES the leg, taught BEFORE the row
        # runs.  The restore step is harmless AFTER the row; before it, the
        # row measures the TIP.
        ('restore-then-run', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then restore the changed files with `git checkout <sha> '
            '-- <the files the fix MODIFIED>` and run the filter (red).',
            TIP_FACTS)), True),
        ('reset-before-run', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then `git reset --hard HEAD` and run the filter (red).',
            TIP_FACTS)), True),
        # The ADMITTING TWINS: the same two commands taught AFTER the row
        # runs, which is the restore step the document really teaches.
        ('restore-after-run', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then run the filter (red) and restore the changed files '
            'with `git checkout <sha> -- <the files the fix MODIFIED>`.',
            TIP_FACTS)), False),
        ('reset-after-run', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then run the filter (red) and restore the worktree with '
            '`git reset --hard HEAD`.', TIP_FACTS)), False),
        # M2 in isolation: the three facts are what reject the legs that are
        # not proofs, and without them the leg reads as MEASURED.
        ('no-facts', _fixture(_item7(SAFE)), True),
        # The BASE tree's item 7, VERBATIM: the issue's actual repro.
        ('base-item-7-verbatim', _fixture(BASE_ITEM7_VERBATIM), True),
        # The tip's item 7, VERBATIM.
        ('tip-item-7', _fixture(_tip_item7()), False),
        # A MUTATION of the tip: the three facts removed.
        ('tip-mutated-facts-removed', _fixture(
            _tip_item7().replace('`git diff --quiet`', 'the diff')
            .replace('`git ls-files --others --exclude-standard`',
                     'the listing')
            .replace('`git diff --name-only\n   <base>`', 'the paths')), True),
        # A document that NAMES the facts in prose but teaches no command:
        # two incidental words must not decide the verdict.
        ('words-but-no-commands', _fixture(_item7(
            SAFE + ' The leg must be untracked and the tree must be quiet.')),
            True),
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
        rows.append({'name': name, 'expect_rejected': expect_rejected,
                     'rejected': rejected, 'ok': good, 'findings': findings})
    findings = judge(doc_text)
    shipped_ok = not findings
    if not shipped_ok:
        ok = False
    rows.append({'name': 'shipped-document', 'expect_rejected': False,
                 'rejected': bool(findings), 'ok': shipped_ok,
                 'findings': findings})
    return ok, rows


# --------------------------------------------------------------------------
# Entry point
# --------------------------------------------------------------------------

def main(argv):
    parser = argparse.ArgumentParser(
        description="Semantic claim checker for docs/ops/lane-contract.md's "
                    "item 7 fail-without leg.")
    parser.add_argument('--strict', action='store_true',
                        help='the gate-compatible spelling; same as the default')
    parser.add_argument('--self-test', action='store_true',
                        help='run the fixed mutant arms')
    parser.add_argument('--doc', default=None,
                        help='the document to check (default: the shipped one)')
    args = parser.parse_args(argv[1:])

    doc_path = pathlib.Path(args.doc) if args.doc else DEFAULT_DOC
    if not doc_path.is_file():
        sys.stderr.write('check_lane_contract_failwithout: cannot read %s\n'
                         % doc_path)
        return 2
    doc_text = doc_path.read_text(encoding='utf-8')

    if args.self_test:
        ok, rows = run_self_test(doc_text)
        for row in rows:
            print('%-30s %-8s %s' % (row['name'],
                                     'REJECT' if row['rejected'] else 'ACCEPT',
                                     'ok' if row['ok'] else 'UNEXPECTED'))
            for f in row['findings']:
                print('    -> %s' % f)
        if not ok:
            print('CONTROL FAILED: an arm came out the other way.')
            return 1
        print("CONTROL HOLDS: every arm came out as declared, so the "
              "shipped document's PASS is not vacuous.")
        return 0

    findings = judge(doc_text)
    if findings:
        print('check_lane_contract_failwithout: FAIL - %d finding(s)'
              % len(findings))
        for f in findings:
            print('  - %s' % f)
        return 1
    print("check_lane_contract_failwithout: PASS - item 7's taught spelling "
          "was MEASURED to certify the base leg, and the conditions item 7 "
          "requires were MEASURED to reject a stray unstaged edit, an "
          "untracked file, a revert that removed more than the fix, and the "
          "row's test file rewritten")
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
