"""Measures the pending-task rule (K6_pending, proposal 0221) and the static-result rule (results, proposal 0222).

usage: python3 -I examples/tasks_and_results.py shapes
       python3 -I examples/tasks_and_results.py tasks|statics FEATURES VARS LEN [if] [while] [after='S / S'] [random=COUNT]

The base is the kernel at v0.370 (K5_paths full). `after` and `random` are read_paths.py's.
"""
import os, sys, time
from collections import Counter
from multiprocessing import Pool
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import read_paths as P
B = P.B

NOW = dict(P.NOW, K5_paths='full')
TASKS = {'today': NOW, 'last-use': dict(NOW, K6_pending='last-use'), 'rule': dict(NOW, K6_pending='on')}
BOTH = dict(NOW, K6_pending='on')                        # the static-result rule is measured with 0221's rule on
STATICS = {'rule': BOTH, 'first argument only': dict(BOTH, results='first'), 'no argument': dict(BOTH, results='none')}
def raced(self, loc): P.RACED.add(self.sent[loc])       # by the raced object's own transfer
B.Run.raced = raced

TASK_SHAPES = [   # program | today | the declined last-use form | the rule      (* = reported)
    ('new a / start t a / send a / wait t', 'RACE', 'reject', 'reject'),
    ('new a / start t a / wait t / send a', 'ok', 'ok', 'ok'),
    ('new a / start t a / send a', 'RACE', 'RACE', 'reject'),
    ('new a / start t a / drop t / send a', 'RACE', 'RACE', 'reject'),
    ('new a / block [start t a] / send a', 'RACE', 'RACE', 'reject'),
    ('new a / start t a / if [wait t] [] / send a', 'RACE', 'RACE', 'reject'),
    ('new a / start t a / if [wait t] [wait t] / send a', 'ok', 'ok', 'ok'),
    ('new a / start t a / disp a / wait t', 'FAULT', 'FAULT', 'FAULT'),
    ('new a / start t a / asg a / wait t', 'FAULT', 'FAULT', 'FAULT'),
    ('new a / start t a / asg a / send a / wait t', 'FAULT', 'FAULT', 'FAULT'),
    ('new a / start t a / move c a / wait t / send c', 'ok', 'ok', 'ok'),
    ('new a / start t a / move c a / send c / wait t', 'RACE', 'reject', 'reject'),
    ('new a / brw b a / start t b / send a / wait t', 'RACE', 'reject', 'reject'),
    ('new a / fbrw b a / start t b / fmove c a / send c / wait t', 'RACE', 'reject', 'reject'),
    ('new a / start t a / fmove c a / send c / wait t', 'RACE', 'RACE*', 'RACE*'),
    ('new a / start t a / wait t / fmove c a / send c', 'ok', 'ok', 'ok'),
    ('new a / new d / start t a / restart t d / wait t / send a', 'RACE', 'RACE', 'reject'),
    ('new a / new d / start t a / start u d / wait t / send a / wait u', 'ok', 'ok*', 'ok*'),
    ('new a / new d / start t a / start u d / wait t / send d / wait u', 'RACE', 'reject', 'reject'),
    ('coll g / new a / start t a / add g t / all g / send a', 'ok', 'ok', 'ok'),
    ('coll g / new a / start t a / add g t / send a / all g', 'RACE', 'reject', 'reject'),
    ('coll g / new a / start t a / add g t / start u a / all g / send a', 'RACE', 'RACE', 'reject'),
    ('new b / new q / start t b / fbrw d b / fmove c b / fstm q c / send q / wait t', 'RACE', 'RACE*', 'RACE*'),
    ('par p / start t p / fmove c p / send c / wait t', 'RACE', 'RACE*', 'RACE*'),
    ('new a / start t a / take c a / send c / wait t', 'RACE', 'RACE*', 'RACE*'),
    ('new a / cap t a / asg a / send a / wait t', 'RACE', 'reject', 'reject'),
    ('new a / cap t a / move c a / asg a / send a / wait t', 'RACE', 'reject', 'reject'),
    ('new a / cap t a / asg a / wait t / send a', 'FAULT', 'FAULT', 'FAULT'),
    ('new a / cap t a / asg a / move b a / send b / wait t', 'RACE', 'reject', 'reject'),
    ('new a / new d / brw b a / cap t b / asgb b d / send d / wait t', 'RACE', 'reject', 'reject'),
    ('coll g / new a / start t a / add g t / clear g / all g / send a', 'RACE', 'RACE', 'reject'),
    ('coll g / new a / start t a / clear g / wait t / send a', 'ok', 'ok', 'ok'),
]
W = 'while'
TASK_LOOPS = [
    ('each round starts and awaits, then sends', [('while', [('new', 'a'), ('start', 't', 'a'), ('wait', 't'), ('send', 'a')])], 'ok', 'ok', 'ok'),
    ('each round starts over one value; all awaited after', [('coll', 'g'), ('new', 'a'), (W, [('start', 't', 'a'), ('add', 'g', 't')]), ('all', 'g'), ('send', 'a')], 'ok', 'ok', 'ok'),
    ('the same, the value sent before', [('coll', 'g'), ('new', 'a'), (W, [('start', 't', 'a'), ('add', 'g', 't')]), ('send', 'a'), ('all', 'g')], 'RACE', 'reject', 'reject'),
    ('a loop drops the last round\'s task', [('new', 'a'), ('new', 'd'), ('start', 't', 'd'), (W, [('restart', 't', 'a')]), ('wait', 't'), ('send', 'a')], 'RACE', 'RACE', 'reject'),
    ('awaited at the top of the next round', [('new', 'a'), ('start', 't', 'a'), (W, [('wait', 't'), ('restart', 't', 'a')]), ('wait', 't'), ('send', 'a')], 'ok', 'ok', 'ok'),
    ('the second task is pending in the handler', [('new', 'a'), ('new', 'd'), ('start', 't', 'a'), ('start', 'u', 'd'), ('try', [('wait', 't'), ('tthrow',)], 'e', [('send', 'd')])], 'RACE', 'RACE', 'reject'),
    ('the awaited one is not', [('new', 'a'), ('new', 'd'), ('start', 't', 'a'), ('start', 'u', 'd'), ('try', [('wait', 't'), ('tthrow',)], 'e', [('send', 'a')])], 'ok', 'ok', 'ok*'),
    ('Wait raises while the task runs', [('new', 'a'), ('start', 't', 'a'), ('try', [('swait', 't')], 'e', []), ('send', 'a')], 'RACE', 'RACE', 'reject'),
    ('after Wait on the normal path', [('new', 'a'), ('start', 't', 'a'), ('try', [('swait', 't'), ('send', 'a')], 'e', [])], 'ok', 'ok', 'ok'),
]
STATIC_SHAPES = [   # program | the rule | first argument only | no argument
    ('new a / new b / sta c a b / use c', 'ok', 'ok', 'ok'),
    ('new a / new b / sta c a b / send a / use c', 'reject', 'reject', 'RACE*'),
    ('new a / new b / sta c a b / send b / use c', 'reject', 'RACE*', 'RACE*'),
    ('new a / new b / sta c a b / use c / send b', 'ok', 'ok', 'ok'),
    ('new a / new b / sta c a b / asg b / use c', 'reject', 'FAULT', 'FAULT'),
    ('new a / new b / sta c a b / disp b / use c', 'FAULT', 'FAULT', 'FAULT'),
    ('new a / new b / sta c a b / disp a / disp b / use c', 'reject', 'reject', 'FAULT'),
    ('new a / decl r / block [new b] / use a', 'ok', 'ok', 'ok'),
    ('new a / new b / staf c a b / fmove d b / send d / use c', 'RACE*', 'RACE*', 'RACE*'),
    ('new a / new b / sta c a b / sta d a c / send b / use d', 'reject', 'RACE*', 'RACE*'),
    ('new a / new b / sta c a b / send c', 'reject', 'reject', 'reject'),
    ('new a / new b / sta c a b / disp c', 'reject', 'reject', 'reject'),
    ('new a / new b / sta c a b / start t c / send b / wait t', 'reject', 'RACE*', 'RACE*'),
]
OUTLIVES = [('a result kept in a wider scope than one argument', [('new', 'a'), ('brw', 'r', 'a'), ('block', [('new', 'b'), ('sta', 'c', 'a', 'b'), ('asgb', 'r', 'c')]), ('use', 'r')], 'reject', 'FAULT', 'FAULT')]

