#!/usr/bin/env python3
"""release_pins_check.py — do the release build's pinned Alpine packages still resolve?

WHY. The --full release build installs exact package versions (`apk add
zstd-static=1.5.7-r2 …`) inside digest-pinned Alpine images. The image digest
fixes the base system, but `apk add` resolves against the LIVE mirror index,
and Alpine's mirrors keep only the newest build of each package on a branch.
When a pinned version is superseded it disappears, and the release build fails
at `apk add`. R43 met this AFTER its final gate had pushed (2026-11-30): the
pre-release failed on `zstd-static=1.5.7-r2` (Alpine 3.23 moved to 1.6.0-r1),
and because scripts/publish_release.sh builds only from the pushed origin/main,
the one-line pin bump (c81a9e5f9) cost a whole extra gate. This check finds
that drift in seconds, BEFORE a gate, so the bump can ride the haul.

WHAT. Everything is derived from the release scripts themselves, so the check
cannot drift from what the build runs:
  * scripts/release_static.sh names each stage's image by digest
    (`ALPINE_IMAGE=docker.io/library/alpine@sha256:…`) and runs each stage as
    `"$ALPINE_IMAGE" sh /src/scripts/release_musl_stage.sh`;
  * each stage script pins packages as `name=version-rN` tokens.
For each image, one throwaway `podman run --rm IMAGE` does `apk update` and
`apk policy <every pinned name>`, and each pin is reported:
  OK     the pinned version is in the live index;
  DRIFT  it is not: the line names what the index carries now (or "not in the
         index" when the package itself is gone).

Exit status: 0 every pin resolves; 1 at least one DRIFT; 2 the checker itself
crashed (a defect here, never drift); 3 the check could not
run (no podman, no network, an image or the index could not be fetched). The
caller decides what each means: scripts/pregate.sh reports 1 as WARN and 3 as
SKIP, and only `pregate.sh --release` (a gate that will cut a release) turns
either into FAIL.

Usage: scripts/release_pins_check.py [--repo PATH] [--timeout SECONDS]
"""
import argparse
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

# `"$ALPINE_IMAGE" sh /src/scripts/release_musl_stage.sh` in release_static.sh.
STAGE_RE = re.compile(r'"\$(\w+)"\s+sh\s+/src/(scripts/release_\w+\.sh)')
# `ALPINE_IMAGE=docker.io/library/alpine@sha256:<64 hex>`.
IMAGE_RE = re.compile(r'^(\w+)=(\S+@sha256:[0-9a-f]{64})\s*$', re.M)
# An Alpine package pin: every Alpine version carries a `-rN` package release,
# which keeps shell assignments such as `LLD_VERSION=17.0.6` out of the match.
PIN_RE = re.compile(r'(?<![\w$.+-])([a-z0-9][a-z0-9+._-]*)=([0-9][0-9A-Za-z.+_~-]*-r[0-9]+)(?![\w.+-])')

EXIT_OK, EXIT_DRIFT, EXIT_UNCHECKED = 0, 1, 3


def stage_images(release_static_text):
    """[(image_var, image_ref, stage_script)] for every Alpine stage, in order."""
    images = dict(IMAGE_RE.findall(release_static_text))
    out = []
    for var, script in STAGE_RE.findall(release_static_text):
        if var not in images:
            raise ValueError(f'release_static.sh runs {script} in ${var}, '
                             f'which is not assigned a digest-pinned image')
        out.append((var, images[var], script))
    return out


def pins(script_text):
    """[(name, version)] pinned in a stage script, comments ignored, in order."""
    found = []
    for line in script_text.splitlines():
        code = line.split('#', 1)[0]
        found.extend(PIN_RE.findall(code))
    return found


