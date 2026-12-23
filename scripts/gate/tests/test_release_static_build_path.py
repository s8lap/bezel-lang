"""scripts/release_static.sh: the embedded-build-path check must FAIL CLOSED.

THE DEFECT (rv-minimax-A, finding on db5d52b56).  The release script checked
that the binary does not embed the path of the tree it was built in with

    BIN_STRINGS="$(strings "$BIN")" || BIN_STRINGS=""
    if grep -qF "$BUILD_DIR" <<<"$BIN_STRINGS"; then die ...; fi

and that check failed OPEN twice:

  * a `strings` that FAILED left the captured text EMPTY, and "the needle is
    not in an empty text" is not "the needle is not in the binary" -- the
    binary that was to be caught was RELEASED;
  * the HERE-STRING was written to a temp file by bash, and when that write
    failed (a full /tmp, a file-size limit) the here-string was EMPTY, grep
    found nothing, and the check passed SILENTLY.

MEASURED on this box (2026-12-23, bash 5.3.15), with BIN_STRINGS of the size
a real bezelc has (3.9 MB):

    $ ( ulimit -f 0; grep -qF /bezel-musl-build <<<"$BIN_STRINGS" )
    bash: line 8: 1921061 File size limit exceeded   (core dumped)
    -> the `if` was FALSE: NO MATCH.

THE FIX.  The text is captured WITH its own status (a failed `strings` stops
the release), and the search runs inside bash -- no temp file and no pipe
between the two steps, so nothing can be lost between them.

THE ROWS.  The check is extracted from scripts/release_static.sh (the block
between its BEGIN/END markers) and run on its own, with a fake `strings` on
PATH and a `die` that stops the run -- the release itself is never run.

  * the_here_string_that_cannot_be_written_is_a_failure  -- RED on the
    pre-fix bytes: the needle is in the text, the check must stop the
    release, and under `ulimit -f 0` the old shape found no match;
  * a_strings_that_cannot_be_run_is_a_failure            -- RED on the
    pre-fix bytes: the old shape read the empty text as "no match";
  * a_text_without_the_needle_is_not_a_failure            -- CONTROL: the
    check must not stop a binary that does not embed the path.

THE FAIL-WITHOUT LEG measures the DEFECT, not the absence of the fix: when
scripts/release_static.sh carries no block to extract, the PRE-FIX shape of
the check (copied verbatim above) is run instead, and the two rows above fail
because that shape lets the binary through.

Stdlib only -- runs inside the #3415 gate-selftest phase
(`python3 -m unittest discover -s scripts/gate/tests`).
"""

import os
import pathlib
import shutil
import stat
import subprocess
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
SCRIPTS = HERE.parent.parent
RELEASE_STATIC_SH = SCRIPTS / "release_static.sh"

BEGIN_MARK = "# BEGIN build-path check"
END_MARK = "# END build-path check"

# The size of a real bezelc's strings output.  It matters: bash writes a
# SMALL here-string through a pipe and a LARGE one through a temp file, so
# only a big text reaches the temp-file path that fails under `ulimit -f 0`.
BIG = 3_900_000

# The PRE-FIX shape of the check, verbatim.  It is used only when
# scripts/release_static.sh carries no block to extract, i.e. on the
# fail-without leg: running it is how that leg measures the DEFECT (the check
# does not stop the release) instead of merely noticing that the fix is gone.
PRE_FIX_SHAPE = '''
check_no_embedded_path() {
  local bin="$1" needle="$2" msg="$3" BIN_STRINGS
  BIN_STRINGS="$(strings "$bin")" || BIN_STRINGS=""
  if grep -qF "$needle" <<<"$BIN_STRINGS"; then die "$msg"; fi
}
'''


def extract_check_block(text):
    """The check's own source, between its BEGIN/END markers.

    When the markers are gone (the pre-fix script), the PRE-FIX shape is
    returned instead, so that the fail-without leg measures the defect the
    fix removes rather than the absence of the fix.
    """
    lines = text.splitlines()
    try:
        b = next(i for i, l in enumerate(lines) if l.startswith(BEGIN_MARK))
        e = next(i for i, l in enumerate(lines) if l.startswith(END_MARK))
    except StopIteration:
        return PRE_FIX_SHAPE
    if e <= b:
        raise AssertionError("the build-path check block is empty or inverted")
    return "\n".join(lines[b + 1:e])


def _force_rmtree(p):
    def onerr(func, path, _exc):
        os.chmod(os.path.dirname(path), stat.S_IRWXU)
        os.chmod(path, stat.S_IRWXU)
    if p.exists():
        shutil.rmtree(p, onerror=onerr)


