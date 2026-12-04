"""fix #10280 — `gate.sh`'s gtest phases could read a STALE `build/bezelc`,
so the gate's own oracle measured a DIFFERENT compiler than the one its test
binaries were built from.

THE DEFECT (issue #10280). `scripts/gate.sh` runs:

    gate[1/5] reconfigure
    gate[2/5] cmake --build build --target bezel_tests      <- no bezelc
    gate[3/5] cmake --build build --target bezelc check-lit  <- the ONLY bezelc build
    gate[4/5] canary    (a gtest subset)
    gate[5/5] sharded suite (the authoritative gtest oracle)

The `bezel_tests` aggregate target does NOT depend on the `bezelc` target, and
the lit phase that does build `bezelc` is SKIPPED ENTIRELY when lit /
FileCheck / not are absent at configure time. A minority of gtests — the
codegen area's `compileAndCaptureIR`-style helpers, which resolve
`<build>/bezelc` through `/proc/self/exe` and run it as a SUBPROCESS
(tests/codegen/*_test.cpp) — then read whatever `build/bezelc` happened to be
on disk: a compiler that need not be this tree's. A stale one produces a
false red (or a false green) in the one phase that cannot notice.

MEASURED (this lane, `r44-n19-gate-stale`, on `r30-c1`): with a synthetic
stale `build/bezelc` planted on disk (a script that prints nothing), the
gate's OWN phase order leaves it there:

    gate[2/5]  cmake --build build --target bezel_tests    -> stale survives
               (sha256 aecdb24c…, 74 bytes, mtime UNCHANGED)
    gate[3/5]  cmake --build build --target bezelc check-lit -> stale survives
               (sha256 aecdb24c…, 74 bytes, mtime UNCHANGED) — the build
               system compares MTIMES, and the planted binary's mtime is
               NEWER than its inputs, so it is "up to date"
    gtest phase (the codegen area's static_init_atomic_1391 filter)
               -> 3 passed, 3 failed   (the three failures are exactly the
                  rows that read the compiler's IR through the subprocess)

with a FRESH `build/bezelc` the same filter reports 6 passed, 0 failed.

THE FIX: the gate's build phase now removes `build/bezelc` and rebuilds the
`bezelc` target, so the binary the gtest phases read is the one THIS tree
produces. The guarantee is made by FORCING a relink, not by comparing
timestamps: a stale binary whose mtime is NEWER than its inputs survives any
mtime check, while a MISSING output is always relinked. The primitive lives
in `scripts/fresh_bezelc.sh` — the ONE implementation, shared with
`scripts/agent_check.sh`, whose #2336 fix is the same treatment.

HOW THE PIN WORKS (the same technique as
test_agent_check_bezelc_freshness.py): the gate's phase-2 build block is
extracted VERBATIM from the real script by sentinel and run under bash with
`$DH` stubbed out by a fake `cmake --build`, against a synthetic build dir
holding a STALE `bezelc`. The fake `cmake --build` writes the FRESH binary
the link would produce — but only if `bezelc` is among the requested targets,
so a phase that never asks for the compiler cannot pass the row.

Rows:

  1. the stale binary is REPLACED by the phase-2 build (the guarantee);
  2. the phase-2 build REQUESTS the `bezelc` target (so the relink is real);
  3. the freshness call happens BEFORE the gtest phases (canary + sharded
     suite), so the guarantee reaches the phase that reads the binary;
  4. the shared primitive removes the binary and runs the build command
     (the ONE implementation both scripts use).

Stdlib only (subprocess/tempfile/unittest) — no build, no cmake, no bezelc.
Runs inside the #3415 gate-selftest phase
(`python3 -m unittest discover -s scripts/gate/tests`).
"""

import os
import pathlib
import subprocess
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
SCRIPTS = HERE.parent.parent
GATE_SH = SCRIPTS / "gate.sh"
FRESH_LIB = SCRIPTS / "fresh_bezelc.sh"

_PHASE2_START = ('echo "== gate[2/5]: build bezel_tests (all per-area '
                 'binaries) =="')
_PHASE2_END = 'rec_ran build "$prc"'
_CANARY_MARK = 'echo "== gate[4/5]: canary'
_SHARD_MARK = 'echo "== gate[5/5]: sharded suite'

