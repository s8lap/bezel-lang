"""Self-test for scripts/using_heads_grid.py (build-free, no real bezelc).

The campaign-1 (`using-heads`) DONE instrument must be EXERCISED, or a change
to its classifier would silently change what "green" means. `scripts/gate/
tests/` is discovered by `scripts/pregate.sh` (it runs
`python3 -m unittest discover -s scripts/gate/tests`), so this file is the
grid's presence at a gate. The real grid is run by hand (and at the gate);
see docs/proposals/papers/campaigns/using-heads.md.

What is asserted — each item is a defect the reviewer demonstrated:

  * every REJ cell's needle NAMES THE RULE it decides (a § marker), and no
    needle is a generic token ("using var" is the §28.3 must-use REMEDY, so a
    cell that named it was green on §28.3's rule while claiming §28.10's — and
    it went RED when a lane implemented §28.10 properly);
  * a needle is matched against the diagnostic that REJECTED the program, not
    against a warning that happens to cite the same section;
  * the §28.9 vacuity lint is recognised by the rule it names, not by its
    wording;
  * every KNOWN-RED row names a fixing commit that exists and whose subject
    names the issue, and a KNOWN-RED cell BLOCKS the DONE verdict (the
    reviewer ran a filter that printed "5 known-red" and exited 0 with five
    cells red and leaking);
  * a quarantined cell (the `task` row, pending #6194) is held out of the
    DONE count and reported on its own line, so the verdict does not flip
    run-to-run;
  * the spelling-agreement check (§28.12's "takes §28.10's admission
    UNCHANGED") detects a disagreement — in the RUN family as well as the
    REJ family — and does NOT judge the head whose spec question is the
    OWNER's;
  * the classifier pins every verdict it can return (CLEAN / LEAK / CRASH /
    CF), because a cell that leaks must be classified LEAK;
  * a TIMEOUT cell (a program that hangs the compiler) BLOCKS the DONE
    verdict, and the sanitizer counter is its OWN counter — a timeout is not
    a sanitizer skip;
  * the EXIT STATUS matches the printed verdict (a grid that prints "DONE:
    NO" and exits 0 reports a red campaign as a pass), and a stale
    executable in the `--out` directory cannot be counted as a cell's
    sanitizer check;
  * the §28.9 vacuity rule (36 of the 153 cells) is driven through the
    grid's OWN VAC/NOVAC branch, and a rejection under the rule a cell names
    makes that cell GREEN;
  * the report TSV has one row per cell with five fields, and two runs into
    different `--out` directories produce byte-identical bytes.
"""
import contextlib
import io
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / 'scripts'))
import using_heads_grid as g  # noqa: E402

# The tokens that must NEVER be a cell's discriminator: each of them is a
# substring of a NEIGHBOURING rule's diagnostic.
GENERIC_TOKENS = {
    'using var', 'Dispose', 'DisposeAsync', 'is vacuous',
    'reflection is not yet implemented',
}

FAKE = r'''#!/bin/bash
# fake bezelc: --sanitize=address -o EXE SRC
out=""; src=""
while [ $0 ] && [ $# -gt 0 ]; do
  case "$1" in
    -o) out="$2"; shift 2;;
    --sanitize=address) shift;;
    *) src="$1"; shift;;
  esac
done
case "$FAKE_MODE" in
  reject)      echo "$src:80:5: owned value in \`src\` would be dropped here without disposal (§28.3 — consider \`using var\`, explicit \`.Dispose()\`, \`move\`, or \`return\`)" >&2; exit 1;;
  reject_2810) echo "$src:80:5: an unmarked \`using var y := x;\` adopts a named owned binding (§28.10)" >&2; exit 1;;
  warn_only)   echo "$src:80:5: warning: \`using var\` \`x\` pins a source that already outlives this scope (§28.10 / §21.1)" >&2
               echo "$src:80:5: owned value in \`src\` would be dropped here without disposal (§28.3 — consider \`using var\`, explicit \`.Dispose()\`, \`move\`, or \`return\`)" >&2; exit 1;;
  vacuous)     echo "$src:80:5: warning: \`using var\` \`x\` is vacuous — the RHS is a value-typed/runtime-managed value with no disposal obligation (§28.9); use \`const x := …;\` for a fixed alias without the disposal hint (§28.10 / §21.1)" >&2
               printf '#!/bin/bash\necho END\n' > "$out"; chmod +x "$out"; exit 0;;
  vacuous_run) echo "$src:80:5: warning: \`using var\` \`x\` is vacuous — the RHS is a value-typed/runtime-managed value with no disposal obligation (§28.9); use \`const x := …;\` for a fixed alias without the disposal hint (§28.10 / §21.1)" >&2
               printf '#!/bin/bash\nfor i in $(seq %s); do echo DTOR; done\necho END\n' "$FAKE_N" > "$out"; chmod +x "$out"; exit 0;;
  markers_run) printf '#!/bin/bash\nfor i in $(seq %s); do for m in %s; do echo $m; done; done\necho END\n' "$FAKE_N" "$FAKE_MARKERS" > "$out"; chmod +x "$out"; exit 0;;
  reject_needle) echo "$src:80:5: error: the rule this cell names ($FAKE_NEEDLE)" >&2; exit 1;;
  clean_run)   printf '#!/bin/bash\nfor i in $(seq %s); do echo DTOR; done\necho END\n' "$FAKE_N" > "$out"; chmod +x "$out"; exit 0;;
  *)           echo "$src:80:5: warning: nothing" >&2;;
esac
printf '#!/bin/bash\necho 42\n' > "$out"; chmod +x "$out"
'''


def _fake_compiler(d, mode='default'):
    p = pathlib.Path(d) / 'fake_bezelc'
    p.write_text(FAKE)
    p.chmod(0o755)
    os.environ['FAKE_MODE'] = mode
    return str(p)


def _one_cell(head, form, mode, **env):
    """Run ONE cell against the fake compiler in `mode` and return the row.
    `FAKE_N` is the loop count the fake's program prints its marker for; any
    other `FAKE_<NAME>` the fake reads comes in as a keyword."""
    with tempfile.TemporaryDirectory() as d:
        bezelc = _fake_compiler(d, mode)
        odir = os.path.join(d, 'run')
        progdir = os.path.join(d, 'programs')
        os.makedirs(odir)
        os.makedirs(progdir)
        os.environ['FAKE_N'] = str(g.LOOP_N)
        for k, v in env.items():
            os.environ['FAKE_' + k.upper()] = v
        try:
            return g.run_cell(bezelc, odir, progdir, head, form, 30, 30, {})
        finally:
            os.environ.pop('FAKE_MODE', None)
            os.environ.pop('FAKE_N', None)
            for k in env:
                os.environ.pop('FAKE_' + k.upper(), None)


