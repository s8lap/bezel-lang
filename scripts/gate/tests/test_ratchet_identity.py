"""scripts/ratchet_identity.py: the identity must name the TREE THAT WAS MEASURED.

#10334.  A ratchet's verdict line used to name no tree at all, so a number read
from the wrong checkout looked like a number about the tree the reader meant.

rev-n64's BLOCKING finding on the first attempt at this fix (F1): the module
replaced the root the CALLER passed with ``git -C <root> rev-parse
--show-toplevel``, and ``--show-toplevel`` WALKS UP.  A tree that is INSIDE a
repository but is not that repository's root was therefore reported as the
ENCLOSING repository, so all four fields of the identity described a tree that
was not measured — silently, and with full confidence.  MEASURED by rev-n64:
two different trees, each measured in its own right (each reported its own
violation), printed the SAME identity.

A field that can name the wrong tree is WORSE than no field: it makes the next
misreading look authoritative.  So these rows pin the property directly:

  * two trees INSIDE one git repository -> each names ITSELF (the F1 case);
  * two trees OUTSIDE any git repository -> each names ITSELF (the control row:
    the same check, where git can say nothing at all);
  * a missing root is an ERROR, not a guess (rev-n64's F6: the WIP's derivation
    survived as the module's DEFAULT);
  * the module does not replace the caller's root with git's answer (F1);
  * every committed call site passes a root (so making the root required is
    safe);
  * the identity is an APPEND that carries no ``check_`` token, so no consumer's
    ``sed`` address can start earlier than it did.

#10365 adds FIVE more shapes to that list, all one family -- the identity can
name a tree that was NOT measured, and nothing enforces that every checker
emits one:

  * an EMPTY root is an ERROR, not the cwd (the module used to invent one);
  * a RELATIVE root is an ERROR, not the cwd resolved against it;
  * ONE tree has ONE spelling: the symlink and the path it points at print the
    same ``tree=``, because an identity that can spell one tree two ways cannot
    be compared across checkers;
  * every committed call site passes a root the module will ACCEPT -- the old
    guard compared SOURCE TEXT, so a call site written ``_ratchet_suffix('')``
    (whose source text is ``''``, not the empty string) passed the very guard
    that exists to catch it;
  * every checker the gate runs CARRIES the identity, and the SWEEP fails one
    that does not, so a checker cannot opt out of the identity quietly.

The two-tree rows run the REAL checker from the REAL tree: the same dangling
citation is planted in each tree, so each run reports its own violation — which
proves it measured the tree it was run from — and the ``tree=`` value must name
that tree.
"""
import ast
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

from orch_tools_support import SCRIPTS

sys.path.insert(0, str(SCRIPTS))
from git_sandbox import clean_git_env  # noqa: E402

CHECKER = 'check_src_citations.py'
MODULE = 'ratchet_identity.py'

# The dangling citation planted in each synthetic tree.  §2923 resolves nowhere,
# so each run reports the violation in ITS OWN src/a.cpp.
DANGLING = '// §2923 issue'


def _tree_of(text):
    """The ``tree=`` value in a verdict line, or None."""
    for tok in text.replace('[', ' ').replace(']', ' ').split():
        if tok.startswith('tree='):
            return tok[len('tree='):]
    return None


def _make_tree(base, name):
    """A synthetic tree with the REAL checker and the REAL identity module."""
    t = pathlib.Path(base) / name
    (t / 'scripts').mkdir(parents=True)
    (t / 'src').mkdir()
    (t / 'docs').mkdir()
    shutil.copy2(SCRIPTS / CHECKER, t / 'scripts' / CHECKER)
    shutil.copy2(SCRIPTS / MODULE, t / 'scripts' / MODULE)
    (t / 'docs' / 'Bezel_Language_Spec.md').write_text(
        '# S\n\n### 9.7 Records\n\n1. First item\n\n**Version 0.300 — October 2026**\n')
    (t / 'src' / 'a.cpp').write_text(DANGLING + '\n')
    return t


