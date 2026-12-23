#!/usr/bin/env python3
"""Finds, in the test tree and the documents, every place that puts a value type that holds borrows (spec 3.6) where 9.7
bars it from an object: a class field or property, a collection held by a field, a generic class that stores its T, and
also the local collections of such values, which are admitted today and which proposal 0223 would bound more tightly.

Syntactic: types are read from the declarations of the same program; no flow. A program is a .bzl file, a ```bezel block
of a document, or one string literal of a C++ test. Read-only.
    python3 -I count_stores.py            the counts
    python3 -I count_stores.py --list K   every hit of kind K (field, null, static, coll, generic, local, token, async)
    python3 -I count_stores.py --check    run over ../probes, whose answers are known"""
import re, glob, os, sys, collections
HERE = os.path.dirname(os.path.abspath(__file__)); R = os.path.abspath(os.path.join(HERE, '../../../..')) + '/'
SPANS = {'Span', 'ReadOnlySpan', 'ArraySpan', 'ReadOnlyArraySpan'}
LIBCLASS = set('''Object Exception Stream StringBuilder OwningBuffer Array List LinkedList Queue Stack Set Dictionary SortedDictionary
OwningArray OwningDictionary CancellationTokenSource Task Thread Channel Shared IEnumerable IComparer IEqualityComparer'''.split())
COLL = r'(?:Array|List|LinkedList|Queue|Stack|PriorityQueue|Set|SortedSet|Dictionary|SortedDictionary|ConcurrentQueue|SlotMap)'
def units():
    man = {}
    for l in open(R + 'tests/conformance/rules/manifest.tsv'):
        c = l.rstrip('\n').split('\t'); man[c[0]] = c[3]
    for p in sorted(glob.glob(R + 'tests/**/*.bzl', recursive=True)) + sorted(glob.glob(R + 'examples/**/*.bzl', recursive=True)):
        n = os.path.basename(p)[:-4]; yield p.replace(R, ''), man.get(n, '?'), open(p, errors='replace').read()
    for p in sorted(glob.glob(R + 'docs/*.md')):
        for i, b in enumerate(re.findall(r'```bezel\n(.*?)```', open(p).read(), re.S)): yield f'{p.replace(R, "")}#{i}', 'doc', b
    raw = re.compile(r'R"([A-Za-z_]*)\((.*?)\)\1"', re.S); lit = re.compile(r'(?:"(?:[^"\\\n]|\\.)*"\s*){3,}')
    for p in sorted(glob.glob(R + 'tests/**/*.cpp', recursive=True)):
        t = open(p, errors='replace').read()
        for i, m in enumerate(raw.finditer(t)): yield f'{p.replace(R, "")}:{t.count(chr(10), 0, m.start()) + 1}', 'cpp', m.group(2)
        for i, m in enumerate(lit.finditer(raw.sub('""', t))):
            s = '\n'.join(re.findall(r'"((?:[^"\\\n]|\\.)*)"', m.group(0))).replace('\\n', '\n').replace('\\"', '"')
            yield f'{p.replace(R, "")}#s{i}', 'cpp', s
def clean(t): return re.sub(r'"(?:[^"\\\n]|\\.)*"', '""', re.sub(r'//[^\n]*', '', re.sub(r'/\*.*?\*/', '', t, flags=re.S)))
def holders(t):
    """names of the record and choice types of this program that hold borrows, by 9.7's field-level definition"""
    kinds = set(re.findall(r'\b(?:class|interface)\s+(\w+)', t)) | LIBCLASS
    comp = {}
    for m in re.finditer(r'\brecord\s+(\w+)(?:<[^>]*>)?\s*\(([^()]*(?:\([^()]*\)[^()]*)*)\)', t):
        comp.setdefault(m.group(1), []).extend(re.findall(r'\w+\s*:\s*(owned\s+)?(\[[^\]]*\])?\s*([A-Z]\w*)', m.group(2)))
    for m in re.finditer(r'\brecord\s+(\w+)(?:<[^>]*>)?(.*?)\bend\s+\1', t, re.S):
        comp.setdefault(m.group(1), []).extend(re.findall(r'^\s*(?:public|private)?\s*\w+\s*:\s*(owned\s+)?(\[[^\]]*\])?\s*([A-Z]\w*)[^;\n(]*;', m.group(2), re.M))
    for m in re.finditer(r'\bchoice\s+(\w+)(?:<[^>]*>)?(.*?)\bend\b', t, re.S):
        for q in re.findall(r'\(([^()]*)\)', m.group(2)):
            comp.setdefault(m.group(1), []).extend((o or '', a, ty) for o, a, ty in re.findall(r'(owned\s+)?\w+\s*:\s*(?:owned\s+)?(\[[^\]]*\])?\s*([A-Z]\w*)', q) if 'owned' not in q)
    hold = set(SPANS)
    while True:
        new = {n for n, cs in comp.items() if any(not o and 'owned' not in a and (ty in kinds or ty in hold) for o, a, ty in cs)} - hold
        if not new: return hold, kinds
        hold |= new
