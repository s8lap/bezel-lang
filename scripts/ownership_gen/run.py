#!/usr/bin/env python3
"""run.py -- compile and run every generated ownership-oracle cell under ASan.

USAGE
    scripts/dev_heavy.sh probe python3 scripts/ownership_gen/run.py \\
        --bezelc PATH --cells DIR --out RESULTS.tsv [--jobs 4] [--filter SUBSTR]
        [--work DIR] [--keep] [--rerun-leaks 2] [--no-token]

    DIR is gen.py's output directory (it reads DIR/manifest.tsv).  Every cell
    is compiled with `bezelc --sanitize=address --link=system` and run with
    `ASAN_OPTIONS=detect_leaks=1:exitcode=86`.  The compile goes through
    scripts/build_token.sh, so it takes a token from the machine-wide build
    jobserver like every other compile on the box; run the whole script under
    `scripts/dev_heavy.sh probe` so its CPU and memory are capped with the
    other probes.

PER CELL (one TSV row, in manifest order)
    class        the verdict, by precedence:
                   ice      the compiler crashed (signal, or no diagnostic)
                   reject   the compiler rejected the program (every cell is
                            legal per the spec, so this is an over-rejection)
                   uaf      ASan heap-use-after-free
                   dfree    ASan double-free
                   asan     any other ASan error (its kind is in `asan`)
                   crash    the program exited non-zero with no ASan report
                            other than a leak
                   wrong    stdout differs from the spec-derived expected value
                   leak     LSan reported a leak (the minimum over the reruns)
                   clean    none of the above
    compile_rc, run_rc, stdout (first line, 40 chars), expected, leak_bytes,
    leak_allocs, asan (the ASan error kind), diag (the first error line).

    A cell that leaks is re-run (not recompiled) up to --rerun-leaks more
    times and keeps the SMALLEST leak, so one run's LSan noise does not move a
    cell; a cell clean on any run is clean.

EXIT STATUS
    0 the table was written (whatever it says); 2 usage / infrastructure error,
    including a REFUSED run: the ASan canary did not report its leak (see
    below), so this build's sanitizer was not measured.

THE ASAN CANARY
    Before it measures anything, run.py compiles `canary/leak.bzl` - a tiny
    program that leaks ON PURPOSE - with the same `--sanitize=address
    --link=system` flags the cells use, and runs it with
    `ASAN_OPTIONS=detect_leaks=1:exitcode=86`.  If the leak is NOT
    reported, run.py ABORTS (exit 2) and writes no table.

    WHY.  This oracle is the acceptance gate for the #9543 migration, and it
    trusts a cell that comes back `clean`.  A build that silently lost its
    sanitizer support compiles every cell WITHOUT instrumentation, so every
    leak and every use-after-free reads as `clean`: `diff.py` finds no
    failing move and exits 0, and the gate passes a build it never measured.
    The canary's leak comes from libc's `malloc` through an FFI declaration
    (spec §32.1), so it is a property of the PROGRAM and not of the
    ownership machinery the campaign changes - it cannot be "fixed" by the
    campaign the way a Bezel-level leak can.

    `--illegal` mode is EXEMPT: it compiles with `-c` and never EXECUTES
    anything, so there is no leak to observe there, and the sanitizer is not
    part of that table's verdicts.

--illegal
    Compiles (`-c`, no run) the cells gen.py pruned as ILLEGAL per the spec
    (DIR/illegal.tsv) instead.  Each must be rejected: class `rejected`, or
    `accepted` -- a silent acceptance of a program the spec rejects -- or `ice`.

    A rejection must be a DIAGNOSTIC: a located diagnostic line
    (`path:line:col: text`, the compiler's canonical form), not merely a
    non-zero exit.  A compiler that CRASHES exits non-zero too, and a crash
    is not a rejection: it would read as "the spec's rejection is enforced"
    when nothing was measured.  A compile that fails with no located
    diagnostic is therefore classed `ice`, not `rejected`.

    The ASan canary does NOT run in this mode: this mode compiles with `-c`
    and never executes anything, and the canary's check is about a RUN.
"""
import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TOKEN = os.path.join(ROOT, 'scripts', 'build_token.sh')

# The ASan canary: a tiny program that leaks ON PURPOSE.  See `asan_canary`.
CANARY_SRC = os.path.join(HERE, 'canary', 'leak.bzl')