def _run_checker(tree):
    """Run the real checker with cwd=tree; return the CompletedProcess."""
    return subprocess.run([sys.executable, 'scripts/' + CHECKER],
                          cwd=str(tree), capture_output=True, text=True, timeout=120)


class TwoTreeTest(unittest.TestCase):
    """The two-tree shape, inside and outside a repository."""

    def _assert_names_itself(self, a, b):
        ra, rb = _run_checker(a), _run_checker(b)
        for tree, r in ((a, ra), (b, rb)):
            # It measured THIS tree: the violation it reports is its own file.
            self.assertIn('a.cpp', r.stdout + r.stderr,
                          'the checker did not report %s\'s own violation' % tree)
            self.assertNotEqual(r.returncode, 0,
                                'the planted citation was not detected in %s' % tree)
        ta = _tree_of(ra.stdout + ra.stderr)
        tb = _tree_of(rb.stdout + rb.stderr)
        # #10365: the identity names the tree in its ONE spelling, so the
        # expectation is the tree's canonical path, not the path the caller
        # happened to spell.
        self.assertEqual(ta, os.path.realpath(str(a)),
                         'tree= must name the tree that was measured (%s)' % a)
        self.assertEqual(tb, os.path.realpath(str(b)),
                         'tree= must name the tree that was measured (%s)' % b)
        self.assertNotEqual(ta, tb,
                            'two different trees must not print one identity')

    def test_two_trees_inside_one_repository_each_name_themselves(self):
        """F1: --show-toplevel walks UP, so the ENCLOSING repo used to be named."""
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-in-') as td:
            outer = pathlib.Path(td) / 'outer'
            outer.mkdir()
            # NO `GIT_*` variable is INHERITED (issue #11336): with `GIT_DIR`
            # exported, `git -C <outer> add -A` stages into the CALLER's index
            # and `git -C <outer> commit` commits into the CALLER's history.
            subprocess.run(['git', 'init', '-q', '-b', 'main'], cwd=str(outer),
                           check=True, env=clean_git_env())
            (outer / 'README').write_text('x\n')
            subprocess.run(['git', '-C', str(outer), 'add', '-A'], check=True,
                           env=clean_git_env())
            subprocess.run(['git', '-C', str(outer),
                            '-c', 'user.email=a@b.invalid', '-c', 'user.name=t',
                            'commit', '-q', '-m', 'init'], check=True,
                           env=clean_git_env())
            self._assert_names_itself(_make_tree(outer, 'A'),
                                      _make_tree(outer, 'B'))

    def test_two_trees_outside_any_repository_each_name_themselves(self):
        """The control row: the same property where git can say nothing."""
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-out-') as td:
            probe = subprocess.run(['git', '-C', td, 'rev-parse', '--show-toplevel'],
                                   capture_output=True, text=True)
            if probe.returncode == 0:
                self.fail('the temporary tree %s is inside the git repository %s, '
                          'so the OUTSIDE case cannot be constructed here'
                          % (td, probe.stdout.strip()))
            self._assert_names_itself(_make_tree(td, 'A'), _make_tree(td, 'B'))


