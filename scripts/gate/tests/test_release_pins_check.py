"""Self-tests for scripts/release_pins_check.py (offline: a fake podman on PATH).

The R43 failure (2026-11-30) is the fixture: the --full stage pinned
zstd-static=1.5.7-r2 after Alpine 3.23 had moved to 1.6.0-r1. The policy text
below is the shape `apk policy` printed in the pinned alpine:3.23 image.
"""
import importlib.util
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

_P = pathlib.Path(__file__).resolve().parents[2] / 'release_pins_check.py'
_spec = importlib.util.spec_from_file_location('release_pins_check', _P)
rpc = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(rpc)
REPO = _P.parent.parent

POLICY_R43 = """bash policy:
  5.3.3-r1:
    https://dl-cdn.alpinelinux.org/alpine/v3.23/main
zlib-static policy:
  1.4-r0:
    https://dl-cdn.alpinelinux.org/alpine/v3.23/main
zstd-static policy:
  1.6.0-r1:
    https://dl-cdn.alpinelinux.org/alpine/v3.23/main
"""


class ParseTests(unittest.TestCase):
    def test_policy_lists_fetchable_versions(self):
        self.assertEqual(rpc.parse_policy(POLICY_R43)['zstd-static'], ['1.6.0-r1'])

    def test_installed_only_version_is_not_fetchable(self):
        text = ('musl policy:\n  1.2.5-r9:\n    lib/apk/db/installed\n'
                '  1.2.5-r10:\n    https://dl-cdn.alpinelinux.org/alpine/v3.23/main\n')
        self.assertEqual(rpc.parse_policy(text)['musl'], ['1.2.5-r10'])

    def test_r43_drift_is_reported_with_the_index_version(self):
        rows = rpc.classify([('zstd-static', '1.5.7-r2'), ('bash', '5.3.3-r1')],
                            rpc.parse_policy(POLICY_R43))
        self.assertEqual(rows[0], ('DRIFT', 'zstd-static', '1.5.7-r2',
                                   'index carries 1.6.0-r1'))
        self.assertEqual(rows[1][0], 'OK')

    def test_a_package_gone_from_the_index_is_drift(self):
        # apk policy prints no block at all for a name the index lacks.
        rows = rpc.classify([('nosuchpkg', '1.0-r0')], rpc.parse_policy(POLICY_R43))
        self.assertEqual(rows[0], ('DRIFT', 'nosuchpkg', '1.0-r0', 'not in the index'))

    def test_pins_skip_comments_and_plain_assignments(self):
        text = ('LLD_VERSION=17.0.6\n'
                '# zstd-static=0.0.0-r0 in a comment\n'
                'PKGS="clang21=21.1.2-r2 libstdc++-dev=15.2.0-r2\n'
                '  zstd-static=1.6.0-r1"\n'
                'JOBS=${JOBS:-8}\n')
        self.assertEqual(rpc.pins(text), [('clang21', '21.1.2-r2'),
                                          ('libstdc++-dev', '15.2.0-r2'),
                                          ('zstd-static', '1.6.0-r1')])


class DerivedFromTheRealScripts(unittest.TestCase):
    """The check reads the release scripts; these pin what it derives from them."""

    def test_both_alpine_stages_are_found_with_digest_pinned_images(self):
        stages = rpc.stage_images((REPO / 'scripts/release_static.sh').read_text())
        scripts = sorted(s for _, _, s in stages)
        self.assertEqual(scripts, ['scripts/release_musl_bezelc.sh',
                                   'scripts/release_musl_stage.sh'])
        for _, image, _ in stages:
            self.assertRegex(image, r'@sha256:[0-9a-f]{64}$')

    def test_every_stage_pins_packages_once_each(self):
        for _, _, script in rpc.stage_images((REPO / 'scripts/release_static.sh').read_text()):
            p = rpc.pins((REPO / script).read_text())
            self.assertGreater(len(p), 5, script)
            names = [n for n, _ in p]
            self.assertEqual(len(names), len(set(names)), f'{script} pins a name twice')

    def test_a_stage_run_in_an_unpinned_image_is_a_derivation_error(self):
        with self.assertRaises(ValueError):
            rpc.stage_images('"$NOPE" sh /src/scripts/release_musl_x.sh\n')


class ExitCodes(unittest.TestCase):
    """main()'s 0 / 1 / 3 contract, which pregate.sh maps to PASS / WARN / SKIP."""

    def _repo(self, tmp, zstd_pin):
        s = pathlib.Path(tmp, 'scripts'); s.mkdir()
        img = 'docker.io/library/alpine@sha256:' + 'a' * 64
        (s / 'release_static.sh').write_text(
            f'ALPINE_BEZELC_IMAGE={img}\n'
            '"$ALPINE_BEZELC_IMAGE" sh /src/scripts/release_musl_bezelc.sh >log\n')
        (s / 'release_musl_bezelc.sh').write_text(
            f'PKGS="bash=5.3.3-r1 zlib-static=1.4-r0 zstd-static={zstd_pin}"\n')
        return tmp

    def _run(self, repo, podman_body):
        with tempfile.TemporaryDirectory() as bindir:
            if podman_body is not None:
                fake = pathlib.Path(bindir, 'podman')
                fake.write_text('#!/bin/sh\n' + podman_body)
                fake.chmod(0o755)
            env = dict(os.environ, PATH=bindir + os.pathsep + '/usr/bin:/bin')
            if podman_body is None:
                env['PATH'] = bindir  # no podman anywhere on PATH
            return subprocess.run([sys.executable, str(_P), '--repo', repo, '--timeout', '30'],
                                  capture_output=True, text=True, env=env)

    def _policy_body(self):
        return "cat <<'EOF'\n" + POLICY_R43 + "EOF\n"

    def test_pins_that_resolve_exit_0(self):
        with tempfile.TemporaryDirectory() as tmp:
            r = self._run(self._repo(tmp, '1.6.0-r1'), self._policy_body())
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn('all 3 pin(s) in 1 stage(s) resolve', r.stdout)

    def test_the_r43_drift_exits_1_and_names_the_pin(self):
        with tempfile.TemporaryDirectory() as tmp:
            r = self._run(self._repo(tmp, '1.5.7-r2'), self._policy_body())
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn('DRIFT scripts/release_musl_bezelc.sh: zstd-static=1.5.7-r2'
                      ' — index carries 1.6.0-r1', r.stdout)

    def test_an_unreachable_index_exits_3_not_drift(self):
        with tempfile.TemporaryDirectory() as tmp:
            r = self._run(self._repo(tmp, '1.5.7-r2'), 'echo "apk update failed"; exit 7\n')
        self.assertEqual(r.returncode, 3, r.stdout + r.stderr)
        self.assertIn('UNCHECKED', r.stdout)

    def test_no_podman_exits_3(self):
        with tempfile.TemporaryDirectory() as tmp:
            r = self._run(self._repo(tmp, '1.6.0-r1'), None)
        self.assertEqual(r.returncode, 3, r.stdout + r.stderr)
        self.assertIn('podman is not on PATH', r.stdout)


if __name__ == '__main__':
    unittest.main()
