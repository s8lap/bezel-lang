"""Measures the read-path rules (K5_paths) against the kernel with K5.3-b, the current text.

usage: python3 -I examples/read_paths.py shapes     the worked shapes, each with its expected verdicts
       python3 -I examples/read_paths.py FEATURES VARS LEN [if] [while] [after='S / S / S'] [random=COUNT [race]]

`after` fixes the first statements (`par a / fbrw c a`), so LEN counts what follows them.

Every program is run on every path. A run is bad when it faults, races or gets stuck. A newly rejected
program is classed by its runs: every one bad, some bad, or none. A run that only copies a
dead borrow (`brw c b`) is not bad in the machine; those programs are counted apart, as `copies a dead borrow`.
"""
import os, random, sys, time
from collections import Counter
from multiprocessing import Pool
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import bzcore as B

NOW = dict(K5_3b_borrow='error', K5_3b_samevar='error')
RULES = {'today': NOW, 'freeze': dict(NOW, K5_paths='freeze'), 'full': dict(NOW, K5_paths='full')}
SHARDS = 4

COPIED = [False]                                        # some run copied a borrow of a value no longer live here
_step = B.Run.step
def step(self, s, site, declared):
    if s[0] in ('brw', 'usingb', 'asgb', 'pick'):
        v = s[1] if s[0] == 'pick' else s[2]; loc = self.env[v][0]
        if loc is not None and self.env[v][1] == 'brw' and self.heap[loc][0] != 'live': COPIED[0] = True
    return _step(self, s, site, declared)
B.Run.step = step

RACED = set()                                           # the transfer sites of the objects some run raced on
_foreign, _read = B.Run.foreign, B.Run.read
def step2(self, s, site, declared, inner=B.Run.step):
    self.at = site
    return inner(self, s, site, declared)
def foreign(self, loc):
    self.__dict__.setdefault('sent', {})[loc] = self.at
    return _foreign(self, loc)
def read(self, var):
    loc = self.env[var][0]
    if loc is not None and self.heap[loc][0] == 'foreign': RACED.add(self.sent[loc])
    return _read(self, var)
def binding(self, var, _binding=B.Run.binding):
    loc = self.env[var][0]
    if loc is not None and self.env[var][1] == 'brw' and self.heap[loc][0] == 'foreign': RACED.add(self.sent[loc])
    return _binding(self, var)
B.Run.step, B.Run.foreign, B.Run.read, B.Run.binding = step2, foreign, read, binding

def random_programs(nv, ln, feats, count, race):
    """Seeded random bodies of up to LEN statements with nested blocks, branches and loops."""
    vs = list('abcdefg')[:nv]; rnd = random.Random(20261222); used = set()      # a name is declared once per program
    def body(n, decl, deep):
        out = []; decl = dict(decl)
        while n > 0:
            if deep < 2 and n > 1 and decl and rnd.random() < .22:
                m = rnd.randint(1, n - 1); k = rnd.choice(['while', 'while', 'if', 'block']); n -= m + 1
                b = body(m, decl, deep + 1)
                out.append((k, b, []) if k == 'if' else (k, b)); continue
            s = rnd.choice([a for a in B.atoms(vs, decl, feats, False) if a[0] != 'decl' and not (a[0] in B.DECL_KINDS and a[1] in used)] or [('tuse',)])
            t = B.decl_type(decl, s)
            if t: decl[s[1]] = t; used.add(s[1])
            out.append(s); n -= 1
        return out
    for _ in range(count):
        used.clear(); prog = body(rnd.randint(4, ln), {}, 0)
        if race:                                        # end by sending an owned value and using a borrow
            top = [(x[0], x[1]) for x in prog if x[0] in B.DECL_KINDS]
            own = [x for k, x in top if k in ('new', 'newx', 'big', 'list', 'fmove', 'take', 'move')]
            brw = [x for k, x in top if k in ('fbrw', 'gbrw', 'brw', 'peek', 'ret')]
            if own and brw: prog += [('send', rnd.choice(own)), ('use', rnd.choice(brw))]
        yield prog