class BuildPathCheckTest(unittest.TestCase):
    """The build-path check of scripts/release_static.sh."""

    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp(prefix="rel-build-path-"))
        self.addCleanup(_force_rmtree, self.tmp)
        self.bin = self.tmp / "bezelc"
        self.bin.write_bytes(b"\x7fELF fake binary")
        # A fake `strings`: it prints a BIG text (the size a real bezelc has)
        # with the needle at the end, or fails, per the mode.
        self.fake_bin = self.tmp / "fakebin"
        self.fake_bin.mkdir()
        self.strings = self.fake_bin / "strings"
        self.strings.write_text(
            "#!/usr/bin/env bash\n"
            "mode=\"${FAKE_STRINGS_MODE:-hit}\"\n"
            "case \"$mode\" in\n"
            "  fail) echo 'strings: cannot open the file' >&2; exit 1 ;;\n"
            "  clean) head -c %d /dev/zero | tr '\\0' 'x'; exit 0 ;;\n"
            "esac\n"
            "head -c %d /dev/zero | tr '\\0' 'x'\n"
            "echo '/bezel-musl-build/x'\n"
            % (BIG, BIG))
        self.strings.chmod(0o755)
        self.block = extract_check_block(RELEASE_STATIC_SH.read_text())

    def run_check(self, needle, mode="hit", file_limit=False):
        """Run the extracted check on its own.  Returns the CompletedProcess."""
        script = self.tmp / ("check-%s.sh" % mode)
        script.write_text(
            "#!/usr/bin/env bash\n"
            "set -uo pipefail\n"
            "die() { echo \"DIE: $*\" >&2; exit 3; }\n"
            + self.block + "\n"
            "check_no_embedded_path \"$1\" \"$2\" \"bezelc embeds the build-dir path $2\"\n"
            "echo 'REACHED-END'\n")
        env = dict(os.environ)
        env["PATH"] = "%s:%s" % (self.fake_bin, env.get("PATH", ""))
        env["FAKE_STRINGS_MODE"] = mode
        if file_limit:
            # The here-string (and any other temp file) cannot be written.
            cmd = ["bash", "-c", 'ulimit -f 0; exec bash "$1" "$2" "$3"',
                   "bash", str(script)]
        else:
            cmd = ["bash", str(script)]
        return subprocess.run(cmd + [str(self.bin), needle],
                              capture_output=True, text=True, timeout=120, env=env)

    # --- the rows ----------------------------------------------------------
    def test_a_here_string_that_cannot_be_written_is_a_failure(self):
        """The needle IS in the binary, and the check must say so.

        RED on the pre-fix bytes: the here-string's temp-file write fails
        under `ulimit -f 0`, so the old shape searched an EMPTY text and
        found nothing -- a SILENT GREEN, and the binary was released.
        """
        r = self.run_check("/bezel-musl-build", mode="hit", file_limit=True)
        self.assertNotEqual(r.returncode, 0,
                            "the check let the binary through:\n%s%s" % (r.stdout, r.stderr))
        self.assertIn("DIE: bezelc embeds the build-dir path /bezel-musl-build",
                      r.stdout + r.stderr,
                      "the check must stop the release:\n%s%s" % (r.stdout, r.stderr))
        self.assertNotIn("REACHED-END", r.stdout, r.stdout)

    def test_a_strings_that_cannot_be_run_is_a_failure(self):
        """A `strings` that fails cannot tell us anything: stop the release.

        RED on the pre-fix bytes: the old shape swallowed the failure, the
        captured text was empty, and "no match" released the binary.
        """
        r = self.run_check("/bezel-musl-build", mode="fail")
        self.assertNotEqual(r.returncode, 0,
                            "a check that could not be made let the binary through:\n%s%s"
                            % (r.stdout, r.stderr))
        self.assertIn("DIE: strings failed", r.stdout + r.stderr,
                      "the failed `strings` must be loud:\n%s%s" % (r.stdout, r.stderr))
        self.assertNotIn("REACHED-END", r.stdout, r.stdout)

    def test_a_text_without_the_needle_is_not_a_failure(self):
        """CONTROL: a binary that does not embed the path is released."""
        r = self.run_check("/bezel-musl-build", mode="clean")
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("REACHED-END", r.stdout, r.stdout)
        self.assertNotIn("DIE:", r.stdout + r.stderr, r.stdout + r.stderr)


if __name__ == "__main__":
    unittest.main()
