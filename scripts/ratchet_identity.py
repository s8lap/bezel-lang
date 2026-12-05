"""ratchet_identity — name the TREE and the CHECKER on a ratchet's verdict line.

WHY THIS EXISTS (#10334).  A ratchet's verdict line used to be

    check_ambiguous_ran_false: OK (count=32)

which says nothing about WHICH tree was measured, WHICH commit it was measured
at, or WHICH checker bytes did the measuring.  This repository has ~70
worktrees plus a main checkout that is DELIBERATELY STALE, and a stale checkout
is a SELF-CONSISTENT measurement: its checker and its baseline are the same old
pair, so it prints a green, confident number that is correct about a tree
nobody was asking about.  MEASURED twice in one run, and both are reproducible:

  * the stale main checkout prints ``OK (count=38)`` with exit 0 while the tree
    under review prints ``OK (count=32)`` — the number #10326 was filed on
    (rev-n58, which established that the observing lane's tree could never have
    measured 38);
  * ``scripts/run_status.sh`` invoked from the main checkout reads a DIFFERENT
    ledger line than the staging worktree's, because the two checkouts carry
    different ``scripts/``: on one frozen range the two print 282 and 2.

Both are the same failure: a number from a tool, quoted without its tree.  The
correctness exposure is nil — each tool was correct about the tree it ran in.
The epistemic exposure is that a green number from the wrong tree reads exactly
like a green number from the right tree.

THE SHAPE IS AN APPEND, NEVER A REFORMAT.  The gate parses these lines
(``scripts/gate_full_cycle.sh``: ``sed -n '/check_ambiguous_ran_false:/,$p'``
then ``GREEN ($(tail -1 ...))``), ``scripts/handback_check.sh`` greps
``^ratchet_sweep: `` for its summary and matches the per-check rows
END-ANCHORED (``^[A-Za-z0-9_.-]+[[:space:]]+FAIL$``), and ``scripts/pregate.sh``
takes ``tail -1`` of the sweep's log.  So a verdict line keeps its first token,
keeps its ``(count=N)`` shape, and stays the LAST line of its log; the identity
is appended inside one pair of square brackets.  Nothing is ever added as a new
line, so no ``head``-capped or ``tail``-capped window moves.

WHAT THE IDENTITY CONTAINS, and why each field earns its place:

  tree=<abs path>   THE TREE THAT WAS MEASURED — the absolute path of the
                    directory the checker scanned.  This is the field both
                    incidents turned on: two worktrees of one repository have
                    different paths, and the stale main checkout sits at
                    muscle-memory ``$HOME``.  It is passed in by the CALLER,
                    because the caller is the only thing that knows — see THE
                    CALLER PASSES THE ROOT below.  For the 25 checkers that
                    root at ``__file__`` it is the checkout root; for the five
                    that root at the cwd it is the cwd, WHICH MAY BE A
                    SUBDIRECTORY of a checkout.  It is exactly the tree that
                    was measured and never anything else — see THE MODULE NEVER
                    OVERRIDES THE ROOT below.
  @ <sha>           WHICH COMMIT that tree is at.  A path alone does not
                    identify a tree: a worktree directory is reused across
                    branches.  It is the commit of the repository the tree
                    belongs to, so for a tree inside a repository it is that
                    repository's HEAD.
  checker=<sha256>  WHICH CHECKER BYTES RAN — the first 12 hex of the checker's
                    own file.  The field a commit sha cannot supply: a dirty
                    worktree runs checker bytes no commit contains, and the
                    issue's own point is that a stale CHECKER plus a stale
                    BASELINE are self-consistent, so the pair has to be
                    nameable.  Content-hashed, not path-hashed, so it is exact.
  dirty=yes|no      WHETHER THAT TREE HOLDS BYTES NO COMMIT CONTAINS.  Without
                    it, ``tree=`` + ``@ <sha>`` does not determine the baseline
                    (or the sources) that were measured, so the identity would
                    be incomplete in exactly the case a bare hand-run reaches.
                    MEASURED cost: ``git status --porcelain`` is 0.01-0.02 s
                    here, so 26 of them add ~0.5 s to a sweep measured at 237 s.

WHAT IT DELIBERATELY DOES NOT CONTAIN:

  * NO TIMESTAMP.  The append exists so that two verdict lines can be COMPARED —
    "same tree, same checker" versus "different".  A timestamp makes every pair
    of lines differ, which destroys the only comparison the field is for, and it
    makes a line that consumers archive and diff non-reproducible (the gate
    writes each ratchet's log; ``handback_check.sh`` quotes the sweep's summary
    into a row that reviews quote back).  A timestamp would manufacture a NEW
    "two numbers that differ" confusion — the exact class this issue is about.
    Nothing in the identity is time-dependent, so a line is byte-reproducible
    for a given tree state.
  * NO BASELINE HASH — with ONE STATED EXCEPTION.  For 29 of the 30 checkers the
    baseline lives in the tree that was measured, so ``tree=`` + ``@ <sha>`` +
    ``dirty=no`` already determines it, and each checker would have to name its
    own (``.baseline``, ``.grandfather``, both or neither).  THE EXCEPTION is
    ``check_string_view_ownership.py``: its SOURCES are cwd-rooted
    (``ROOTS = ('src', 'tests')``) but its BASELINE is ``__file__``-rooted
    (``BASELINE = pathlib.Path(__file__).with_name(...)``), so a CROSS-TREE run
    — this checker's bytes from one tree, the cwd in another — compares the
    cwd's sources against the OTHER tree's baseline while ``tree=`` names the
    cwd, and the identity then does NOT determine the baseline.  MEASURED by
    rev-n64.  No committed consumer runs a checker across trees, and changing
    which baseline a checker compares against would change WHAT IS COUNTED,
    which this module does not touch — so the exception is STATED here rather
    than fixed.  The other four cwd-rooted checkers have no baseline at all.
  * NO VERSION STRING.  There is none in these scripts; the content hash is the
    version.

THE CALLER PASSES THE ROOT — this module does NOT guess it, and it does not
accept a missing one.  An earlier draft derived the tree from THIS module's own
``__file__`` on the assumption that every ratchet derives its root from
``__file__`` too.  **That assumption is false for five ratchets** —
``check_src_citations`` (``scan(root='.')``), ``check_k_citations``
(``scan(root='.')``), ``check_vacuous_tests`` (``--paths`` defaults to
``['tests']``), ``check_string_view_ownership`` (``ROOTS = ('src', 'tests')``)
and ``check_commit_trailers`` (runs ``git rev-list`` / ``git log`` with no
``-C``) all measure the CURRENT WORKING DIRECTORY.  For those five, running
``python3 /other/tree/scripts/check_x.py`` from ``$PWD`` scans ``$PWD`` while a
self-derived ``tree=`` would name ``/other/tree`` — the very misreading this
module exists to prevent.  So every call site passes the root it measured, and
``root=None`` is an ERROR (a ``ValueError``), not a fallback: a module whose
one job is to name a tree must not be allowed to invent one.  A fallback that
derived the tree from the CHECKER's location would be wrong for exactly the
five ratchets named above, and one that derived it from the cwd would be wrong
for the other twenty-five.

THE MODULE NEVER OVERRIDES THE ROOT IT IS GIVEN.  A later draft normalised the
caller's root with ``git -C <root> rev-parse --show-toplevel``, so that a
caller sitting in a subdirectory would name the checkout instead.
``--show-toplevel`` WALKS UP, so for a tree that is INSIDE a repository but is
not that repository's root it answers with the ENCLOSING repository — and the
identity then names a tree that was NOT measured.  MEASURED (rev-n64, #10334):
two different trees, each measured in its own right (each reported its own
violation), printed the SAME identity naming the enclosing repository, so all
four fields described the wrong tree, silently.  The normalisation is therefore
GONE: ``tree=`` is the path the caller passed, full stop.  A caller that wants
the checkout asks for it (``git rev-parse --show-toplevel``); the five
cwd-rooted checkers name the directory they actually scanned, which is the
truth, and the twenty-five ``__file__``-rooted ones already name the checkout.

FAIL-SOFT, AND LOUD WHEN IT FAILS.  Three committed gate tests COPY a checker
into a synthetic tree WITHOUT its neighbours
(``test_check_internal_residual_stale_bezelc.py``,
``test_cmake_configure_blindspots.py``, ``test_documented_configure_command.py``)
and run it as a subprocess asserting an exact exit code, so a hard
``import ratchet_identity`` would turn those rows red.  Callers therefore import
it under ``try/except ImportError`` and fall back to a suffix that SAYS the
identity is unknown — a line that silently lacked its identity would be the
defect this module exists to remove.  A MISSING ROOT is not fail-soft: it is a
caller bug, and it raises.

This module changes NO verdict, NO count, NO baseline, NO ``.grandfather``, NO
scan set, NO pattern, NO allow-list and NO protection rule: it only appends
text to a line that was already printed.
"""