def programs(nv, ln, feats, cons, after):
    vs = list('abcd')[:nv]
    n = [int(c[7:]) for c in cons if c.startswith('random=')]
    if n: yield from random_programs(nv, ln, feats, n[0], 'race' in cons); return
    if not after:
        yield from B.enum_programs(vs, ln, feats, 'if' in cons, False, 'while' in cons); return
    d = {}
    for s in after:
        t = B.decl_type(d, s)
        if t: d[s[1]] = t
    for n in range(1, ln + 1):
        for rest in B.enum_straight(vs, n, d, feats): yield after + rest

def verdict(prog, flips):
    RACED.clear()
    with B.mutated(flips):
        r, ctx = B.evaluate(prog)
    return r, ctx.reports

SHAPES = [   # program, then the outcome today / freeze / full: ok, reject, or accepted with bad runs (* = reported)
    ('new a / fbrw b a / fmove c a / send c / use b', 'RACE', 'reject', 'reject'),
    ('new a / fbrw b a / brw d b / fmove c a / send c / use d', 'RACE', 'reject', 'reject'),
    ('new a / brw h a / fbrw b a / fmove c h / send c / use b', 'RACE', 'reject', 'reject'),
    ('new a / fbrw b a / call a / fmove c a / send c / use b', 'FAULT RACE', 'reject', 'reject'),
    ('big o / fbrw h o / fbrw b h / fmove r o / send r / use b', 'RACE', 'reject', 'reject'),
    ('new a / fbrw b a / use b / fmove c a / send c', 'ok', 'ok', 'ok'),
    ('new a / brw b a / fmove c a / send c / use b', 'ok', 'ok', 'ok'),
    ('new a / fmove c a / fbrw b a / send c / use b', 'ok', 'ok', 'ok'),
    ('new a / fbrw b a / fmove c a / use b', 'ok', 'ok', 'ok'),
    ('new a / new d / fbrw b a / fmove c d / send c / use b', 'ok', 'ok', 'ok'),
    ('new a / take c a / send c / use a', 'ok', 'ok', 'ok'),
    ('new a / fbrw b a / fmove c a / fstm a c / use b', 'ok', 'ok', 'ok'),
    ('par p / par q / fbrw b p / fmove c q / send c / use b', 'RACE', 'RACE*', 'RACE*'),
    ('new a / gbrw b a / fmove c a / send c / use b', 'RACE', 'RACE*', 'RACE*'),
    ('new a / fbrw b a / take c a / send c / use b', 'RACE', 'RACE*', 'RACE*'),
    ('new a / ret h a / fbrw b h / fmove c a / send c / use b', 'RACE', 'RACE*', 'RACE*'),
    ('new a / new d / fbrw b a / swap a d / fmove c d / send c / use b', 'RACE', 'RACE*', 'RACE*'),
    ('big o / fbrw h o / fbrw b h / take r o / send r / use b', 'RACE', 'RACE*', 'RACE*'),
    ('new a / call a / fst a / peek b / fmove c a / send c / use b', 'RACE', 'RACE*', 'RACE*'),
    ('new a / new d / swap a d / fst a / fst d / fbrw b a / mix / fmove c d / send c / use b', 'RACE', 'RACE*', 'RACE*'),
    ('new a / new d / swap a d / fst a / fbrw b a / mix / fst a / use b', 'FAULT', 'FAULT', 'FAULT'),
    ('new a / new d / swap a d / fbrw b a / send d / use b', 'ok', 'ok', 'ok'),
    ('par p / par q / call p / fbrw b p / fmove c q / send c / use b', 'RACE', 'RACE*', 'RACE*'),
    ('new a / fbrw b a / fst a / use b', 'FAULT', 'FAULT', 'reject'),
    ('big d / fbrw h d / gbrw b h / fmove p d / send p / use b', 'RACE', 'reject', 'reject'),
    ('big o / call o / fbrw h o / fmove c h / fbrw i o / fbrw b i / send c / use b', 'ok', 'ok', 'ok'),
    ('new a / if [asg a] [] / fmove c a / fbrw b a / send c / use b', 'ok', 'ok', 'ok'),
    ('new a / new d / swap a d / fbrw b a / new c / send c / use b', 'ok', 'ok', 'ok'),
    ('newx a / peek b / fmove c a / send c / use b', 'RACE', 'RACE*', 'RACE*'),
    ('new a / new d / fbrw b a / pick b d / fmove c d / send c / use b', 'RACE', 'RACE*', 'RACE*'),
    ('new a / new d / fbrw b a / pick b d / fmove c a / send c / use b', 'RACE', 'reject', 'reject'),
    ('new a / new d / fbrw b a / pick b d / new e / send e / use b', 'ok', 'ok', 'ok'),
    ('new a / fbrw b a / fmove c a / move d c / use b', 'ok', 'ok', 'ok'),
    ('new a / fbrw b a / fmove c a / move d c / send d / use b', 'RACE', 'reject', 'reject'),
    ('new a / new d / fbrw b a / fmove c a / fstm d c / use b', 'ok', 'ok', 'ok'),
    ('new a / new d / fbrw b a / fmove c a / fstm d c / send d / use b', 'RACE', 'reject', 'reject'),
    ('new a / new d / fbrw b a / fmove c a / fstm d c / fmove e d / send e / use b', 'RACE', 'reject', 'reject'),
    ('new x / new a / ret h a / fbrw b x / fmove c x / fstm h c / send a / use b', 'RACE', 'reject', 'reject'),
    ('new x / new a / new d / swap a d / ret h d / fbrw b x / fmove c x / fstm h c / send a / use b', 'ok', 'ok*', 'ok*'),
    ('list a / fbrw h a / fbrw b h / fmove n h / fstm h n / use b', 'ok', 'ok', 'ok'),
    ('par p / par q / fbrw b p / fst p / use b', 'FAULT', 'FAULT', 'reject'),
    ('new a / fbrw b a / brw d b / fst a / use d', 'FAULT', 'FAULT', 'reject'),
    ('new a / fbrw b a / if [disp a] [fst a] / use b', 'FAULT', 'FAULT', 'FAULT'),
    ('new a / fbrw b a / fmove c a / disp c / use b', 'FAULT', 'FAULT', 'reject'),
    ('new a / fbrw b a / block [fmove c a] / use b', 'FAULT', 'FAULT', 'reject'),
    ('new a / ret h a / fmove c a / fst h / use c', 'ok', 'ok', 'ok'),
]

