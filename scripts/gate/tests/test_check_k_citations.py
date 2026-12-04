"""Tests for scripts/check_k_citations.py (build-free, fail-closed).

fix #5586: a §-citation names a SECTION; a K-citation names a ROW of the
ownership kernel (spec §28.3.1, v0.361).  `scripts/check_src_citations.py`
resolved the §-citations, and NOTHING resolved the K-citations -- so the
v0.288 K3.9/K3.10 merge, which folded the old K3.10 row into K3.9 and left
the consume table (spec §28.3) with ELEVEN rows, orphaned four comments
that cited a row the spec does not have.

What is asserted here:

  * the checker AGREES with the specification on the tree it lives in (no
    false positive) -- this is the row that goes RED when a K-citation is
    orphaned, and it is what the fix for #5586's four sites turns GREEN;
  * the derived row set IS the kernel's: the eleven consume-table rows and
    the numbered clauses of every kernel block, so a citation of a row that
    EXISTS is never reported;
  * a citation of a row that does NOT exist IS detected, and the message
    NAMES the row and the file:line -- a checker that cannot fail is a
    green that means nothing;
  * the DEFECT CLASS of #5586 is detected: `K3.10`, the row the v0.288
    merge removed, in `src/`, in `tests/`, and in a `.bzl` conformance case;
  * a spec with no ownership-kernel subsection FAILS CLOSED rather than
    reporting every citation in the tree.
"""

import os
import pathlib
import sys
import tempfile
import unittest

SCRIPTS_DIR = pathlib.Path(__file__).resolve().parent.parent.parent
ROOT = SCRIPTS_DIR.parent
sys.path.insert(0, str(SCRIPTS_DIR))
import check_k_citations as c  # noqa: E402


# The ELEVEN rows of the consume table (spec §28.3, v0.361): the three
# consume families, with the v0.288 K3.9/K3.10 merge's result -- K3.9 is
# the row for an explicit `Dispose()`, and K3.10 is GONE.
CONSUME_TABLE_ROWS = frozenset([
    'K3.1', 'K3.2', 'K3.3', 'K3.4', 'K3.5',
    'K3.6', 'K3.7', 'K3.8', 'K3.9', 'K3.11', 'K3.12',
])

# The kernel blocks (spec §28.3.1) and their clause counts.  A kernel
# block's numbered clause `N.` is the row `K<n>.<N>`.
KERNEL_BLOCKS = {
    'K1': 7, 'K2': 4, 'K4': 3, 'K5': 8,
    'K6': 5, 'K7': 5, 'K8': 5, 'K9': 5,
}


class KernelRows(unittest.TestCase):
    """The resolution set is DERIVED from the spec, not hard-coded."""

    @classmethod
    def setUpClass(cls):
        cls.rows = c.defined_rows(str(ROOT))

    def test_the_kernel_subsection_is_found(self):
        self.assertTrue(self.rows,
                        'the spec\'s ownership-kernel subsection defines no '
                        'K-row; the checker would report every citation')

    def test_the_consume_table_has_eleven_rows(self):
        for row in sorted(CONSUME_TABLE_ROWS):
            self.assertIn(row, self.rows,
                          'the consume table\'s row %s is not derived' % row)

    def test_k3_10_is_not_a_row(self):
        self.assertNotIn('K3.10', self.rows,
                         'K3.10 is a row again; the v0.288 K3.9/K3.10 merge '
                         'folded it into K3.9 (spec §28.3, v0.361)')

    def test_every_kernel_block_clause_is_derived(self):
        for block, count in sorted(KERNEL_BLOCKS.items()):
            for n in range(1, count + 1):
                row = '%s.%d' % (block, n)
                self.assertIn(row, self.rows,
                              'the kernel block %s\'s clause %d is not '
                              'derived' % (block, n))

    def test_the_three_principles_follow_the_table(self):
        # K3.13-K3.15 are the principles that FOLLOW the consume table, not
        # rows of it -- they are numbered clauses of the K3 block.
        for row in ('K3.13', 'K3.14', 'K3.15'):
            self.assertIn(row, self.rows,
                          'the K3 principle %s is not derived' % row)