class ModuleTest(unittest.TestCase):
    """The module's own contract: it names the tree it is given, or it errors."""

    def setUp(self):
        sys.path.insert(0, str(SCRIPTS))
        self.addCleanup(sys.path.remove, str(SCRIPTS))
        import ratchet_identity
        self.mod = ratchet_identity

    def test_a_missing_root_is_an_error_not_a_guess(self):
        """F6: root=None must not fall back to a derivation."""
        with self.assertRaises(ValueError):
            self.mod.suffix(None)
        with self.assertRaises(ValueError):
            self.mod.tag('check_x: OK', None)

    def test_the_root_is_not_replaced_by_the_git_toplevel(self):
        """F1, at the module level: a subdirectory of a repo stays itself."""
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-mod-') as td:
            outer = pathlib.Path(td) / 'outer'
            outer.mkdir()
            # NO `GIT_*` variable is INHERITED (issue #11336): with `GIT_DIR`
            # exported, `git -C <outer> add -A` stages into the CALLER's index
            # and `git -C <outer> commit` commits into the CALLER's history.
            subprocess.run(['git', 'init', '-q', '-b', 'main'], cwd=str(outer),
                           check=True, env=clean_git_env())
            (outer / 'README').write_text('x\n')
            subprocess.run(['git', '-C', str(outer), 'add', '-A'], check=True,
                           env=clean_git_env())
            subprocess.run(['git', '-C', str(outer),
                            '-c', 'user.email=a@b.invalid', '-c', 'user.name=t',
                            'commit', '-q', '-m', 'init'], check=True,
                           env=clean_git_env())
            sub = outer / 'sub'
            sub.mkdir()
            suffix = self.mod.suffix(str(sub), str(SCRIPTS / MODULE))
            self.assertIn('tree=%s ' % os.path.realpath(str(sub)), suffix,
                          'the module replaced the caller\'s root: %s' % suffix)
            self.assertNotIn('tree=%s ' % os.path.realpath(str(outer)), suffix,
                             'the module named the enclosing repository: %s' % suffix)

    def test_an_empty_root_is_an_error_not_a_guess(self):
        """#10365: ``abspath('')`` is the CWD, so accepting it invents a tree.

        MEASURED before the fix: ``suffix('')`` returned the CWD's identity --
        the CWD's sha, the CWD's dirty flag, the CWD's path -- for a root
        nobody passed.  A module whose one job is to name a tree must not be
        allowed to invent one, so this is an ERROR.
        """
        for empty in ('', '   ', '\t'):
            with self.assertRaises(ValueError):
                self.mod.suffix(empty)
            with self.assertRaises(ValueError):
                self.mod.tag('check_x: OK', empty)

    def test_a_relative_root_is_an_error_not_a_guess(self):
        """#10365: a relative root resolves against the CWD -- the same lie."""
        for relative in ('.', '..', 'scripts', './scripts'):
            with self.assertRaises(ValueError):
                self.mod.suffix(relative)

    def test_one_tree_has_one_spelling(self):
        """#10365: a symlinked root and the path it points at are ONE tree.

        MEASURED before the fix: the module named the symlink, so one tree
        had two spellings and two verdict lines about it did not compare
        equal.  An identity that can spell one tree two ways cannot be
        compared across checkers, which is the only comparison it is for.
        """
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-spell-') as td:
            target = pathlib.Path(td) / 'target'
            target.mkdir()
            link = pathlib.Path(td) / 'link'
            os.symlink(str(target), str(link))
            a = self.mod.suffix(str(target), str(SCRIPTS / MODULE))
            b = self.mod.suffix(str(link), str(SCRIPTS / MODULE))
            self.assertEqual(_tree_of(a), os.path.realpath(str(target)))
            self.assertEqual(_tree_of(b), _tree_of(a),
                             'one tree printed two spellings: %r and %r'
                             % (_tree_of(a), _tree_of(b)))

    def test_the_identity_is_an_append_without_a_checker_name_token(self):
        """The consumer-safety property: no sed address can start earlier."""
        line = 'check_src_citations: clean (every §-citation in src/ resolves)'
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-tag-') as td:
            suffix = self.mod.suffix(td, str(SCRIPTS / MODULE))
            tagged = self.mod.tag(line, td, str(SCRIPTS / MODULE))
            self.assertTrue(tagged.startswith(line),
                            'the identity must be an append: %r' % tagged)
            self.assertTrue(tagged.endswith(suffix))
            appended = tagged[len(line):]
            self.assertNotIn('check_', appended,
                             'the appended text carries a check_ token: %r' % appended)

    def test_every_committed_call_site_passes_a_root(self):
        """F6's guard: making the root required is safe because all pass one.

        #10365 STRENGTHENED this row.  It used to compare the SOURCE TEXT
        between the parentheses against the empty string, and the source text
        of a call site written ``_ratchet_suffix('')`` is the two characters
        ``''`` -- which is NOT the empty string, so the row stayed GREEN on the
        very shape it exists to catch.  MEASURED by rev-n78 (mutation C).  The
        row now reads the call site's argument as an AST node, so a literal
        that is empty, blank, or RELATIVE is caught: a relative root resolves
        against the cwd, and the module now refuses both.
        """
        callers = []
        offenders = []
        for path in sorted(SCRIPTS.glob('*.py')):
            if path.name == MODULE:
                continue
            src = path.read_text(encoding='utf-8', errors='replace')
            if 'from ratchet_identity import suffix' not in src:
                continue
            callers.append(path.name)
            for node in ast.walk(ast.parse(src)):
                if not isinstance(node, ast.Call):
                    continue
                func = node.func
                name = getattr(func, 'id', None) or getattr(func, 'attr', None)
                if name != '_ratchet_suffix':
                    continue
                for arg in node.args:
                    if not (isinstance(arg, ast.Constant)
                            and isinstance(arg.value, str)):
                        continue
                    if not os.path.isabs(arg.value):
                        offenders.append(
                            '%s calls _ratchet_suffix(%r), which is not an '
                            'absolute path' % (path.name, arg.value))
        self.assertEqual(offenders, [],
                         'a call site passes a root the module will refuse:\n'
                         + '\n'.join(offenders))
        self.assertGreaterEqual(len(callers), 30,
                                'only %d checkers use the identity: %s'
                                % (len(callers), callers))


