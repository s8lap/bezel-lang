"""scripts/ratchet_sweep.sh reuses a stored PASS only for the SAME state.

The sweep decides what may land, so every row here is about one question: can a
stored result hide a red check?  The tree is a synthetic repository with the
real sweep, the real store and one stub checker that logs each run, so "it ran"
and "it was reused" are measured, not read off a message.
"""

import os
import pathlib
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest

SCRIPTS = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(SCRIPTS))
import ratchet_sweep_store as store  # noqa: E402

# Logs its run, then does what $STUB_MODE says. Neither variable is in the key,
# so a test can make the SAME state answer differently.
STUB = '''import os, sys, time
with open(os.environ["STUB_LOG"], "a") as fh:
    fh.write("run\\n")
mode = os.environ.get("STUB_MODE", "green")
if mode == "red":
    print("check_stub: ROSE")
    sys.exit(1)
if mode.startswith("exit"):
    print("check_stub: did not measure")
    sys.exit(int(mode[4:]))
if mode == "hang":
    time.sleep(120)
if mode == "slow":
    time.sleep(3)
if mode == "touch-and-restore":
    # The mtime goes back too: only the ctime shows that the file changed.
    text, st = open("src/a.cpp").read(), os.stat("src/a.cpp")
    for t in ("int changed;\\n", text):
        with open("src/a.cpp", "w") as fh:
            fh.write(t)
    os.utime("src/a.cpp", ns=(st.st_atime_ns, st.st_mtime_ns))
print("check_stub: OK (count=0) [tree=/tmp/stub @ abc1234567 checker=0123456789ab dirty=no]")
'''


