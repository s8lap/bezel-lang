"""scripts/ratchet_sweep.sh must not report a GREEN ratchet as RED.

The sweep asks every checker it runs for the ratchet identity (#10365): a
checker that printed no identity is a FAIL, not a PASS, because a verdict
that names no tree cannot be traced to one.  The question was asked on the
bytes the checker printed, and it was asked with a PIPE:

    if ! printf '%s\\n' "$out" | grep -qE '<the identity>'; then ... FAIL ...

`grep -q` exits at the FIRST match and closes the read end of the pipe, so a
checker whose output is longer than a pipe holds still has bytes to write: it
dies of SIGPIPE (141), and `set -o pipefail` hands the PIPELINE's status to
the caller.  The caller reads "no identity" for a checker that printed one,
and the sweep turns a GREEN ratchet into a RED -- "do NOT launch a gate" on a
tree whose ratchets are all green.

MEASURED (scripts/gate/tests/test_ratchet_sweep_sigpipe.py, and the sweep's
own tree): a checker whose output is 1115 bytes missed its identity 1 time in
1500 runs; one of 829 KB missed it in EVERY run.  The rows here pin the
deterministic end of that: the fake checker prints the identity FIRST and
then a megabyte, so the pipe form misses it EVERY time -- the row is RED on
the base, every time, not once in a while.

The fix is a here-string (`grep -qE '<the identity>' <<<"$out"`): no pipe, no
producer to kill, and the same bytes are matched.  The second row pins what
the fix must NOT change: a checker that prints NO identity is still a FAIL.
"""

import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

SCRIPTS = pathlib.Path(__file__).resolve().parents[2]

# The identity is the FIRST line, and a megabyte follows it.  A pipe holds
# 64 KiB, so the producer is certain to still have bytes to write when
# `grep -q` exits at the first match: the SIGPIPE is not a race here, it is
# the certain shape.
LOUD = '''import sys

# The identity FIRST: `grep -q` matches it and exits at once, so everything
# below it is still unwritten when the pipe closes.
print("[tree=/tmp/loud @ 0123456789ab checker=check_loud dirty=no]")
sys.stdout.write("filler line that goes on and on and on so the output grows past a pipe\\n" * 20000)
sys.stdout.flush()
'''

# A checker that prints no identity at all: the sweep must still call it a
# FAIL (#10365).  This row is GREEN on the base -- it is the control that
# says the fix did not weaken the check, not a row that pins the bug.
SILENT = '''import sys

print("check_silent: OK (count=0)")
sys.stdout.write("filler\\n" * 20000)
sys.stdout.flush()
'''


class RatchetSweepSigpipe(unittest.TestCase):
    """The sweep's identity question must not be a false miss."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix='ratchet-sigpipe-')
        self.addCleanup(tmp.cleanup)
        base = pathlib.Path(tmp.name)
        self.repo = base / 'repo'
        self.store = base / 'store'
        self.env = {k: v for k, v in os.environ.items()
                    if not k.startswith(('GIT_', 'BEZEL'))}
        self.env.update(HOME=str(base), GIT_CONFIG_NOSYSTEM='1',
                        BEZEL_RATCHET_SWEEP_STORE=str(self.store))
        scripts = self.repo / 'scripts'
        scripts.mkdir(parents=True)
        for name in ('ratchet_sweep.sh', 'ratchet_sweep_store.py',
                     'ratchet_identity.py'):
            shutil.copy2(SCRIPTS / name, scripts / name)
        (scripts / 'gate_full_cycle.sh').write_text(
            'python3 scripts/check_loud.py --strict\n')
        (scripts / 'check_loud.py').write_text(LOUD)
        (self.repo / '.gitignore').write_text('/build/\n__pycache__/\n*.o\n')
        (self.repo / 'src').mkdir()
        (self.repo / 'src' / 'a.cpp').write_text('int a;\n')
        self.git('init', '-q', '-b', 'main')
        self.git('add', '.')
        self.git('commit', '-q', '-m', 'first')

    def git(self, *args):
        subprocess.run(['git', '-c', 'user.name=t', '-c', 'user.email=t@example.com', *args],
                       cwd=self.repo, env=self.env, check=True, capture_output=True)

    def sweep(self):
        return subprocess.run(['bash', 'scripts/ratchet_sweep.sh', '--fresh'],
                              cwd=self.repo, env=self.env,
                              capture_output=True, text=True, timeout=300)

    def test_a_checker_that_printed_its_identity_is_not_a_red(self):
        """The row that is RED on the base, EVERY time.

        The fake checker prints the identity and then a megabyte.  On the base
        the sweep asks the question down a pipe, the producer dies of SIGPIPE,
        `pipefail` turns that into "no identity", and the sweep reports a
        GREEN checker as FAIL -- the tree is refused with "do NOT launch a
        gate".
        """
        r = self.sweep()
        self.assertNotIn('printed NO ratchet identity', r.stdout,
                         'the sweep called a checker RED for the wrong reason:\n'
                         + r.stdout + r.stderr)
        self.assertRegex(r.stdout, r'(?m)^check_loud +PASS$')
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        last = r.stdout.splitlines()[-1]
        self.assertRegex(last, r'^ratchet_sweep: 1/1 PASS')

    def test_a_checker_that_printed_no_identity_is_still_a_red(self):
        """The control: the fix must not weaken the question (#10365).

        A checker that prints no identity is still a FAIL, and the sweep must
        still say so by name -- that is the rule the pipe form was there to
        enforce.
        """
        (self.repo / 'scripts' / 'check_loud.py').write_text(SILENT)
        r = self.sweep()
        self.assertIn('printed NO ratchet identity', r.stdout,
                      r.stdout + r.stderr)
        self.assertRegex(r.stdout, r'(?m)^check_loud +FAIL$')
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        last = r.stdout.splitlines()[-1]
        self.assertRegex(last, r'^ratchet_sweep: 1 of 1 RED')


if __name__ == '__main__':
    unittest.main()