class CoverageTest(unittest.TestCase):
    """Every checker the gate runs must carry the identity (#10365).

    MEASURED before the fix: the gate runs 28 checkers, and TWO of them
    printed no identity at all -- ``check_coverage_currency.py`` and
    ``check_run_state_copies.py``, both landed by later picks -- and NOTHING
    noticed, because nothing asked.  A check that is supposed to make every
    verdict traceable, but whose absence no check detects, loses coverage one
    pick at a time.
    """

    def _gate_checks(self):
        """The checkers the GATE runs -- derived, never enumerated."""
        gate = (SCRIPTS / 'gate_full_cycle.sh').read_text(encoding='utf-8',
                                                          errors='replace')
        return sorted(set(re.findall(r'scripts/check_[a-z_]+\.py', gate)))

    def test_every_checker_the_gate_runs_carries_the_identity(self):
        missing = []
        for rel in self._gate_checks():
            src = (SCRIPTS.parent / rel).read_text(encoding='utf-8',
                                                    errors='replace')
            if 'from ratchet_identity import suffix' not in src:
                missing.append(rel)
        self.assertEqual(missing, [],
                         'these checkers the gate runs print no identity, so '
                         'their verdicts name no tree: %s' % ', '.join(missing))

    def _sweep_tree(self, tmp, checker_text):
        """A tree the REAL sweep can run: a stub gate and one stub checker."""
        repo = pathlib.Path(tmp) / 'repo'
        (repo / 'scripts').mkdir(parents=True)
        sweep = repo / 'scripts' / 'ratchet_sweep.sh'
        shutil.copy2(SCRIPTS / 'ratchet_sweep.sh', sweep)
        sweep.chmod(0o755)
        (repo / 'scripts' / 'gate_full_cycle.sh').write_text(
            "# stub gate: the sweep greps its check list out of this file\n"
            "python3 scripts/check_stub.py --strict\n")
        (repo / 'scripts' / 'check_stub.py').write_text(checker_text)
        return repo

    def test_the_sweep_fails_a_checker_that_printed_no_identity(self):
        """THE ENFORCEMENT MECHANISM: the sweep is what makes a checker
        without an identity FAIL rather than pass quietly.

        The sweep runs every checker the gate runs, so it is where the
        question can be asked of the BYTES the checker printed.  A checker
        that exits 0 but printed no identity is a FAIL there -- at every
        pre-gate sweep, and at every review's check-12 sweep -- instead of a
        quiet PASS.
        """
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-cover-') as tmp:
            repo = self._sweep_tree(tmp,
                                    "#!/usr/bin/env python3\n"
                                    "print('check_stub: OK (count=0)')\n")
            r = subprocess.run(['bash', 'scripts/ratchet_sweep.sh'], cwd=repo,
                               capture_output=True, text=True, timeout=120)
            self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
            self.assertIn('1 of 1 RED', r.stdout)
            self.assertIn('check_stub', r.stdout)
            self.assertIn('NO ratchet identity', r.stdout)

    def test_the_sweep_passes_a_checker_that_printed_the_identity(self):
        """The control row: the enforcement above is not a blanket FAIL.

        A checker that prints the identity in the module's shape passes, so
        the row above cannot be passing because the sweep fails everything.
        """
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-ctrl-') as tmp:
            repo = self._sweep_tree(
                tmp,
                "#!/usr/bin/env python3\n"
                "print('check_stub: OK (count=0) [tree=/tmp/stub @ abc1234567"
                " checker=0123456789ab dirty=no]')\n")
            r = subprocess.run(['bash', 'scripts/ratchet_sweep.sh'], cwd=repo,
                               capture_output=True, text=True, timeout=120)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertIn('1/1 PASS', r.stdout)
            self.assertNotIn('NO ratchet identity', r.stdout)


