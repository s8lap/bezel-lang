"""scripts/handback_check.sh, against throwaway repos (read-only by design)."""
import pathlib
import re
import tempfile
import unittest

from orch_tools_support import SCRIPTS, WANT, Repo, git_env, run


class HandbackCheckTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="handback-")
        self.env = git_env(self._tmp.name)
        self.repo = Repo(self._tmp.name + "/repo", self.env)
        self.repo.git("switch", "-q", "-c", "lane")
        self.repo.change("src/sema/a.cpp", "fix #4100: a\n\n" + WANT)
        self.tip = self.repo.change("tests/sema/a_4100_test.cpp",
                                    "test #4100\n\nPins tests/sema/a_4100_test.cpp.\n\n" + WANT,
                                    text="TEST(SemaA, rejects_thing_4100) {}\n")

    def tearDown(self):
        self._tmp.cleanup()

    def check(self, *args, branch="lane"):
        return run("handback_check.sh", branch, "--base", "main",
                   "--repo", str(self.repo.root), *args, cwd=self.repo.root, env=self.env)

    def row(self, out, name):
        m = re.search(r"^(PASS|WARN|FAIL|SKIP)\s+%s\b.*$" % re.escape(name), out, re.M)
        self.assertIsNotNone(m, "no %s row in:\n%s" % (name, out))
        return m.group(0)

    def test_clean_branch_passes(self):
        r = self.check("--reported-sha", self.tip, "--grant", "src/sema/*,tests/sema/*")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("VERDICT: PASS", r.stdout)
        for name in ("branch", "reported-sha", "base", "commits", "trailers",
                     "author", "grant", "scripts", "named-tests"):
            self.assertTrue(self.row(r.stdout, name).startswith("PASS"), self.row(r.stdout, name))

    def test_reported_sha_mismatch_fails_and_detects_dangling(self):
        # Amend the tip: the old sha is then in no branch.
        old = self.tip
        self.repo.git("commit", "-q", "--amend", "-m", "test #4100 amended\n\n" + WANT)
        r = self.check("--reported-sha", old)
        self.assertEqual(r.returncode, 1)
        self.assertIn("FAIL", self.row(r.stdout, "reported-sha"))
        self.assertIn("DANGLING", self.row(r.stdout, "reported-sha"))

    def test_reported_sha_inside_branch_is_named(self):
        r = self.check("--reported-sha", self.repo.out("rev-parse", "lane~1"))
        self.assertEqual(r.returncode, 1)
        self.assertIn("IN the branch, 1 commit(s) behind", self.row(r.stdout, "reported-sha"))

    def test_base_not_ancestor_fails(self):
        self.repo.git("switch", "-q", "main")
        self.repo.change("other.txt", "main moved\n\n" + WANT)
        r = self.check()
        self.assertEqual(r.returncode, 1)
        base = self.row(r.stdout, "base")
        self.assertTrue(base.startswith("FAIL"), base)
        self.assertIn("behind base by 1", base)

    def test_bad_trailer_fails(self):
        self.repo.change("src/sema/b.cpp", "fix #4101: b\n\nCo-Authored-By: Claude Sonnet 5 <x>")
        r = self.check()
        self.assertEqual(r.returncode, 1)
        self.assertTrue(self.row(r.stdout, "trailers").startswith("FAIL"))

    def test_outside_grant_warns(self):
        self.repo.change("src/codegen/x.cpp", "fix #4102: x\n\n" + WANT)
        r = self.check("--grant", "src/sema/*,tests/sema/*")
        self.assertEqual(r.returncode, 0, r.stdout)
        grant = self.row(r.stdout, "grant")
        self.assertTrue(grant.startswith("WARN"), grant)
        self.assertIn("src/codegen/x.cpp", r.stdout)

    def test_claude_author_is_a_config_leak(self):
        leak = dict(self.env, GIT_AUTHOR_NAME="Claude Opus 5",
                    GIT_AUTHOR_EMAIL="noreply@anthropic.com")
        self.repo.write("src/sema/c.cpp", "c\n")
        self.repo.commit("fix #4103: c\n\n" + WANT, ["src/sema/c.cpp"], env=leak)
        r = self.check()
        self.assertEqual(r.returncode, 1)
        self.assertIn("git-config leak", self.row(r.stdout, "author"))

    def test_hardcoded_home_path_in_new_script_fails(self):
        self.repo.change("scripts/x.sh", "add x\n\n" + WANT,
                         text="#!/bin/sh\nREPO=/home/someone/checkout\n")
        r = self.check()
        self.assertEqual(r.returncode, 1)
        self.assertIn("scripts/x.sh", self.row(r.stdout, "scripts"))

    def test_named_test_missing_at_tip_warns(self):
        self.repo.change("src/sema/d.cpp", "fix #4104\n\nFlips SemaA.gone_row_4104.\n\n" + WANT)
        r = self.check()
        self.assertIn("SemaA.gone_row_4104", self.row(r.stdout, "named-tests"))
        self.assertTrue(self.row(r.stdout, "named-tests").startswith("WARN"))

    def test_missing_branch_fails(self):
        r = self.check(branch="no-such-branch")
        self.assertEqual(r.returncode, 1)
        self.assertIn("VERDICT: FAIL", r.stdout)


    def test_new_hook_file_with_home_path_fails(self):
        self.repo.change("scripts/hooks/pre-push", "add hook\n\n" + WANT,
                         text="#!/bin/sh\nexec /home/someone/checkout/x\n")
        r = self.check()
        self.assertEqual(r.returncode, 1)
        self.assertIn("scripts/hooks/pre-push", self.row(r.stdout, "scripts"))

    def test_base_defaults_to_bezel_staging_ref(self):
        # The temp repo has no origin/main: only the env default can make base PASS.
        env = dict(self.env, BEZEL_STAGING_REF="main")
        r = run("handback_check.sh", "lane", "--repo", str(self.repo.root),
                cwd=self.repo.root, env=env)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("main (", self.row(r.stdout, "base"))
        self.assertTrue(self.row(r.stdout, "base").startswith("PASS"))

    def test_value_flag_with_no_value_exits_64_instead_of_looping(self):
        import subprocess
        from orch_tools_support import SCRIPTS
        for flag in ("--base", "--reported-sha", "--grant", "--author", "--repo"):
            r = subprocess.run([str(SCRIPTS / "handback_check.sh"), "lane", flag],
                               cwd=str(self.repo.root), env=self.env,
                               capture_output=True, text=True, timeout=20)
            self.assertEqual(r.returncode, 64, flag)
            self.assertIn("needs a value", r.stderr)

    def _snapshot(self, root):
        gd = pathlib.Path(self.repo.out("-C", str(root), "rev-parse", "--absolute-git-dir"))
        return {
            "refs": self.repo.out("-C", str(root), "for-each-ref", "--format=%(refname) %(objectname)"),
            "head": (gd / "HEAD").read_text(),
            "index": (gd / "index").read_bytes() if (gd / "index").exists() else b"",
            "status": self.repo.out("-C", str(root), "status", "--porcelain", "--untracked-files=all"),
            "worktrees": self.repo.out("worktree", "list", "--porcelain"),
        }

    def test_is_read_only(self):
        # The lane branch is checked out in its own worktree with an untracked
        # script, as in real use; the check runs from the main checkout.
        self.repo.git("switch", "-q", "main")
        wt = self.repo.root.parent / "lane-wt"
        self.repo.git("worktree", "add", "-q", str(wt), "lane")
        (wt / "scripts").mkdir()
        (wt / "scripts" / "u.sh").write_text("#!/bin/sh\n")
        before = [self._snapshot(self.repo.root), self._snapshot(wt)]
        r = self.check("--reported-sha", self.tip, "--grant", "src/*")
        self.assertIn("VERDICT:", r.stdout)
        self.assertEqual([self._snapshot(self.repo.root), self._snapshot(wt)], before)


