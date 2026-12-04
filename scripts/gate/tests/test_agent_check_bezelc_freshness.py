"""fix #2336 — `agent_check.sh --area` could let a gtest read a STALE
`build/bezelc`, so the test measured a DIFFERENT compiler than the one its
own binary was built from.

THE DEFECT (issue #2336): `build_tests()` builds only the area's test
binary (`bezel_tests_$AREA`), never the `bezelc` target. A minority of
tests — the codegen area's `compileAndCaptureIR`-style helpers, which
resolve `<build>/bezelc` through `/proc/self/exe` and run it as a
SUBPROCESS — then read whatever `build/bezelc` happened to be on disk. The
lit track does rebuild bezelc, but it runs AFTER the gtest phase, so it
cannot help. The default (no `--area`) mode has the same hole: the
`bezel_tests` aggregate target does not depend on `bezelc` either.

MEASURED (this lane, `r44-n11-buildhygiene`): with a synthetic stale
`build/bezelc` planted on disk (a script that prints nothing), the base
script's `--area codegen static_init_atomic_1391` run reported
**3 passed, 3 failed** — the three failures are exactly the tests that
read the compiler's IR through the subprocess — and the planted binary
SURVIVED the run byte-for-byte (`sha256 306c6ca7…`, mtime unchanged).
With the fix, the same command reports **6 passed, 0 failed** and the
planted binary is replaced by a freshly linked bezelc (20,699,096 bytes,
`sha256 2ca4abd0…`).

THE FIX: `ensure_fresh_bezelc()` removes `build/bezelc` and rebuilds it
before the gtest phase (and before a `--probe`). The guarantee is made by
FORCING a relink, not by comparing timestamps: a stale binary whose mtime
is NEWER than its inputs survives any mtime check, while a MISSING output
is always relinked.

HOW THE PIN WORKS (the same technique as
test_agent_check_arg_parsing.py): the function is extracted VERBATIM from
the real script by sentinel and run under bash with `build_target` stubbed
out, against a synthetic build dir holding a STALE `bezelc`. Two rows:

  1. the ordinary path — the stale binary must be REPLACED (the stub's
     `build_target` stands in for the link);
  2. the `--use-shared` path — the published build is READ-ONLY and
     belongs to another lane, so the stale binary must be left ALONE and
     `build_target` must still be called (verify-only).

Two more rows pin the CALL SITES: both the gtest phase (`build_tests`)
and the `--probe` phase must call `ensure_fresh_bezelc`, or the guarantee
would not reach the phase that reads the binary.

Stdlib only (subprocess/tempfile/unittest) — no build, no cmake, no
bezelc. Runs inside the #3415 gate-selftest phase
(`python3 -m unittest discover -s scripts/gate/tests`).
"""

import os
import pathlib
import subprocess
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
SCRIPTS = HERE.parent.parent
AGENT_CHECK_SH = SCRIPTS / "agent_check.sh"

_FUNC_START = "ensure_fresh_bezelc() {  # $1 = the bezelc path"
_BUILD_TESTS_START = "build_tests() {"
_PROBE_START = "# --- probe mode: compile (and optionally run under ASan) ONE .bzl"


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


def _function_block(text):
    """The whole `ensure_fresh_bezelc()` function: from its definition to
    the first line that closes it at column 0."""
    return _slice(text, _FUNC_START, "\n}\n", "agent_check.sh ensure_fresh_bezelc")


# Extracted ONCE at import time so every test in this module runs against
# the identical bytes; a sentinel miss fails EVERY test loudly rather than
# one test silently matching nothing.
_AGENT_CHECK = AGENT_CHECK_SH.read_text()
_FUNC = _function_block(_AGENT_CHECK)
_BUILD_TESTS = _slice(_AGENT_CHECK, _BUILD_TESTS_START, "\n}\n",
                      "agent_check.sh build_tests")
_PROBE = _slice(_AGENT_CHECK, _PROBE_START,
                "# --- --no-lit: strip it from ANYWHERE in the remaining args",
                "agent_check.sh probe phase")

# The stub stands in for the real build_target(): it records the call and
# (outside --use-shared) writes the FRESH binary the link would produce.
# Under SHARED_MODE=1 it only VERIFIES — the published build is read-only.
_HARNESS = r'''
set -uo pipefail
# #10280: the rm-and-relink primitive now lives in scripts/fresh_bezelc.sh,
# the ONE implementation shared with scripts/gate.sh — so the harness has to
# source it, exactly as agent_check.sh does. The ASSERTIONS below are
# unchanged: they still fail if the guarantee is removed.
. "$SCRIPTS_DIR/fresh_bezelc.sh"
die() { echo "DIED: $*" >&2; exit 42; }
build_target() {
  echo "build_target $1 $2" >> "$REC"
  if [ "${SHARED_MODE:-0}" = 1 ]; then
    [ -x "$2" ] || { echo "DIED: published $2 is missing" >&2; exit 42; }
    return 0
  fi
  printf 'FRESH\n' > "$2"
}
BUILD_DIR="$BUILD_DIR"
SHARED_MODE="$SHARED_MODE"
REC="$REC"
%(block)s
ensure_fresh_bezelc "$BUILD_DIR/bezelc"
'''


