#!/usr/bin/env python3
"""gc_shardlog_claims_probe.py -- the MEASURING half of the #10407 claim checker.

Issue #10407's fix ships PROSE about what the shard-log needle's guard does:
the test file's docstring and the commit body both CLAIM which rows are RED
against which tree, and what a wrong fix that breaks both of the missed wrong
fixes at once does to the bundle.  A prose change cannot turn a test row red,
so the fail-without for the prose has to be a CLAIM CHECKER: a tool that
MEASURES what the prose talks about and COMPARES the prose's claims with the
measurement.  `scripts/check_gc_shardlog_claims.py` is that tool.  THIS file
is its measuring half.

WHAT IS MEASURED HERE.  The five rows of
`scripts/gate/tests/test_gc_shardlog_needle.py` are run against ONE ARM -- a
tree's `scripts/gc_scratch.sh`, or that script with a mutation applied -- and
the set of rows that FAIL is the measurement.  An arm is a directory that
holds the arm's own `scripts/gc_scratch.sh` and the arm's own
`scripts/gate/tests/`, so the test file resolves its own `SCRIPTS` from its own
`__file__` and runs the ARM's reaper.  The arm's own tree is never touched.

THE ARMS THIS FILE KNOWS.

  * a TREE: `scripts/gc_scratch.sh` as that tree has it.
  * the `combined` MUTANT: that script with BOTH wrong fixes at once --
    `canon` DROPPED and the SHORTEST-suffix extraction (`%` instead of `%%`).
    The mutation is asserted to hit the shipped needle block EXACTLY ONCE: a
    mutation that hits zero or two places is not the mutation this file
    claims to make, and a probe that cannot fail is not a proof.

THE SYMLINK TRAP.  `/var/tmp/bezel-scratch` is a SYMLINK on this box (it
points at `/run/media/stepan/3/bezel-scratch`), and the reaper's DEFAULT
shard-log root is spelled THROUGH it.  A probe that puts an arm's root under
that symlink measures a different thing from one that does not: the reaper
compares a RAW needle with a RESOLVED live path, and a root spelled through a
symlink makes the two differ for EVERY shape, not only the symlinked one.
This file does not choose the spelling: it takes a WORKDIR from the caller,
and the caller can put it on a real path and on the symlinked one and compare.

No `assert` statement is used anywhere in this file, and it is run under
PYTHONOPTIMIZE=1 as well as under the default interpreter -- under -O an
`assert` would be stripped and a check built on one would pass vacuously
(#10379).

`sys.dont_write_bytecode` is set before anything is imported, so running this
file cannot leave a `.pyc` behind in `scripts/__pycache__`.
"""

import os
import re
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True

# The SHIPPED needle extraction, from the SHARD-LOG scope's guard (3) of
# `scripts/gc_scratch.sh`.  One line, and it must occur EXACTLY ONCE in the
# script.
SHIPPED_NEEDLE = r'''_d1="$(canon "$d")"; _d1="${_d1%%$'\n'*}"'''

# The `combined` mutant: `canon` DROPPED and the SHORTEST suffix removed.
# `%` removes the shortest suffix matching `$'\n'*`, so on `A\n\n/B` it removes
# `\n/B` and leaves `A\n` -- a needle that STILL carries a newline, and a
# needle that carries a newline can never equal a line of the line-oriented
# live list.  Dropping `canon` leaves the RAW spelling of the path, and the
# live list holds the RESOLVED one.
COMBINED_NEEDLE = r'''_d1="$d"; _d1="${_d1%$'\n'*}"'''

ROW_RE = re.compile(r"^\s*def (test_\w+)\(", re.M)
FAIL_RE = re.compile(r"^(?:FAIL|ERROR): (test_\w+)", re.M)
SUMMARY_RE = re.compile(r"^Ran (\d+) tests?", re.M)


class ProbeError(Exception):
    """A measurement that could not be taken."""


def rows_of(text):
    """-> the row names the file under test defines."""
    return ROW_RE.findall(text)


def mutate(script_text, old, new, what):
    """-> `script_text` with `old` replaced by `new`, EXACTLY ONCE."""
    count = script_text.count(old)
    if count != 1:
        raise ProbeError("the %s mutation hits the shipped needle block %d "
                         "times, not exactly once -- so this is not the "
                         "mutation the probe claims to make" % (what, count))
    return script_text.replace(old, new, 1)


def combined_mutant(script_text):
    """-> the script with BOTH wrong fixes at once."""
    return mutate(script_text, SHIPPED_NEEDLE, COMBINED_NEEDLE, "combined")


def build_arm(workdir, name, script_text, test_file, support_file):
    """-> the arm's directory: its own reaper and its own copy of the rows."""
    arm = os.path.join(workdir, name)
    # An arm is rebuilt from scratch every time: a leftover directory from an
    # earlier arm would carry an earlier arm's rows.
    shutil.rmtree(arm, ignore_errors=True)
    tests = os.path.join(arm, "scripts", "gate", "tests")
    os.makedirs(tests, exist_ok=True)
    reaper = os.path.join(arm, "scripts", "gc_scratch.sh")
    with open(reaper, "w", encoding="utf-8") as fh:
        fh.write(script_text)
    os.chmod(reaper, 0o755)
    shutil.copy2(test_file, os.path.join(tests, os.path.basename(test_file)))
    if support_file and os.path.isfile(support_file):
        shutil.copy2(support_file, os.path.join(tests, "orch_tools_support.py"))
    return arm


def run_arm(arm, module):
    """-> (failing rows, rc, the run's stderr) for one arm.

    The run is the arm's OWN copy of the rows, in the arm's own directory, so
    the rows run the arm's reaper.
    """
    tests = os.path.join(arm, "scripts", "gate", "tests")
    env = dict(os.environ)
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    # A REAL directory for TMPDIR: the rows resolve their own temp dir, but
    # the arm must not depend on that, and a symlinked TMPDIR is the one
    # spelling this box makes dangerous.
    env["TMPDIR"] = os.path.join(arm, "tmp")
    os.makedirs(env["TMPDIR"], exist_ok=True)
    proc = subprocess.run([sys.executable, "-m", "unittest", "-v", module],
                          cwd=tests, env=env, capture_output=True, text=True)
    out = proc.stdout + proc.stderr
    if SUMMARY_RE.search(out) is None:
        raise ProbeError("the arm's rows did not run at all:\n" + out[-4000:])
    failing = FAIL_RE.findall(out)
    # Preserve order, drop duplicates: unittest reports a row once.
    seen = []
    for row in failing:
        if row not in seen:
            seen.append(row)
    return seen, proc.returncode, out


def measure(workdir, name, script_text, test_file, support_file, module):
    """-> (failing rows, rc, the run's output) for one arm."""
    arm = build_arm(workdir, name, script_text, test_file, support_file)
    rows, rc, out = run_arm(arm, module)
    return rows, rc, out