def classes(t):
    """(name, type parameters, primary parameters, body) for each class; nested ones are read with their parent"""
    for m in re.finditer(r'\bclass\s+(\w+)(<[^>]*>)?\s*(\([^()]*(?:\([^()]*\)[^()]*)*\))?(.*?)\bend\s+\1\s*;', t, re.S): yield m.group(1), re.findall(r'\b([A-Z]\w*)\b', m.group(2) or ''), m.group(3) or '', m.group(4)
def scan(t):
    t = clean(t); hold, kinds = holders(t); T = r'(?:' + '|'.join(sorted(hold)) + r')'
    H = rf'(?:\[\d+\]\s*(?:{T}\b|(?:{"|".join(sorted(kinds - LIBCLASS)) or "ZZZ"})\b(?!\s*\())|{T}\b)'
    fld = rf'^\s*((?:(?:public|private|protected|internal|static|readonly|owned|property|virtual|override)\s+)*)(\w+)\s*:\s*({{}})(?:<[^;:=]*>)?\??\s*(?=:=|;|$)'
    out = collections.defaultdict(list); gen = {}
    for name, tps, prim, body in classes(t):
        lines = [l for l in body.split('\n') if not re.match(r'\s*(var|const|return|if|for|while|method)\b', l) and ' method ' not in l and 'constructor' not in l]
        for l in lines:
            s = ' '.join(l.split())
            m = re.match(fld.format(H), l)
            if m and '=>' not in l:
                out['static' if 'static' in m.group(1) else 'null' if re.search(r':=\s*new\s+\w+(<[^>]*>)?\((?:null|\d+|,|\s)*\)|CancellationToken\.None', l) else 'field'].append(f'{name}: {s[:110]}')
            m = re.match(fld.format(rf'{COLL}<[^;:=]*\b{T}\b[^;:=]*>|CancellationToken\b'), l)
            if m and '=>' not in l: out['token' if 'CancellationToken' in l.split(':', 1)[1][:22] else 'coll'].append(f'{name}: {s[:110]}')
            for p in tps:
                if re.match(fld.format(rf'{p}\b|{COLL}<[^;:=]*\b{p}\b[^;:=]*>'), l): gen[name] = s[:80]
        if prim and re.search(rf':\s*{H}', prim) : out['field'].append(f'{name}: primary {prim[:90]}')
        if 'CancellationToken' in prim: out['token'].append(f'{name}: primary {prim[:90]}')
    for g in gen:
        for m in re.finditer(rf'\b{g}<[^;()]*\b{T}\b[^;()]*>', t): out['generic'].append(f'{m.group(0)} over {gen[g]}'); break
    for l in t.split('\n'):
        if re.search(rf'\bvar\s+\w+.*(?::|new)\s*(?:owned\s+)?{COLL}<[^;]*\b{T}\b', l): out['local'].append(' '.join(l.split())[:120])
        if re.search(rf'\basync\b.*\(.*:\s*{H}', l) or re.search(rf'\bTask<\s*{H}', l): out['async'].append(' '.join(l.split())[:120])
    return out
if __name__ == '__main__':
    if '--check' in sys.argv:
        for p in sorted(glob.glob(HERE + '/../probes/*.bzl')): print(os.path.basename(p), {k: len(v) for k, v in scan(open(p).read()).items()})
        sys.exit()
    want = sys.argv[sys.argv.index('--list') + 1] if '--list' in sys.argv else None
    n = 0; tab = collections.Counter()
    for p, exp, t in units():
        n += 1
        for k, v in scan(t).items():
            tab[k, exp] += 1
            if k == want: print(exp, '|', p, '|', ' ;; '.join(v[:3]))
    if not want:
        exps = ['accept', 'run', 'reject', 'cpp', 'doc', '?']
        print('programs read:', n); print('programs with at least one', *exps, sep='\t')
        for k in ('field', 'null', 'coll', 'generic', 'token', 'static', 'local', 'async'): print(k, *(tab[k, e] for e in exps), sep='\t')
