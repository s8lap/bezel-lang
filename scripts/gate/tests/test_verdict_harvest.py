"""scripts/verdict_tokens.py --harvest: the NAME-SCOPED harvest of review
verdicts (#10332, option (b)).

WHY.  The `verdict-token` row of scripts/handback_check.sh enforces a
POSITIONAL rule -- a line DECLARES a verdict when the line's CONTENT starts
with "VERDICT:" -- while the hazard it used to name was a coordinator grepping
the run's LOGS for the last "VERDICT:" line, which is not positional.  rev-n57
§6c ruled on the issue's three options and REQUIRED (b): the harvest is
NAME-SCOPED.  The coordinator reads the run's `reviews/` directory -- one file
per review -- and takes each report's TERMINAL verdict line.  The harvest
never reads the producer handbacks, so a handback's mid-line verdict token is
a MENTION the harvest cannot see.

The harvest's rule is "the TERMINAL line", NOT "the only declaring line in
the file": MEASURED with the detector in `scripts/verdict_tokens.py` over this
run's real review reports -- the run's `reviews/` directory, pattern `rev-*.md`,
357 reports as of 2026-12-06 09:33 (+1300), whose contents md5 to
3edf20f80f370befe644938e75ccb166 taken in name order -- 22 carry MORE than one
declaring line: 28 extra declaring lines in all, 17 pasted CHECK verdicts (what
`handback_check.sh` prints) and 11 pasted REVIEW verdicts (a review quoting the
verdict it is answering); 11 of the 22 carry a pasted CHECK verdict and 11 of
them a pasted REVIEW verdict.  Those lines declare a verdict by the detector,
and the CHECK ones are not review verdicts.  A harvest that required "exactly
one" would fail 22 real reports.  (The corpus GROWS as reviews land, so this is
a dated snapshot of the 357 reports named here and NOT a standing figure: the
figure MOVES with the corpus.  RE-DERIVE IT with the RECIPE below -- run over the
corpus named here it prints the six figures this paragraph carries, and it prints
that corpus's md5, so a reader can tell whether the corpus they hold is the one
these figures were measured on.  A recipe that does not run is worse than no
recipe: `--declarations` takes a FILE and cannot be handed a directory, so it is
NOT the recipe for this figure.)

THE RECIPE -- run it from the repository root with the run's `reviews/`
directory as the argument.  It is written FLUSH LEFT so that it can be copied
verbatim ONCE THE DIRECTORY IS SUBSTITUTED into the `<REPORTS-DIR>` placeholder
on the command line -- and that placeholder sits INSIDE DOUBLE QUOTES, so the
substituted path reaches `sys.argv[1]` as ONE argument even when it contains a
SPACE (unquoted, the shell SPLIT the path at the space, and the recipe measured
the truncated prefix and reported that measurement with exit 0).  The shell
still acts on `$`, a backtick, `"` and `\\` inside double quotes, so a path
holding one of those has to be escaped by the reader (a backslash before each
of them).  Pasted unsubstituted the recipe measures nothing -- python takes the
literal text `<REPORTS-DIR>` as `sys.argv[1]`, the glob finds no report there,
and the guard below exits non-zero -- so a literal paste never reports a
measurement.  And it FAILS (non-zero exit) when it measures nothing: the guard
is a `sys.exit`, not an `assert`, so it holds under `PYTHONOPTIMIZE=1` too.

python3 - "<REPORTS-DIR>" <<'PY'
import glob, hashlib, sys
sys.path.insert(0, "scripts")
import verdict_tokens as v
C = set(v.TOKENS) - set(v.REVIEW_TOKENS)
P = sorted(glob.glob(sys.argv[1] + "/rev-*.md"))
if not P:
    sys.exit("no rev-*.md under " + sys.argv[1])
T = [[t for t in map(v.declaration_token, v._read_lines(p)) if t] for p in P]
E = [t for d in T for t in d[:-1]]
cr = {i for i, d in enumerate(T) if any(t in C for t in d[:-1])}
rr = {i for i, d in enumerate(T) if any(t not in C for t in d[:-1])}
print("multi=%d extra=%d check=%d review=%d check_reports=%d review_reports=%d"
      % (sum(len(d) > 1 for d in T), len(E), sum(t in C for t in E),
         sum(t not in C for t in E), len(cr), len(rr)))
print("corpus_md5=%s"
      % hashlib.md5(b"".join(open(p, "rb").read() for p in P)).hexdigest())
PY

THE TOKEN SETS ARE DISJOINT.  The review contract's five (ACCEPT,
ACCEPT-W-NOTES, ACCEPT-HOLD, REJECT, NO VERDICT) are the only tokens a review
report may END in; the check script's three (PASS, PASS-WITH-WARNINGS, FAIL)
are what a producer pastes into its handback AND what a review report pastes
in.  So a report that ends in a check verdict is a FINDING, and a handback
that ends in a check verdict can never be read as a review verdict.
"""

