"""Counts task starts that are not awaited in place, and later transfers of a value such a task was started over.
Syntactic, one method at a time: a later `move x` or `return x;` of a name that appears in the start. Read-only over the tree."""
import re,glob,os
R=os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)),'../../..'))+'/'
def units():
    for p in glob.glob(R+'tests/**/*.bzl',recursive=True): yield p,open(p,errors='replace').read()
    for p in glob.glob(R+'docs/**/*.md',recursive=True):
        for i,m in enumerate(re.finditer(r'```bezel\n(.*?)```',open(p,errors='replace').read(),re.S)): yield f'{p}#{i}',m.group(1)
    raw=re.compile(r'R"([A-Za-z_]*)\((.*?)\)\1"',re.S); lit=re.compile(r'(?:"(?:[^"\\\n]|\\.)*"\s*){3,}')
    for p in glob.glob(R+'tests/**/*.cpp',recursive=True):
        t=open(p,errors='replace').read()
        for i,m in enumerate(raw.finditer(t)): yield f'{p}#r{i}',m.group(2)
        for i,m in enumerate(lit.finditer(t)):
            s=''.join(re.findall(r'"((?:[^"\\\n]|\\.)*)"',m.group(0))).replace('\\n','\n').replace('\\"','"')
            if 'Task' in s: yield f'{p}#s{i}',s
n=starts=0
for p,t in units():
    if 'Task' not in t: continue
    n+=1
    names=set(re.findall(r'method\s+(\w+)(?:<[^>]*>)?\s*\((?:[^()]|\([^()]*\))*\)\s*:\s*(?:owned\s+)?(?:Owning)?Task\b',t))|{'Delay','WhenAll','WhenAny'}
    L=t.split('\n')
    for i,l in enumerate(L):
        for m in re.finditer(r'(?<!await )\b(?:(\w+)\.)?(\w+)(?:<[^>]*>)?\(',l):
            if m.group(2) not in names or re.search(r'\bmethod\b',l) or 'await '+m.group(0) in l: continue
            args=l[m.end():]; used=set(re.findall(r'(?<![\w.])([a-z_]\w*)\b(?!\s*\()',args))|({m.group(1)} if m.group(1) else set())
            starts+=1
            for j in range(i+1,len(L)):
                if re.match(r'\s*end\s+\w+;|\s*(public|private|static).*\bmethod\b',L[j]): break
                seg=L[j]
                for x in re.findall(r'\bmove\s+(\w+)',seg)+([re.search(r'return\s+(\w+);',seg).group(1)] if re.search(r'return\s+(\w+);',seg) else []):
                    if x in used: print(f'{p.replace(R,"")}:{i+1}->{j+1}: {l.strip()[:90]} || {L[j].strip()[:80]}')
print('units naming Task',n,'starts not awaited in place',starts)