import hashlib
import os
import subprocess
import sys

__all__ = ['suffix', 'tag']

# Resolved once per process: a sweep runs each checker as its own subprocess,
# and the identity of a tree does not change while one checker runs.
_CACHE = {}

_UNKNOWN = 'unknown'


def _git(args, tree):
    """Run ``git -C <tree> <args>``; return stripped stdout, or None.  Never raises."""
    try:
        r = subprocess.run(['git', '-C', tree] + list(args),
                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                           timeout=30)
    except Exception:
        return None
    if r.returncode != 0:
        return None
    return r.stdout.decode('utf-8', 'replace').strip()


def _git_head(tree):
    """The tree's HEAD as a short sha, or ``unknown``.  Never raises."""
    out = _git(['rev-parse', '--short=10', 'HEAD'], tree)
    # A sha is one token of hex; anything else (a detached message, a localised
    # error) must not be pasted into a verdict line.
    if not out or any(c not in '0123456789abcdef' for c in out):
        return _UNKNOWN
    return out


def _dirty(tree):
    """``yes`` when the tree holds bytes no commit contains, else ``no``.

    Never raises and never returns ``unknown``: a tree that is not a git
    checkout at all has no uncommitted changes to report, and the reader is
    better served by ``no`` plus a non-git ``@ unknown`` than by a third value
    that every consumer would have to learn.
    """
    out = _git(['status', '--porcelain'], tree)
    if out is None:
        return 'no'
    return 'yes' if out else 'no'


