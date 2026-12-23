"""fix #11134 — scripts/agent_check.sh counted a NESTED test run's summary
line as if it were the outer run's, so a cut-short run could pass unnoticed.

THE DEFECT (issue #11134).  `run_sharded()` in scripts/agent_check.sh merged
the shard logs by summing EVERY line that matches
"^[0-9]+ passed, [0-9]+ failed", and the caller's CUT SHORT guard read the
resulting count and compared it with the number of rows the enumeration said
would run.  A test that runs the test binary again as a CHILD puts the
child's own summary into the SAME log —
tests/support/scratch_dir_reap_test.cpp:54 `execl`s /proc/self/exe WITHOUT
redirecting stdout, and it starts TWO such children — so the merged count
included the child's rows a second time.

MEASURED on the pre-fix bytes (the merge awk extracted VERBATIM out of
scripts/agent_check.sh at HEAD before this fix, fed a synthetic shard log):

    276 passed, 0 failed, 274 total

i.e. more rows passed than the binary has tests — the issue's own quote.  And
with the outer binary dead and two child summaries left in the log, the CUT
SHORT guard compared 2 against the 2 rows the enumeration promised and did
NOT fire: the cut-short run passed unnoticed.

THE FIX.  ONE rule, ONE place (`run_counts` in scripts/agent_check.sh): the
count comes from the OUTER binary's OWN summary line — the LAST summary line
of the run's log, because the outer binary prints its summary last, after
every test and after every child it waited for — and NEVER from every summary
line the log carries.  A run whose summary is MISSING, or whose counts do
not add up (the rows that ran plus the rows that were filtered cannot exceed
the number of tests the binary has), is a FAILURE with a loud diagnostic; a
count that does not match the enumeration is a FAILURE too; and a filter that
matches ZERO tests stays a failure.

THE PIN.  The rows below drive the REAL scripts/agent_check.sh in a fake repo
whose test binaries are FAKE — they answer BEZEL_TEST_ENUMERATE, emulate the
harness's shard split, and print the harness's summary line (including a
NESTED child's) — the same technique scripts/gate/tests/test_shared_build.py
uses: no cmake, no clang, no bezelc, no compiler build.

THE ROWS.  Five are the new checks and are RED on the pre-fix bytes: the
nested summary, the missing summary, the truncated log, the two binaries, and
counts that do not add up.  Four are CONTROLS — they are green (or red) on the
pre-fix bytes too, and they pin that the fix does not change a normal run: the
unsharded path, the normal pass, the normal failure, and the zero-match
filter.

Stdlib only — runs inside the #3415 gate-selftest phase
(`python3 -m unittest discover -s scripts/gate/tests`).
"""

import os
import pathlib
import shutil
import stat
import subprocess
import unittest
import uuid

HERE = pathlib.Path(__file__).resolve().parent
SCRIPTS = HERE.parent.parent
WORKTREE = SCRIPTS.parent
AGENT_CHECK_SH = SCRIPTS / "agent_check.sh"
SHARED_BUILD_SH = SCRIPTS / "shared_build.sh"
SCRATCH = WORKTREE / "scratch" / "test_agent_check_summary"

