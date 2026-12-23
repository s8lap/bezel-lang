"""Counts task starts that are not awaited in place, and later transfers of a value such a task was started over.
Syntactic, one method at a time: a later `move x` or `return x;` of a name that appears in the start. No aliases, no
control flow. Read-only over the tree. The probes beside this file are a check of the script: it must find `t23_handler`."""
import re, glob, os
HERE = os.path.dirname(os.path.abspath(__file__)); R = os.path.abspath(os.path.join(HERE, '../../..')) + '/'
LIB = set('''Delay WhenAll WhenAny SendAsync ReceiveAsync Receive ReadAsync WriteAsync MoveNextAsync DisposeAsync LockAsync AcquireAsync
ReadAllAsync WriteAllAsync FlushAsync Join ReadAllTextAsync WaitAsync RaiseAsync ConnectAsync AcceptAsync'''.split())
def units():
    for p in glob.glob(R + 'tests/**/*.bzl', recursive=True): yield p, open(p, errors='replace').read()
    for p in glob.glob(R + 'docs/**/*.md', recursive=True):
        for i, m in enumerate(re.finditer(r'```bezel\n(.*?)```', open(p, errors='replace').read(), re.S)): yield f'{p}#{i}', m.group(1)
    raw = re.compile(r'R"([A-Za-z_]*)\((.*?)\)\1"', re.S); lit = re.compile(r'(?:"(?:[^"\\\n]|\\.)*"\s*){3,}')
    for p in glob.glob(R + 'tests/**/*.cpp', recursive=True):
        t = open(p, errors='replace').read()
        for i, m in enumerate(raw.finditer(t)): yield f'{p}#r{i}', m.group(2)
        for i, m in enumerate(lit.finditer(t)):
            s = '\n'.join(re.findall(r'"((?:[^"\\\n]|\\.)*)"', m.group(0))).replace('\\n', '\n').replace('\\"', '"')
            if 'Task' in s: yield f'{p}#s{i}', s
def scan(p, t):
    names = set(re.findall(r'method\s+(\w+)(?:<[^>]*>)?\s*\((?:[^()]|\([^()]*\))*\)\s*:\s*(?:owned\s+)?(?:Owning)?Task\b', t)) | LIB
    names |= set(re.findall(r'(?:var|const)\s+(\w+)(?:\s*:[^=]*)?\s*:=\s*async lambda', t))
    L = t.split('\n'); starts = 0; hits = []
    for i, l in enumerate(L):
        if re.search(r'\bmethod\b', l) or l.strip().startswith('//'): continue
        for m in re.finditer(r'(?<![\w.])(?:([\w.\[\]]+)\.)?(\w+)(?:<[^>]*>)?\(', l):
            if m.group(2) not in names or re.search(r'await\s+$', l[:m.start()]): continue
            args = l[m.end():]; used = set(re.findall(r'(?<![\w.])([a-z_]\w*)\b(?!\s*\()', args)) - set(re.findall(r'\bmove\s+(\w+)', args))
            if m.group(1): used.add(re.split(r'[.\[]', m.group(1))[0])
            starts += 1
            for j in range(i + 1, len(L)):
                if re.search(r'\bmethod\b', L[j]): break
                for x in re.findall(r'\bmove\s+(\w+)|\breturn\s+(\w+);', L[j]):
                    if (x[0] or x[1]) in used: hits.append(f'{p.replace(R, "")}:{i+1}->{j+1}: {l.strip()[:90]} || {L[j].strip()[:80]}')
    return starts, hits
if __name__ == '__main__':
    n = starts = 0
    for p, t in units():
        if 'Task' not in t and 'async' not in t: continue
        n += 1; k, hits = scan(p, t); starts += k
        for h in hits: print(h)
    print('units naming Task or async', n, '; starts not awaited in place', starts)
    for p in sorted(glob.glob(HERE + '/probes/*.bzl')): print('check', os.path.basename(p), len(scan(p, open(p).read())[1]))
