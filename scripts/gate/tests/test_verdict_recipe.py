"""The SHIPPED verdict-token recipe, EXECUTED — a checker, not a test of a string.

WHY THIS FILE EXISTS.  The recipe in `scripts/verdict_tokens.py`'s module
docstring is PROSE: it is a block of text a reader copies and runs.  #10377
fixed a recipe that did not run at all, and the fix shipped with NO committed
guard, because that lane's acceptance forbade a code change.  So the rot-risk
was real and the instrument was left to a review.

rev-n97 §8 recommended the right instrument: not "assert the prose matches a
copy" (a test of a string, which the gate's own discipline is hostile to), but
**lift the block out of the shipped file and RUN IT**.  That is what this
module does: it reads the bytes of the shipped file, extracts the block, and
executes it.  A prose change that breaks the recipe breaks THIS.

WHAT IT PINS.

  * The two shipped copies of the recipe — the module docstring of
    `scripts/verdict_tokens.py` and the mirror in
    `scripts/gate/tests/test_verdict_harvest.py` — are BYTE-IDENTICAL.  A fix
    applied to one copy and not the other is the same defect in a new place.
  * The recipe FAILS (non-zero exit) when it measures nothing — an empty
    directory AND a missing directory.
  * **AND IT FAILS UNDER `PYTHONOPTIMIZE=1` TOO.**  This is the leg that was
    MISSING: the guard used to be an `assert`, which `-O` removes, so under
    `-O` the recipe printed `multi=0 extra=0 …` and EXITED 0 — a green
    measurement of an empty corpus.  The two negative controls of the lane
    that shipped the recipe both passed under the DEFAULT interpreter, which
    is exactly why `-O` was missed: **a control has to be shown to fail in the
    condition that matters, not only in the default one.**
  * The recipe still SUCCEEDS (exit 0, and prints the corpus digest) on a
    directory that holds a report — under both interpreters.  These are the
    admitting twins: a fix that made the recipe always fail would pass the
    rows above and be useless.
  * The command line pasted VERBATIM — placeholder unsubstituted — never
    reports a measurement.  `<REPORTS-DIR>` lexes as shell redirections, so
    bash exits 2 before python starts.  That is why the shipped prose now
    says the recipe can be copied verbatim *once the directory is substituted*.

THE BYTECODE TRAP.  CPython validates a cached `.pyc` by the source's mtime
(SECONDS) and size, so a same-length mutation inside the same second leaves
the cache VALID and python loads STALE bytecode — a self-test then reports a
failure that is the lane's own artefact.  MEASURED here: a same-second,
same-length edit of an imported module leaves the interpreter printing the
OLD value.  So every subprocess below runs with `PYTHONPYCACHEPREFIX` pointed
at a FRESH, EMPTY directory: the interpreter then finds no cached bytecode at
all and compiles the shipped source as it stands.

Stdlib only; no build.  Runs inside the #3415 gate-selftest phase.
"""

import hashlib
import os
import pathlib
import subprocess
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parents[2]
MODULE = REPO / "scripts" / "verdict_tokens.py"
TWIN = REPO / "scripts" / "gate" / "tests" / "test_verdict_harvest.py"

# The recipe's first line and its terminator, as they are shipped.
START = "python3 - <REPORTS-DIR> <<'PY'"
END = "PY"

# The one report the success legs measure.  Its bytes are the corpus, so its
# digest is the corpus digest the recipe must print.
REPORT_NAME = "rev-synthetic.md"
REPORT_TEXT = "VERDICT: ACCEPT\n"


def lift(path):
    """The recipe block, lifted from the SHIPPED file, byte for byte.

    Nothing is read from a saved copy: the block is taken from the file as it
    is on disk, so what this module runs is what the file ships.
    """
    lines = path.read_text(encoding="utf-8").split("\n")
    try:
        first = lines.index(START)
    except ValueError:
        raise AssertionError("no recipe block in %s" % path)
    try:
        last = lines.index(END, first + 1)
    except ValueError:
        raise AssertionError("no PY terminator in %s" % path)
    return "\n".join(lines[first:last + 1])