def _known_red_row_errors(table, repo):
    """What is wrong with the rows of a KNOWN-RED table, checked against the
    repository at `repo`. A row must name an issue, a needle and a fixing
    commit that HEAD reaches (git may drop any other object, and a fresh
    clone does not have it) and whose subject names the issue."""
    def git(*args):
        return subprocess.run(['git', '-C', str(repo)] + list(args),
                              capture_output=True, text=True)

    errors = []
    for (head, form), (issue, needle, commit) in table.items():
        cell = f'{head}/{form}'
        if not issue.startswith('#'):
            errors.append(f'{cell}: {issue!r} is not an issue number')
        if not needle:
            errors.append(f'{cell}: no needle')
        if not commit:
            errors.append(f'{cell}: no fixing commit')
        elif git('merge-base', '--is-ancestor', commit, 'HEAD').returncode:
            errors.append(f'{cell}: {commit} is not a commit HEAD reaches')
        elif issue not in git('log', '-1', '--format=%s', commit).stdout:
            errors.append(f'{cell}: {commit} does not name {issue}')
    return errors


# A KNOWN-RED table of the tests' own: the mechanism is pinned whether or not
# the grid carries a row today.
FIXTURE_CELL = ('value_choice', 'copy_local_source')
FIXTURE_KNOWN_RED = {FIXTURE_CELL: ('#123', 'LEAK', 'deadbeef')}


def _run_main(argv):
    """Drive the grid's `main()` and return (exit status, what it printed).

    The exit status is the grid's DONE verdict as a shell sees it, and it is
    the only thing a caller (the campaign's runner, a CI job) can see: a grid
    that prints "DONE: NO" and exits 0 is a grid that reports a red campaign
    as a pass.
    """
    old = sys.argv
    sys.argv = ['using_heads_grid.py'] + list(argv)
    buf = io.StringIO()
    try:
        with contextlib.redirect_stdout(buf):
            rc = g.main()
    finally:
        sys.argv = old
    return rc, buf.getvalue()