def parse(text):
    out = []
    for s in text.split(' / '):
        k, *rest = s.replace('[', ' [ ').replace(']', ' ] ').split()
        if '[' not in rest: out.append((k, *rest)); continue
        bodies = [b.replace(']', '').split() for b in ' '.join(rest).split('[')[1:]]
        out.append((k, *[[tuple(b)] if b else [] for b in bodies]))
    return out

WALK = ('while', [('fbrw', 't', 'h'), ('asgb', 'h', 't')])
LOOPS = [
    ('walk a list, cut it there, send the rest', [('list', 'a'), ('brw', 'h', 'a'), WALK, ('fmove', 'x', 'h'), ('send', 'x'), ('use', 'h')], 'ok', 'ok', 'ok'),
    ('the same, using the first removed node after', [('list', 'a'), ('brw', 'h', 'a'), WALK, ('fbrw', 'b', 'h'), ('fmove', 'x', 'h'), ('send', 'x'), ('use', 'b')], 'RACE', 'reject', 'reject'),
    ('the same, using a copy of the walking borrow', [('list', 'a'), ('brw', 'h', 'a'), WALK, ('brw', 'k', 'h'), ('fmove', 'x', 'h'), ('send', 'x'), ('use', 'k')], 'ok', 'reject', 'reject'),
    ('walk a list and send every other node',
     [('list', 'a'), ('brw', 'h', 'a'), ('while', [('fmove', 'x', 'h'), ('fmove', 'n', 'x'), ('fstm', 'h', 'n'), ('send', 'x'), ('fbrw', 't', 'h'), ('asgb', 'h', 't')]), ('use', 'h')], 'ok', 'ok', 'ok'),
    ('nine wraps, then send the outermost', [('list', 'a'), ('fbrw', 'b', 'a'), ('fmove', 'c', 'a')] + [x for i in range(9) for x in (('list', f'n{i}'), ('fstm', f'n{i}', f'n{i-1}' if i else 'c'))] + [('send', 'n8'), ('use', 'b')], 'RACE', 'reject', 'reject'),
    ('a holder that changes each round',
     [('new', 'a'), ('new', 'd'), ('brw', 'h', 'a'), ('while', [('fbrw', 'b', 'h'), ('fmove', 'c', 'a'), ('send', 'c'), ('use', 'b'), ('asgb', 'h', 'd')])], 'RACE', 'reject', 'reject'),
    ('front and back buffers, chosen together',
     [('new', 'a'), ('new', 'd'), ('decl', 'r'), ('decl', 's'), ('if', [('asgb', 'r', 'a'), ('asgb', 's', 'd')], [('asgb', 'r', 'd'), ('asgb', 's', 'a')]),
      ('fbrw', 'b', 'r'), ('fmove', 'c', 's'), ('send', 'c'), ('use', 'b')], 'ok', 'reject', 'reject'),
    ('one site, two objects: k is last round\'s a',
     [('new', 'k'), ('while', [('new', 'a'), ('fbrw', 'b', 'k'), ('fst', 'a'), ('fmove', 'c', 'k'), ('send', 'c'), ('use', 'b'), ('asgm', 'k', 'a')])],
     'RACE', 'reject', 'reject'),
    ('the taker dies each round, the new occupant is live',
     [('new', 'x'), ('while', [('block', [('fmove', 'o', 'x')]), ('fbrw', 'b', 'x'), ('use', 'b')])], 'ok', 'ok', 'ok'),
]