# The fake builder shared_build.sh runs instead of a real build
# (BEZEL_SHARED_BUILD_TEST_BUILDER).  It publishes TWO fake test binaries.
#
# Each fake binary answers BEZEL_TEST_ENUMERATE with the rows the filter
# matches (the enumeration ignores the shard, exactly as the real harness
# does when the shard count is 1), and otherwise emulates the harness: the
# round-robin shard split, one "[ OK ]" row per row of its slice, and the
# summary line "N passed, M failed[, K filtered], T total".
#
# The modes:
#   normal      rows + its own summary.
#   nested      rows + a NESTED child's summary + its own summary.  The
#               child's summary is what #11134 is about: it lands in the same
#               log and must not be counted as the outer run's rows.
#   nosummary   rows and NO summary at all: the outer binary's summary is
#               MISSING and the run must fail loudly.
#   truncnested rows + TWO nested children's summaries and NO summary of its
#               own: the outer binary died, and the children's summaries are
#               all that is left.  The pre-fix merge counted the children's
#               rows and the cut-short run passed unnoticed.
#   fail        one row FAILS, and the binary exits 1.
#   failzero    one row FAILS, the summary says so, and the binary exits 0:
#               the shape a LOST exit code produces.
#   enumfail    the ENUMERATION exits 3 (a missing shared library): the
#               binary's rows can neither be counted nor run.
#   hang        the binary never returns: the shard TIMES OUT.
#   bogus       the summary claims MORE rows than the binary has: the shape
#               #11134 quotes ("276 passed, 0 failed, 274 total"). The counts
#               do not add up, so the run must fail loudly.
FAKE_BUILDER = r'''
set -e
: "${SB_BUILD:?}"
mkdir -p "$SB_BUILD/tests"
cat > "$SB_BUILD/bezelc" <<EOF
#!/usr/bin/env bash
echo "FAKE-BEZELC \$0 \$*" >> "\${FAKE_BEZELC_LOG:-/dev/null}"
out=""; while [ \$# -gt 0 ]; do [ "\$1" = -o ] && out="\$2"; shift; done
[ -z "\$out" ] || : > "\$out"
EOF
chmod +x "$SB_BUILD/bezelc"
emit() {   # $1 = binary name, $2 = its rows, $3 = its registry size, $4 = mode
  cat > "$SB_BUILD/tests/$1" <<EOF
#!/usr/bin/env bash
# A FAKE test binary (scripts/gate/tests/test_agent_check_summary.py).
# baked path, as build_paths.cpp embeds it: $SB_BUILD/bezelc
MODE="$4"
TESTS="$2"
TOTAL="$3"
FILT="\${BEZEL_TEST_FILTER:-}"
if [ -n "\${BEZEL_TEST_ENUMERATE:-}" ]; then
  if [ "\$MODE" = enumfail ] && [ -n "\${FAKE_ENUM_FAIL:-}" ]; then
    echo "error while loading shared libraries: libfake.so: cannot open shared object file" >&2
    exit 3
  fi
  for t in \$TESTS; do
    case "\$t" in *"\$FILT"*) echo "fake_suite.\$t" ;; esac
  done
  exit 0
fi
case "\$MODE" in
  hang) exec sleep 600 ;;
esac
shardc="\${BEZEL_SHARD_COUNT:-1}"
shardi="\${BEZEL_SHARD_INDEX:-0}"
all=0; mine=0; idx=0; failed=0
for t in \$TESTS; do
  case "\$t" in *"\$FILT"*) ;; *) continue ;; esac
  all=\$((all+1))
  if [ \$((idx % shardc)) -eq "\$shardi" ]; then
    echo "[ RUN      ] fake_suite.\$t"
    if { [ "\$MODE" = fail ] || [ "\$MODE" = failzero ]; } && [ \$failed -eq 0 ]; then
      echo "[  FAILED  ] fake_suite.\$t"
      failed=1
    else
      echo "[       OK ] fake_suite.\$t"
    fi
    mine=\$((mine+1))
  fi
  idx=\$((idx+1))
done
child="1 passed, 0 failed, \$((TOTAL-1)) filtered, \$TOTAL total"
case "\$MODE" in
  nested)      echo "\$child" ;;
  truncnested) echo "\$child"; echo "\$child"; exit 0 ;;
  nosummary)   exit 0 ;;
  bogus)       printf '\n%s passed, 0 failed, %s total\n' \$((TOTAL+2)) "\$TOTAL"; exit 0 ;;
esac
k=\$((TOTAL-all))
passed=\$mine
[ \$failed -eq 0 ] || passed=\$((mine-1))
printf '\n%s passed, %s failed' "\$passed" "\$failed"
[ "\$k" -gt 0 ] && printf ', %s filtered' "\$k"
printf ', %s total\n' "\$TOTAL"
# The failzero mode: a row FAILS, the summary says so, and the process still
# exits 0 -- the shape a LOST exit code produces.
case "\$MODE" in
  failzero) exit 0 ;;
esac
[ \$failed -eq 0 ] || exit 1
exit 0
EOF
  chmod +x "$SB_BUILD/tests/$1"
}
emit bezel_tests_fakea "${FAKE_TESTS_A:-fakea_one fakea_two fakea_three fakea_four}" "${FAKE_TOTAL_A:-4}" "${FAKE_MODE_A:-normal}"
emit bezel_tests_fakeb "${FAKE_TESTS_B:-fakeb_one fakeb_two fakeb_three}" "${FAKE_TOTAL_B:-3}" "${FAKE_MODE_B:-normal}"
printf 'fakea\t%s\t4\n' "$SB_BUILD/tests/bezel_tests_fakea" > "$SB_BUILD/tests/test_binaries.txt"
printf 'fakeb\t%s\t3\n' "$SB_BUILD/tests/bezel_tests_fakeb" >> "$SB_BUILD/tests/test_binaries.txt"
'''