class NoFalsePositive(unittest.TestCase):
    """The checker agrees with the spec on the tree it lives in."""

    def test_the_tree_is_clean(self):
        bad = c.scan(str(ROOT))
        self.assertEqual([], bad,
                         'the checker reports a dangling K-citation on the '
                         'tree it lives in: %s' % bad)


class Detection(unittest.TestCase):
    """A checker that cannot fail is a green that means nothing."""

    def _fixture(self, d, spec_text=None, files=None):
        os.makedirs(os.path.join(d, 'docs'))
        os.makedirs(os.path.join(d, 'src'))
        os.makedirs(os.path.join(d, 'tests'))
        if spec_text is None:
            spec_text = (
                "# S\n\n"
                "#### 28.3.1 The ownership kernel (K1-K9)\n\n"
                "**K1 -- Value classification.**\n\n"
                "1. **owned** -- the holder carries the obligation.\n\n"
                "**K3 -- Discharge and consumption.**\n\n"
                "| Row | Position |\n"
                "| --- | --- |\n"
                "| K3.9 | explicit disposal of an owned binding |\n\n"
                "13. **Marker economy.**\n\n"
            )
        with open(os.path.join(d, c.SPEC), 'w', encoding='utf-8') as fh:
            fh.write(spec_text)
        for rel, text in (files or {}).items():
            path = os.path.join(d, rel)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'w', encoding='utf-8') as fh:
                fh.write(text)
        return d

    def test_a_dangling_citation_is_detected_and_named(self):
        with tempfile.TemporaryDirectory() as d:
            self._fixture(d, files={'src/a.cpp': "// per K3.10\n"})
            bad = c.scan(d)
            self.assertEqual(1, len(bad), bad)
            self.assertIn('K3.10', bad[0], bad)
            self.assertIn('src/a.cpp:1', bad[0], bad)

    def test_the_defect_class_is_detected_in_tests(self):
        # #5586's four sites: two in src/, two in tests/.  A checker that
        # read src/ only would miss half of them.
        with tempfile.TemporaryDirectory() as d:
            self._fixture(d, files={
                'src/a.cpp': "// per K3.10\n",
                'tests/ownership/b_test.cpp': "// per K3.10\n",
            })
            bad = c.scan(d)
            self.assertEqual(2, len(bad), bad)
            self.assertTrue(any('src/a.cpp:1' in b for b in bad), bad)
            self.assertTrue(any('tests/ownership/b_test.cpp:1' in b
                                for b in bad), bad)

    def test_a_bzl_conformance_case_is_read(self):
        with tempfile.TemporaryDirectory() as d:
            self._fixture(d, files={
                'tests/conformance/cases/x.bzl': "// per K3.10\n"})
            bad = c.scan(d)
            self.assertEqual(1, len(bad), bad)
            self.assertIn('tests/conformance/cases/x.bzl:1', bad[0], bad)

    def test_a_real_row_is_not_reported(self):
        with tempfile.TemporaryDirectory() as d:
            self._fixture(d, files={
                'src/a.cpp': "// per K1.1 and K3.9\n"})
            self.assertEqual([], c.scan(d))

    def test_an_identifier_that_ends_in_a_row_number_is_not_a_citation(self):
        with tempfile.TemporaryDirectory() as d:
            self._fixture(d, files={
                'src/a.cpp': "// see AK3.10 and xK3.10\n"})
            self.assertEqual([], c.scan(d))

    def test_a_spec_without_a_kernel_fails_closed(self):
        with tempfile.TemporaryDirectory() as d:
            self._fixture(d, spec_text="# S\n\n### 9.7 Records\n\n1. x\n",
                          files={'src/a.cpp': "// per K1.1\n"})
            with self.assertRaises(c.KernelNotFound):
                c.scan(d)


if __name__ == '__main__':
    unittest.main()
