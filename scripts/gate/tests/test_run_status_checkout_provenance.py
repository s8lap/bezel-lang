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

    [scripts=<checkout> @ <sha> range=<range> tree=<worktree> dirty=<yes|no>]

`scripts=` is the CHECKOUT whose `scripts/` produced the figure -- naming the
TREE alone would be the same defect wearing a label, because the figure did
not come from the tree's own scripts -- and `range=`/`tree=` say what was
measured and where, so a reader can reproduce the number by hand with

    cd <tree> && <checkout>/scripts/pick_ledger.sh <range>

`dirty=` says whether that checkout holds bytes no commit contains (#10417):
if it does, the sha does not name the bytes that ran.

THE FIXTURE. Two checkouts of ONE synthetic repository, over ONE frozen range:

  * "old" -- this tree's `scripts/` with the #10312 honest-figure change
    reverted, so the row reads the ledger's RAW figure. That is the shape the
    stale main checkout's copy has, and it is what makes the two checkouts
    DISAGREE about the same range;
  * "new" -- this tree's `scripts/` as they are, with ONE label changed in
    the ledger (see below).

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

#10417 -- THE TWO MUTATION GAPS THIS BUNDLE HAD, AND WHAT MADE THEM
INVISIBLE.  The rev-n138 review measured TWO mutations that leave EVERY row
above GREEN, and each of them now has a row of its own:

  * M4 -- THE SHA TAKEN FROM THE TREE RATHER THAN FROM THE CHECKOUT.  The
    block's `@ <sha>` names the BYTES that ran: the CHECKOUT's own HEAD, the
    revision of `scripts/` whose `pick_ledger.sh` produced the figure.  No
    row above read the sha at all, so a block that printed the TREE's sha
    there satisfied every one of them -- and the reader saw a sha that
    identifies a tree whose scripts never spoke.

  * M5 -- THE COMMIT COUNT COMPUTED OFF A RANGE THAT IS NOT THE NAMED ONE.
    The row's `+N over <base>` counts the commits of the range the row
    NAMES, read in the tree the row names -- the same range the ledger read,
    so the figure and the count cannot describe two different ranges.  No
    row above read the count either, so a count taken over another range,
    or over the same range in another tree, satisfied every one of them.

AND THE TWO THINGS THAT MADE THOSE MUTATIONS INVISIBLE:

  * THE FIXTURE'S TWO LEDGERS WERE BYTE-IDENTICAL.  "Reproducible from the
    named checkout" was then a claim about ONE artifact said twice: the
    wrong checkout's tools printed the same line, so no row could tell the
    two checkouts apart.  Each checkout's ledger now prints exactly ONE
    closable figure, in its OWN shape, so the other checkout's ledger
    prints no line of that shape at all.

  * THE ROW DID NOT SAY WHETHER THE SCRIPTS' CHECKOUT HELD BYTES NO COMMIT
    CONTAINS.  A checkout that does runs bytes its sha does not contain, so
    `scripts=<checkout> @ <sha>` does not determine the figure: a reader who
    checks the named sha out gets a DIFFERENT answer.  The row now carries
    `dirty=yes|no` -- the same question `scripts/ratchet_identity.py` asks
    of its own tree -- and the row that pins it dirties the checkout and
    measures the flag.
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
# THE ROW'S COMMIT COUNT: `+N over <base>` (#10417).
COUNT_RE = re.compile(r"\+(?P<count>\d+) over (?P<base>\S+) \|")
# The provenance block. The `dirty` group is OPTIONAL, so a row that carries
# no dirty flag at all still MATCHES: the row that pins the flag then fails
# on the MISSING flag, not on a shape that no longer parses (#10417).
PROV_RE = re.compile(
    r"\[scripts=(?P<scripts>\S+) @ (?P<sha>\S+) "
    r"range=(?P<range>\S+) tree=(?P<tree>\S+)"
    r"( dirty=(?P<dirty>yes|no))?\]")

# THE LEDGER'S TWO FIGURE ECHOES (#10417). The fixture's two ledgers must
# DIFFER: the OLD checkout's ledger reports NO NOW figure at all (the
# pre-#10312 shape -- its run_status.sh reads the RAW figure, so a ledger
# without the NOW line is what that checkout really has), and the NEW
# checkout's ledger labels the raw summary differently. Each ledger then
# prints exactly ONE closable figure, in its OWN shape, and the OTHER
# checkout's ledger prints no line of that shape at all.
NOW_ECHO = ('    echo "github-closable issues open now (newly closable): '
            '$open_now"\n')
RAW_ECHO = 'echo "github-closable issues: $gh_count"\n'
RAW_ECHO_RENAMED = 'echo "github-closable issues (raw): $gh_count"\n'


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
        reverted) and the NEW one (as they are, with ONE label changed).

        THE TWO LEDGERS DIFFER (#10417).  Before this change the two
        checkouts held BYTE-IDENTICAL ledgers, so "reproducible from the
        named checkout" was a claim about ONE artifact said twice: the
        wrong checkout's tools printed the same line, so no row could tell
        the two checkouts apart.  Now:

          * the OLD checkout's ledger reports NO NOW figure at all -- the
            pre-#10312 shape, which is what that checkout really has, since
            its run_status.sh reads the RAW figure; and
          * the NEW checkout's ledger labels the raw summary
            `github-closable issues (raw):`, so it reports exactly ONE
            closable figure -- the NOW one.

        So each ledger prints exactly ONE closable figure, in its OWN shape,
        and the OTHER checkout's ledger prints no line of that shape at all.
        """
        repo = self.d / "scripts-repo"
        repo.mkdir()
        self._git(repo, "init", "-q", "-b", "main")
        # The tree under test's scripts, WITHOUT the .pyc files: they are
        # build artefacts, and a stale one inside the fixture would be a lie.
        shutil.copytree(SCRIPTS, repo / "scripts",
                        ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))
        # The OLD checkout: the row reads the ledger's RAW figure, and its
        # ledger has no NOW figure to read.
        src = (repo / "scripts" / "run_status.sh").read_text()
        self.assertEqual(src.count(HONEST_SED), 1,
                         "the honest-figure sed pattern moved: the fixture's "
                         "OLD checkout cannot be built")
        (repo / "scripts" / "run_status.sh").write_text(
            src.replace(HONEST_SED, RAW_SED))
        ledger = (repo / "scripts" / "pick_ledger.sh").read_text()
        self.assertEqual(ledger.count(NOW_ECHO), 1,
                         "the ledger's NOW-figure echo moved: the fixture's "
                         "OLD checkout cannot be built")
        (repo / "scripts" / "pick_ledger.sh").write_text(
            ledger.replace(NOW_ECHO, ""))
        self._git(repo, "add", "-A")
        self._git(repo, "commit", "-q", "-m", "old scripts")
        self._git(repo, "branch", "old")
        # `origin/main` in the scripts repo, so a count read in the WRONG
        # tree is a NUMBER and not `n/a` (#10417's M5): the row's count must
        # be the count over the named range in the NAMED tree, and the
        # fixture has to make the wrong tree's count a DIFFERENT number.
        self._git(repo, "update-ref", "refs/remotes/origin/main", "HEAD")
        # The NEW checkout: this tree's scripts, with the raw summary
        # RELABELLED so that its ledger prints exactly ONE closable figure.
        shutil.copy2(SCRIPTS / "run_status.sh",
                     repo / "scripts" / "run_status.sh")
        shutil.copy2(SCRIPTS / "pick_ledger.sh",
                     repo / "scripts" / "pick_ledger.sh")
        ledger = (repo / "scripts" / "pick_ledger.sh").read_text()
        self.assertEqual(ledger.count(RAW_ECHO), 1,
                         "the ledger's raw-figure echo moved: the fixture's "
                         "NEW checkout cannot be built")
        (repo / "scripts" / "pick_ledger.sh").write_text(
            ledger.replace(RAW_ECHO, RAW_ECHO_RENAMED))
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

    def ledger_output(self, checkout, rng="origin/main..HEAD"):
        """What THIS checkout's own pick_ledger.sh prints, read in the tree
        the row measures."""
        r = subprocess.run(
            [str(checkout / "scripts" / "pick_ledger.sh"), rng],
            cwd=str(self.tree.root), env=self.env, capture_output=True,
            text=True, timeout=120)
        self.assertEqual(r.returncode, 0, r.stderr + r.stdout)
        return r.stdout

    def count_of(self, row):
        """The row's commit count, and the base it names."""
        m = COUNT_RE.search(row)
        self.assertIsNotNone(m, "no commit count in: %s" % row)
        return int(m.group("count")), m.group("base")

    def rev_count(self, repo, rng):
        """`git rev-list --count <rng>` in `repo`."""
        r = self._git(repo, "rev-list", "--count", rng)
        return int(r.stdout.strip())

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

    # ---- the #10417 rows ------------------------------------------------
    def test_the_provenance_sha_is_the_named_checkouts_own_sha_and_not_the_trees(self):
        """M4 (#10417): the block's `@ <sha>` is the CHECKOUT's own sha.

        THE MUTATION.  The block's sha names the BYTES that ran: the
        CHECKOUT's HEAD, the revision of `scripts/` whose `pick_ledger.sh`
        produced the figure.  No row above read the sha at all, so a block
        that printed the TREE's sha there satisfied every one of them -- and
        the reader saw a sha that identifies a tree whose scripts never
        spoke.

        THE FIXTURE MAKES IT VISIBLE.  The two checkouts and the tree are
        THREE different repositories, so the three shas are three different
        shas: the block's sha can be the checkout's or the tree's, and the
        difference is a fact about the fixture, not a coincidence.
        """
        tree_sha = self._git(self.tree.root, "rev-parse", "--short",
                             "HEAD").stdout.strip()
        shas = {}
        for checkout in (self.old, self.new):
            row = self.row(self.status(checkout))
            prov = self.provenance(row)
            own = self._git(checkout, "rev-parse", "--short",
                            "HEAD").stdout.strip()
            shas[checkout] = own
            self.assertEqual(
                prov.group("sha"), own,
                "the provenance block must name the CHECKOUT's own sha (%s), "
                "not the tree's (%s): %s" % (own, tree_sha, row))
            self.assertNotEqual(
                own, tree_sha,
                "the fixture is vacuous: the checkout's sha must differ from "
                "the tree's")
        # The two checkouts' shas differ too, so the block tells the two
        # checkouts apart and not only the checkout from the tree.
        self.assertNotEqual(shas[self.old], shas[self.new])

    def test_the_commit_count_is_the_count_over_the_named_range_in_the_named_tree(self):
        """M5 (#10417): the row's `+N` is the count over the NAMED range, in
        the NAMED tree.

        THE MUTATION.  The row's `+N over <base>` counts the commits of the
        range the row NAMES, read in the tree the row names -- the same
        range the ledger read, so the figure and the count cannot describe
        two different ranges.  No row above read the count either, so a
        count taken over another range, or over the same range in another
        tree, satisfied every one of them.

        THE FIXTURE MAKES IT VISIBLE.  The measured tree holds FOUR commits
        over its range; the two scripts checkouts hold ZERO and ONE over
        the same range expression; and the tree's own HEAD alone counts
        FIVE.  So a count taken anywhere but the named range in the named
        tree is a different number, and this row can see it.
        """
        for checkout in (self.old, self.new):
            row = self.row(self.status(checkout))
            prov = self.provenance(row)
            count, base = self.count_of(row)
            rng = prov.group("range")
            tree = prov.group("tree")
            expected = self.rev_count(tree, rng)
            self.assertEqual(
                count, expected,
                "the row's commit count must be the count over the range it "
                "names (%s) in the tree it names (%s): %s" % (rng, tree, row))
            # The label names the range's base, not a second literal.
            self.assertEqual(
                base, rng.split("..")[0],
                "the count's label must be the base of the range the row "
                "names: %s" % row)
            # And the fixture can tell the wrong answers apart.
            self.assertNotEqual(
                expected, self.rev_count(checkout, rng),
                "the fixture is vacuous: the WRONG tree's count must differ "
                "from the right one")
            self.assertNotEqual(
                expected, self.rev_count(tree, "HEAD"),
                "the fixture is vacuous: the count over HEAD alone must "
                "differ from the right one")

    def test_the_range_is_one_value_and_the_count_reads_the_range_variable(self):
        """#10417: `range=` is ONE value, read by BOTH the ledger and the
        count -- and the count's LABEL is derived from it.

        Nothing pinned this.  A later edit could reintroduce a second
        literal (`rev-list --count "origin/main..HEAD"` beside
        `local range="origin/main..HEAD"`) and every row would stay GREEN,
        because the fixture's range IS the default one: the two spellings
        agree THERE, so only the SOURCE can tell them apart.

        So this row reads the source: the range literal appears ONCE in the
        CODE -- a comment may name it as often as it likes -- and the count
        is read over the range VARIABLE.
        """
        code = [ln for ln in (SCRIPTS / "run_status.sh").read_text().splitlines()
                if ln.strip() and not ln.strip().startswith("#")]
        literals = [ln for ln in code if "origin/main..HEAD" in ln]
        self.assertEqual(
            len(literals), 1,
            "the range must be ONE literal in the CODE, so a later edit "
            "cannot reintroduce a second one: %r" % (literals,))
        counts = [ln for ln in code if "rev-list" in ln and "--count" in ln]
        self.assertEqual(
            len(counts), 1,
            "the commit count must be read ONCE: %r" % (counts,))
        self.assertRegex(
            counts[0], r"rev-list\s+--count\s+\"?\$\{?range\}?",
            "the commit count must be read over the range VARIABLE, so it "
            "cannot drift from the range the row names: %s" % counts[0])

    def test_each_figure_is_reproducible_from_the_named_checkout_and_from_no_other(self):
        """#10417: the two ledgers DIFFER, so the claim has teeth.

        Before #10417 the fixture's two ledgers were BYTE-IDENTICAL, so
        "reproducible from the named checkout" was a claim about ONE
        artifact said twice: the wrong checkout's tools printed the same
        line, and no row could tell the two checkouts apart.  Now each
        ledger prints exactly ONE closable figure, in its OWN shape, so the
        other checkout's ledger prints no line of that shape at all.

        This row pins the FIXTURE's discriminating power: the figure the row
        shows is printed by the NAMED checkout's ledger, and by NO line of
        the OTHER checkout's ledger.
        """
        for checkout, other, pattern in ((self.old, self.new, RAW_LINE_RE),
                                         (self.new, self.old, NOW_LINE_RE)):
            row = self.row(self.status(checkout))
            prov = self.provenance(row)
            named = self.ledger_output(pathlib.Path(prov.group("scripts")))
            other_out = self.ledger_output(other)
            m = pattern.search(named)
            self.assertIsNotNone(
                m, "the named checkout's ledger prints no line of its own "
                "shape:\n%s" % named)
            self.assertIsNone(
                pattern.search(other_out),
                "the OTHER checkout's ledger prints a line of the NAMED "
                "checkout's shape: the two ledgers must DIFFER for the "
                "recipe to discriminate:\n%s" % other_out)
            self.assertEqual(self.figure(row), m.group(1))

    def test_the_row_says_whether_the_scripts_checkout_holds_bytes_no_commit_contains(self):
        """#10417: the block carries `dirty=yes|no` for the SCRIPTS' checkout.

        `scripts=<checkout> @ <sha>` says which bytes ran -- but a checkout
        that holds bytes no commit contains runs bytes its sha does not
        contain, so the pair does NOT determine the figure: a reader who
        checks the named sha out gets a DIFFERENT answer.  The row therefore
        says so, the same question `scripts/ratchet_identity.py` asks of its
        own tree.

        THE TWO HALVES.  A CLEAN checkout says `dirty=no`; a checkout whose
        ledger has been edited says `dirty=yes`, AND the figure it then
        produces is the edited ledger's -- so the flag is not decoration: it
        is what tells the reader that the named sha does not name the bytes
        that ran.
        """
        row = self.row(self.status(self.new))
        prov = self.provenance(row)
        self.assertEqual(
            prov.group("dirty"), "no",
            "the row must say whether the scripts' checkout holds bytes no "
            "commit contains: %s" % row)
        clean_figure = self.figure(row)
        ledger = self.new / "scripts" / "pick_ledger.sh"
        original = ledger.read_bytes()
        try:
            text = original.decode()
            self.assertEqual(text.count(NOW_ECHO), 1,
                             "the ledger's NOW-figure echo moved")
            ledger.write_text(text.replace(
                NOW_ECHO, NOW_ECHO.replace("$open_now", "4242")))
            row2 = self.row(self.status(self.new))
            prov2 = self.provenance(row2)
            self.assertEqual(
                prov2.group("dirty"), "yes",
                "a checkout that holds bytes no commit contains must say so: "
                "%s" % row2)
            self.assertEqual(
                self.figure(row2), "4242",
                "the dirty ledger's figure is the one the row must show: %s"
                % row2)
            self.assertNotEqual(self.figure(row2), clean_figure)
        finally:
            ledger.write_bytes(original)
        # And the restore really restored it.
        self.assertEqual(ledger.read_bytes(), original)
        prov3 = self.provenance(self.row(self.status(self.new)))
        self.assertEqual(prov3.group("dirty"), "no",
                         "the restore must leave the checkout clean again")


if __name__ == "__main__":
    unittest.main()