STUB_DEV_HEAVY = r'''#!/usr/bin/env bash
kind="$1"; shift
echo "$kind $*" >> "${FAKE_DH_LOG:?}"
if [ "$kind" = build ]; then echo "stub dev_heavy: refusing a real build" >&2; exit 1; fi
exec "$@"
'''

GIT_ENV = {"GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.invalid",
           "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@example.invalid",
           "GIT_CONFIG_NOSYSTEM": "1"}


def _force_rmtree(p):
    def onerr(func, path, _exc):
        os.chmod(os.path.dirname(path), stat.S_IRWXU)
        os.chmod(path, stat.S_IRWXU)
    if p.exists():
        shutil.rmtree(p, onerror=onerr)


class AgentCheckSummaryTest(unittest.TestCase):
    """The counting rules of scripts/agent_check.sh."""

    def setUp(self):
        self.base = SCRATCH / uuid.uuid4().hex[:10]
        self.repo = self.base / "repo"
        self.root = self.base / "shared"
        self.logs = self.base / "logs"
        for d in (self.repo, self.logs):
            d.mkdir(parents=True)
        self.addCleanup(_force_rmtree, self.base)
        self.env = dict(os.environ)
        for k in list(self.env):
            if k.startswith(("BEZEL_", "GIT_")) or k in ("JOBS",):
                del self.env[k]
        self.env.update(GIT_ENV)
        self.env.update({
            "BEZEL_SHARED_BUILD_ROOT": str(self.root),
            "BEZEL_SHARED_BUILD_TEST_BUILDER": FAKE_BUILDER,
            "BEZEL_SHARED_BUILD_MIN_TOKENS": "0",
            "BEZEL_AGENT_SCRATCH": str(self.base / "agent"),
            "BEZEL_RESULTS_CACHE": "0",
            "FAKE_DH_LOG": str(self.logs / "dev_heavy.log"),
            "FAKE_BEZELC_LOG": str(self.logs / "bezelc.log"),
            # Two shards, so the SHARDED path (run_sharded) is the one under
            # test; a filter of one row would take the unsharded path.
            "AGENT_CHECK_JOBS": "2",
        })
        self.git("init", "-q", "-b", "main")
        (self.repo / "src").mkdir()
        (self.repo / "tests").mkdir()
        (self.repo / "docs").mkdir()
        (self.repo / "src" / "a.cpp").write_text("int a;\n")
        (self.repo / "tests" / "t.cpp").write_text("int t;\n")
        (self.repo / "docs" / "d.md").write_text("doc\n")
        (self.repo / "CMakeLists.txt").write_text("# fake\n")
        (self.repo / ".gitignore").write_text("build/\nscratch/\n")
        self.git("add", "src", "tests", "docs", "CMakeLists.txt", ".gitignore")
        self.git("commit", "-q", "-m", "c1")
        # The scripts under test, plus a stub dev_heavy.sh.  Left untracked
        # (scripts/ is not part of the tree key).
        sd = self.repo / "scripts"
        sd.mkdir()
        for src in (AGENT_CHECK_SH, SHARED_BUILD_SH,
                    SCRIPTS / "cmake_configure.sh", SCRIPTS / "fresh_bezelc.sh"):
            shutil.copy2(src, sd / src.name)
        (sd / "dev_heavy.sh").write_text(STUB_DEV_HEAVY)
        (sd / "dev_heavy.sh").chmod(0o755)

    # --- helpers -----------------------------------------------------------
    def git(self, *args):
        r = subprocess.run(["git", "-C", str(self.repo), *args], env=self.env,
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, "git %s failed: %s" % (args, r.stderr))
        return r.stdout.strip()

    def publish(self, mode_a="normal", mode_b="normal"):
        """Publish a shared build whose two fake binaries have these modes."""
        self.env["FAKE_MODE_A"] = mode_a
        self.env["FAKE_MODE_B"] = mode_b
        r = subprocess.run(["bash", str(self.repo / "scripts" / "shared_build.sh"),
                            "ensure", "HEAD"], cwd=self.repo, env=self.env,
                           capture_output=True, text=True, timeout=120)
        self.assertEqual(r.returncode, 0, "shared_build ensure failed: %s%s"
                         % (r.stdout, r.stderr))
        return pathlib.Path(r.stdout.strip().splitlines()[-1])

    def ac(self, *args, timeout=120):
        return subprocess.run(["bash", str(self.repo / "scripts" / "agent_check.sh"), *args],
                              cwd=self.repo, env=self.env, capture_output=True,
                              text=True, timeout=timeout)

    # --- the four NEW checks (red on the pre-fix bytes) --------------------
    def test_nested_summary_counts_only_the_outer_binary(self):
        """The child's summary is in the log; it must not be counted."""
        self.publish(mode_a="nested")
        r = self.ac("--use-shared", "HEAD", "fakea")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        # fakea holds 4 rows; the outer binary's own summary says 4, and the
        # nested child's "1 passed" must NOT be added to it.
        self.assertIn("4 passed, 0 failed, 4 total", r.stdout,
                      "the nested child's summary was counted as the outer run's:\n%s"
                      % r.stdout)
        self.assertNotIn("5 passed", r.stdout, r.stdout)
        self.assertIn("green (4 passed across 1 binaries)", r.stdout, r.stdout)

    def test_missing_summary_fails_loudly(self):
        """A run whose summary is missing is a failure, and says so."""
        self.publish(mode_b="nosummary")
        r = self.ac("--use-shared", "HEAD", "fakeb")
        self.assertNotEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("printed NO summary line", r.stdout + r.stderr,
                      "a missing summary must be loud:\n%s%s" % (r.stdout, r.stderr))
        self.assertIn("some filters FAILED", r.stdout, r.stdout)

    def test_truncated_log_is_a_failure(self):
        """The outer binary died; the children's summaries are all that is left.

        Pre-fix, the merge summed the children's rows, the count matched the
        enumeration, and the cut-short run was reported GREEN.
        """
        self.publish(mode_b="truncnested")
        r = self.ac("--use-shared", "HEAD", "fakeb")
        self.assertNotEqual(r.returncode, 0,
                            "a cut-short run must never be green:\n%s%s"
                            % (r.stdout, r.stderr))
        self.assertIn("CUT SHORT", r.stdout + r.stderr, r.stdout + r.stderr)

    def test_two_binaries_are_each_counted_on_their_own(self):
        """A filter that spans two binaries: each count is its own."""
        self.publish(mode_a="nested", mode_b="nested")
        r = self.ac("--use-shared", "HEAD", "fake")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("4 passed, 0 failed, 4 total", r.stdout, r.stdout)
        self.assertIn("3 passed, 0 failed, 3 total", r.stdout, r.stdout)
        self.assertIn("green (7 passed across 2 binaries)", r.stdout, r.stdout)

    def test_counts_that_do_not_add_up_are_a_failure(self):
        """The shape #11134 quotes: more rows passed than the binary has."""
        self.publish(mode_a="bogus")
        r = self.ac("--use-shared", "HEAD", "fakea")
        self.assertNotEqual(r.returncode, 0,
                            "counts that do not add up must never be green:\n%s%s"
                            % (r.stdout, r.stderr))
        self.assertIn("does not add up", r.stdout + r.stderr, r.stdout + r.stderr)

    # --- the follow-up rows (rv-minimax-A findings A, B and C) ------------
    def test_a_hanging_shard_is_reported_as_a_timeout(self):
        """FINDING A: a hang must be reported as a TIMEOUT, not as a crash.

        The sharded path ran `run_counts ... || rc=1`, and a shard that timed
        out has NO summary line, so run_counts failed and the 124 was
        OVERWRITTEN by a 1: the run stayed red, but it was reported as a
        crash/abort and the "timed out after Ns (exit 124)" line was lost.
        """
        self.env["BEZEL_GTEST_TIMEOUT"] = "5"
        self.publish(mode_a="hang")
        r = self.ac("--use-shared", "HEAD", "fakea", timeout=180)
        self.assertNotEqual(r.returncode, 0,
                            "a hang must never be green:\n%s%s" % (r.stdout, r.stderr))
        self.assertIn("timed out after 5s (exit 124)", r.stdout + r.stderr,
                      "the timeout verdict was lost:\n%s%s" % (r.stdout, r.stderr))

    def test_a_failed_enumeration_is_a_failure(self):
        """FINDING B: a binary that cannot be enumerated is NOT a 0-match.

        `binaries_matching` read the enumeration through `| grep -c .`, so the
        enumeration's exit status was grep's and the failure vanished: the
        binary was dropped, and the filter was GREEN because the OTHER binary
        matched -- while the rows of the binary that could not be enumerated
        were never run and never counted.
        """
        self.publish(mode_a="enumfail")
        # The enumeration fails only NOW: the publish step verifies the
        # binaries by enumerating them, so the failure is switched on after
        # the build was published.
        self.env["FAKE_ENUM_FAIL"] = "1"
        r = self.ac("--use-shared", "HEAD", "fake")
        self.assertNotEqual(r.returncode, 0,
                            "a failed enumeration must never be green:\n%s%s"
                            % (r.stdout, r.stderr))
        self.assertIn("ENUMERATION FAILED", r.stdout + r.stderr,
                      "the failed enumeration must be loud:\n%s%s"
                      % (r.stdout, r.stderr))
        self.assertIn("had failures", r.stdout, r.stdout)

    def test_a_summary_with_failed_rows_is_a_failure_with_exit_zero(self):
        """FINDING C: the summary outranks the exit code.

        A summary that reports FAILED rows is a failure even when the process
        exits 0: the exit code can be lost (a wrapper, a pipe, a shim), and
        then a red run is reported green.
        """
        self.publish(mode_a="failzero")
        r = self.ac("--use-shared", "HEAD", "fakea")
        self.assertNotEqual(r.returncode, 0,
                            "a summary with failed rows must never be green:\n%s%s"
                            % (r.stdout, r.stderr))
        self.assertIn("2 passed, 2 failed, 4 total", r.stdout,
                      "the summary must still count the failed rows:\n%s" % r.stdout)
        self.assertNotIn("CUT SHORT", r.stdout, r.stdout)

    # --- the CONTROLS (the same verdict before and after the fix) -----------
    def test_nested_summary_in_the_unsharded_path(self):
        """CONTROL: the single-process path counts the outer binary too."""
        self.env["AGENT_CHECK_JOBS"] = "1"
        self.publish(mode_a="nested")
        r = self.ac("--use-shared", "HEAD", "fakea")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("4 passed, 0 failed, 4 total", r.stdout, r.stdout)
        self.assertNotIn("5 passed", r.stdout, r.stdout)

    def test_normal_pass_is_green(self):
        """CONTROL: an ordinary run is green and reports its own count."""
        self.publish()
        r = self.ac("--use-shared", "HEAD", "fakea")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("4 passed, 0 failed, 4 total", r.stdout, r.stdout)
        self.assertIn("green (4 passed across 1 binaries)", r.stdout, r.stdout)
        self.assertIn("ALL requested filters green", r.stdout, r.stdout)

    def test_normal_failure_is_red(self):
        """CONTROL: a failing row is still a failure, and is named."""
        self.publish(mode_a="fail")
        r = self.ac("--use-shared", "HEAD", "fakea")
        self.assertNotEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("[  FAILED  ] fake_suite.fakea_", r.stdout, r.stdout)
        # The summary must count the FAILED rows too: 2 passed, 2 failed, and
        # all 4 rows -- a failed row is not a missing row.
        self.assertIn("2 passed, 2 failed, 4 total", r.stdout, r.stdout)
        self.assertNotIn("CUT SHORT", r.stdout, r.stdout)
        self.assertIn("some filters FAILED", r.stdout, r.stdout)

    def test_a_filter_that_matches_no_test_is_a_failure(self):
        """CONTROL: a filter matching ZERO tests stays a failure."""
        self.publish()
        r = self.ac("--use-shared", "HEAD", "no_such_row_anywhere")
        self.assertNotEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("matched 0 tests", r.stdout + r.stderr, r.stdout + r.stderr)
        self.assertIn("some filters FAILED", r.stdout, r.stdout)


if __name__ == "__main__":
    unittest.main()