class UsingHeadsGridTest(unittest.TestCase):
    # ---------------------------------------------------------------- needles
    def test_every_rej_cell_names_the_rule_it_decides(self):
        """H1: the needle must be the RULE's marker, so a diagnostic that
        decides a NEIGHBOURING rule cannot make the cell green — and a correct
        fix (which cites the right section) makes it green."""
        seen = 0
        for (head, form), expect in g.EXPECT.items():
            if expect is None or expect[0] != 'REJ':
                continue
            seen += 1
            needle = expect[1]
            needles = list(needle) if isinstance(needle, (list, tuple)) \
                else [needle]
            self.assertTrue(needles, f'{head}/{form}: no needle')
            for n in needles:
                self.assertIn('§', n,
                              f'{head}/{form}: the needle {n!r} must name the '
                              'rule it decides')
        self.assertGreater(seen, 20)

    def test_no_rej_needle_is_a_generic_token(self):
        """'using var' is the §28.3 must-use remedy; 'Dispose' and
        'DisposeAsync' are member names; 'is vacuous' is the lint's wording."""
        for (head, form), expect in g.EXPECT.items():
            if expect is None or expect[0] != 'REJ':
                continue
            needle = expect[1]
            needles = list(needle) if isinstance(needle, (list, tuple)) \
                else [needle]
            for n in needles:
                self.assertNotIn(n, GENERIC_TOKENS,
                                 f'{head}/{form}: {n!r} is a generic token')

    def test_needle_hit_accepts_a_list(self):
        self.assertTrue(g.needle_hit('see §28.10', ['§28.10', '§28.12']))
        self.assertTrue(g.needle_hit('see §28.12', ['§28.10', '§28.12']))
        self.assertFalse(g.needle_hit('see §28.3', ['§28.10', '§28.12']))
        self.assertTrue(g.needle_hit('see §28.10', '§28.10'))
        self.assertFalse(g.needle_hit('see §28.3', '§28.10'))

    def test_a_warning_may_not_satisfy_a_reject_needle(self):
        """The §28.10 borrow-pin WARNING cites §28.10. A cell that needed
        §28.10's rejection must not be made green by that warning."""
        log = ('prog.bzl:80:5: warning: `using var` `x` pins a source that '
               'already outlives this scope (§28.10 / §21.1)')
        rejecting = '\n'.join(ln for ln in log.splitlines()
                              if ln.strip() and 'warning:' not in ln)
        self.assertFalse(g.needle_hit(rejecting, '§28.10'))

    def test_vacuity_lint_is_recognised_by_its_rule(self):
        vacuous = ('prog.bzl:80:5: warning: `using var` `x` is vacuous — the '
                   'RHS is a value-typed/runtime-managed value with no '
                   'disposal obligation (§28.9); use `const x := …;` for a '
                   'fixed alias without the disposal hint (§28.10 / §21.1)')
        self.assertTrue(g.VACUOUS_RE.search(vacuous))
        must_use = ('prog.bzl:80:5: owned value in `src` would be dropped here '
                    'without disposal (§28.3 — consider `using var`, explicit '
                    '`.Dispose()`, `move`, or `return`)')
        self.assertFalse(g.VACUOUS_RE.search(must_use))

    # ----------------------------------------------------------- classifier
    def test_the_classifier_pins_every_verdict(self):
        """The classifier is the heart of the leak oracle: a program that
        leaks must be classified LEAK, one that crashes CRASH, a clean one
        CLEAN, and one that would not build CF. (The reviewer's mutation
        check showed that a `classify` that never reports LEAK left every
        test GREEN.)"""
        self.assertEqual(g.classify(False, 1, 'error: something'),
                         (g.CF, 'compile failed'))
        self.assertEqual(g.classify(True, 0, ''), (g.CLEAN, ''))
        leak = ('==42==ERROR: LeakSanitizer: 2100 byte(s) leaked in 120 '
                'allocation(s).')
        self.assertEqual(g.classify(True, 0, leak), (g.LEAK, '2100B/120'))
        crash = '==42==ERROR: AddressSanitizer: SEGV on unknown address 0x0'
        self.assertEqual(g.classify(True, 0, crash), (g.CRASH, 'SEGV'))
        self.assertEqual(g.classify(True, 3, ''), (g.CRASH, 'rc=3'))
        self.assertEqual(g.classify(True, 0, 'free(): invalid pointer'),
                         (g.CRASH, 'glibc'))

    # ------------------------------------------------------- the REJ branch
    def test_a_warning_citing_the_section_does_not_make_a_rej_cell_green(self):
        """The grid's own REJ branch must match the needle against the lines
        that REJECTED the program, not against a warning that happens to
        cite the same section. The fake compiler emits a §28.10 WARNING
        beside an unrelated §28.3 ERROR, so the cell (which claims §28.10's
        rejection) must be WRONG — this is the admitting twin the
        fix-forward claims to have closed."""
        with tempfile.TemporaryDirectory() as d:
            bezelc = _fake_compiler(d, 'warn_only')
            os.makedirs(os.path.join(d, 'run'))
            os.makedirs(os.path.join(d, 'programs'))
            try:
                out = g.run_cell(bezelc, os.path.join(d, 'run'),
                                 os.path.join(d, 'programs'), 'class',
                                 'copy_local_source', 30, 30, {})
            finally:
                os.environ.pop('FAKE_MODE', None)
        _head, _form, verdict, observed, _detail = out
        self.assertEqual(
            verdict, 'WRONG',
            'a §28.10 WARNING beside an unrelated §28.3 ERROR must not make '
            f'the cell green (got {verdict!r}: {observed!r})')

    # ------------------------------------------------------------ known-red
    def test_known_red_rows_name_a_fixing_commit_that_exists(self):
        """M1: the demotion must be earned — the row names the issue AND the
        commit that fixes the cell, and the commit is real."""
        self.assertEqual(_known_red_row_errors(g.KNOWN_RED, ROOT), [])

    def test_the_known_red_row_check_rejects_an_unearned_row(self):
        """M1, over a repository of the test's own: a good row passes; a row
        whose commit is missing, unreachable from HEAD, or silent about the
        issue does not."""
        with tempfile.TemporaryDirectory() as d:
            def git(*args):
                return subprocess.run(
                    ['git', '-C', d, '-c', 'user.name=t',
                     '-c', 'user.email=t@example.invalid',
                     '-c', 'commit.gpgsign=false',
                     '-c', 'core.hooksPath=/dev/null'] + list(args),
                    capture_output=True, text=True, check=True).stdout.strip()

            def commit(subject):
                git('commit', '-q', '--allow-empty', '-m', subject)
                return git('rev-parse', 'HEAD')

            git('init', '-q')
            silent = commit('unrelated change')
            dropped = commit('fix #123 on a branch that is thrown away')
            git('reset', '-q', '--hard', silent)
            good = commit('fix #123: the leak')

            def errors(sha):
                return _known_red_row_errors(
                    {FIXTURE_CELL: ('#123', 'LEAK', sha)}, d)

            self.assertEqual(errors(good), [])
            for sha, why in ((silent, 'does not name #123'),
                             (dropped, 'is not a commit HEAD reaches'),
                             ('0' * 40, 'is not a commit HEAD reaches'),
                             ('', 'no fixing commit')):
                found = errors(sha)
                self.assertEqual(len(found), 1, found)
                self.assertIn(why, found[0])

    @mock.patch.dict(g.KNOWN_RED, FIXTURE_KNOWN_RED, clear=True)
    def test_a_known_red_cell_blocks_the_done_verdict(self):
        """M1: the reviewer ran a filter that printed '5 known-red' and EXITED
        0 with five cells red and leaking. A KNOWN-RED cell must block."""
        results = [(*FIXTURE_CELL, 'WRONG', 'LEAK: 2100B/120', '')]
        rows, counts, jc, quarantined, done, _qv = g.judge(results)
        self.assertEqual(jc.get('KNOWN-RED', 0), 1)
        self.assertFalse(done, 'a KNOWN-RED cell must block the DONE verdict')
        self.assertEqual(counts.get('KNOWN-RED', 0), 1)

    @mock.patch.dict(g.KNOWN_RED, FIXTURE_KNOWN_RED, clear=True)
    def test_a_known_red_row_needs_its_needle_in_the_observed_text(self):
        """A red that does not carry the needle is a DIFFERENT defect."""
        results = [(*FIXTURE_CELL, 'WRONG', 'CRASH: heap-use-after-free', '')]
        _rows, _counts, jc, _q, done, _qv = g.judge(results)
        self.assertEqual(jc.get('WRONG', 0), 1)
        self.assertEqual(jc.get('KNOWN-RED', 0), 0)
        self.assertFalse(done)

    # ------------------------------------------------------------ quarantine
    def test_the_task_row_is_quarantined_out_of_the_done_count(self):
        """H3: the Task row flips run-to-run on the SAME build (#6194's hang),
        so it must not be part of a verdict that must not flip."""
        results = [('task', 'using_var', 'WRONG', 'run timeout (hang)', ''),
                   ('class', 'using_var', 'OK', 'clean, output []', '')]
        rows, _counts, jc, quarantined, done, _qv = g.judge(results)
        self.assertEqual(len(quarantined), 1)
        self.assertEqual(jc.get('WRONG', 0), 0)
        self.assertTrue(done, 'a quarantined cell must not block the verdict')
        self.assertEqual([r[2] for r in rows if r[0] == 'task'],
                         ['QUARANTINED'])

    def test_every_quarantined_cell_names_the_issue_that_lifts_it(self):
        for (head, form), issue in g.QUARANTINE.items():
            self.assertTrue(issue.startswith('#'), f'{head}/{form}')

    # --------------------------------------------------------------- foreign
    def test_every_foreign_cell_names_the_issue_that_owns_it(self):
        """The R37 plan's 12 foreign cells: function copy x4 (#7288),
        collection_literal x5 (#7092), builtin_collection copy_param
        (#7241), string explicit_dispose x2 (#7273)."""
        self.assertEqual(len(g.FOREIGN), 12)
        per_issue = {}
        for (head, form), issue in g.FOREIGN.items():
            self.assertRegex(issue, r'^#\d+$', f'{head}/{form}')
            per_issue[issue] = per_issue.get(issue, 0) + 1
            self.assertIn((head, form), g.all_cells(), f'{head}/{form}')
        self.assertEqual(per_issue, {'#7288': 4, '#7092': 5, '#7241': 1,
                                     '#7273': 2})

    def test_a_foreign_cell_is_shown_but_held_out_of_the_done_count(self):
        """Mutation killed: a FOREIGN cell counted as blocking (the demotion
        removed), or hidden from the rows."""
        results = [('function', 'copy_local_source', 'WRONG',
                    'LEAK: 3840B/60', ''),
                   ('class', 'using_var', 'OK', 'clean, output []', '')]
        rows, _c, jc, _q, done, _qv = g.judge(results)
        self.assertEqual(rows[0][2], 'FOREIGN(#7288)')
        self.assertIn('LEAK: 3840B/60', rows[0][3])
        self.assertIn('#7288', rows[0][3])
        self.assertEqual(jc.get('WRONG', 0), 0)
        self.assertEqual(jc, {'OK': 1}, 'FOREIGN is outside the judged counts')
        self.assertTrue(done, 'a FOREIGN cell must not block the verdict')
        self.assertEqual(len(g.foreign_rows(rows)), 1)

    def test_a_foreign_cell_that_is_not_red_is_not_demoted(self):
        """An OK FOREIGN cell stays OK (and says to delete its row); a
        TIMEOUT is UNMEASURED and keeps blocking. Mutation killed: the
        demotion applied to every verdict."""
        ok = g.judge([('function', 'copy_local_source', 'OK', 'clean', '')])
        self.assertEqual(ok[0][0][2], 'OK')
        self.assertIn('delete the FOREIGN row', ok[0][0][3])
        to = g.judge([('function', 'copy_local_source', 'TIMEOUT', 'hang',
                       '')])
        self.assertEqual(to[0][0][2], 'TIMEOUT')
        self.assertFalse(to[4])

    def test_a_non_foreign_cell_with_the_same_failure_still_blocks(self):
        """Mutation killed: FOREIGN keyed on the failure text or the head
        alone instead of the (head, form) pair."""
        _r, _c, jc, _q, done, _qv = g.judge(
            [('function', 'using_var', 'WRONG', 'LEAK: 3840B/60', '')])
        self.assertEqual(jc.get('WRONG', 0), 1)
        self.assertFalse(done)

    def test_a_closed_foreign_issue_is_promoted_back_to_blocking(self):
        """`--check-issues`: an issue that is CLOSED no longer excuses its
        cell. Mutation killed: the CLOSED check dropped from the FOREIGN arm."""
        real = g.issue_is_open
        g.issue_is_open = lambda n: False
        try:
            rows, _c, jc, _q, done, _qv = g.judge(
                [('function', 'copy_local_source', 'WRONG', 'LEAK', '')],
                check_issues=True)
        finally:
            g.issue_is_open = real
        self.assertEqual(rows[0][2], 'WRONG')
        self.assertIn('CLOSED', rows[0][3])
        self.assertFalse(done)

    def test_the_summary_has_a_foreign_line_and_done_stays_honest(self):
        foreign = [('function', 'copy_local_source', 'FOREIGN(#7288)', 'x',
                    '')]
        lines = g.summary_lines(10, {'OK': 9}, 0, [], {}, foreign=foreign)
        self.assertTrue(any(l.startswith('FOREIGN: 1 cell(s)')
                            and '#7288 x1' in l for l in lines), lines)
        self.assertTrue(lines[-1].startswith('DONE: YES'), lines)
        self.assertIn('FOREIGN', lines[-1])
        lines = g.summary_lines(10, {'OK': 8, 'WRONG': 1}, 0, [], {},
                                foreign=foreign)
        self.assertTrue(lines[-1].startswith('DONE: NO'), lines)
        plain = g.summary_lines(10, {'OK': 10}, 0, [], {})
        self.assertFalse(any(l.startswith('FOREIGN') for l in plain))

    # ------------------------------------------------------------ agreement
    def test_the_agreement_check_sees_a_disagreement(self):
        """H2: §28.12's "takes §28.10's admission UNCHANGED" — the two
        spellings must agree, and the grid must SEE it."""
        rows = [('class', 'copy_local_source', 'WRONG',
                 'compiled, expected rejection', ''),
                ('class', 'copy_await_source', 'WRONG',
                 'rejected, but no ... in the diagnostic', '')]
        out = g.check_agreement(rows)
        self.assertEqual(len(out), 1)
        self.assertEqual(out[0][2], 'MISMATCH')

    def test_agreement_is_silent_when_the_spellings_agree(self):
        rows = [('class', 'copy_local_source', 'WRONG',
                 'compiled, expected rejection', ''),
                ('class', 'copy_await_source', 'WRONG',
                 'compiled, expected rejection', '')]
        self.assertEqual(g.check_agreement(rows), [])

    def test_the_open_question_head_is_not_judged_by_the_agreement_check(self):
        """The `object_class` await-spelling cells turn on §28.12's
        "unchanged" — the OWNER's question. The grid adds no verdict."""
        rows = [('object_class', 'copy_local_source', 'OK', 'clean, output []',
                 ''),
                ('object_class', 'copy_await_source', 'WRONG',
                 'rejected, expected a run', '')]
        self.assertEqual(g.check_agreement(rows), [])

    def test_a_mismatch_blocks_the_done_verdict(self):
        results = [('class', 'copy_local_source', 'WRONG',
                    'compiled, expected rejection', ''),
                   ('class', 'copy_await_source', 'WRONG',
                    'rejected, but no ... in the diagnostic', '')]
        _rows, _counts, jc, _q, done, _qv = g.judge(results)
        self.assertEqual(jc.get('MISMATCH', 0), 1)
        self.assertFalse(done)

    def test_a_mismatch_blocks_the_done_verdict_on_its_own(self):
        """The MISMATCH must be the ONLY blocker here: the plain cell is OK,
        so a `blocking` set without MISMATCH would let this cell family
        through — and a §28.12 "takes §28.10's admission UNCHANGED" violation
        would then print "DONE: YES" once the other red cells are fixed.
        (The fixture of the test above has BOTH cells WRONG, so its WRONG
        blocks independently of the MISMATCH: the reviewer's mutation check
        found that a MISMATCH removed from the blocking set left every test
        GREEN.)"""
        results = [('class', 'copy_local_source', 'OK',
                    'rejected (§28.10)', ''),
                   ('class', 'copy_await_source', 'WRONG',
                    'compiled, expected rejection', '')]
        out = g.check_agreement(results)
        self.assertEqual(len(out), 1, f'expected one MISMATCH, got {out!r}')
        self.assertEqual(out[0][2], 'MISMATCH')
        _rows, _counts, jc, _q, done, _qv = g.judge(results)
        self.assertEqual(jc.get('MISMATCH', 0), 1)
        self.assertEqual(jc.get('WRONG', 0), 0,
                         'this fixture must leave the MISMATCH as the only '
                         'blocker')
        self.assertFalse(done,
                         'a MISMATCH must block the DONE verdict on its own')

    def test_a_mismatch_in_the_run_family_blocks_the_done_verdict(self):
        """The agreement check is load-bearing in the RUN family too: the two
        spellings of a RUN cell must AGREE on the admission (§28.12), and a
        disagreement blocks the DONE verdict. The fixture here is a RUN cell
        — a REJ-family fixture does not exercise this path (the reviewer's
        mutation check found the RUN-family comparison unpinned).

        The plain cell is OK and the await cell is the one that was REJECTED:
        the MISMATCH is then the only blocker, so a `blocking` set without
        MISMATCH is caught here."""
        rows = [('class', 'using_var', 'OK', 'clean, output []', ''),
                ('class', 'await_using_var', 'WRONG',
                 'rejected, expected a run', '')]
        out = g.check_agreement(rows)
        self.assertEqual(len(out), 1, f'expected one MISMATCH, got {out!r}')
        self.assertEqual(out[0][2], 'MISMATCH')
        _rows, _counts, jc, _q, done, _qv = g.judge(rows)
        self.assertEqual(jc.get('MISMATCH', 0), 1)
        self.assertEqual(jc.get('WRONG', 0), 0)
        self.assertFalse(done, 'a MISMATCH must block the DONE verdict')

    # ------------------------------------------------- the timeout / sanitizer
    def test_a_timeout_cell_blocks_the_done_verdict(self):
        """A cell whose program hangs the compiler is UNMEASURED. A DONE
        instrument must not print YES with an unmeasured cell — the
        reviewer's measurement: `judge([('class','using_var','TIMEOUT',
        'compile timeout','')])` returned `done=True`."""
        results = [('class', 'using_var', 'TIMEOUT', 'compile timeout', '')]
        _rows, _counts, jc, _q, done, _qv = g.judge(results)
        self.assertEqual(jc.get('TIMEOUT', 0), 1)
        self.assertFalse(done, 'a TIMEOUT cell must block the DONE verdict')

    def test_the_sanitizer_counter_is_its_own_counter(self):
        """`NATIVE SANITIZER: n check(s) skipped` counts the cells whose
        ASan check was skipped because the ASan RUNTIME was unavailable — it
        is NOT the timeout count."""
        with tempfile.TemporaryDirectory() as d:
            odir = os.path.join(d, 'run')
            os.makedirs(odir)
            exe = os.path.join(odir, 'class__using_var.exe')
            with open(exe, 'wb') as f:
                f.write(b'not an asan binary')
            self.assertEqual(
                g.asan_skipped_count(odir, [('class', 'using_var')]), 1)
            with open(exe, 'wb') as f:
                f.write(b'\x00__asan_init\x00')
            self.assertEqual(
                g.asan_skipped_count(odir, [('class', 'using_var')]), 0)

    def test_the_summary_names_the_timeout_and_keeps_the_sanitizer_separate(self):
        """The cells line names the TIMEOUT cells; the sanitizer line carries
        the SANITIZER counter; and the verdict is NO. The DONE line's FULL
        parenthetical is pinned too: the record quotes that line verbatim, so
        a dropped "+ timeout" would make the record's quote drift from the
        code — the class of drift D3 exists to prevent."""
        lines = g.summary_lines(1, {'TIMEOUT': 1}, 0, [], {})
        text = '\n'.join(lines)
        self.assertIn('1 timeout', text)
        self.assertIn('NATIVE SANITIZER: 0 check(s) skipped', text)
        self.assertIn('DONE: NO', text)
        self.assertIn('wrong + known-red + mismatch + timeout', text)

    # ------------------------------------------- the exit status, the counter
    def test_the_exit_status_matches_the_printed_verdict(self):
        """The exit status is the ONLY thing a caller sees. A grid that prints
        "DONE: NO" and exits 0 reports a red campaign as a pass — the
        reviewer's measurement with the mutant: "DONE: NO — 5 cell(s) block
        it" and exit status 0."""
        with tempfile.TemporaryDirectory() as d:
            bezelc = _fake_compiler(d, 'default')
            try:
                # The fake's program prints 42, so the cell never reaches its
                # END marker: it is WRONG, and it BLOCKS.
                red_rc, red_out = _run_main(
                    ['--bezelc', bezelc, '--out', os.path.join(d, 'red'),
                     '--filter', 'string using_var', '--jobs', '2'])
                # The `vacuous` fake's program prints END and emits the §28.9
                # vacuity warning: the VAC cell is OK, and nothing blocks.
                # (The fake reads FAKE_MODE when it RUNS, so the mode is
                # switched here, not at the fake's creation.)
                os.environ['FAKE_MODE'] = 'vacuous'
                green_rc, green_out = _run_main(
                    ['--bezelc', bezelc, '--out', os.path.join(d, 'green'),
                     '--filter', 'value_choice using_var', '--jobs', '2'])
            finally:
                os.environ.pop('FAKE_MODE', None)
        self.assertIn('DONE: NO', red_out)
        self.assertEqual(red_rc, 1,
                         'a grid that blocks the DONE verdict must exit 1')
        self.assertIn('DONE: YES', green_out)
        self.assertEqual(green_rc, 0,
                         'a grid with nothing blocking must exit 0')

    def test_a_stale_executable_is_removed_before_the_compile(self):
        """A stale executable from an earlier run in the same `--out`
        directory must not be mistaken for THIS run's: the sanitizer counter
        reads it. With the guard gone, a stale NON-ASan binary makes the
        counter report "1 check(s) skipped" for a cell that never built."""
        with tempfile.TemporaryDirectory() as d:
            bezelc = _fake_compiler(d, 'reject')
            odir = os.path.join(d, 'run')
            progdir = os.path.join(d, 'programs')
            os.makedirs(odir)
            os.makedirs(progdir)
            exe = os.path.join(odir, 'class__using_var.exe')
            with open(exe, 'wb') as f:
                f.write(b'\x00a stale, non-ASan binary\x00')
            try:
                status, _clog = g.compile_program(
                    bezelc, odir, progdir, 'class__using_var',
                    'method Main()\nend Main;\n', 30)
            finally:
                os.environ.pop('FAKE_MODE', None)
            self.assertEqual(status, 'rejected')
            self.assertFalse(os.path.exists(exe),
                             'a stale executable must not survive a compile '
                             'that did not produce one')
            self.assertEqual(
                g.asan_skipped_count(odir, [('class', 'using_var')]), 0,
                'a cell that produced NO executable has no sanitizer check to '
                'skip, and must not be counted as one')

    # ------------------------------------------------- the vacuity branch
    def test_the_vacuity_rule_is_driven_by_the_grid_own_branch(self):
        """The §28.9 vacuity rule governs 36 of the 153 cells: a VAC cell
        asserts the vacuity warning IS there, a NOVAC cell asserts it is
        ABSENT. The `vacuous` fake emits it, so the grid's own branch must
        make the VAC cell green and the NOVAC cell red — with the rule
        INVERTED both flip (the reviewer measured three cells' verdicts
        flipping on `--filter string` with no test noticing)."""
        with tempfile.TemporaryDirectory() as d:
            bezelc = _fake_compiler(d, 'vacuous')
            odir = os.path.join(d, 'run')
            progdir = os.path.join(d, 'programs')
            os.makedirs(odir)
            os.makedirs(progdir)
            try:
                vac = g.run_cell(bezelc, odir, progdir, 'string',
                                 'using_var', 30, 30, {})
                novac = g.run_cell(bezelc, odir, progdir, 'builtin_collection',
                                   'using_var', 30, 30, {})
            finally:
                os.environ.pop('FAKE_MODE', None)
        self.assertEqual(vac[2], 'OK',
                         'a VAC cell with the §28.9 vacuity warning must be '
                         f'green (got {vac[2]!r}: {vac[3]!r})')
        self.assertEqual(novac[2], 'WRONG',
                         'a NOVAC cell must be red when the §28.9 vacuity '
                         f'warning is emitted (got {novac[2]!r}: {novac[3]!r})')

    def test_object_class_cells_assert_the_vacuity_warning_is_absent(self):
        """FINDING 11 (exit review): the `object_class` head holds a CLASS
        instance, so §28.9's vacuity premise ("value-typed/runtime-managed")
        is false of it (§28.9: the tier is exhaustive and none of it is a
        class). Its run-family cells must therefore be NOVAC, not RUN -- a
        plain RUN does not look at the warning, so the false warning was
        invisible to the DONE verdict. Mutation killed: `object_class` cells
        reverted to RUN."""
        run_cells = [(f, e) for (h, f), e in g.EXPECT.items()
                     if h == 'object_class' and e is not None
                     and e[0] != 'REJ']
        self.assertGreaterEqual(len(run_cells), 6, run_cells)
        for form, e in run_cells:
            self.assertEqual(e[0], 'NOVAC', f'object_class/{form}')

    def test_an_object_class_cell_is_red_on_the_vacuity_warning(self):
        """The grid's OWN branch, driven for an `object_class` cell: the
        compiler emits the §28.9 vacuity warning and the program runs clean
        and prints the right lines -- the cell must be WRONG, and with the
        warning absent it must be OK. (With the expectation mutated back to
        RUN the first assertion fails.)"""
        for form in ('using_var', 'copy_local_source', 'copy_const_source',
                     'copy_param_source'):
            red = _one_cell('object_class', form, 'vacuous_run')
            self.assertEqual(red[2], 'WRONG', f'{form}: {red!r}')
            self.assertIn('vacuity warning', red[3], f'{form}: {red!r}')
            green = _one_cell('object_class', form, 'clean_run')
            self.assertEqual(green[2], 'OK', f'{form}: {green!r}')

    # --------------------------------------------------------- extended cells
    # The R37 additions (`EXTRA`): every new cell KIND has a killer. A killer
    # is verified by actually mutating `using_heads_grid.py` (see the commit
    # body); each test names the mutation it kills.
    def _src(self, head, form):
        return g.build(head, form)[0]

    def test_the_extended_cells_are_in_the_table_with_a_spec_expectation(self):
        self.assertEqual(len(g.EXTRA), 29)
        base = {(h, f) for h in g.HEADS for f, _ in g.FORMS}
        cells = g.all_cells()
        self.assertEqual(len(cells), 153 + 29)
        for key, (decls, members, setup, lines, expect) in g.EXTRA.items():
            self.assertIn(key, cells)
            self.assertNotIn(key, base)
            self.assertIs(g.EXPECT[key], expect, key)
            self.assertIn(key[0], g.EXTRA_HEADS)
            self.assertIn(expect[0], ('RUN', 'REJ'), key)
            src, ex = g.build(*key)
            self.assertIn('public class Program', src, key)
            self.assertIn('Console.WriteLine("END");', src, key)
            self.assertIs(ex, expect)

    def test_every_extended_cell_is_judged_by_the_grids_own_branches(self):
        """Each extended cell is DRIVEN through the grid's judge: a program
        that prints exactly the expectation is OK and one that prints
        something else is WRONG; a rejection under the named rule is OK and a
        compile that succeeds is WRONG. Mutation killed: an expectation or a
        cell dropped, or a cell whose judge never reaches the markers."""
        for key, (_d, _m, _s, _l, expect) in g.EXTRA.items():
            head, form = key
            if expect[0] == 'REJ':
                needle = expect[1] if isinstance(expect[1], str) \
                    else expect[1][0]
                ok = _one_cell(head, form, 'reject_needle', needle=needle)
                self.assertEqual(ok[2], 'OK', f'{key}: {ok!r}')
                bad = _one_cell(head, form, 'default')
                self.assertEqual(bad[2], 'WRONG', f'{key}: {bad!r}')
            else:
                ok = _one_cell(head, form, 'markers_run',
                               markers=' '.join(expect[1]))
                self.assertEqual(ok[2], 'OK', f'{key}: {ok!r}')
                if expect[1]:
                    bad = _one_cell(head, form, 'markers_run',
                                    markers=' '.join(expect[1][:-1]))
                    self.assertEqual(bad[2], 'WRONG', f'{key}: {bad!r}')

    def test_call_rhs_cells_bind_an_owned_returning_call_not_a_new(self):
        """#3483/#7417 (§28.10, §28.12): the head is the CALL's result.
        Mutation killed: the call replaced by `new`, which is the product
        grid's already-green head and measures nothing new."""
        for head in ('call_rhs_class', 'call_rhs_class_async',
                     'call_rhs_interface', 'call_rhs_derived_base'):
            for form in ('using_var', 'await_using_var'):
                src = self._src(head, form)
                self.assertIn('using var x := Program.Make();', src)
                self.assertIn('method Make(): owned ', src)
                self.assertNotIn('using var x := new ', src)
        # the expectation is the `new` head's, per §28.12's "never by the
        # binding's static type": the await cell of a base-typed or
        # interface-typed head is NOT the using_var cell's markers.
        for call, new in (('call_rhs_derived_base', 'derived_base'),
                          ('call_rhs_interface', 'interface'),
                          ('call_rhs_class_async', 'class_async')):
            for form in ('using_var', 'await_using_var'):
                self.assertEqual(g.EXPECT[(call, form)],
                                 g.EXPECT[(new, form)], (call, form))
        self.assertNotEqual(g.EXPECT[('call_rhs_derived_base', 'using_var')],
                            g.EXPECT[('call_rhs_derived_base',
                                      'await_using_var')])

    def test_owned_param_adoption_pairs_a_rejection_with_its_control(self):
        """#7481 (§28.10 "Adopting a named owned binding"): the unmarked
        adoption of an `owned` PARAMETER is a compile error in both
        spellings; the `move` spelling is the control that must RUN.
        Mutation killed: the REJ flipped to RUN (copying the compiler), the
        `move` slipped into the rejected program, or the parameter made a
        plain (borrow) one."""
        for form, kw in (('adopt_unmarked', 'using var'),
                         ('adopt_unmarked_await', 'await using var')):
            self.assertEqual(g.EXPECT[('owned_param', form)][0], 'REJ')
            src = self._src('owned_param', form)
            self.assertIn('(owned src: Res)', src)
            self.assertIn(f'{kw} x := src;', src)
            self.assertNotIn('move src', src)
        for form in ('adopt_move', 'adopt_move_await'):
            self.assertEqual(g.EXPECT[('owned_param', form)],
                             ('RUN', ['DTOR']))
            self.assertIn('x := move src;', self._src('owned_param', form))
        self.assertIn('§28.10', g.EXPECT[('owned_param', 'adopt_unmarked')][1])

    def test_the_nullable_owned_param_cell_is_a_nullable_param(self):
        """#7486: the nullable wrapper is the point. Mutation killed: the
        parameter or the caller's local declared non-nullable (that is the
        #7415 control cell), which would leave the second codegen branch
        unmeasured."""
        src = self._src('owned_param_nullable', 'using_var_param')
        self.assertIn('Take(owned src: OChoice?)', src)
        self.assertIn('var src: OChoice? := OChoice.Text(', src)
        ctl = self._src('owned_param_choice', 'using_var_param')
        self.assertIn('Take(owned src: OChoice)', ctl)
        self.assertNotIn('OChoice?', ctl.split('public class Program')[1])
        self.assertEqual(g.EXPECT[('owned_param_nullable', 'using_var_param')],
                         ('RUN', ['DTOR']))

    def test_pin_and_move_out_cells_keep_the_later_use_and_the_controls(self):
        """#7405/#7406 (§28.10 pin; axiom A5): the freeze is about a LIVE
        borrow, so the rejected program must read through the pin AFTER the
        transfer. Mutation killed: the `p.Use()` dropped (nothing is live, the
        program is legal), the transfer dropped from the rejected cell, or
        the control cells turned into rejections."""
        src = self._src('pin_move_out', 'pin_then_transfer')
        body = src.split('public static async method Main')[1]
        self.assertLess(body.index('using var p := b;'),
                        body.index('RC.Take(move a);'))
        self.assertLess(body.index('RC.Take(move a);'),
                        body.index('p.Use();'))
        self.assertEqual(g.EXPECT[('pin_move_out', 'pin_then_transfer')][0],
                         'REJ')
        ctl = self._src('pin_move_out', 'pin_no_transfer')
        self.assertNotIn('RC.Take', ctl.split('public static async method Main')[1])
        self.assertEqual(g.EXPECT[('pin_move_out', 'pin_no_transfer')][0],
                         'RUN')
        for form in ('move_out_of_using_var', 'move_out_after_dispose'):
            self.assertEqual(g.EXPECT[('pin_move_out', form)][0], 'REJ')
            b = self._src('pin_move_out', form).split(
                'public static async method Main')[1]
            self.assertIn('using var a := new RC();', b)
            self.assertIn('RC.Take(move a);', b)
        self.assertIn('a.Dispose();', self._src('pin_move_out',
                                                'move_out_after_dispose'))
        self.assertEqual(g.EXPECT[('pin_move_out', 'move_out_of_var')][0],
                         'RUN')

    def test_per_level_cell_needs_an_owned_field_in_the_derived_level(self):
        """#3515 (§28.12 step 2): the stranded thing is the DERIVED level's
        owned field behind a base-typed `await using`. Mutation killed: the
        field removed (nothing to strand), the static type made the derived
        class, or the DTOR marker dropped from the expectation."""
        src = self._src('per_level_reclaim', 'await_using_virtual_base')
        derv = src.split('public class DerV: BaseV')[1].split('end DerV;')[0]
        self.assertIn('public owned _d: Res;', derv)
        self.assertIn('async override method DisposeAsync', derv)
        self.assertIn('await using var u: BaseV := new DerV();', src)
        self.assertEqual(
            g.EXPECT[('per_level_reclaim', 'await_using_virtual_base')],
            ('RUN', ['DA', 'DTOR']))
        # the field is disposed BEFORE the base level's destructor (the
        # generated Dispose: destructor, owned fields in reverse, base chain)
        self.assertEqual(
            g.EXPECT[('per_level_reclaim', 'await_using_plain_base')][1],
            ['DA', 'DTOR', 'BASE_DTOR'])

    def test_owning_collection_cell_binds_the_interface_typed_owned_call(self):
        """#7463 (stdlib 4.2: an owning collection's `Dispose()` cascades
        through its elements). Mutation killed: the local declared with the
        concrete type (the control) or the `owned` return dropped."""
        src = self._src('owning_collection_local', 'using_var_interface')
        self.assertIn('using var c: IOwningCollection<Res> := Program.Make();',
                      src)
        self.assertIn('Make(): owned IOwningCollection<Res>', src)
        self.assertIn('a.Add(new Res());', src)
        self.assertEqual(
            g.EXPECT[('owning_collection_local', 'using_var_interface')],
            ('RUN', ['DTOR']))

    def test_iterator_frame_cells_advance_the_frame_into_the_try(self):
        """#2623/#7422 (§29.7): the `finally` runs only if the frame was
        advanced INTO the `try`. Mutation killed: the advance dropped from a
        cell that expects `FIN`."""
        for key, call in (
                (('async_enumerator', 'using_var'), 'await e.MoveNextAsync()'),
                (('async_enumerator', 'await_using_var'),
                 'await e.MoveNextAsync()'),
                (('async_enumerator', 'field_store'),
                 'await h.F!.MoveNextAsync()'),
                (('sync_enumerator', 'field_store'), 'h.F!.MoveNext()')):
            self.assertEqual(g.EXPECT[key], ('RUN', ['FIN']), key)
            self.assertIn(call, self._src(*key), key)
            self.assertIn('finally', self._src(*key), key)
        # the owned FIELD cells hold the frame in an `owned` field
        self.assertIn('public owned F: IAsyncEnumerator<int>? := null;',
                      self._src('async_enumerator', 'field_store'))
        self.assertIn('public owned F: IEnumerator<int>? := null;',
                      self._src('sync_enumerator', 'field_store'))
        self.assertIn('public owned F: IAsyncEnumerable<int>? := null;',
                      self._src('async_enumerable', 'field_store'))

    def test_the_agreement_check_sees_the_extended_heads(self):
        """§28.12's "takes §28.10's admission unchanged" for the call heads:
        mutation killed: `check_agreement` iterating only `HEADS`."""
        rows = [('call_rhs_interface', 'using_var', 'OK', 'clean, output []',
                 ''),
                ('call_rhs_interface', 'await_using_var', 'WRONG',
                 'rejected, expected a run', '')]
        out = g.check_agreement(rows)
        self.assertEqual([(o[0], o[1], o[2]) for o in out],
                         [('call_rhs_interface', 'await_using_var',
                           'MISMATCH')])

    def test_a_correct_section_rejection_makes_the_cell_green(self):
        """The REJ branch's POSITIVE direction: a diagnostic that rejects the
        program under the rule the cell names makes the cell GREEN. The
        `reject_2810` fake rejects with §28.10 — the rule
        `class/copy_local_source` names — so the cell must be OK. (Only the
        NEGATIVE direction — a §28.10 warning must not make the cell green —
        was pinned before.)"""
        with tempfile.TemporaryDirectory() as d:
            bezelc = _fake_compiler(d, 'reject_2810')
            odir = os.path.join(d, 'run')
            progdir = os.path.join(d, 'programs')
            os.makedirs(odir)
            os.makedirs(progdir)
            try:
                cell = g.run_cell(bezelc, odir, progdir, 'class',
                                  'copy_local_source', 30, 30, {})
            finally:
                os.environ.pop('FAKE_MODE', None)
        self.assertEqual(cell[2], 'OK',
                         'a rejection under the rule the cell names must make '
                         f'the cell green (got {cell[2]!r}: {cell[3]!r})')

    # ------------------------------------------------------------ the report
    def test_report_tsv_has_one_row_per_cell_and_five_fields(self):
        """M3: the detail column used to be a multi-line slice of the compile
        log, so 12 of the 153 rows split across physical lines."""
        rows = [('class', 'using_var', 'OK', 'clean, output []', ''),
                ('class', 'copy_local_source', 'WRONG', 'compiled',
                 'prog.bzl:80:5: line one\nline two\twith a tab')]
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, 'r.tsv')
            g.write_report(rows, p)
            with open(p, encoding='utf-8') as fh:
                lines = fh.read().splitlines()
        self.assertEqual(len(lines), len(rows) + 1)
        for ln in lines:
            self.assertEqual(len(ln.split('\t')), 5, ln)

    def test_the_report_path_is_cell_relative(self):
        """M4: an ABSOLUTE program path makes two runs into different --out
        directories differ byte-for-byte."""
        with tempfile.TemporaryDirectory() as d:
            bezelc = _fake_compiler(d, 'reject')
            os.makedirs(os.path.join(d, 'run'))
            os.makedirs(os.path.join(d, 'programs'))
            try:
                out = g.run_cell(bezelc, os.path.join(d, 'run'),
                                 os.path.join(d, 'programs'), 'class',
                                 'copy_await_source', 30, 30, {})
            finally:
                os.environ.pop('FAKE_MODE', None)
        detail = out[4]
        self.assertNotIn(d, detail, detail)
        self.assertIn('programs/class__copy_await_source.bzl', detail)

    def test_two_out_dirs_produce_byte_identical_reports(self):
        """M4: the whole point — the report must be comparable across runs."""
        def _run(d):
            bezelc = _fake_compiler(d, 'reject')
            os.makedirs(os.path.join(d, 'run'))
            os.makedirs(os.path.join(d, 'programs'))
            try:
                cell = g.run_cell(bezelc, os.path.join(d, 'run'),
                                  os.path.join(d, 'programs'), 'class',
                                  'copy_await_source', 30, 30, {})
            finally:
                os.environ.pop('FAKE_MODE', None)
            rows = [cell]
            p = os.path.join(d, 'report.tsv')
            g.write_report(rows, p)
            with open(p, encoding='utf-8') as fh:
                return fh.read()
        with tempfile.TemporaryDirectory() as a, \
                tempfile.TemporaryDirectory() as b:
            self.assertEqual(_run(a), _run(b))

    # ------------------------------------------------------------ the filter
    def test_the_filter_matches_a_form_name(self):
        """L5: the record documented `--filter copy_local_source` and the
        filter did not match it (exit 2, 'no cells match the filter')."""
        cells = g.all_cells('copy_await_source')
        self.assertTrue(cells)
        self.assertTrue(all(f == 'copy_await_source' for _h, f in cells))
        self.assertTrue(g.all_cells('class'))

    def test_the_cell_count_is_the_documented_one(self):
        # 17 heads x 9 forms = 153 product cells, plus the 29 EXTENDED cells
        self.assertEqual(len(g.HEADS) * len(g.FORMS), 153)
        self.assertEqual(len(g.all_cells()), 182)


if __name__ == '__main__':
    unittest.main()