def parse_policy(text):
    """{name: [versions available from a repository]} from `apk policy` output.

    The format (apk-tools 2.14, measured on alpine 3.23):
        zstd-static policy:
          1.6.0-r1:
            https://dl-cdn.alpinelinux.org/alpine/v3.23/main
    An installed-only version is listed under `lib/apk/db/installed`, not a
    URL, and does not count: the build needs the version to be FETCHABLE. A
    name the index does not know produces no block at all.
    """
    avail = {}
    name = ver = None
    for line in text.splitlines():
        m = re.match(r'^(\S+) policy:$', line)
        if m:
            name, ver = m.group(1), None
            avail.setdefault(name, [])
            continue
        m = re.match(r'^  (\S+):$', line)
        if m and name is not None:
            ver = m.group(1)
            continue
        if name is not None and ver is not None and re.match(r'^    \S+://', line):
            if ver not in avail[name]:
                avail[name].append(ver)
    return avail


def classify(pinned, avail):
    """[(status, name, pinned_version, detail)] — status is OK or DRIFT."""
    rows = []
    for name, ver in pinned:
        have = avail.get(name, [])
        if ver in have:
            rows.append(('OK', name, ver, ''))
        elif have:
            rows.append(('DRIFT', name, ver, 'index carries ' + ', '.join(have)))
        else:
            rows.append(('DRIFT', name, ver, 'not in the index'))
    return rows


def query(image, names, timeout):
    """(ok, policy_text_or_error) from one throwaway container."""
    cmd = ['podman', 'run', '--rm', image, 'sh', '-c',
           'apk update >/dev/null 2>&1 || { echo "apk update failed"; exit 7; }; '
           'apk policy "$@"', 'sh', *names]
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        return False, f'timed out after {timeout}s'
    if r.returncode != 0:
        err = (r.stdout + r.stderr).strip().splitlines()
        return False, f'rc={r.returncode}: ' + (err[-1] if err else 'no output')
    return True, r.stdout


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n', 1)[0])
    ap.add_argument('--repo', default=str(ROOT))
    ap.add_argument('--timeout', type=int, default=240,
                    help='per-image limit in seconds (pull + apk update)')
    a = ap.parse_args(argv)
    repo = pathlib.Path(a.repo)

    try:
        stages = stage_images((repo / 'scripts/release_static.sh').read_text())
        if not stages:
            raise ValueError('release_static.sh runs no Alpine stage this check recognises')
        plan = []
        for var, image, script in stages:
            p = pins((repo / script).read_text())
            if not p:
                raise ValueError(f'{script} pins no packages this check recognises')
            plan.append((var, image, script, p))
    except (OSError, ValueError) as e:
        # A parse failure is a defect in this check or the scripts, not drift.
        print(f'release_pins_check: cannot derive the pins: {e}')
        return EXIT_UNCHECKED

    if shutil.which('podman') is None:
        print('release_pins_check: UNCHECKED — podman is not on PATH')
        return EXIT_UNCHECKED

    drift = unchecked = 0
    for var, image, script, p in plan:
        short = image.split('@sha256:')[0] + '@' + image.split('@sha256:')[1][:12]
        ok, text = query(image, sorted({n for n, _ in p}), a.timeout)
        if not ok:
            print(f'UNCHECKED {script} (${var} = {short}): {text}')
            unchecked += 1
            continue
        for status, name, ver, detail in classify(p, parse_policy(text)):
            tail = f' — {detail}' if detail else ''
            print(f'{status:<5} {script}: {name}={ver}{tail}')
            drift += status == 'DRIFT'

    total = sum(len(p) for *_, p in plan)
    if drift:
        print(f'release_pins_check: {drift} of {total} pin(s) DRIFTED — the --full '
              f'release build would fail at apk add; bump them (precedent c81a9e5f9)')
        return EXIT_DRIFT
    if unchecked:
        print(f'release_pins_check: UNCHECKED — {unchecked} stage(s) could not be queried')
        return EXIT_UNCHECKED
    print(f'release_pins_check: OK — all {total} pin(s) in {len(plan)} stage(s) resolve')
    return EXIT_OK


if __name__ == '__main__':
    # An unexpected exception must not read as DRIFT (Python's own exit
    # status for a traceback is 1): exit 2, a checker defect.
    try:
        sys.exit(main())
    except Exception:  # noqa: BLE001 — report, never masquerade as drift
        import traceback
        traceback.print_exc()
        sys.exit(2)