COLUMNS = ('cell', 'family', 'value_kind', 'producer', 'position', 'flow', 'class',
           'compile_rc', 'run_rc', 'stdout', 'expected', 'leak_bytes', 'leak_allocs',
           'asan', 'diag')

# ASan's exit code is set to this, so a run that only leaks is told apart from a
# program that exits non-zero by itself.
LEAK_EXIT = 86
LEAK_RE = re.compile(r'SUMMARY: AddressSanitizer: (\d+) byte\(s\) leaked in (\d+) allocation\(s\)')
ASAN_RE = re.compile(r'ERROR: AddressSanitizer: (attempting double-free|[A-Za-z-]+)')

# The canary's leak report.  `LEAK_RE` matches the SUMMARY line; this one
# matches the banner LeakSanitizer prints above it.  The canary is refused
# unless BOTH are there, so a program that merely exits 86 cannot pass as a
# leak report.
LEAK_BANNER = 'LeakSanitizer: detected memory leaks'

# A LOCATED DIAGNOSTIC.  The compiler's canonical form is
# `path:line:col: <text>` (src/driver/Driver.cpp:53-66) and only a WARNING
# carries a severity prefix ("warning: "), so an ERROR line is a located line
# whose text is neither a warning nor a note.  A line that spells the
# severity out ("error: ") is accepted too.
LOCATED_DIAG_RE = re.compile(
    r'^(?P<file>[^\s].*?):(?P<line>\d+):(?P<col>\d+):\s*'
    r'(?P<sev>error:\s*|warning:\s*|note:\s*)?(?P<msg>\S.*)$', re.MULTILINE)


def read_manifest(cells_dir, name='manifest.tsv'):
    rows = []
    with open(os.path.join(cells_dir, name), encoding='utf-8') as f:
        head = f.readline().rstrip('\n').split('\t')
        for line in f:
            rows.append(dict(zip(head, line.rstrip('\n').split('\t'))))
    return rows


def classify_run(rc, stdout, stderr, expected):
    """-> (class, stdout_first, leak_bytes, leak_allocs, asan_kind).  Pure: the self-test drives it."""
    first = (stdout.splitlines() or [''])[0][:40]
    m = ASAN_RE.search(stderr)
    asan = ''
    if m:
        kind = m.group(1)
        asan = 'heap-use-after-free' if kind.startswith('heap-use-after-free') else kind
        if kind.startswith('attempting double-free'):
            asan = 'double-free'
    lb = la = 0
    for lm in LEAK_RE.finditer(stderr):
        lb += int(lm.group(1))
        la += int(lm.group(2))
    if asan == 'heap-use-after-free':
        cls = 'uaf'
    elif asan == 'double-free':
        cls = 'dfree'
    elif asan:
        cls = 'asan'
    elif rc != 0 and not (la and rc == LEAK_EXIT):
        cls = 'crash'
    elif stdout.strip() != expected:
        cls = 'wrong'
    elif la:
        cls = 'leak'
    else:
        cls = 'clean'
    return cls, first, lb, la, asan


def classify_compile(rc, out):
    """-> (class or None, first diagnostic line).  None means it compiled."""
    if rc == 0:
        return None, ''
    diag = ''
    lines = out.splitlines()
    # the first located diagnostic that is not a warning or a note; else any line
    for line in lines:
        if re.search(r'\.bzl:\d+:\d+: ', line) and not re.search(r'\.bzl:\d+:\d+: (warning|note): ', line):
            diag = line.strip()
            break
    if not diag:
        diag = next((l.strip() for l in lines if l.strip()), '')
    diag = re.sub(r'^\S*\.bzl:', '', diag)[:200]
    if rc < 0 or rc >= 128 or not diag or 'internal' in diag.lower() or 'Assertion' in out:
        return 'ice', diag or ('signal %d' % -rc if rc < 0 else 'rc %d' % rc)
    return 'reject', diag


def located_error(out):
    """-> the first LOCATED, non-warning diagnostic in `out`, or ''.

    WHY.  `--illegal` mode must decide that a program the spec rejects was
    rejected BY A DIAGNOSTIC, not merely that the compiler exited non-zero.
    A compiler that CRASHES exits non-zero too, and a crash is not a
    rejection - it would read as "the spec's rejection is enforced" when
    nothing was measured.

    The compiler renders a diagnostic as `path:line:col: text` and gives
    only a WARNING a severity prefix ("warning: "), so a warning or a note
    is not a rejection either.  Pure: the self-test drives it.
    """
    for m in LOCATED_DIAG_RE.finditer(out):
        sev = (m.group('sev') or '').strip().lower()
        if sev in ('warning:', 'note:'):
            continue
        if not m.group('msg').strip():
            continue
        return m.group(0)
    return ''


