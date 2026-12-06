"""#10339 -- the `staging` row must NAME the checkout whose scripts produced it.

THE DEFECT. `scripts/run_status.sh`'s `staging` row printed a `closable N/100`
figure and named NO checkout. The row is produced by whichever copy of
`run_status.sh` the caller's working directory holds, and that copy calls its
OWN sibling `scripts/pick_ledger.sh`, so TWO CHECKOUTS OF ONE REPOSITORY print
two DIFFERENT figures for the SAME frozen range -- and nothing in the row
distinguished them. Both rows were green, both named the same branch and the
same tip, and both were about a different tree than the reader thought.

MEASURED 2026-12-06 on the live tree: the range `origin/main..HEAD` of the
staging worktree read 60 through the MAIN checkout's `scripts/` and 58 through
the staging tree's own `scripts/`. The split is the ledger's honest-figure
change (#10312) -- the main checkout's copy is older -- and the row said
nothing about which copy had spoken.

THE FIX. The row carries a provenance block:

    [scripts=<checkout> @ <sha> range=<range> tree=<worktree>]

`scripts=` is the CHECKOUT whose `scripts/` produced the figure -- naming the
TREE alone would be the same defect wearing a label, because the figure did
not come from the tree's own scripts -- and `range=`/`tree=` say what was
measured and where, so a reader can reproduce the number by hand with

    cd <tree> && <checkout>/scripts/pick_ledger.sh <range>

THE FIXTURE. Two checkouts of ONE synthetic repository, over ONE frozen range:

  * "old" -- this tree's `scripts/` with the #10312 honest-figure change
    reverted in ONE line, so the row reads the ledger's RAW figure. That is
    the shape the stale main checkout's copy has, and it is what makes the
    two checkouts DISAGREE about the same range;
  * "new" -- this tree's `scripts/` as they are.

Four commits in the measured tree name four issues; a fake `gh` reports two of
them OPEN. So the RAW figure is 4 and the HONEST one is 2: the two checkouts
of one repository genuinely disagree about one range, offline and
deterministically.

WHAT IS PINNED, one row each:

  * the row names the checkout whose scripts produced the figure;
  * two checkouts print TWO different names and TWO different figures;
  * each figure is REPRODUCIBLE from the named checkout -- that checkout's own
    `pick_ledger.sh`, over the named range, in the named tree, prints it;
  * the row does not depend on the CALLER's cwd.
"""
import os
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

from orch_tools_support import SCRIPTS, WANT, Repo, git_env

# A fake `gh api repos/<owner>/<repo>/issues/<n>` with canned states:
#   7101 open, 7104 open      -> the HONEST figure (open NOW) is 2;
#   7102 closed 40 days ago, 7103 closed 2 days ago -> the RAW figure is 4.
# The dates are RELATIVE to the moment the fake runs, so the fixture means
# the same thing on any day the test runs.
FAKE_GH = '''#!/usr/bin/env bash
n="${2##*/}"
day() { date -u -d "$1" +%Y-%m-%dT%H:%M:%SZ; }
case "$n" in
  7101) printf '{"number":7101,"state":"open","closed_at":null}\\n' ;;
  7102) printf '{"number":7102,"state":"closed","closed_at":"%s"}\\n' "$(day '-40 days')" ;;
  7103) printf '{"number":7103,"state":"closed","closed_at":"%s"}\\n' "$(day '-2 days')" ;;
  7104) printf '{"number":7104,"state":"open","closed_at":null}\\n' ;;
  *) echo "gh: no such issue: $n" >&2; exit 1 ;;
esac
'''

# The ledger prints BOTH figures:
#   github-closable issues: N                       (RAW -- every issue named)
#   github-closable issues open now (newly closable): M   (HONEST -- open NOW)
# The row reads the HONEST one; the pre-#10312 row read the RAW one. The OLD
# checkout below is this tree's scripts with exactly that ONE line reverted.
HONEST_SED = (r"sed -n 's/^github-closable issues open now (newly closable): "
              r"\([0-9]*\).*/\1/p'")
RAW_SED = r"sed -n 's/^github-closable issues: \([0-9]*\).*/\1/p'"

RAW_LINE_RE = re.compile(r"^github-closable issues: (\d+)$", re.M)
NOW_LINE_RE = re.compile(
    r"^github-closable issues open now \(newly closable\): (\d+)$", re.M)
