"""Measures the value-name rules (K5_names) against the kernel with K5.3-b, the current text.

usage: python3 -I examples/value_names.py shapes     the worked shapes, each with its expected verdicts
       python3 -I examples/value_names.py FEATURES VARS LEN [if] [while] [after='S / S / S']

`after` fixes the first statements (`par a / fbrw c a`), so LEN counts what follows them.

Every program is run on every path. A run is bad when it faults, races or gets stuck. A newly rejected
program is classed by its runs: every one bad, some bad, or none. A run that only copies a
dead borrow (`brw c b`) is not bad in the machine; those programs are counted apart, as `copies a dead borrow`.
"""
import os, sys, time
from collections import Counter
from multiprocessing import Pool
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import bzcore as B

NOW = dict(K5_3b_borrow='error', K5_3b_samevar='error')
RULES = {'today': NOW, 'freeze': dict(NOW, K5_names='freeze'), 'full': dict(NOW, K5_names='full')}
SHARDS = 4

COPIED = [False]                                        # some run copied a borrow of a value no longer live here
_step = B.Run.step
def step(self, s, site, declared):
    if s[0] in ('brw', 'usingb', 'asgb'):
        loc = self.env[s[2]][0]
        if loc is not None and self.env[s[2]][1] == 'brw' and self.heap[loc][0] != 'live': COPIED[0] = True
    return _step(self, s, site, declared)
B.Run.step = step

def programs(nv, ln, feats, cons, after):
    vs = list('abcd')[:nv]
    if not after:
        yield from B.enum_programs(vs, ln, feats, 'if' in cons, False, 'while' in cons); return
    d = {}
    for s in after:
        t = B.decl_type(d, s)
        if t: d[s[1]] = t
    for n in range(1, ln + 1):
        for rest in B.enum_straight(vs, n, d, feats): yield after + rest

def verdict(prog, flips):
    with B.mutated(flips):
        r, ctx = B.evaluate(prog)
    return r, bool(ctx.reports)

SHAPES = [   # program, then the outcome today / freeze / full: ok, reject, or accepted with bad runs (* = reported)
    ('new a / fbrw b a / fmove c a / send c / use b', 'RACE', 'reject', 'reject'),
    ('new a / fbrw b a / brw d b / fmove c a / send c / use d', 'RACE', 'reject', 'reject'),
    ('new a / brw h a / fbrw b a / fmove c h / send c / use b', 'RACE', 'reject', 'reject'),
    ('par p / par q / fbrw b p / fmove c q / send c / use b', 'RACE', 'reject', 'reject'),
    ('new a / fbrw b a / call a / fmove c a / send c / use b', 'FAULT RACE', 'reject', 'reject'),
    ('new a / fbrw b a / use b / fmove c a / send c', 'ok', 'ok', 'ok'),
    ('new a / brw b a / fmove c a / send c / use b', 'ok', 'ok', 'ok'),
    ('new a / fmove c a / fbrw b a / send c / use b', 'ok', 'ok', 'ok'),
    ('new a / fbrw b a / fmove c a / use b', 'ok', 'ok', 'ok'),
    ('new a / fbrw b a / fmove c a / fstm a c / use b', 'ok', 'reject', 'reject'),
    ('new a / gbrw b a / fmove c a / send c / use b', 'RACE', 'RACE*', 'RACE*'),
    ('new a / fbrw b a / take c a / send c / use b', 'RACE', 'RACE*', 'RACE*'),
    ('new a / fbrw b a / fst a / use b', 'FAULT', 'FAULT', 'reject'),
    ('new a / fbrw b a / brw d b / fst a / use d', 'FAULT', 'FAULT', 'reject'),
    ('new a / fbrw b a / if [disp a] [fst a] / use b', 'FAULT', 'FAULT', 'reject'),
    ('new a / fbrw b a / fmove c a / disp c / use b', 'FAULT', 'FAULT', 'reject'),
    ('new a / fbrw b a / block [fmove c a] / use b', 'FAULT', 'FAULT', 'reject'),
]