def _sh(cmd, env=None, timeout=None):
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env,
                           timeout=timeout)
        return p.returncode, p.stdout.decode('utf-8', 'replace'), p.stderr.decode('utf-8', 'replace')
    except subprocess.TimeoutExpired:
        return 124, '', 'TIMEOUT'


def asan_canary(bezelc, work, no_token=False, timeout=600):
    """Compile and run the tiny KNOWN-LEAKING program.  -> (ok, message).

    WHY.  This oracle is the acceptance gate for the #9543 migration and it
    trusts a cell that comes back `clean`.  A build that silently lost its
    sanitizer support compiles every cell WITHOUT instrumentation, so every
    leak and every use-after-free reads as `clean`: `diff.py` finds no
    failing move and exits 0, and the gate passes a build it never measured.
    The canary is measured ONCE per run, before any cell, and a run that
    cannot show the leak does not run at all.

    The canary (`canary/leak.bzl`) allocates 64 bytes through libc's
    `malloc` via an FFI declaration (spec §32.1) and never frees them, so
    its leak is a property of the PROGRAM: it does not ride on any defect
    the campaign will fix, and it cannot stop leaking when the campaign
    succeeds.
    """
    exe = os.path.join(work, 'asan-canary.elf')
    try:
        os.unlink(exe)
    except OSError:
        pass
    cmd = [bezelc, CANARY_SRC, '--sanitize=address', '--link=system', '-o', exe]
    if not no_token and os.access(TOKEN, os.X_OK):
        cmd = [TOKEN] + cmd
    crc, cout, cerr = _sh(cmd, timeout=timeout)
    if crc != 0 or not os.path.exists(exe):
        return False, ('the canary did not compile (rc=%d): %s'
                       % (crc, (cout + cerr).strip()[:400]))
    env = dict(os.environ)
    env['ASAN_OPTIONS'] = 'detect_leaks=1:exitcode=%d' % LEAK_EXIT
    rc, _so, se = _sh([exe], env=env, timeout=timeout)
    try:
        os.unlink(exe)
    except OSError:
        pass
    summary = LEAK_RE.search(se)
    if rc == LEAK_EXIT and LEAK_BANNER in se and summary:
        return True, ('the canary leaked as expected (%s)' % summary.group(0))
    return False, ('the canary did NOT report its leak (rc=%d, %d byte(s) of '
                   'stderr): %s' % (rc, len(se), se.strip()[:400]))


def run_cell(row, a):
    name = row['cell']
    src = os.path.join(a.cells, row['program'])
    exe = os.path.join(a.work, name + ('.o' if a.illegal else '.elf'))
    if a.illegal:
        cmd = [a.bezelc, src, '-c', '-o', exe]
    else:
        cmd = [a.bezelc, src, '--sanitize=address', '--link=system', '-o', exe]
    if not a.no_token and os.access(TOKEN, os.X_OK):
        cmd = [TOKEN] + cmd
    crc, cout, cerr = _sh(cmd, timeout=600)
    out = {c: row.get(c, '') for c in COLUMNS}
    out.update(compile_rc=str(crc), run_rc='', stdout='', leak_bytes='0', leak_allocs='0',
               asan='', diag='')
    ccls, diag = classify_compile(crc, cout + cerr)
    if a.illegal:
        # An illegal cell must be rejected BY A DIAGNOSTIC - a located
        # `path:line:col: text` line - not merely by a non-zero exit.  A
        # compiler that CRASHES exits non-zero too, and a crash is not a
        # rejection: it would read as "the spec's rejection is enforced"
        # when nothing was measured.  So a compile that failed with no
        # located diagnostic is `ice`, not `rejected`.
        located = located_error(cout + cerr)
        if ccls is None:
            cls = 'accepted'
        elif ccls == 'ice':
            # a signal, an `internal:` diagnostic or an assertion: the
            # compiler did not REJECT the program, it fell over
            cls = 'ice'
        elif located:
            cls = 'rejected'
        else:
            cls = 'ice'
        out.update({'class': cls, 'diag': diag})
        try:
            os.unlink(exe)
        except OSError:
            pass
        return out
    if ccls:
        out.update({'class': ccls, 'diag': diag})
        return out
    env = dict(os.environ)
    env['ASAN_OPTIONS'] = 'detect_leaks=1:exitcode=%d' % LEAK_EXIT
    best = None
    for attempt in range(1 + a.rerun_leaks):
        rc, so, se = _sh([exe], env=env, timeout=a.timeout)
        res = (rc,) + classify_run(rc, so, se, row['expected'])
        if best is None or (res[1] == 'leak' and best[1] == 'leak' and res[3] < best[3]) \
                or (res[1] == 'clean' and best[1] == 'leak'):
            best = res
            if a.keep and res[1] != 'clean':
                with open(os.path.join(a.work, name + '.stderr.txt'), 'w') as f:
                    f.write(se)
        if best[1] != 'leak':
            break
    try:
        os.unlink(exe)
    except OSError:
        pass
    rc, cls, first, lb, la, asan = best
    out.update({'class': cls, 'run_rc': str(rc), 'stdout': first, 'leak_bytes': str(lb),
                'leak_allocs': str(la), 'asan': asan})
    return out


