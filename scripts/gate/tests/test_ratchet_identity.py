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

The two-tree rows run the REAL checker from the REAL tree: the same dangling
citation is planted in each tree, so each run reports its own violation — which
proves it measured the tree it was run from — and the ``tree=`` value must name
that tree.
"""
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

from orch_tools_support import SCRIPTS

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
        self.assertEqual(ta, str(a),
                         'tree= must name the tree that was measured (%s)' % a)
        self.assertEqual(tb, str(b),
                         'tree= must name the tree that was measured (%s)' % b)
        self.assertNotEqual(ta, tb,
                            'two different trees must not print one identity')

    def test_two_trees_inside_one_repository_each_name_themselves(self):
        """F1: --show-toplevel walks UP, so the ENCLOSING repo used to be named."""
        with tempfile.TemporaryDirectory(prefix='ratchet-ident-in-') as td:
            outer = pathlib.Path(td) / 'outer'
            outer.mkdir()
            subprocess.run(['git', 'init', '-q', '-b', 'main'], cwd=str(outer),
                           check=True)
            (outer / 'README').write_text('x\n')
            subprocess.run(['git', '-C', str(outer), 'add', '-A'], check=True)
            subprocess.run(['git', '-C', str(outer),
                            '-c', 'user.email=a@b.invalid', '-c', 'user.name=t',
                            'commit', '-q', '-m', 'init'], check=True)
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
            subprocess.run(['git', 'init', '-q', '-b', 'main'], cwd=str(outer),
                           check=True)
            (outer / 'README').write_text('x\n')
            subprocess.run(['git', '-C', str(outer), 'add', '-A'], check=True)
            subprocess.run(['git', '-C', str(outer),
                            '-c', 'user.email=a@b.invalid', '-c', 'user.name=t',
                            'commit', '-q', '-m', 'init'], check=True)
            sub = outer / 'sub'
            sub.mkdir()
            suffix = self.mod.suffix(str(sub), str(SCRIPTS / MODULE))
            self.assertIn('tree=%s ' % sub, suffix,
                          'the module replaced the caller\'s root: %s' % suffix)
            self.assertNotIn('tree=%s ' % outer, suffix,
                             'the module named the enclosing repository: %s' % suffix)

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
        """F6's guard: making the root required is safe because all pass one."""
        callers = []
        for path in sorted(SCRIPTS.glob('*.py')):
            if path.name == MODULE:
                continue
            src = path.read_text(encoding='utf-8', errors='replace')
            if 'from ratchet_identity import suffix' not in src:
                continue
            callers.append(path.name)
            for m in re.finditer(r'_ratchet_suffix\(([^)]*)\)', src):
                args = m.group(1).strip()
                if args.startswith('*'):
                    continue          # the fail-soft fallback's own signature
                self.assertNotEqual(args, '',
                                    '%s calls _ratchet_suffix() with no root'
                                    % path.name)
        self.assertGreaterEqual(len(callers), 30,
                                'only %d checkers use the identity: %s'
                                % (len(callers), callers))


if __name__ == '__main__':
    unittest.main()
