"""scripts/dev_heavy.sh starts its command in a scope of its own, arguments intact.

These rows use the real systemd user manager: the two defects were in what
systemd-run does with our arguments, which a stub would only repeat back.
"""

import os
import pathlib
import subprocess
import sys
import unittest

SCRIPTS = pathlib.Path(__file__).resolve().parents[2]
DEV_HEAVY = str(SCRIPTS / 'dev_heavy.sh')


def user_manager():
    try:
        return subprocess.run(['systemctl', '--user', 'show', '-p', 'Version'],
                              capture_output=True, timeout=30).returncode == 0
    except (OSError, subprocess.SubprocessError):
        return False


@unittest.skipUnless(user_manager(), 'needs a systemd user manager')
class DevHeavyScope(unittest.TestCase):
    def heavy(self, kind, *argv):
        env = {**os.environ, 'BEZEL_ALLOW_TMPFS_CCACHE': '1'}
        env.pop('x', None)
        r = subprocess.run([DEV_HEAVY, kind, *argv], env=env, text=True,
                           capture_output=True, timeout=120)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        return r

    def test_a_nested_call_gets_its_own_scope(self):
        # Each level execs the next, so all of them have one pid.
        for kind in ('probe', 'suite'):
            with self.subTest(kind=kind):
                r = self.heavy(kind, DEV_HEAVY, kind, 'cat', '/proc/self/cgroup')
                self.assertRegex(r.stdout, r'bezel-heavy-\d+-\d+\.scope')

    def test_a_command_may_exec_systemd_run_itself(self):
        # The shape of tests/conformance/conformance.py, enter_run_cage().
        code = ('import os; os.execvp("systemd-run", ["systemd-run", "--user", '
                '"--scope", "-q", "--", "echo", "inner"])')
        self.assertEqual(self.heavy('probe', sys.executable, '-c', code).stdout, 'inner\n')

    def test_a_dollar_in_an_argument_reaches_the_command(self):
        for kind in ('probe', 'suite'):
            with self.subTest(kind=kind):
                r = self.heavy(kind, 'bash', '-c', 'x=5; echo "$x ${x} $$x"')
                self.assertRegex(r.stdout, r'^5 5 \d+x\n$')
                self.assertEqual(r.stderr, '')


if __name__ == '__main__':
    unittest.main()