class HandbackVerdictTokenTest(unittest.TestCase):
    """The `verdict-token` row: a PRODUCER's handback renders NO review verdict.

    Every review report in a run is REQUIRED to end in exactly one verdict
    line, so that token is the coordinator's harvest key.  A producer
    handback that carries one can therefore be read as a review verdict for a
    branch that had NO review at all (rev-n27's caveat C1, rev-n33).
    """

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="handback-verdict-")
        self.env = git_env(self._tmp.name)
        self.repo = Repo(self._tmp.name + "/repo", self.env)
        self.repo.git("switch", "-q", "-c", "lane")
        self.repo.change("src/sema/a.cpp", "fix #4100: a\n\n" + WANT)
        self.dir = pathlib.Path(self._tmp.name)

    def tearDown(self):
        self._tmp.cleanup()

    def handback(self, text, name="r44-n45.handback.md"):
        p = self.dir / name
        p.write_text(text)
        return str(p)

    def check(self, *args):
        return run("handback_check.sh", "lane", "--base", "main",
                   "--repo", str(self.repo.root), *args,
                   cwd=self.repo.root, env=self.env)

    def row(self, out, name="verdict-token"):
        m = re.search(r"^(PASS|WARN|FAIL|SKIP)\s+%s\b.*$" % re.escape(name), out, re.M)
        self.assertIsNotNone(m, "no %s row in:\n%s" % (name, out))
        return m.group(0)

    # -- the rule: a DECLARATION fails ------------------------------------

    def test_a_handback_that_declares_a_verdict_fails(self):
        path = self.handback("# lane\n\nAll good.\n\nVERDICT: ACCEPT\n")
        r = self.check("--handback", path)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("FAIL"), row)
        self.assertIn("DECLARES a review verdict", row)
        self.assertIn("VERDICT: ACCEPT", r.stdout)
        self.assertIn("VERDICT: FAIL", r.stdout)

    def test_every_verdict_token_in_the_closed_set_fails(self):
        # The review contract's verdict list (ACCEPT, ACCEPT-W-NOTES,
        # ACCEPT-HOLD, REJECT, NO VERDICT) plus this script's own verdicts
        # (PASS, PASS-WITH-WARNINGS, FAIL).  Nothing else is a verdict.
        for token in ("ACCEPT", "ACCEPT-W-NOTES", "ACCEPT-HOLD", "REJECT",
                      "NO VERDICT", "PASS", "PASS-WITH-WARNINGS", "FAIL"):
            with self.subTest(token=token):
                path = self.handback("# lane\n\nVERDICT: %s\n" % token)
                r = self.check("--handback", path)
                self.assertEqual(r.returncode, 1, token)
                self.assertTrue(self.row(r.stdout).startswith("FAIL"), token)

    def test_a_bare_no_verdict_declaration_fails(self):
        # "NO VERDICT" is the review contract's escape for a review that could
        # not be completed, so a producer handback must not carry it either:
        # a coordinator grepping for that token would catch it spuriously.
        path = self.handback(
            "# lane\n\nNO VERDICT - this is a producer handback: it renders no "
            "review verdict.\n")
        r = self.check("--handback", path)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertTrue(self.row(r.stdout).startswith("FAIL"), r.stdout)
        self.assertIn("NO VERDICT", r.stdout)

    def test_a_declaration_behind_markdown_decoration_fails(self):
        # "1) " is in this list on purpose: the ")" of an ordered list item
        # is a markdown MARKER, not a closing bracket, so the fragment rule
        # must not read it as one.  MEASURED: the first cut of the fragment
        # rule ran on the RAW line, and that shape stopped FAILING -- a
        # declaration that had always failed.
        for text in ("> VERDICT: ACCEPT\n", "- VERDICT: REJECT\n",
                     "1. VERDICT: ACCEPT-HOLD\n", "1) VERDICT: ACCEPT-HOLD\n",
                     "**VERDICT: ACCEPT**\n",
                     "`VERDICT: ACCEPT`\n", "- `VERDICT: ACCEPT`.\n"):
            with self.subTest(text=text):
                path = self.handback("# lane\n\n" + text)
                r = self.check("--handback", path)
                self.assertEqual(r.returncode, 1, text)
                self.assertTrue(self.row(r.stdout).startswith("FAIL"), text)

    def test_the_asterisk_emphasis_family_fails(self):
        # Bold and italic, in the asterisk flavour.  Each shape is its own
        # record: the family's members are separate bypasses when one of them
        # is missed.
        for text in ("**VERDICT: ACCEPT**\n", "*VERDICT: ACCEPT*\n",
                     "***VERDICT: ACCEPT***\n", "**VERDICT: REJECT**\n",
                     "*VERDICT: ACCEPT-HOLD*\n"):
            with self.subTest(text=text):
                path = self.handback("# lane\n\n" + text)
                r = self.check("--handback", path)
                self.assertEqual(r.returncode, 1, text)
                self.assertTrue(self.row(r.stdout).startswith("FAIL"), text)

    def test_the_underscore_emphasis_family_fails(self):
        # Bold and italic, in the UNDERSCORE flavour.  This whole family
        # BYPASSED the row before it was wired and narrowed: the leading "_"
        # was never stripped and the trailing "_" tripped the boundary test,
        # which counts "_" as a word character (rev-n45's note N2).  The
        # row's own comment claimed the bold/italic marks were stripped, so
        # the code and the comment are pinned together here.
        for text in ("__VERDICT: ACCEPT__\n", "_VERDICT: ACCEPT_\n",
                     "___VERDICT: ACCEPT___\n", "____VERDICT: ACCEPT____\n",
                     "VERDICT: ACCEPT__\n", "_VERDICT: ACCEPT\n",
                     "__VERDICT: ACCEPT\n", "__VERDICT: REJECT__\n",
                     "_VERDICT: ACCEPT-W-NOTES_\n"):
            with self.subTest(text=text):
                path = self.handback("# lane\n\n" + text)
                r = self.check("--handback", path)
                self.assertEqual(r.returncode, 1, text)
                self.assertTrue(self.row(r.stdout).startswith("FAIL"), text)

    def test_the_emphasis_family_is_not_a_bypass(self):
        # The bypass is measured over a MATRIX, not one shape: every
        # emphasis wrapper around a declaration must FAIL, and the token's
        # own boundary must still hold ("ACCEPTEDISH" is not "ACCEPT").
        for text in ("__VERDICT: ACCEPT__\n", "_VERDICT: ACCEPT_\n",
                     "___VERDICT: ACCEPT___\n", "**VERDICT: ACCEPT**\n",
                     "*VERDICT: ACCEPT*\n", "***VERDICT: ACCEPT***\n"):
            with self.subTest(text=text):
                path = self.handback("# lane\n\n" + text)
                r = self.check("--handback", path)
                self.assertEqual(r.returncode, 1, text)
                self.assertIn("DECLARES a review verdict", r.stdout)

    def test_the_heading_marker_family_fails(self):
        # "## VERDICT: ACCEPT" is a DECLARATION, and the shape is NATURAL in
        # this repo's producer handbacks: MEASURED, four of this run's
        # handbacks use the "## VERDICT: ..." shape (with PROSE values, so
        # they carry no verdict token -- the shape is a live bypass, not a
        # hypothetical).  rev-n57 §6d ruled the heading marker into #10332:
        # it is the same defect class as the underscore family, a decoration
        # the stripper did not know.
        for text in ("## VERDICT: ACCEPT\n", "### VERDICT: REJECT\n",
                     "###### VERDICT: ACCEPT-HOLD\n",
                     "## `VERDICT: ACCEPT`\n"):
            with self.subTest(text=text):
                path = self.handback("# lane\n\n" + text)
                r = self.check("--handback", path)
                self.assertEqual(r.returncode, 1, text)
                self.assertTrue(self.row(r.stdout).startswith("FAIL"), text)

    def test_the_label_only_emphasis_family_fails(self):
        # "**VERDICT:** ACCEPT" is a declaration whose LABEL is emphasised
        # rather than whose token is: the emphasis sits BETWEEN the colon and
        # the token, which the stripper did not know.  MEASURED: this whole
        # family slipped through before (#10332, rev-n57 §2c).
        for text in ("**VERDICT:** ACCEPT\n", "__VERDICT:__ ACCEPT\n",
                     "*VERDICT:* ACCEPT\n", "**VERDICT:** ACCEPT-W-NOTES\n"):
            with self.subTest(text=text):
                path = self.handback("# lane\n\n" + text)
                r = self.check("--handback", path)
                self.assertEqual(r.returncode, 1, text)
                self.assertTrue(self.row(r.stdout).startswith("FAIL"), text)

    def test_the_underscore_gloss_family_fails(self):
        # The closing mark of "_VERDICT: ACCEPT_" is the same character as
        # the underscore of an identifier, and the row's own comment named
        # that as the root cause of this family's gap ("_BOUND counts _ as a
        # word character"): the boundary test read the closing mark as part
        # of the word.  MEASURED: these shapes slipped through before
        # (#10332, rev-n57 §2c).
        for text in ("_VERDICT: ACCEPT_ (partial fix)\n",
                     "__VERDICT: ACCEPT__ (partial fix)\n",
                     "_VERDICT: ACCEPT_.\n", "_VERDICT: ACCEPT_ \n",
                     "___VERDICT: ACCEPT___.\n", "__VERDICT: ACCEPT__!\n"):
            with self.subTest(text=text):
                path = self.handback("# lane\n\n" + text)
                r = self.check("--handback", path)
                self.assertEqual(r.returncode, 1, text)
                self.assertTrue(self.row(r.stdout).startswith("FAIL"), text)

    def test_emphasis_around_a_code_span_fails(self):
        # A code span that declares a verdict still declares it when the
        # emphasis wraps the SPAN rather than the token.  MEASURED: this
        # shape slipped through before (#10332, rev-n57 §2c).
        for text in ("_`VERDICT: ACCEPT`_\n", "`VERDICT: ACCEPT`_\n"):
            with self.subTest(text=text):
                path = self.handback("# lane\n\n" + text)
                r = self.check("--handback", path)
                self.assertEqual(r.returncode, 1, text)
                self.assertTrue(self.row(r.stdout).startswith("FAIL"), text)

    def test_an_underscore_in_an_identifier_is_still_not_a_verdict(self):
        # The other side of the underscore rule: the token's own boundary
        # must still hold, so "ACCEPT_foo" does not declare ACCEPT and the
        # underscore fix does not become a licence to end a word anywhere.
        for text in ("VERDICT: ACCEPTEDISH\n", "VERDICT: ACCEPT_foo\n",
                     "VERDICT: ACCEPT__foo\n"):
            with self.subTest(text=text):
                path = self.handback("# lane\n\n" + text)
                r = self.check("--handback", path)
                self.assertEqual(r.returncode, 0, text)
                self.assertTrue(self.row(r.stdout).startswith("PASS"), text)

    # -- the false positives that must NOT fire --------------------------

    def test_a_block_quoted_quotation_of_the_contract_passes(self):
        # A lane that is EDITING docs/ops/review-contract.md quotes its
        # verdict bullet verbatim, and a block quote is someone else's text:
        # the row must not read it as the producer's own verdict.  MEASURED:
        # two of this run's producer handbacks (r44-n27, r44-n40) did exactly
        # this (rev-n45's note N3).
        path = self.handback(
            "# lane\n\n"
            "and, in `## Verdict`, a fifth verdict:\n\n"
            "> - **NO VERDICT**: the review could not be completed - a required "
            "check could not be run (check 12's ratchet sweep, with no compiler; "
            "the reason is in the report).\n")
        r = self.check("--handback", path)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue(self.row(r.stdout).startswith("PASS"), r.stdout)

    def test_a_block_quote_that_is_only_a_verdict_fails(self):
        # The narrow boundary of the block-quote rule: a quote that IS the
        # verdict and nothing else still DECLARES it.  Without this row the
        # narrowing would be a bypass of its own.  The gloss may nest one
        # level of parentheses: the first cut of the quote test used a
        # non-nesting gloss, and that shape stopped FAILING.
        for text in ("> VERDICT: ACCEPT\n", "> `VERDICT: ACCEPT`\n",
                     "> - VERDICT: REJECT\n",
                     "> VERDICT: ACCEPT (see the contract (v0.131))\n",
                     "> VERDICT: ACCEPT (a partial fix).\n",
                     "> NO VERDICT.\n"):
            with self.subTest(text=text):
                path = self.handback("# lane\n\n" + text)
                r = self.check("--handback", path)
                self.assertEqual(r.returncode, 1, text)
                self.assertTrue(self.row(r.stdout).startswith("FAIL"), text)

    def test_a_mention_that_wraps_onto_a_line_start_passes(self):
        # Prose that merely MENTIONS a verdict and wraps so that the token
        # lands at the start of a line is still a mention: the line closes
        # the parenthesis the PREVIOUS line opened, so it is a fragment of
        # that sentence, not a declaration.  MEASURED: one of this run's
        # producer handbacks (r44-m79) read exactly this way.
        path = self.handback(
            "# lane\n\n"
            "The non-author review (`/var/tmp/bezel-scratch/reviews/rev-m79.md`,\n"
            "VERDICT: REJECT) found an **over-rejection**: the first attempt of "
            "this commit\n"
            "answered \"no\" whenever the guarantee walk met a declaration.\n")
        r = self.check("--handback", path)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue(self.row(r.stdout).startswith("PASS"), r.stdout)

    def test_a_line_that_closes_an_unopened_bracket_passes(self):
        # The FRAGMENT rule, stated on its own: a line that closes a bracket
        # it did not open continues an earlier line's bracketed span.
        path = self.handback(
            "# lane\n\n"
            "The review (see the report,\n"
            "VERDICT: ACCEPT) concluded that the fix is sound.\n")
        r = self.check("--handback", path)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue(self.row(r.stdout).startswith("PASS"), r.stdout)

    def test_a_parenthetical_gloss_may_span_lines(self):
        # The other side of the fragment rule: an extra OPENER is not a
        # fragment.  A producer that pastes its own check output writes a
        # parenthetical gloss that runs over the line break, and that must
        # still FAIL.
        path = self.handback(
            "# lane\n\n"
            "  **VERDICT: PASS** (every row PASS: branch, reported-sha, base, "
            "commits, trailers,\n"
            "author, files, scripts, needles, named-tests, reverts.\n")
        r = self.check("--handback", path)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertTrue(self.row(r.stdout).startswith("FAIL"), r.stdout)

    def test_prose_that_mentions_a_verdict_passes(self):
        # A handback that QUOTES the token list is a mention, not a
        # declaration: a check that flags honest prose gets disabled, which is
        # worse than the gap.
        path = self.handback(
            "# lane\n\n"
            "- The contract's verdict list is `VERDICT: ACCEPT`, "
            "`VERDICT: ACCEPT-W-NOTES`,\n"
            "  `VERDICT: REJECT`, `VERDICT: NO VERDICT` and `VERDICT: PASS`.\n"
            "- rev-n29 accepted the row; nothing here renders a verdict.\n"
            "- A longer word that starts with a token is not one: "
            "VERDICT: ACCEPTEDISH\n"
            "- The prose mentions VERDICT: ACCEPT mid-line too.\n")
        r = self.check("--handback", path)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue(self.row(r.stdout).startswith("PASS"), r.stdout)

    def test_a_review_report_is_not_judged(self):
        # A review report is REQUIRED to end in a verdict line, so the row
        # refuses to judge a path that is not named like a producer handback.
        path = self.handback("# review\n\nVERDICT: ACCEPT\n", name="rev-n45.md")
        r = self.check("--handback", path)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("WARN"), row)
        self.assertIn("not named like a producer handback", row)

    def test_no_handback_given_skips_the_row(self):
        r = self.check()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertTrue(self.row(r.stdout).startswith("SKIP"), r.stdout)

    def test_a_missing_handback_file_warns(self):
        r = self.check("--handback", str(self.dir / "nope.handback.md"))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        row = self.row(r.stdout)
        self.assertTrue(row.startswith("WARN"), row)
        self.assertIn("not there", row)


