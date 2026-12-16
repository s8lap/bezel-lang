#!/usr/bin/env python3
"""diff.py -- compare two ownership-oracle result tables (base vs candidate).

USAGE
    scripts/ownership_gen/diff.py BASE.tsv CANDIDATE.tsv [--quiet]

    Both tables are run.py's output.  Every cell whose verdict moved is printed,
    grouped by its transition, e.g. `clean->leak`, `leak->clean`, `leak->uaf`,
    `uaf->clean`, `output`.  This is the #9543 managed-value migration's
    acceptance gate: zero new use-after-free, leaks non-increasing, outputs
    unchanged.

FAILING MOVES (exit 1 if any)
    clean->leak       a cell that did not leak now leaks
    leak-grew         a leaking cell leaks more bytes or more allocations
    ->uaf             a cell that was not a memory error (uaf, dfree, asan) now is
    ->crash           a cell that ran to completion now exits non-zero by itself
    output            a cell's stdout changed, or it became `wrong`
    ->reject / ->ice  a cell that compiled no longer does
    missing           a base cell is absent from the candidate table
    ->accepted        (--illegal tables) a program the spec rejects now compiles

IMPROVEMENTS (reported, exit 0)
    leak->clean, leak-shrank, uaf->clean, uaf->leak, wrong->ok, crash->ran,
    reject->compiles (an over-rejection fixed), accepted->rejected (a silent
    acceptance fixed), new (a cell only the candidate has)

EXIT STATUS
    0 no failing move; 1 at least one failing move; 2 usage error.
"""
import argparse
import sys

MEMERR = ('uaf', 'dfree', 'asan')
RAN = ('clean', 'leak', 'wrong')          # ran to completion
NOCOMPILE = ('reject', 'ice')
ILLEGAL = ('rejected', 'accepted')          # run.py --illegal classes
FAILING = ('clean->leak', 'leak-grew', '->uaf', '->crash', 'output', '->reject', '->ice', 'missing',
           '->accepted')


def read(path):
    rows = {}
    order = []
    with open(path, encoding='utf-8') as f:
        head = f.readline().rstrip('\n').split('\t')
        if 'cell' not in head or 'class' not in head:
            raise SystemExit('diff.py: %s is not a run.py table' % path)
        for line in f:
            r = dict(zip(head, line.rstrip('\n').split('\t')))
            rows[r['cell']] = r
            order.append(r['cell'])
    return rows, order


def _int(s):
    try:
        return int(s)
    except (TypeError, ValueError):
        return 0


def moves(b, c):
    """The transitions of one cell, base row b -> candidate row c (either may be None)."""
    if c is None:
        return ['missing']
    if b is None:
        return ['new']
    bc, cc = b['class'], c['class']
    out = []
    if cc in MEMERR and bc not in MEMERR:
        out.append('->uaf')
    if bc in MEMERR and cc not in MEMERR:
        out.append('uaf->clean' if cc == 'clean' else 'uaf->%s' % cc)
    if bc in ILLEGAL or cc in ILLEGAL:
        # run.py --illegal tables: a program the spec rejects must stay rejected
        if cc == 'accepted' and bc != 'accepted':
            return ['->accepted']
        if bc == 'accepted' and cc == 'rejected':
            return ['accepted->rejected']
        if cc == 'ice' and bc != 'ice':
            return ['->ice']
        return []
    if cc in NOCOMPILE and bc not in NOCOMPILE:
        out.append('->%s' % cc)
    if bc in NOCOMPILE and cc not in NOCOMPILE:
        out.append('reject->compiles')
    if cc == 'crash' and bc != 'crash' and bc not in NOCOMPILE:
        out.append('->crash')
    if bc == 'crash' and cc in RAN:
        out.append('crash->ran')
    # output: a cell that became `wrong`, or whose printed value changed while
    # both arms ran to completion (a memory error or a crash may stop a run
    # mid-way, so its partial stdout is not compared)
    if cc == 'wrong' and bc != 'wrong':
        out.append('output')
    elif bc == 'wrong' and cc in ('clean', 'leak'):
        out.append('wrong->ok')
    elif bc in RAN and cc in RAN and b.get('stdout', '') != c.get('stdout', ''):
        out.append('output')
    bl, cl = _int(b.get('leak_bytes')), _int(c.get('leak_bytes'))
    ba, ca = _int(b.get('leak_allocs')), _int(c.get('leak_allocs'))
    if cc not in MEMERR and bc not in MEMERR:
        if ca and not ba:
            out.append('clean->leak')
        elif ba and not ca and cc not in NOCOMPILE:
            out.append('leak->clean')
        elif ba and ca and (cl > bl or ca > ba):
            out.append('leak-grew')
        elif ba and ca and (cl < bl or ca < ba):
            out.append('leak-shrank')
    elif bc in MEMERR and cc not in MEMERR and ca and not ba:
        pass  # reported as uaf->leak above
    elif bc not in MEMERR and cc in MEMERR and ba:
        out = ['leak->uaf' if m == '->uaf' else m for m in out]
    return out


def compare(base, border, cand, corder):
    table = {}
    for name in border + [n for n in corder if n not in base]:
        for m in moves(base.get(name), cand.get(name)):
            key = '->uaf' if m == 'leak->uaf' else m
            table.setdefault(key, []).append((name, m, base.get(name), cand.get(name)))
    return table


def _desc(r):
    if r is None:
        return '-'
    s = r['class']
    if _int(r.get('leak_allocs')):
        s += ':%s/%s' % (r.get('leak_bytes'), r.get('leak_allocs'))
    if r['class'] in ('wrong', 'clean', 'leak'):
        s += ' out=%s' % r.get('stdout', '')
    return s


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('base')
    ap.add_argument('candidate')
    ap.add_argument('--quiet', action='store_true', help='print only the counts')
    a = ap.parse_args(argv)
    base, border = read(a.base)
    cand, corder = read(a.candidate)
    table = compare(base, border, cand, corder)
    nfail = 0
    keys = list(FAILING) + sorted(k for k in table if k not in FAILING)
    for k in keys:
        rows = table.get(k, [])
        if not rows:
            continue
        failing = k in FAILING
        nfail += len(rows) if failing else 0
        print('%s %s: %d' % ('FAIL' if failing else 'ok  ', k, len(rows)))
        if not a.quiet:
            for name, m, b, c in rows:
                print('    %-60s %s -> %s%s' % (name, _desc(b), _desc(c),
                                               '' if m == k else '  (%s)' % m))
    print('diff.py: %d base cells, %d candidate cells, %d failing move(s)'
          % (len(base), len(cand), nfail))
    return 1 if nfail else 0


if __name__ == '__main__':
    sys.exit(main())