def shapes():
    wrong = 0
    for rules, table in ((TASKS, TASK_SHAPES + TASK_LOOPS), (STATICS, STATIC_SHAPES + OUTLIVES)):
        print('#', ' | '.join(rules))
        for text, *want in table:
            prog = P.parse(text) if isinstance(want[0], str) else want.pop(0)
            got = []
            for flips in rules.values():
                r, rep = P.verdict(prog, flips)
                bad = ' '.join(sorted(set(r.outs) - {'ok', 'CYCLE'})) or 'ok'
                got.append('reject' if r.verdict != 'accept' else bad + ('*' if rep else ''))
            wrong += got != want
            print('OK ' if got == want else 'BAD', f'{text:72}', ' | '.join(got), '' if got == want else f'   expected {want}')
    return wrong

def shard(job):
    n, which, feats, nv, ln, cons, after = job
    c = Counter(); wit = {}
    def note(key, prog):
        c[key] += 1; line = B.oneline(prog)
        if key not in wit or (len(line), line) < (len(wit[key]), wit[key]): wit[key] = line
    kinds = ('start', 'restart', 'cap') if which == 'tasks' else ('sta', 'staf')
    for i, prog in enumerate(P.programs(nv, ln, feats, cons, after)):
        if i % P.SHARDS != n or not any(s[0] in kinds for s in B.iter_stmts(prog)): continue
        c['programs'] += 1
        if which == 'statics':
            for name, flips in STATICS.items():
                r, rep = P.verdict(prog, flips)
                if r.verdict != 'accept': c[f'{name}: rejected'] += 1; continue
                c[f'{name}: accepted'] += 1
                if P.RACED - set(rep): note(f'{name}: SILENT RACE', prog)
                elif rep: note(f'{name}: reported transfer, ' + ('may race' if P.RACED else 'never races'), prog)
                if 'FAULT' in r.outs: note(f'{name}: may fault', prog)
                other = set(r.bad) - {'RACE', 'reported-residual'} - ({'T1-leak'} if 'CYCLE' in r.outs else set())
                if other: note(f'{name}: VIOLATION {sorted(other)}', prog)
            continue
        base, rep0 = P.verdict(prog, TASKS['today']); racy = bool(P.RACED)
        if base.verdict != 'accept': continue
        c['today: accepted'] += 1
        if racy: note('today: may race', prog)
        for name in ('last-use', 'rule'):
            r, rep = P.verdict(prog, TASKS[name])
            if r.verdict != 'accept': note(f'{name}: newly rejected, ' + ('may race' if racy else 'NEEDLESS'), prog); continue
            if P.RACED - set(rep): note(f'{name}: SILENT RACE', prog)
            elif rep: note(f'{name}: reported transfer, ' + ('may race' if P.RACED else 'never races'), prog)
            other = set(r.bad) - {'RACE', 'reported-residual'} - ({'T1-leak'} if 'CYCLE' in r.outs else set())
            if other: note(f'{name}: VIOLATION {sorted(other)}', prog)
    return c, wit

if __name__ == '__main__':
    if sys.argv[1] == 'shapes': sys.exit(shapes())
    which = sys.argv[1]; feats = set(sys.argv[2].split(',')); nv, ln = int(sys.argv[3]), int(sys.argv[4]); cons = sys.argv[5:]
    after = [tuple(x.split()) for a in cons if a.startswith('after=') for x in a[6:].split(' / ')]
    t = time.time(); c = Counter(); wit = {}
    with Pool(P.SHARDS) as p:
        for c1, w1 in p.map(shard, [(n, which, feats, nv, ln, cons, after) for n in range(P.SHARDS)]):
            c += c1
            for k, w in w1.items():
                if k not in wit or (len(w), w) < (len(wit[k]), wit[k]): wit[k] = w
    print(f'# {which} features={sys.argv[2]} vars={nv} len={ln} {" ".join(cons)}')
    print(f'({time.time() - t:.0f} s)', file=sys.stderr)
    for k in sorted(c): print(f'{c[k]:9d}  {k}' + (f'\n             e.g. {wit[k]}' if k in wit else ''))