_GATE = GATE_SH.read_text()
# The shared primitive is absent on the pre-fix tree; read it defensively so a
# missing file is a FAILING ROW, not an import error that hides the others.
_LIB = FRESH_LIB.read_text() if FRESH_LIB.exists() else ""


def _slice(text, start, end, what):
    """text[start .. end] by sentinel; a miss is a loud failure, never an
    empty block (mirrors test_agent_check_arg_parsing.py's helper of the
    same name/contract)."""
    i = text.find(start)
    if i < 0 or text.find(start, i + 1) >= 0:
        raise AssertionError("%s: start sentinel %r not found exactly once"
                             % (what, start))
    j = text.find(end, i + len(start))
    if j < 0:
        raise AssertionError("%s: end sentinel %r not found after start"
                             % (what, end))
    return text[i:j + len(end)]


_PHASE2 = _slice(_GATE, _PHASE2_START, _PHASE2_END, "gate.sh phase-2 build")

# The harness runs the extracted block under bash. `$DH` is a fake
# `cmake --build`: it records its argv and, when `bezelc` is among the
# requested targets, writes the FRESH binary the real link would produce.
# `now`, `rec_ran` and `fail` are the gate's own helpers, stubbed out.
_HARNESS = r'''
set -uo pipefail
. "$SCRIPTS_DIR/fresh_bezelc.sh"
now() { echo 0; }
rec_ran() { :; }
fail() { echo "DIED: $*" >&2; exit 42; }
%(block)s
'''

_FAKE_CMAKE = r'''#!/bin/sh
# Fake `cmake --build <dir> --target <t>...`: records its argv and, when
# `bezelc` is among the requested targets, writes the binary a real link
# would produce. A build that never asks for the compiler produces nothing.
printf '%s\n' "$*" >> "$REC"
dir=""
targets=""
while [ $# -gt 0 ]; do
  case "$1" in
    --build) dir="$2"; shift 2 ;;
    --target)
      shift
      # cmake takes the target LIST positionally after --target, up to the
      # next option.
      while [ $# -gt 0 ]; do
        case "$1" in -*) break ;; esac
        targets="$targets $1"; shift
      done
      ;;
    *) shift ;;
  esac
done
for t in $targets; do
  if [ "$t" = "bezelc" ]; then
    printf 'FRESH\n' > "$dir/bezelc"
  fi
done
exit 0
'''


class _Fixture:
    """A synthetic build dir holding a STALE `bezelc` (a file whose content
    says STALE), a fake `cmake --build`, and a recorder file."""

    def __init__(self):
        self.dir = tempfile.mkdtemp(prefix="gate-bezelc-")
        self.build = os.path.join(self.dir, "build")
        os.makedirs(self.build)
        self.bezelc = os.path.join(self.build, "bezelc")
        with open(self.bezelc, "w") as f:
            f.write("STALE\n")
        os.chmod(self.bezelc, 0o755)
        self.scratch = os.path.join(self.dir, "scratch")
        os.makedirs(self.scratch)
        self.rec = os.path.join(self.dir, "rec.txt")
        with open(self.rec, "w"):
            pass
        self.dh = os.path.join(self.dir, "fake_cmake")
        with open(self.dh, "w") as f:
            f.write(_FAKE_CMAKE)
        os.chmod(self.dh, 0o755)

    def bezelc_text(self):
        with open(self.bezelc) as f:
            return f.read()

    def recorded(self):
        with open(self.rec) as f:
            return f.read()

    def run_phase2(self, timeout=30):
        script = _HARNESS % {"block": _PHASE2}
        env = dict(os.environ)
        env.update({
            "SCRIPTS_DIR": str(SCRIPTS),
            "DH": self.dh,
            "S": self.scratch,
            "REC": self.rec,
        })
        return subprocess.run(["bash", "-c", script], capture_output=True,
                              text=True, env=env, cwd=self.dir, timeout=timeout)

    def cleanup(self):
        import shutil
        shutil.rmtree(self.dir, ignore_errors=True)