# The fixture the vacuous-assertion checker needs to REPORT a Class B finding:
# a running program whose oracle cannot be satisfied.
VACUOUS_ROW = '''#include "support/aot_support.hpp"
namespace {
bool hasNote(const bezel::test::JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("internal:") != std::string::npos) return true;
    return false;
}
}
BEZEL_TEST(VacSuite, VacuousShape) {
    auto r = runAot("module M;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(hasNote(r));
}
'''


class VacuousPathsTest(unittest.TestCase):
    """check_vacuous_tests must name the tree its --paths live in (#10365).

    MEASURED before the fix: ``--paths <another tree>`` reported a violation
    found in the OTHER tree while ``tree=`` named the tree the checker had
    been started in.  A field that can name the wrong tree is WORSE than no
    field, so the checker now names the tree it scanned -- and refuses, rather
    than naming one of several, when its paths do not live in one tree.
    """

    def _other_tree(self):
        """A tree that is NOT the one the checker is started in.

        Two SEPARATE temporary directories, on purpose: a path inside the
        tree the checker was started in names that tree (which is the
        committed default, `--paths tests` relative to the cwd), so the shape
        this row is about needs a path OUTSIDE it.
        """
        base = tempfile.mkdtemp(prefix='ratchet-ident-elsewhere-')
        self.addCleanup(shutil.rmtree, base, True)
        other = pathlib.Path(base) / 'other'
        (other / 'tests').mkdir(parents=True)
        (other / 'tests' / 'vac_test.cpp').write_text(VACUOUS_ROW)
        return other

    def _run(self, cwd, *args):
        return subprocess.run(
            [sys.executable, str(SCRIPTS / 'check_vacuous_tests.py')] + list(args),
            cwd=str(cwd), capture_output=True, text=True, timeout=300)

    def test_the_identity_names_the_tree_the_paths_live_in(self):
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-paths-') as td:
            other = self._other_tree()
            r = self._run(td, '--paths', str(other / 'tests'))
            named = _tree_of(r.stdout + r.stderr)
            self.assertIsNotNone(named, r.stdout + r.stderr)
            self.assertEqual(named, os.path.realpath(str(other / 'tests')),
                             'the identity must name the tree that was '
                             'scanned: %s' % r.stdout)
            # It really did measure the OTHER tree: the finding is that
            # tree's own file.
            self.assertIn('vac_test.cpp', r.stdout)

    def test_paths_in_two_trees_cannot_measure(self):
        """Two trees, one verdict line: the checker refuses rather than
        naming one of them.  Exit 2 - CANNOT MEASURE - never a green."""
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-two-') as td:
            other = self._other_tree()
            r = self._run(td, '--paths', str(other / 'tests'), 'tests')
            self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
            self.assertIn('CANNOT MEASURE', r.stderr)
            self.assertNotIn('tree=', r.stdout,
                             'a refused run must not print a verdict line')


if __name__ == '__main__':
    unittest.main()