class HandbackVerdictTokenWiringTest(unittest.TestCase):
    """The `verdict-token` row is only as good as its INVOCATION.

    rev-n45's note N1: no documented call site passed `--handback`, and none
    of the run's 49 recorded `handback_check.sh` command lines passed it
    either -- so on the documented command the row printed SKIP and caught
    none of the three R44 producer handbacks that ended with a verdict line.
    A row that never runs fixes nothing, so these rows pin the DOCUMENTED
    invocation: without `--handback` the row SKIPs (pinned by
    `test_no_handback_given_skips_the_row`), and with it the row runs.

    The docs are checked as CODE SPANS, because a markdown code span may
    wrap over a line break -- the peer contract's invocation does.
    """

    DOCS = (
        "docs/ops/coordinator-runbook.md",
        "docs/ops/peer-contract.md",
        "docs/ops/triggers.md",
    )

    def test_every_documented_invocation_passes_the_handback(self):
        for doc in self.DOCS:
            with self.subTest(doc=doc):
                text = (SCRIPTS.parent / doc).read_text()
                spans = [s for s in re.findall(r"`([^`]*)`", text, re.S)
                         if "scripts/handback_check.sh" in s]
                self.assertTrue(spans, "%s documents no handback_check.sh command" % doc)
                for span in spans:
                    self.assertIn("--handback", span,
                                  "%s: the documented invocation omits --handback: %s"
                                  % (doc, span))

    def test_the_scripts_own_usage_names_the_handback(self):
        text = (SCRIPTS / "handback_check.sh").read_text()
        self.assertIn("[--handback PATH]", text)
        self.assertIn("--handback", text)


if __name__ == "__main__":
    unittest.main()