def _run(block, build_dir, shared_mode, rec, timeout=30):
    """Run the extracted block under bash against a synthetic build dir."""
    script = _HARNESS % {"block": block}
    env = dict(os.environ)
    env.update({
        "BUILD_DIR": build_dir,
        "SHARED_MODE": str(shared_mode),
        "REC": rec,
        "SCRIPTS_DIR": str(SCRIPTS),
    })
    proc = subprocess.run(["bash", "-c", script], capture_output=True,
                          text=True, env=env, timeout=timeout)
    return proc


class _Fixture:
    """A synthetic build dir holding a STALE `bezelc` (a file whose content
    says STALE), plus a recorder file for the stubbed build_target."""

    def __init__(self):
        self.dir = tempfile.mkdtemp(prefix="agent-check-bezelc-")
        self.build = os.path.join(self.dir, "build")
        os.makedirs(self.build)
        self.bezelc = os.path.join(self.build, "bezelc")
        with open(self.bezelc, "w") as f:
            f.write("STALE\n")
        os.chmod(self.bezelc, 0o755)
        self.rec = os.path.join(self.dir, "rec.txt")
        with open(self.rec, "w"):
            pass

    def bezelc_text(self):
        with open(self.bezelc) as f:
            return f.read()

    def recorded(self):
        with open(self.rec) as f:
            return f.read()

    def cleanup(self):
        import shutil
        shutil.rmtree(self.dir, ignore_errors=True)


class FreshBezelcTest(unittest.TestCase):
    """ensure_fresh_bezelc() replaces a stale `build/bezelc`."""

    def setUp(self):
        self.fx = _Fixture()

    def tearDown(self):
        self.fx.cleanup()

    def test_stale_bezelc_is_replaced(self):
        """A stale build/bezelc is gone after the call (the link ran)."""
        self.assertEqual(self.fx.bezelc_text().strip(), "STALE",
                         "fixture must start with a STALE bezelc")
        proc = _run(_FUNC, self.fx.build, 0, self.fx.rec)
        self.assertEqual(proc.returncode, 0,
                         "ensure_fresh_bezelc must succeed; stderr=%r"
                         % proc.stderr)
        self.assertEqual(self.fx.bezelc_text().strip(), "FRESH",
                         "the stale bezelc must have been REPLACED by the "
                         "freshly built one; content=%r" % self.fx.bezelc_text())
        self.assertIn("build_target bezelc", self.fx.recorded(),
                      "the bezelc target must be (re)built; recorded=%r"
                      % self.fx.recorded())

    def test_shared_build_is_not_touched(self):
        """--use-shared: the published, read-only build is left ALONE."""
        proc = _run(_FUNC, self.fx.build, 1, self.fx.rec)
        self.assertEqual(proc.returncode, 0,
                         "ensure_fresh_bezelc must succeed under "
                         "--use-shared; stderr=%r" % proc.stderr)
        self.assertEqual(self.fx.bezelc_text().strip(), "STALE",
                         "the published build is READ-ONLY and belongs to "
                         "another lane: it must not be rewritten; content=%r"
                         % self.fx.bezelc_text())
        self.assertIn("build_target bezelc", self.fx.recorded(),
                      "the published bezelc must still be VERIFIED; "
                      "recorded=%r" % self.fx.recorded())


class CallSiteTest(unittest.TestCase):
    """Both phases that can read the binary call ensure_fresh_bezelc()."""

    def test_gtest_phase_refreshes_bezelc(self):
        """build_tests() — the phase that runs the gtests — refreshes it."""
        self.assertIn("ensure_fresh_bezelc", _BUILD_TESTS,
                      "build_tests() must call ensure_fresh_bezelc before "
                      "the gtest phase runs")

    def test_probe_phase_refreshes_bezelc(self):
        """--probe compiles WITH bezelc, so it must refresh it too."""
        self.assertIn("ensure_fresh_bezelc", _PROBE,
                      "the --probe phase must call ensure_fresh_bezelc — a "
                      "probe that measures a stale compiler is the same "
                      "defect")


if __name__ == "__main__":
    unittest.main()