def depth(n, w):
    """`k` and `h_n` borrow the node at a path of `n` fields; the list then moves under `a`, so `k` names `a` by its path only."""
    walk = ''.join(f' / fbrw h{i + 1} ' + ('y' if i == 0 else f'h{i}') for i in range(n))
    return f'list y{walk} / brw k h{n} / fmove z y / list a / fstm a z / {w} h{n} / send a / use k'
DEEP = [(depth(n, w), 'RACE', 'reject', 'reject') for n in (7, 8, 9) for w in ('fst', 'fmove c')]      # the path limit is eight

def shapes():
    wrong = 0
    for text, *want in SHAPES + DEEP + [(n, prog, *w) for n, prog, *w in LOOPS]:
        prog = parse(text) if isinstance(want[0], str) else want.pop(0)
        got = []
        for name in ('today', 'freeze', 'full'):
            r, rep = verdict(prog, RULES[name])
            bad = ' '.join(sorted(set(r.outs) - {'ok', 'CYCLE'})) or 'ok'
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
                bad = [o not in ('ok', 'CYCLE') for o in base.outs]
                note(f'{name}: newly rejected, ' + ('every run bad' if all(bad) else 'some run bad' if any(bad)
                     else 'copies a dead borrow' if copied
                     else 'needless (puts the value back)' if any(x[0] == 'fstm' for x in B.iter_stmts(prog))
                     else 'needless (hands it to another local)' if any(x[0] in ('move', 'asgm', 'usingm') for x in B.iter_stmts(prog)) else 'needless (OTHER)'), prog)
                continue
            if RACED - set(rep): note(f'{name}: SILENT RACE', prog)      # by the raced object's own transfer
            elif rep: note(f'{name}: reported transfer, ' + ('may race' if RACED else 'never races'), prog)
            if 'FAULT' in r.outs: note(f'{name}: accepted, may FAULT', prog)
            if r.outs and all(o == 'FAULT' for o in r.outs): note(f'{name}: accepted, every run FAULTs', prog)
            if set(r.bad) - {'RACE', 'reported-residual'} - ({'T1-leak'} if 'CYCLE' in r.outs else set()): note(f'{name}: VIOLATION {r.bad}', prog)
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