FIGURE_RE = re.compile(r"closable (\d+|unknown)/")
PROV_RE = re.compile(
    r"\[scripts=(?P<scripts>\S+) @ (?P<sha>\S+) "
    r"range=(?P<range>\S+) tree=(?P<tree>\S+)\]")


class RunStatusCheckoutProvenanceTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="run-status-provenance-")
        self.d = pathlib.Path(self._tmp.name)
        self.env = git_env(self.d)
        # Every probe except the staging row reads the machine; skip them.
        self.env["BEZEL_STATUS_SKIP"] = ("gate jobserver builders memory disk "
                                         "lanes pool stale agents")
        # A fake `gh`, so the ledger's issue states are canned and the
        # figures do not depend on the real state of a real issue.
        self.bin = self.d / "bin"
        self.bin.mkdir()
        gh = self.bin / "gh"
        gh.write_text(FAKE_GH)
        gh.chmod(0o755)
        self.env["PATH"] = str(self.bin) + os.pathsep + self.env["PATH"]
        # THE TREE THE ROW MEASURES: one range, four commits, four issues.
        self.tree = Repo(self.d / "tree", self.env)
        self.tree.git("remote", "add", "origin",
                      "https://github.com/s8lap/bezel-lang.git")
        self.tree.git("update-ref", "refs/remotes/origin/main", "HEAD")
        for rel, issue in (("a", 7101), ("b", 7102), ("c", 7103), ("d", 7104)):
            self.tree.change(rel, "fix #%d: a closing keyword\n\n%s"
                             % (issue, WANT))
        # TWO CHECKOUTS OF ONE REPOSITORY.
        self.old, self.new = self._two_checkouts()

    def tearDown(self):
        self._tmp.cleanup()

    # ---- the fixture ----------------------------------------------------
    def _git(self, repo, *args):
        return subprocess.run(["git", "-C", str(repo)] + list(args),
                              env=self.env, check=True, capture_output=True,
                              text=True)

    def _two_checkouts(self):
        """Two worktrees of ONE synthetic repository, holding two revisions
        of this tree's `scripts/`: the OLD one (the honest-figure change
        reverted in one line) and the NEW one (as they are)."""
        repo = self.d / "scripts-repo"
        repo.mkdir()
        self._git(repo, "init", "-q", "-b", "main")
        # The tree under test's scripts, WITHOUT the .pyc files: they are
        # build artefacts, and a stale one inside the fixture would be a lie.
        shutil.copytree(SCRIPTS, repo / "scripts",
                        ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))
        # The OLD checkout: the row reads the ledger's RAW figure.
        src = (repo / "scripts" / "run_status.sh").read_text()
        self.assertEqual(src.count(HONEST_SED), 1,
                         "the honest-figure sed pattern moved: the fixture's "
                         "OLD checkout cannot be built")
        (repo / "scripts" / "run_status.sh").write_text(
            src.replace(HONEST_SED, RAW_SED))
        self._git(repo, "add", "-A")
        self._git(repo, "commit", "-q", "-m", "old scripts")
        self._git(repo, "branch", "old")
        # The NEW checkout: this tree's scripts as they are.
        shutil.copy2(SCRIPTS / "run_status.sh",
                     repo / "scripts" / "run_status.sh")
        self._git(repo, "add", "-A")
        self._git(repo, "commit", "-q", "-m", "new scripts")
        self._git(repo, "branch", "new")
        old = self.d / "checkout-old"
        new = self.d / "checkout-new"
        self._git(repo, "worktree", "add", str(old), "old")
        self._git(repo, "worktree", "add", str(new), "new")
        return old, new

    # ---- the helpers ----------------------------------------------------
    def status(self, checkout, cwd=None):
        """run_status.sh AS THIS CHECKOUT'S COPY OF IT, measuring the tree."""
        r = subprocess.run(
            [str(checkout / "scripts" / "run_status.sh"),
             "--staging", str(self.tree.root), "--target", "100"],
            cwd=str(cwd or self.d), env=self.env, capture_output=True,
            text=True, timeout=120)
        self.assertEqual(r.returncode, 0, r.stderr + r.stdout)
        return r.stdout

    def row(self, out, name="staging"):
        for ln in out.splitlines():
            if ln.split()[:1] == [name]:
                return ln
        self.fail("no %s row in:\n%s" % (name, out))

    def provenance(self, row):
        m = PROV_RE.search(row)
        self.assertIsNotNone(
            m, "the staging row names NO checkout: %s" % row)
        return m

    def figure(self, row):
        m = FIGURE_RE.search(row)
        self.assertIsNotNone(m, "no closable figure in: %s" % row)
        return m.group(1)

    def ledger_figure(self, checkout, pattern):
        """The figure THIS checkout's own pick_ledger.sh prints for the
        range, read in the tree the row measures."""
        r = subprocess.run(
            [str(checkout / "scripts" / "pick_ledger.sh"), "origin/main..HEAD"],
            cwd=str(self.tree.root), env=self.env, capture_output=True,
            text=True, timeout=120)
        self.assertEqual(r.returncode, 0, r.stderr + r.stdout)
        m = pattern.search(r.stdout)
        self.assertIsNotNone(m, "no such ledger line in:\n%s" % r.stdout)
        return m.group(1)

    # ---- the rows -------------------------------------------------------
    def test_the_row_names_the_checkout_whose_scripts_produced_the_figure(self):
        old = self.provenance(self.row(self.status(self.old)))
        new = self.provenance(self.row(self.status(self.new)))
        # The name is the CHECKOUT whose scripts/ ran -- the worktree the
        # row's own script was copied from -- and not the measured tree.
        self.assertEqual(old.group("scripts"), str(self.old.resolve()))
        self.assertEqual(new.group("scripts"), str(self.new.resolve()))
        # The name is not the tree that was measured: naming the tree would
        # be the same defect wearing a label.
        self.assertNotEqual(old.group("scripts"), str(self.tree.root.resolve()))
        self.assertNotEqual(new.group("scripts"), str(self.tree.root.resolve()))
        # The range and the tree are named too, so the figure can be
        # reproduced by hand.
        self.assertEqual(old.group("range"), "origin/main..HEAD")
        self.assertEqual(new.group("range"), "origin/main..HEAD")
        self.assertEqual(old.group("tree"), str(self.tree.root.resolve()))
        self.assertEqual(new.group("tree"), str(self.tree.root.resolve()))

    def test_two_checkouts_print_two_different_names_and_two_figures(self):
        old_row = self.row(self.status(self.old))
        new_row = self.row(self.status(self.new))
        old = self.provenance(old_row)
        new = self.provenance(new_row)
        # TWO NAMES: the two checkouts are told apart.
        self.assertNotEqual(old.group("scripts"), new.group("scripts"))
        # TWO FIGURES for the SAME range -- which is why the name matters.
        self.assertNotEqual(self.figure(old_row), self.figure(new_row))
        # And each figure is the one ITS OWN checkout's tools produce.
        self.assertEqual(self.figure(old_row),
                         self.ledger_figure(self.old, RAW_LINE_RE))
        self.assertEqual(self.figure(new_row),
                         self.ledger_figure(self.new, NOW_LINE_RE))

    def test_each_figure_is_reproducible_from_the_named_checkout(self):
        for checkout, pattern in ((self.old, RAW_LINE_RE),
                                  (self.new, NOW_LINE_RE)):
            row = self.row(self.status(checkout))
            prov = self.provenance(row)
            # The named checkout's OWN ledger, over the named range, in the
            # named tree, prints the figure the row shows.
            r = subprocess.run(
                [str(pathlib.Path(prov.group("scripts")) / "scripts" /
                     "pick_ledger.sh"), prov.group("range")],
                cwd=prov.group("tree"), env=self.env, capture_output=True,
                text=True, timeout=120)
            self.assertEqual(r.returncode, 0, r.stderr + r.stdout)
            m = pattern.search(r.stdout)
            self.assertIsNotNone(m, "no such ledger line in:\n%s" % r.stdout)
            self.assertEqual(self.figure(row), m.group(1))

    def test_the_row_does_not_depend_on_the_callers_cwd(self):
        # The row's figure is read from the TREE and its tools from the
        # CHECKOUT; the caller's working directory is neither. A row that
        # NAMED the caller's cwd would be the same defect wearing a label.
        a = self.row(self.status(self.new, cwd=self.tree.root))
        b = self.row(self.status(self.new, cwd=self.d))
        self.provenance(a)
        self.provenance(b)
        self.assertEqual(a, b)


if __name__ == "__main__":
    unittest.main()
