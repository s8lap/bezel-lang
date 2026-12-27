import re,subprocess,collections
fs=subprocess.run(['git','ls-files','*.bzl','*.cpp'],capture_output=True,text=True).stdout.split()
Q=set('Where Select SelectMany Take Skip TakeWhile SkipWhile OrderBy OrderByDescending GroupBy Concat Zip Distinct Union Intersect Except'.split())
LIB=set('Split ToArray Sorted Reversed ToSet ToDictionary ReadAllLines GetFiles GetDirectories ToCharArray ReadAllBytes'.split())
call=re.compile(r'(new\s+)?\b(\w+)(?:<[\w<>, ]*>)?\((?:[^()\n]|\((?:[^()\n]|\((?:[^()\n]|\([^()\n]*\))*\))*\))*\)\.(\w+)(?:<[^>()\n]*>)?\(')
C=collections.defaultdict(lambda:[0,set()])
for f in fs:
    t=open(f,errors='replace').read()
    if f.endswith('.bzl'): t='\n'.join(l for l in t.split('\n') if not l.lstrip().startswith('//'))
    else: t='\n'.join(l for l in t.split('\n') if not l.lstrip().startswith('//'))
    ow=set(re.findall(r'\b(\w+)(?:<[^>]*>)?\([^()\n]*\)\s*:\s*owned\s+(?!IEnum|IOwning|IAsync|Task|OwningTask|IOrd|IGroup)',t))
    g='study' if 'ergonomics' in f else 'rule cases' if 'rules/cases' in f else 'compiler tests' if f.startswith('tests') else 'other'
    for m in call.finditer(t):
        if not (m[1] or m[2] in ow or m[2] in LIB): continue
        k='query' if m[3] in Q else 'Drain' if m[3]=='Drain' else 'GetEnumerator' if re.fullmatch(r'Get(Owning|Async|OwningAsync)?Enumerator',m[3]) else None
        if k: C[g,k][0]+=1; C[g,k][1].add(f)
for k in sorted(C): print(k,C[k][0],'uses in',len(C[k][1]),'files')
for k in [('compiler tests','GetEnumerator'),('compiler tests','Drain'),('compiler tests','query'),('study','query')]:
    print(k,sorted(x.split('/')[-1] for x in C[k][1])[:30])