class VerdictRecipeTest(unittest.TestCase):
    """The shipped recipe, executed."""

    @classmethod
    def setUpClass(cls):
        # A FRESH, EMPTY bytecode-cache prefix: the subprocesses below then
        # compile the shipped source as it stands (see the module docstring).
        cls._cache = tempfile.TemporaryDirectory(prefix="verdict-recipe-pycache-")
        cls._pycache = cls._cache.name
        cls._tmp = tempfile.TemporaryDirectory(prefix="verdict-recipe-")
        cls.empty = pathlib.Path(cls._tmp.name) / "empty"
        cls.empty.mkdir(parents=True)
        cls.one = pathlib.Path(cls._tmp.name) / "one"
        cls.one.mkdir(parents=True)
        (cls.one / REPORT_NAME).write_text(REPORT_TEXT, encoding="utf-8")
        cls.missing = pathlib.Path(cls._tmp.name) / "not-there"

    @classmethod
    def tearDownClass(cls):
        cls._cache.cleanup()
        cls._tmp.cleanup()

    def run_recipe(self, directory, optimize=False, literal=False):
        """Run the LIFTED recipe; returns (returncode, stdout, stderr).

        `literal=True` runs the shipped text with the placeholder UNSUBSTITUTED
        — the "a reader pasted it as it stands" leg.
        """
        block = lift(MODULE)
        if not literal:
            block = block.replace("<REPORTS-DIR>", str(directory))
        env = dict(os.environ)
        env["PYTHONPYCACHEPREFIX"] = self._pycache
        env.pop("PYTHONOPTIMIZE", None)
        if optimize:
            env["PYTHONOPTIMIZE"] = "1"
        p = subprocess.run(["bash", "-c", block], cwd=str(REPO), env=env,
                           capture_output=True, text=True, timeout=120)
        return p.returncode, p.stdout, p.stderr

    # -- the two shipped copies --------------------------------------------

    def test_the_two_shipped_copies_of_the_recipe_are_byte_identical(self):
        a = lift(MODULE)
        b = lift(TWIN)
        self.assertTrue(a.startswith(START), "the lifted block is not the recipe")
        self.assertEqual(
            hashlib.md5(a.encode()).hexdigest(),
            hashlib.md5(b.encode()).hexdigest(),
            "the two shipped copies of the recipe have drifted apart:\n"
            "--- %s\n%s\n--- %s\n%s"
            % (MODULE, a, TWIN, b))
        self.assertEqual(a, b)

    # -- the guard fails when it measures nothing ---------------------------

    def test_the_recipe_fails_on_an_empty_directory(self):
        rc, out, err = self.run_recipe(self.empty)
        self.assertNotEqual(rc, 0, out + err)
        self.assertIn("no rev-*.md", err)
        self.assertNotIn("multi=", out)

    def test_the_recipe_fails_on_an_empty_directory_under_pythonoptimize(self):
        # THE LEG THAT WAS MISSING.  Under `-O` the guard used to be an
        # `assert`, which `-O` removes, so the recipe printed a green
        # measurement of an empty corpus and EXITED 0.
        rc, out, err = self.run_recipe(self.empty, optimize=True)
        self.assertNotEqual(rc, 0, out + err)
        self.assertIn("no rev-*.md", err)
        self.assertNotIn("multi=", out)

    def test_the_recipe_fails_on_a_missing_directory(self):
        rc, out, err = self.run_recipe(self.missing)
        self.assertNotEqual(rc, 0, out + err)
        self.assertIn("no rev-*.md", err)
        self.assertNotIn("multi=", out)

    def test_the_recipe_fails_on_a_missing_directory_under_pythonoptimize(self):
        rc, out, err = self.run_recipe(self.missing, optimize=True)
        self.assertNotEqual(rc, 0, out + err)
        self.assertIn("no rev-*.md", err)
        self.assertNotIn("multi=", out)

    # -- the admitting twins: the recipe still works ------------------------

    def test_the_recipe_measures_a_directory_that_holds_a_report(self):
        rc, out, err = self.run_recipe(self.one)
        self.assertEqual(rc, 0, out + err)
        self.assertIn("multi=", out)
        self.assertIn("corpus_md5=%s"
                      % hashlib.md5(REPORT_TEXT.encode()).hexdigest(), out)

    def test_the_recipe_measures_a_directory_that_holds_a_report_under_pythonoptimize(self):
        rc, out, err = self.run_recipe(self.one, optimize=True)
        self.assertEqual(rc, 0, out + err)
        self.assertIn("multi=", out)
        self.assertIn("corpus_md5=%s"
                      % hashlib.md5(REPORT_TEXT.encode()).hexdigest(), out)

    # -- the pasted command line -------------------------------------------

    def test_the_command_line_pasted_verbatim_never_reports_a_measurement(self):
        # `<REPORTS-DIR>` lexes as shell redirections, so bash exits 2 before
        # python starts.  Whatever the reason, a literal paste must NEVER
        # report a measurement.
        rc, out, err = self.run_recipe(self.one, literal=True)
        self.assertNotEqual(rc, 0, out + err)
        self.assertNotIn("multi=", out)


if __name__ == "__main__":
    unittest.main()