def parse(text):
    out = []
    for s in text.split(' / '):
        k, *rest = s.replace('[', ' [ ').replace(']', ' ] ').split()
        if '[' not in rest: out.append((k, *rest)); continue
        bodies = [tuple(b.split()) for b in ' '.join(rest).replace(']', '').split('[') if b.strip()]
        out.append((k, *[[b] for b in bodies]))
    return out

def shapes():
    wrong = 0
    for text, *want in SHAPES:
        got = []
        for name in ('today', 'freeze', 'full'):
            r, rep = verdict(parse(text), RULES[name])
            bad = ' '.join(sorted(set(r.outs) - {'ok'})) or 'ok'
            got.append('reject' if r.verdict != 'accept' else bad + ('*' if rep and name != 'today' else ''))
        wrong += got != want
        print('OK ' if got == want else 'BAD', f'{text:58}', ' | '.join(got))
    return wrong

def shard(job):
    n, feats, nv, ln, cons, after = job
    c = Counter(); wit = {}
    def note(key, prog):
        c[key] += 1
        line = B.oneline(prog)
        if key not in wit or (len(line), line) < (len(wit[key]), wit[key]): wit[key] = line
    for i, prog in enumerate(programs(nv, ln, feats, cons, after)):
        if i % SHARDS != n: continue
        c['programs'] += 1
        COPIED[0] = False
        base, _ = verdict(prog, RULES['today']); copied = COPIED[0]
        if base.verdict != 'accept':
            for name in ('freeze', 'full'):
                if verdict(prog, RULES[name])[0].verdict == 'accept': note(f'{name}: NEWLY ACCEPTED', prog)
            continue
        c['today: accepted'] += 1
        for o in ('RACE', 'FAULT'):
            if o in base.outs: note(f'today: accepted, may {o}', prog)
        for name in ('freeze', 'full'):
            r, rep = verdict(prog, RULES[name])
            if r.verdict != 'accept':
                bad = [o != 'ok' for o in base.outs]
                note(f'{name}: newly rejected, ' + ('every run bad' if all(bad) else 'some run bad' if any(bad)
                     else 'copies a dead borrow' if copied
                     else 'needless (puts the value back)' if any(x[0] == 'fstm' for x in B.iter_stmts(prog))
                     else 'needless (hands it to another local)' if any(x[0] in ('move', 'asgm') for x in B.iter_stmts(prog)) else 'needless (OTHER)'), prog)
                continue
            if rep: note(f'{name}: reported transfer, ' + ('may race' if 'RACE' in r.outs else 'never races'), prog)
            elif 'RACE' in r.outs: note(f'{name}: SILENT RACE', prog)
            if 'FAULT' in r.outs: note(f'{name}: accepted, may FAULT', prog)
            if r.outs and all(o == 'FAULT' for o in r.outs): note(f'{name}: accepted, every run FAULTs', prog)
            if set(r.bad) - {'RACE', 'reported-residual'}: note(f'{name}: VIOLATION {r.bad}', prog)
    return c, wit

if __name__ == '__main__':
    if sys.argv[1] == 'shapes': sys.exit(shapes())
    feats = set(sys.argv[1].split(',')); nv, ln = int(sys.argv[2]), int(sys.argv[3]); cons = sys.argv[4:]
    after = [tuple(x.split()) for a in cons if a.startswith('after=') for x in a[6:].split(' / ')]
    t = time.time(); c = Counter(); wit = {}
    with Pool(SHARDS) as p:
        for c1, w1 in p.map(shard, [(n, feats, nv, ln, cons, after) for n in range(SHARDS)]):
            c += c1
            for k, w in w1.items():
                if k not in wit or (len(w), w) < (len(wit[k]), wit[k]): wit[k] = w
    print(f'# features={sys.argv[1]} vars={nv} len={ln} {" ".join(cons)}')
    print(f'({time.time() - t:.0f} s)', file=sys.stderr)
    for k in sorted(c): print(f'{c[k]:9d}  {k}' + (f'\n             e.g. {wit[k]}' if k in wit else ''))