def write_tsv(path, rows):
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\t'.join(COLUMNS) + '\n')
        for r in rows:
            f.write('\t'.join(str(r.get(c, '')).replace('\t', ' ') for c in COLUMNS) + '\n')


def summary(rows):
    counts = {}
    for r in rows:
        counts[r['class']] = counts.get(r['class'], 0) + 1
    order = ('clean', 'leak', 'uaf', 'dfree', 'asan', 'crash', 'wrong', 'reject', 'ice',
             'rejected', 'accepted')
    return '  '.join('%s=%d' % (k, counts.get(k, 0)) for k in order)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--bezelc', required=True)
    ap.add_argument('--cells', required=True, help="gen.py's output directory")
    ap.add_argument('--out', required=True, help='results TSV')
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--filter', default='')
    ap.add_argument('--work', default='')
    ap.add_argument('--keep', action='store_true', help='keep stderr of every non-clean cell')
    ap.add_argument('--rerun-leaks', type=int, default=2)
    ap.add_argument('--timeout', type=int, default=120)
    ap.add_argument('--no-token', action='store_true', help='do not route compiles through build_token.sh')
    ap.add_argument('--illegal', action='store_true',
                    help='compile-only the ILLEGAL cells (illegal.tsv): each must be rejected')
    a = ap.parse_args(argv)
    if not os.access(a.bezelc, os.X_OK):
        print('run.py: bezelc not executable: %s' % a.bezelc, file=sys.stderr)
        return 2
    rows = [r for r in read_manifest(a.cells, 'illegal.tsv' if a.illegal else 'manifest.tsv')
            if a.filter in r['cell']]
    if not rows:
        print('run.py: no cell matches', file=sys.stderr)
        return 2
    own_work = not a.work
    if own_work:
        a.work = os.path.join('/var/tmp/bezel-scratch', 'ownership_gen-%d' % os.getpid())
    os.makedirs(a.work, exist_ok=True)
    if not a.illegal:
        # THE ASAN CANARY, before any cell.  A run whose sanitizer was
        # never measured would report every leak as `clean`, and diff.py
        # would exit 0 on a build it never measured - so the run is
        # REFUSED, not reported.
        ok, msg = asan_canary(a.bezelc, a.work, no_token=a.no_token)
        if not ok:
            sys.stderr.write('run.py: ASAN CANARY FAILED: %s\n' % msg)
            sys.stderr.write(
                'run.py: refusing to run the oracle.  Without a working '
                'sanitizer every leak and every use-after-free in this table '
                'would read as `clean`, and diff.py would exit 0 on a build '
                'it never measured.\n')
            return 2
    results = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as ex:
        futs = {ex.submit(run_cell, r, a): r['cell'] for r in rows}
        done = 0
        for fut in concurrent.futures.as_completed(futs):
            results[futs[fut]] = fut.result()
            done += 1
            if done % 100 == 0:
                print('run.py: %d/%d' % (done, len(rows)), file=sys.stderr, flush=True)
    ordered = [results[r['cell']] for r in rows]
    write_tsv(a.out, ordered)
    if own_work and not a.keep:
        shutil.rmtree(a.work, ignore_errors=True)
    print('run.py: %d cells  %s  -> %s' % (len(ordered), summary(ordered), a.out))
    return 0


if __name__ == '__main__':
    sys.exit(main())
