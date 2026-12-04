"""scripts/pool_lanes.sh against a synthetic ledger, session list and process table.

pool_lanes.sh counts the live lanes from the PROCESS TABLE and reconciles them
against the claims ledger, so all three inputs are faked here:

  * a fake `ps` on PATH (the script reads `ps -eo args=` and a lane is an
    `opencode run --session <id>` process),
  * a `--sessions` JSON file (the script never calls the opencode server),
  * a synthetic claims.tsv (the ledger).

The test therefore reads nothing outside its TemporaryDirectory, never calls
the server, and depends on neither another run's ledger nor this machine's
scratch layout.

WHAT IS PINNED. #10277: the ledger default named the R38 run's file, so with
BEZEL_STATUS_CLAIMS unset the script reconciled the WRONG RUN's claims against
the current server. The default must be the SAME one run_status.sh uses
($BEZEL_STATUS_CLAIMS, else $BEZEL_SCRATCH/claims.tsv), and a ledger that
cannot be read must be loud — a missing ledger is not an empty pool (the
fail-open shape #10302 measured in gc_scratch.sh).
"""
import json
import os
import pathlib
import subprocess
import tempfile
import unittest

from orch_tools_support import SCRIPTS

TOOL = SCRIPTS / "pool_lanes.sh"

HEADER = "issue\tlane\tbranch\tworktree\thot\tstart\tstatus"


class PoolLanesTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="pool-lanes-")
        self.d = pathlib.Path(self._tmp.name)
        self.home = self.d / "home"
        self.bin = self.d / "bin"
        self.scratch = self.d / "scratch"
        for p in (self.home, self.bin, self.scratch):
            p.mkdir()
        # The fake `ps`: the agent processes are written to $FAKE_PS_OUT.
        ps = self.bin / "ps"
        ps.write_text('#!/bin/sh\n[ -n "$FAKE_PS_OUT" ] && cat "$FAKE_PS_OUT"\nexit 0\n')
        ps.chmod(0o755)
        self.ps_out = self.d / "ps.out"
        self.ps_out.write_text("")
        self.env = dict(os.environ)
        self.env.pop("BEZEL_STATUS_CLAIMS", None)
        self.env.pop("BEZEL_PROJECT_DIR", None)
        self.env.update({
            "HOME": str(self.home),          # so $HOME/.opencode/bin cannot shadow the fake ps
            "PATH": str(self.bin) + os.pathsep + self.env["PATH"],
            "TMPDIR": str(self.d),
            "BEZEL_SCRATCH": str(self.scratch),
            "FAKE_PS_OUT": str(self.ps_out),
        })

    def tearDown(self):
        self._tmp.cleanup()

    # ---- fixtures ------------------------------------------------------
    def ledger(self, path, *rows):
        """Write a claims.tsv: one tuple per row (issue, lane, status)."""
        path = pathlib.Path(path)
        path.parent.mkdir(parents=True, exist_ok=True)
        body = "".join("\t".join((iss, lane, "b", "w", "h", "t", status)) + "\n"
                       for iss, lane, status in rows)
        path.write_text(HEADER + "\n" + body)
        return str(path)

    def sessions(self, *ids):
        """A session list in which every id is a child of the coordinator."""
        rows = [{"id": sid, "parentID": "ses_PARENT", "title": "lane " + sid,
                 "time": {"updated": 1, "idle": 2}, "outcome": None} for sid in ids]
        p = self.d / "sessions.json"
        p.write_text(json.dumps(rows))
        return str(p)

    def agents(self, *ids):
        """The agent processes the fake `ps` will report."""
        self.ps_out.write_text("".join(
            "opencode run --session %s --title lane\n" % sid for sid in ids))

    def run_tool(self, *args):
        r = subprocess.run([str(TOOL)] + list(args), env=self.env, cwd=str(self.d),
                           capture_output=True, text=True, timeout=60)
        return r

    # ---- the default ledger (#10277) ------------------------------------
    def test_the_default_ledger_is_the_runs_own_file(self):
        # BEZEL_STATUS_CLAIMS is unset: the ledger must be $BEZEL_SCRATCH/claims.tsv,
        # the same default run_status.sh uses. The base read the R38 run's file.
        c = self.ledger(self.scratch / "claims.tsv",
                        ("100", "laneA", "live:producing:ses_POOLTESTLIVE"))
        self.agents("ses_POOLTESTLIVE")
        r = self.run_tool("--sessions", self.sessions("ses_POOLTESTLIVE"))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn(str(self.scratch / "claims.tsv"), r.stdout)
        self.assertIn("laneA", r.stdout)
        self.assertIn("ses_POOLTESTLIVE", r.stdout)
        self.assertNotIn("PHANTOM", r.stdout)
        self.assertNotIn("MISMATCH", r.stdout)
        self.assertNotIn("r38-coord", r.stdout)

    def test_bezel_status_claims_overrides_the_default(self):
        # The explicit override still wins over $BEZEL_SCRATCH/claims.tsv.
        self.ledger(self.scratch / "claims.tsv",
                    ("100", "laneFromScratch", "live:producing:ses_POOLTESTLIVE"))
        other = self.d / "other.tsv"
        self.ledger(other, ("100", "laneFromOverride", "live:producing:ses_POOLTESTLIVE"))
        self.agents("ses_POOLTESTLIVE")
        self.env["BEZEL_STATUS_CLAIMS"] = str(other)
        r = self.run_tool("--sessions", self.sessions("ses_POOLTESTLIVE"))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("laneFromOverride", r.stdout)
        self.assertNotIn("laneFromScratch", r.stdout)

    # ---- an unreadable ledger is not an empty pool ----------------------
    def test_a_missing_ledger_is_loud_and_never_reports_agreement(self):
        # No claims.tsv under $BEZEL_SCRATCH: the reconciliation did not happen.
        self.agents("ses_POOLTESTLIVE")
        r = self.run_tool("--sessions", self.sessions("ses_POOLTESTLIVE"))
        self.assertEqual(r.returncode, 70, r.stdout + r.stderr)
        self.assertNotIn("AGREE", r.stdout)
        self.assertIn("CANNOT BE READ", r.stderr)
        self.assertIn(str(self.scratch / "claims.tsv"), r.stderr)

    def test_a_directory_is_not_a_ledger(self):
        d = self.d / "adir"
        d.mkdir()
        self.agents("ses_POOLTESTLIVE")
        r = self.run_tool("--claims", str(d), "--sessions", self.sessions("ses_POOLTESTLIVE"))
        self.assertEqual(r.returncode, 70, r.stdout + r.stderr)
        self.assertNotIn("Traceback", r.stderr)
        self.assertNotIn("AGREE", r.stdout)
        self.assertIn("CANNOT BE READ", r.stderr)

    # ---- the reconciliation itself still works -------------------------
    def test_a_live_claim_without_an_agent_is_dead(self):
        self.ledger(self.scratch / "claims.tsv",
                    ("100", "laneGhost", "live:producing:ses_POOLTESTGONE"))
        self.agents()                      # no agent process at all
        r = self.run_tool("--sessions", self.sessions("ses_POOLTESTGONE"))
        self.assertEqual(r.returncode, 3, r.stdout + r.stderr)
        self.assertIn("DEAD", r.stdout)
        self.assertIn("laneGhost", r.stdout)

    def test_a_live_claim_without_a_session_id_is_a_phantom(self):
        self.ledger(self.scratch / "claims.tsv",
                    ("100", "laneNoId", "live:producing"))
        self.agents("ses_POOLTESTLIVE")
        r = self.run_tool("--sessions", self.sessions("ses_POOLTESTLIVE"))
        self.assertEqual(r.returncode, 3, r.stdout + r.stderr)
        self.assertIn("PHANTOM", r.stdout)
        self.assertIn("laneNoId", r.stdout)

    def test_a_running_agent_without_a_claim_is_unrecorded(self):
        self.ledger(self.scratch / "claims.tsv")
        self.agents("ses_POOLTESTLIVE")
        r = self.run_tool("--sessions", self.sessions("ses_POOLTESTLIVE"))
        self.assertEqual(r.returncode, 3, r.stdout + r.stderr)
        self.assertIn("UNRECORDED", r.stdout)


if __name__ == "__main__":
    unittest.main()