import pathlib
import tempfile
import unittest

from orch_tools_support import SCRIPTS, git_env, run


class VerdictHarvestTest(unittest.TestCase):
    """`scripts/verdict_tokens.py --harvest DIR`."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="verdict-harvest-")
        self.env = git_env(self._tmp.name)
        self.dir = pathlib.Path(self._tmp.name) / "reviews"
        self.dir.mkdir(parents=True)

    def tearDown(self):
        self._tmp.cleanup()

    def review(self, name, text):
        p = self.dir / name
        p.write_text(text)
        return p

    def harvest(self, *args):
        return run("verdict_tokens.py", "--harvest", str(self.dir), *args,
                   cwd=self.dir, env=self.env)

    # -- the happy path ---------------------------------------------------

    def test_a_review_that_ends_in_a_verdict_is_harvested(self):
        self.review("rev-n1.md", "# review\n\nAll good.\n\nVERDICT: ACCEPT\n")
        r = self.harvest()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("PASS", r.stdout)
        self.assertIn("rev-n1.md", r.stdout)
        self.assertIn("VERDICT: ACCEPT", r.stdout)
        self.assertIn("1/1", r.stdout)

    def test_the_five_review_verdicts_are_harvested(self):
        # The review contract's verdict list, and NOTHING else: the check
        # script's own three are not review verdicts.
        for i, token in enumerate(("ACCEPT", "ACCEPT-W-NOTES", "ACCEPT-HOLD",
                                   "REJECT", "NO VERDICT")):
            with self.subTest(token=token):
                self.review("rev-v%d.md" % i, "# review\n\nVERDICT: %s\n" % token)
        r = self.harvest()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("5/5", r.stdout)

    def test_a_report_that_pastes_check_output_is_still_harvested(self):
        # MEASURED: 11 of this run's real review reports (the run's `reviews/`
        # directory, pattern `rev-*.md`, 357 reports as of 2026-12-06 09:33
        # (+1300)) carry a pasted CHECK verdict (what handback_check.sh's own
        # output prints) as an extra declaring line -- 17 such lines.  The
        # harvest takes the TERMINAL line, so those reports are harvested by
        # their review verdict and not by the pasted check verdict.
        self.review("rev-n2.md",
                    "# review\n\n"
                    "The producer's own check run:\n\n"
                    "    PASS branch   reported-sha   base\n"
                    "    VERDICT: PASS\n\n"
                    "Everything else checks out.\n\n"
                    "VERDICT: ACCEPT-W-NOTES\n")
        r = self.harvest()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("1/1", r.stdout)
        self.assertIn("VERDICT: ACCEPT-W-NOTES", r.stdout)

    # -- the findings -----------------------------------------------------

    def test_a_report_that_does_not_end_in_a_verdict_is_a_finding(self):
        self.review("rev-n3.md", "# review\n\nEverything checks out.\n")
        r = self.harvest()
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("FAIL", r.stdout)
        self.assertIn("rev-n3.md", r.stdout)
        self.assertIn("does not declare a verdict", r.stdout)

    def test_a_report_that_ends_in_a_check_verdict_is_a_finding(self):
        # "VERDICT: PASS" is what handback_check.sh prints.  It is NOT one of
        # the review contract's five, so a report that ends in one has not
        # rendered a review verdict, and the harvest must say so rather than
        # hand the coordinator a token it would read as a review.
        self.review("rev-n4.md", "# review\n\nAll good.\n\nVERDICT: PASS\n")
        r = self.harvest()
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("FAIL", r.stdout)
        self.assertIn("CHECK verdict", r.stdout)

    def test_the_harvest_never_reads_the_producer_handbacks(self):
        # THE POINT OF THE NAME-SCOPED HARVEST.  A producer handback in the
        # same directory, full of verdict tokens, is not a review and is
        # never harvested: the harvest reads the reviews BY NAME.
        self.review("rev-n5.md", "# review\n\nVERDICT: ACCEPT\n")
        self.review("lane-x.handback.md",
                    "# lane\n\nVERDICT: ACCEPT\nVERDICT: REJECT\n"
                    "NO VERDICT\n")
        r = self.harvest()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("1/1", r.stdout)
        self.assertNotIn("lane-x.handback.md", r.stdout)
        self.assertNotIn("REJECT", r.stdout)

    # -- fail closed ------------------------------------------------------

    def test_an_empty_reviews_directory_fails_closed(self):
        r = self.harvest()
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
        self.assertNotIn("PASS", r.stdout)

    def test_a_missing_reviews_directory_fails_closed(self):
        r = run("verdict_tokens.py", "--harvest",
                str(self.dir / "nope"), cwd=self.dir, env=self.env)
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr)

    def test_the_pattern_selects_the_reviews(self):
        self.review("rev-n6.md", "# review\n\nVERDICT: ACCEPT\n")
        self.review("notes.md", "not a review\n")
        r = self.harvest()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("1/1", r.stdout)
        self.assertNotIn("notes.md", r.stdout)


class VerdictDeclarationsModeTest(unittest.TestCase):
    """`scripts/verdict_tokens.py --declarations FILE` -- the row's detector."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="verdict-decl-")
        self.env = git_env(self._tmp.name)
        self.dir = pathlib.Path(self._tmp.name)

    def tearDown(self):
        self._tmp.cleanup()

    def declare(self, text):
        p = self.dir / "lane.handback.md"
        p.write_text(text)
        r = run("verdict_tokens.py", "--declarations", str(p),
                cwd=self.dir, env=self.env)
        return r

    def test_a_declaration_is_reported_with_its_line_number(self):
        r = self.declare("# lane\n\nAll good.\n\nVERDICT: ACCEPT\n")
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("5: VERDICT: ACCEPT", r.stdout)

    def test_a_file_with_no_declaration_is_clean(self):
        r = self.declare("# lane\n\nAll good.\n")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(r.stdout, "")

    def test_an_unreadable_file_is_refused(self):
        r = run("verdict_tokens.py", "--declarations",
                str(self.dir / "nope.md"), cwd=self.dir, env=self.env)
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
        self.assertIn("cannot read", r.stderr)


class OneDetectorTest(unittest.TestCase):
    """The row and the harvest must not drift: one implementation, two uses.

    The harvest re-implemented the rule once already in the review that
    required it (rev-n57 §6c), and a second copy of a rule is a second copy
    of a question.  The row's detector now LIVES in the tool that also
    harvests, and this pins the two together at the source level.
    """

    def test_the_row_calls_the_shared_detector(self):
        text = (SCRIPTS / "handback_check.sh").read_text()
        self.assertIn("verdict_tokens.py", text)
        self.assertIn("--declarations", text)

    def test_the_detector_lives_in_the_tool_that_harvests(self):
        path = SCRIPTS / "verdict_tokens.py"
        self.assertTrue(path.is_file(), "%s is missing" % path)
        text = path.read_text()
        self.assertIn("--harvest", text)
        self.assertIn("--declarations", text)


if __name__ == "__main__":
    unittest.main()
