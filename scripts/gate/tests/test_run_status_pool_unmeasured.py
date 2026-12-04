"""#10310 -- a pool that could NOT be measured must not read OK.

THE DEFECT. `scripts/run_status.sh`'s `pool` row raised its ACTION only when
`scripts/live_lanes.py` exited 3 -- "the ledger DISAGREES with the measured
agents", a verdict on two things that were BOTH read. Every other non-zero
status -- the tool's own 70, "the measurement could not be completed" -- left
the row `OK` with NO ACTION line at all:

    pool       OK    7 live lane(s) of 7, measured (claude 0, opencode 7) | ledger UNREADABLE: .../unreadable.tsv (permission denied)

A pool that was NEVER reconciled reads exactly like a pool that is fine, and
the ACTION lines are what the coordinator's heartbeat reads.

THE FIX. A non-zero status that is not 3 is a FAILURE TO MEASURE, not a
verdict: the row FLAGS and raises ONE action that says what is wrong, what
the number above it is, and what to do. It is never reported as a
disagreement (exit 3's meaning) and never as an empty pool (a drained pool is
legitimate -- it is what a gate wants).

THE SELF-TEST needs no network, no live opencode server, no real ledger and no
change to the tool under test. The failing measurements are driven through a
FAKE `python3` on PATH -- the same trick `test_ledger_unknown_figure.py` uses
for the staging row's failed analysis -- which reproduces the three shapes
`scripts/live_lanes.py` can fail in and defers every other call to the real
interpreter. The healthy row and the disagreeing row are driven by the REAL
tool over a synthetic `/proc` and a synthetic ledger, so they are twins of the
base: they must keep reading exactly as they read before the fix.
"""
import os
import stat
import sys
import tempfile
import unittest

from orch_tools_support import git_env, run

# A `python3` that reproduces the shapes `scripts/live_lanes.py` fails in, and
# defers every other call to the real interpreter:
#
#   no_measurement     exit 70, nothing on stdout (the tool's own exit 70:
#                      "cannot read the process table")
#   unreadable_ledger  exit 70 with the tool's summary line, whose trailing
#                      clause names the failed read (`ledger UNREADABLE: ...`)
#   died               exit 1 with a traceback (an unexpected failure)
FAKE_PYTHON = """#!/bin/sh
for a in "$@"; do
  case "$a" in
    *live_lanes.py)
      case "$BEZEL_TEST_LIVE_LANES" in
        no_measurement)
          echo "live_lanes: cannot read the process table at /proc" >&2
          exit 70 ;;
        unreadable_ledger)
          echo "live_lanes: the claims ledger $BEZEL_TEST_CLAIMS CANNOT BE READ (permission denied) -- the reconciliation was NOT performed" >&2
          echo "measured 1 live (claude 0, opencode 1) | ledger UNREADABLE: $BEZEL_TEST_CLAIMS (permission denied)"
          exit 70 ;;
        died)
          echo "Traceback (most recent call last):" >&2
          echo "UnicodeDecodeError: 'utf-8' codec can't decode byte 0xff in position 0: invalid start byte" >&2
          exit 1 ;;
      esac
      ;;
  esac
done
exec %s "$@"
"""

LEDGER_HEADER = "issue\tlane\tbranch\tworktree\thot\tstart\tstatus\n"


class PoolUnmeasuredTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="pool-unmeasured-")
        self.d = self._tmp.name
        os.makedirs(os.path.join(self.d, "scratch", "gate-cycle"))
        os.makedirs(os.path.join(self.d, "fast"))
        for s in ("aot-bincache", "aot-harness"):
            os.symlink(os.path.join(self.d, "fast", s),
                       os.path.join(self.d, "scratch", s))
        with open(os.path.join(self.d, "meminfo"), "w") as f:
            f.write("MemTotal: 33554432 kB\nMemAvailable: 20971520 kB\n")
        self.env = git_env(self.d)
        self.env.update({
            "BEZEL_SCRATCH": os.path.join(self.d, "scratch"),
            "BEZEL_GATE_PIDFILE": os.path.join(self.d, "scratch", "gate.pid"),
            "BEZEL_GATE_DONEFILE": os.path.join(self.d, "scratch", "gate.done"),
            "BEZEL_AOT_FAST_ROOT": os.path.join(self.d, "fast"),
            "BEZEL_MEMINFO": os.path.join(self.d, "meminfo"),
            # The `agents` probe is NOT skipped: the pool measurement is the
            # row under test. The machine-wide probes are.
            "BEZEL_STATUS_SKIP": "jobserver builders lanes stale",
        })
        # The synthetic ledger: ONE live lane, in a file the operator CAN read
        # (the failure under test is the MEASUREMENT, not the file).
        self.claims = os.path.join(self.d, "claims.tsv")
        self.write_ledger("ses_LIVE")
        # The fake interpreter.
        self.fakebin = os.path.join(self.d, "bin")
        os.makedirs(self.fakebin)
        p = os.path.join(self.fakebin, "python3")
        with open(p, "w") as f:
            f.write(FAKE_PYTHON % sys.executable)
        os.chmod(p, os.stat(p).st_mode | stat.S_IEXEC | stat.S_IXGRP | stat.S_IXOTH)

    def tearDown(self):
        self._tmp.cleanup()

    # ---- fixtures -----------------------------------------------------
    def write_ledger(self, session_id):
        with open(self.claims, "w") as f:
            f.write(LEDGER_HEADER +
                    "#10310\tlaneA\tb1\t/w/a\tf\tt\tlive:producing:%s\n" % session_id)

    def fake_proc(self, session_id="ses_LIVE"):
        """A synthetic process table: ONE `opencode run` agent."""
        proc = os.path.join(self.d, "proc")
        os.makedirs(os.path.join(proc, "40"), exist_ok=True)
        with open(os.path.join(proc, "40", "cmdline"), "wb") as f:
            f.write(b"opencode\0run\0--session\0" + session_id.encode() + b"\0")
        with open(os.path.join(proc, "40", "stat"), "w") as f:
            f.write("40 (opencode) " + " ".join(["S"] + ["0"] * 30) + "\n")
        os.makedirs(os.path.join(self.d, "claude", "sessions"), exist_ok=True)
        self.env["BEZEL_PROC_ROOT"] = proc
        self.env["BEZEL_CLAUDE_HOME"] = os.path.join(self.d, "claude")

    def status(self, mode=None, **extra):
        env = dict(self.env)
        if mode is not None:
            env["PATH"] = self.fakebin + os.pathsep + env["PATH"]
            env["BEZEL_TEST_LIVE_LANES"] = mode
            env["BEZEL_TEST_CLAIMS"] = self.claims
        env.update(extra)
        r = run("run_status.sh", "--claims", self.claims, "--pool", "1",
                cwd=self.d, env=env)
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout

    def row(self, out, name):
        for ln in out.splitlines():
            if ln.split()[:1] == [name]:
                return ln
        self.fail("no %s row in:\n%s" % (name, out))

    # ---- the defect ---------------------------------------------------
    def test_a_measurement_that_could_not_be_completed_flags_the_row(self):
        out = self.status(mode="no_measurement")
        pool = self.row(out, "pool")
        self.assertIn("FLAG", pool)
        self.assertIn("NOT MEASURED", pool)
        self.assertIn("ACTION: pool:", out)
        self.assertIn("could NOT be measured", out)
        # The reason is named, not swallowed: the tool said why on stderr.
        self.assertIn("cannot read the process table", out)
        # It is NOT a disagreement verdict (that is exit 3's meaning, a
        # verdict on two things that were BOTH read), and it is NOT an empty
        # pool (a drained pool is legitimate -- it is what a gate wants).
        self.assertNotIn("the ledger disagrees", out)
        self.assertNotIn("the pool is drained", out)
        self.assertNotIn("refill a slot", out)

    def test_a_ledger_that_could_not_be_read_flags_the_row(self):
        out = self.status(mode="unreadable_ledger")
        pool = self.row(out, "pool")
        self.assertIn("FLAG", pool)
        # The tool's summary line still carries its own clause: the failed
        # read is named in the row, not dropped.
        self.assertIn("ledger UNREADABLE:", pool)
        self.assertIn("permission denied", pool)
        self.assertIn("NOT RECONCILED", pool)
        self.assertIn("ACTION: pool:", out)
        self.assertIn("the pool was NOT reconciled", out)
        self.assertNotIn("the ledger disagrees", out)
        self.assertNotIn("the pool is drained", out)

    def test_an_unexpected_failure_flags_the_row_too(self):
        # The row must not act only on the tool's own exit 70: any status
        # that is neither 0 nor 3 means the verdict was never reached.
        out = self.status(mode="died")
        pool = self.row(out, "pool")
        self.assertIn("FLAG", pool)
        self.assertIn("ACTION: pool:", out)
        self.assertIn("exited 1", out)
        self.assertIn("UnicodeDecodeError", out)

    # ---- the twins: the rows that must NOT change ---------------------
    def test_the_healthy_row_is_unchanged(self):
        self.fake_proc()
        out = self.status()
        pool = self.row(out, "pool")
        self.assertIn(" OK ", pool)
        self.assertIn("1 live lane(s) of 1, measured (claude 0, opencode 1)", pool)
        self.assertIn("| ledger 1 lane(s): phantom 0, unrecorded 0, no-id 0", pool)
        self.assertNotIn("ACTION: pool", out)

    def test_a_disagreement_still_raises_its_own_action(self):
        self.fake_proc()
        # A ledger row naming an agent that is not running -> PHANTOM -> the
        # tool's exit 3.
        self.write_ledger("ses_DEAD")
        out = self.status()
        pool = self.row(out, "pool")
        self.assertIn("FLAG", pool)
        self.assertIn("phantom 1", pool)
        self.assertIn("ACTION: pool: the ledger disagrees with the measured agents", out)
        # The new failure action must not fire on the disagreement path.
        self.assertNotIn("NOT RECONCILED", pool)
        self.assertNotIn("NOT MEASURED", pool)


if __name__ == "__main__":
    unittest.main()