@unittest.skipUnless(os.path.exists(store.RPMDB), 'the store is off without an rpm database')
class RatchetSweepReuse(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix='ratchet-reuse-')
        self.addCleanup(tmp.cleanup)
        base = pathlib.Path(tmp.name)
        self.repo, self.store, self.log = base / 'repo', base / 'store', base / 'runs'
        self.env = {k: v for k, v in os.environ.items()
                    if not k.startswith(('GIT_', 'BEZEL'))}
        self.env.update(HOME=str(base), STUB_LOG=str(self.log),
                        GIT_CONFIG_NOSYSTEM='1',
                        BEZEL_RATCHET_SWEEP_STORE=str(self.store))
        scripts = self.repo / 'scripts'
        scripts.mkdir(parents=True)
        for name in ('ratchet_sweep.sh', 'ratchet_sweep_store.py',
                     'ratchet_identity.py', 'check_internal_residual.py'):
            shutil.copy2(SCRIPTS / name, scripts / name)
        (scripts / 'gate_full_cycle.sh').write_text('python3 scripts/check_stub.py --strict\n')
        (scripts / 'check_stub.py').write_text(STUB)
        (self.repo / '.gitignore').write_text('/build/\n__pycache__/\n*.o\n')
        (self.repo / 'src').mkdir()
        (self.repo / 'src' / 'a.cpp').write_text('int a;\n')
        self.git('init', '-q', '-b', 'main')
        self.commit('first')
        self.bezelc = self.repo / 'build' / 'bezelc'
        self.bezelc.parent.mkdir()
        self.write_bezelc('one')

    def git(self, *args):
        subprocess.run(['git', '-c', 'user.name=t', '-c', 'user.email=t@example.com', *args],
                       cwd=self.repo, env=self.env, check=True, capture_output=True)

    def commit(self, message, *extra):
        self.git('add', '.')
        self.git('commit', '-q', '-m', message, *extra)

    def write_bezelc(self, text):
        self.bezelc.write_text(text)
        self.bezelc.chmod(0o755)

    def sweep(self, *args, mode='green'):
        return subprocess.run(['bash', 'scripts/ratchet_sweep.sh', *args], cwd=self.repo,
                              env={**self.env, 'STUB_MODE': mode},
                              capture_output=True, text=True, timeout=120)

    def start(self, mode):
        proc = subprocess.Popen(['bash', 'scripts/ratchet_sweep.sh'], cwd=self.repo,
                                env={**self.env, 'STUB_MODE': mode}, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                start_new_session=True)

        def stop():
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            proc.communicate()
        self.addCleanup(stop)
        return proc

    def runs(self):
        return len(self.log.read_text().splitlines()) if self.log.exists() else 0

    def wait_for_runs(self, count):
        deadline = time.time() + 60
        while self.runs() < count:
            self.assertLess(time.time(), deadline, 'the checker did not start')
            time.sleep(0.05)

    def assert_green(self, result, runs, reused):
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(self.runs(), runs, result.stdout + result.stderr)
        self.assertRegex(result.stdout, r'(?m)^check_stub +PASS$')
        last = result.stdout.splitlines()[-1]
        self.assertRegex(last, r'^ratchet_sweep: 1/1 PASS \[tree=%s @ [0-9a-f]+ '
                               r'checker=[0-9a-f]+ dirty=(yes|no)\]' % re.escape(str(self.repo)))
        self.assertEqual(' reused: measured ' in last, reused, last)

    def stored(self):
        return sorted(self.store.glob('*.json')) if self.store.exists() else []

    # --- the hit, and the ways to refuse one ---------------------------------

    def test_a_clean_unchanged_state_is_reused(self):
        self.assert_green(self.sweep(), 1, False)
        self.assert_green(self.sweep(), 1, True)

    def test_fresh_runs_and_the_quiet_hit_prints_no_row(self):
        self.sweep()
        self.assert_green(self.sweep('--fresh'), 2, False)
        quiet = self.sweep('--quiet')
        self.assertNotRegex(quiet.stdout, r'(?m)PASS$')
        self.assertIn('1/1 PASS', quiet.stdout)
        self.assertEqual(self.runs(), 2)

    def test_an_unknown_argument_is_refused(self):
        self.assertEqual(self.sweep('--frsh').returncode, 2)
        self.assertEqual(self.runs(), 0)

    def test_a_dirty_tree_is_neither_served_nor_stored(self):
        self.sweep()
        for path, text in (('src/a.cpp', 'int b;\n'), ('src/new.cpp', 'int n;\n'),
                           ('src/ignored.o', 'x')):
            with self.subTest(path=path):
                before = self.runs()
                target = self.repo / path
                old = target.read_text() if target.exists() else None
                target.write_text(text)
                self.write_bezelc('one')    # not stale: the tree alone decides
                self.assert_green(self.sweep(), before + 1, False)
                self.assertEqual(len(self.stored()), 1)
                target.write_text(old) if old is not None else target.unlink()
                self.write_bezelc('one')
                self.assert_green(self.sweep(), before + 1, True)

    def test_an_edit_the_index_hides_is_not_served(self):
        self.sweep()
        self.git('update-index', '--assume-unchanged', 'src/a.cpp')
        (self.repo / 'src' / 'a.cpp').write_text('int hidden;\n')
        self.write_bezelc('one')
        self.assert_green(self.sweep(), 2, False)

    def test_a_changed_tree_or_message_runs(self):
        self.sweep()
        (self.repo / 'src' / 'a.cpp').write_text('int b;\n')
        self.commit('second')
        self.write_bezelc('one')
        self.assert_green(self.sweep(), 2, False)
        # The same tree under another message: check_commit_trailers reads it.
        self.commit('other words', '--amend')
        self.assert_green(self.sweep(), 3, False)

    def test_a_moved_origin_main_runs(self):
        self.sweep()
        self.git('update-ref', 'refs/remotes/origin/main', 'HEAD')
        self.assert_green(self.sweep(), 2, False)

    def test_a_changed_bezelc_or_compile_database_runs(self):
        self.sweep()
        self.write_bezelc('two')
        self.assert_green(self.sweep(), 2, False)
        (self.repo / 'build' / 'compile_commands.json').write_text('[]')
        self.assert_green(self.sweep(), 3, False)

    def test_a_stale_bezelc_is_not_served(self):
        self.sweep()
        os.utime(self.bezelc, (1, 1))
        result = self.sweep()
        self.assert_green(result, 2, False)
        self.assertIn('refuses this bezelc', result.stderr)

    def test_a_changed_environment_runs(self):
        self.sweep()
        self.env['BEZEL_ANYTHING'] = '1'
        self.assert_green(self.sweep(), 2, False)

    def test_another_compiler_behind_the_same_clang_runs(self):
        """ccache is the clang++ in PATH: its file says nothing about clang."""
        tools = self.repo.parent / 'tools'
        tools.mkdir()
        says = self.repo.parent / 'says'
        (tools / 'clang++').write_text('#!/bin/sh\ncat "%s"\n' % says)
        (tools / 'clang++').chmod(0o755)
        self.env['PATH'] = '%s:%s' % (tools, self.env['PATH'])
        says.write_text('clang version 23\nInstalledDir: /one\n')
        self.sweep()
        self.assert_green(self.sweep(), 1, True)
        says.write_text('clang version 23\nInstalledDir: /two\n')
        self.assert_green(self.sweep(), 2, False)

    def test_a_damaged_or_old_entry_runs(self):
        self.sweep()
        entry = self.stored()[0]
        good = entry.read_text()
        for bad in ('', '{}', good.replace('check_stub', 'check_gone'),
                    re.sub(r'"at": \d+', '"at": 1', good)):
            with self.subTest(bad=bad[:20]):
                before = self.runs()
                entry.write_text(bad)
                self.assert_green(self.sweep(), before + 1, False)

    # --- a RED ----------------------------------------------------------------

    def test_a_red_is_not_stored_and_bars_the_state(self):
        for _ in range(2):
            result = self.sweep(mode='red')
            self.assertEqual(result.returncode, 1)
            self.assertIn('1 of 1 RED', result.stdout)
        self.assertEqual((self.runs(), self.stored()), (2, []))
        # The same state green afterwards: a checker that fails sometimes.
        self.assert_green(self.sweep(), 3, False)
        self.assert_green(self.sweep(), 4, False)

    def test_a_fresh_red_removes_the_stored_pass(self):
        self.sweep()
        self.assertEqual(self.sweep('--fresh', mode='red').returncode, 1)
        self.assertEqual(self.stored(), [])
        self.assertEqual(self.sweep(mode='red').returncode, 1)

    def test_a_red_that_cannot_be_written_leaves_no_pass(self):
        # As when the store fails while the sweep runs: the call of `red` is lost.
        script = self.repo / 'scripts' / 'ratchet_sweep.sh'
        text = script.read_text()
        self.assertEqual(text.count('"$STORE" red '), 1)
        script.write_text(text.replace('"$STORE" red ', '/nonexistent red '))
        self.commit('a store that loses the RED')
        self.sweep()
        self.assertEqual(len(self.stored()), 1)
        result = self.sweep('--fresh', mode='red')
        self.assertEqual((result.returncode, self.runs()), (1, 2), result.stderr)
        self.assertEqual(self.stored(), [])

    def test_a_checker_that_did_not_measure_does_not_bar_the_state(self):
        for i, code in enumerate(('124', '137', '2')):
            with self.subTest(code=code):
                self.write_bezelc('state %s' % code)
                result = self.sweep(mode='exit' + code)
                self.assertEqual(result.returncode, 1)
                self.assertIn('1 of 1 RED', result.stdout)
                self.assert_green(self.sweep(), 3 * i + 2 - i, False)
                self.assert_green(self.sweep(), 3 * i + 2 - i, True)

    def test_a_tree_edited_and_restored_during_the_sweep_is_not_stored(self):
        result = self.sweep(mode='touch-and-restore')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('src/a.cpp changed during the sweep', result.stderr)
        self.assertEqual(self.stored(), [])

    # --- two sweeps of one state ---------------------------------------------

    def test_the_second_waits_and_reuses(self):
        first = self.start('slow')
        self.wait_for_runs(1)
        self.assert_green(self.sweep(), 1, True)
        self.assertEqual(first.wait(timeout=60), 0)

    def test_a_killed_holder_does_not_block(self):
        holder = self.start('hang')
        self.wait_for_runs(1)
        os.kill(holder.pid, signal.SIGKILL)     # its checker lives on
        began = time.time()
        self.assert_green(self.sweep(), 2, False)
        self.assertLess(time.time() - began, 60)

    # --- the store's bounds, and the gate --------------------------------------

    def test_the_store_is_bounded(self):
        with tempfile.TemporaryDirectory() as tmp:
            now = time.time()
            for i in range(store.MAX_ENTRIES + 5):
                path = os.path.join(tmp, '%064x.json' % i)
                open(path, 'w').close()
                os.utime(path, (now - i, now - i))
            old = os.path.join(tmp, 'f' * 64 + '.red')
            open(old, 'w').close()
            os.utime(old, (1, 1))
            store.prune(tmp)
            left = sorted(os.listdir(tmp))
            self.assertEqual(left, ['%064x.json' % i for i in range(store.MAX_ENTRIES)])

    def test_pregate_never_reuses(self):
        calls = [l for l in (SCRIPTS / 'pregate.sh').read_text().splitlines()
                 if 'ratchet_sweep.sh' in l and not l.lstrip().startswith('#')]
        self.assertEqual(calls, ['run_bg ratchets scripts/ratchet_sweep.sh --fresh'])

    def test_the_runbook_sweeps_fresh_before_a_gate(self):
        text = (SCRIPTS.parent / 'docs/ops/coordinator-runbook.md').read_text()
        for words in ('Run **`scripts/ratchet_sweep.sh%s`**',
                      're-run `scripts/ratchet_sweep.sh%s` before the gate'):
            self.assertTrue(words % ' --fresh' in text and words % '' not in text, words)


if __name__ == '__main__':
    unittest.main()