class GatePhase2FreshBezelcTest(unittest.TestCase):
    """The gate's build phase makes build/bezelc the binary THIS tree makes."""

    def setUp(self):
        self.fx = _Fixture()

    def tearDown(self):
        self.fx.cleanup()

    def test_the_stale_bezelc_is_replaced(self):
        """A stale build/bezelc is gone after the phase-2 build."""
        self.assertEqual(self.fx.bezelc_text().strip(), "STALE",
                         "fixture must start with a STALE bezelc")
        proc = self.fx.run_phase2()
        self.assertEqual(proc.returncode, 0,
                         "the phase-2 block must succeed; stderr=%r"
                         % proc.stderr)
        self.assertEqual(self.fx.bezelc_text().strip(), "FRESH",
                         "the stale bezelc must have been REPLACED by the "
                         "freshly built one; content=%r"
                         % self.fx.bezelc_text())

    def test_the_build_requests_the_bezelc_target(self):
        """The phase-2 build asks for the `bezelc` target, so the relink is
        a real one and not a no-op."""
        proc = self.fx.run_phase2()
        self.assertEqual(proc.returncode, 0,
                         "the phase-2 block must succeed; stderr=%r"
                         % proc.stderr)
        recorded = self.fx.recorded()
        self.assertIn("--target", recorded,
                      "the phase-2 build must name its targets; recorded=%r"
                      % recorded)
        self.assertIn("bezelc", recorded.split("--target", 1)[1].split(),
                      "the phase-2 build must request the `bezelc` target "
                      "(the compiler the gtest phases read); recorded=%r"
                      % recorded)


class CallSiteTest(unittest.TestCase):
    """The guarantee is in place BEFORE the phases that read the binary."""

    def test_the_freshness_call_precedes_the_gtest_phases(self):
        """The compiler is refreshed before the canary and the sharded suite."""
        i = _GATE.find("bezel_force_fresh")
        self.assertGreaterEqual(
            i, 0,
            "gate.sh must refresh build/bezelc (bezel_force_fresh) before the "
            "gtest phases run")
        for mark, what in ((_CANARY_MARK, "the canary phase"),
                           (_SHARD_MARK, "the sharded-suite phase")):
            j = _GATE.find(mark)
            self.assertGreater(j, 0, "gate.sh must still contain %r" % mark)
            self.assertLess(
                i, j,
                "the bezelc refresh must come BEFORE %s — a compiler "
                "refreshed after the gtest phases ran protects nothing"
                % what)

    def test_the_shared_primitive_exists(self):
        """scripts/fresh_bezelc.sh holds the ONE implementation."""
        self.assertTrue(FRESH_LIB.exists(),
                        "scripts/fresh_bezelc.sh must exist: it is the shared "
                        "implementation of the freshness guarantee "
                        "(#2336's agent_check.sh, #10280's gate.sh)")
        self.assertIn("bezel_force_fresh()", _LIB,
                      "scripts/fresh_bezelc.sh must define bezel_force_fresh")
        self.assertIn(". scripts/fresh_bezelc.sh", _GATE,
                      "gate.sh must source the shared implementation")

    def test_the_primitive_removes_the_binary_and_builds(self):
        """bezel_force_fresh removes the binary, then runs the build."""
        self.assertIn("bezel_force_fresh()", _LIB,
                      "scripts/fresh_bezelc.sh must define bezel_force_fresh")
        fx = _Fixture()
        try:
            script = ('. "%s/fresh_bezelc.sh"\n'
                      'bezel_force_fresh "%s" sh -c \'printf FRESH > "$1"\' _ %s\n'
                      % (SCRIPTS, fx.bezelc, fx.bezelc))
            proc = subprocess.run(["bash", "-c", script], capture_output=True,
                                  text=True, timeout=30)
            self.assertEqual(proc.returncode, 0,
                             "bezel_force_fresh must succeed; stderr=%r"
                             % proc.stderr)
            self.assertEqual(fx.bezelc_text().strip(), "FRESH",
                             "bezel_force_fresh must remove the binary and "
                             "let the build command write the fresh one; "
                             "content=%r" % fx.bezelc_text())
        finally:
            fx.cleanup()


if __name__ == "__main__":
    unittest.main()