def _checker_hash(checker):
    """The first 12 hex of the checker's own sha256, or ``unknown``."""
    if not checker:
        return _UNKNOWN
    try:
        with open(checker, 'rb') as fh:
            return hashlib.sha256(fh.read()).hexdigest()[:12]
    except Exception:
        return _UNKNOWN


def suffix(root, checker=None):
    """``' [tree=... @ ... checker=... dirty=...]'`` — appended to a verdict line.

    ``root`` is REQUIRED: the tree the CALLER MEASURED, as an absolute path.
    Pass it — this module cannot know it (see THE CALLER PASSES THE ROOT in the
    module docstring) and it will not derive one: ``root=None`` raises
    ``ValueError``.  The path is used AS GIVEN (after ``abspath``); the module
    never replaces it with git's answer, because git's answer can name a tree
    that was not measured (see THE MODULE NEVER OVERRIDES THE ROOT).

    ``checker`` is the file whose bytes ran and defaults to ``sys.argv[0]``,
    which is what a ratchet invocation is.
    """
    if root is None:
        raise ValueError(
            'ratchet_identity.suffix() needs the tree the CALLER MEASURED: '
            'pass it explicitly.  This module does not guess a tree and does '
            'not accept a missing one.')
    if checker is None:
        checker = sys.argv[0] if sys.argv and sys.argv[0] else None
    if checker:
        checker = os.path.abspath(checker)
    root = os.path.abspath(str(root))
    key = (root, checker)
    if key in _CACHE:
        return _CACHE[key]
    out = ' [tree=%s @ %s checker=%s dirty=%s]' % (
        root, _git_head(root), _checker_hash(checker), _dirty(root))
    _CACHE[key] = out
    return out


def tag(line, root, checker=None):
    """``line`` with the identity appended.  ``line`` keeps its own shape."""
    return line + suffix(root, checker)


if __name__ == '__main__':
    # Shell callers (scripts/ratchet_sweep.sh) read the suffix from here.
    # argv[1] is the tree measured, argv[2] the script whose bytes to name.
    # argv[1] is REQUIRED: the module does not guess a tree.
    _sys_argv = sys.argv
    if len(_sys_argv) < 2:
        sys.stderr.write(
            'usage: ratchet_identity.py <tree-measured> [checker-file]\n')
        sys.exit(2)
    sys.stdout.write(suffix(_sys_argv[1],
                            _sys_argv[2] if len(_sys_argv) > 2 else None))
