"""Lists static methods that return a record or choice which may hold a borrow and that take a plain argument which
can lend one. Syntactic, over the declarations in the same program. Read-only over the tree."""
import re,glob
import os
R=os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)),"../../.."))+"/"
LIB=set('Object Span ReadOnlySpan ArraySpan ReadOnlyArraySpan Array List Dictionary HashSet OwningArray Exception Random Encoding StringBuilder Stream'.split())
def units():
    for p in glob.glob(R+'tests/**/*.bzl',recursive=True)+glob.glob(R+'docs/**/*.bzl',recursive=True)+glob.glob(R+'examples/**/*.bzl',recursive=True): yield p,open(p,errors='replace').read()
    for p in glob.glob(R+'docs/*.md'):
        for i,b in enumerate(re.findall(r'```bezel\n(.*?)```',open(p).read(),re.S)): yield f'{p}#{i}',b
    for p in glob.glob(R+'tests/**/*.cpp',recursive=True):
        t=open(p,errors='replace').read()
        for i,b in enumerate(re.split(r'\n(?:TEST(?:_F|_P)?)\(',t)):
            raw=re.findall(r'R"(\w*)\((.*?)\)\1"',b,re.S); 
            s='\n'.join(x[1] for x in raw)+'\n'+' '.join(x.replace('\\n','\n').replace('\\"','"') for x in re.findall(r'"((?:[^"\\\n]|\\.)*)"',re.sub(r'R"(\w*)\((.*?)\)\1"','',b,flags=re.S)))
            nm=b.split(')')[0].replace('\n',' ')[:90]
            yield f'{p}:{nm}',s
u=h=0
for p,t in units():
    u+=1
    kinds=set(re.findall(r'\b(?:class|interface)\s+(\w+)',t)); hold=set()
    f=lambda x: (lambda a: a and not a.group(1) and not a.group(2) and a.group(3) in kinds|LIB)(re.match(r'\s*(owned\s+)?\w+\s*:\s*(owned\s+)?([\w.]+)',x))
    for m in re.finditer(r'\brecord\s+(?:struct\s+)?(\w+)(?:<[^>]*>)?\s*\(([^()]*)\)',t):
        if any(f(x) for x in m.group(2).split(',')): hold.add(m.group(1))
    for m in re.finditer(r'\bchoice\s+(\w+)(?:<[^>]*>)?(.*?)\bend\b',t,re.S):
        if any(f(x) for q in re.findall(r'\(([^()]*)\)',m.group(2)) for x in q.split(',')): hold.add(m.group(1))
    if not hold: continue
    h+=1
    for m in re.finditer(r'\bstatic\s+(?:async\s+)?method\s+(\w+)(?:<[^>]*>)?\s*\(([^()]*)\)\s*:\s*(\w+)[^\n;=]{0,12}(?=(.{0,170}))',t,re.S):
        if m.group(3) in hold and any(f(x) or (lambda a:a and a.group(1) in hold)(re.match(r'\s*\w+\s*:\s*(\w+)',x)) for x in m.group(2).split(',')):
            print(p.replace(R,''),'|',m.group(1)+'('+m.group(2)+'): '+m.group(3),'|',' '.join(m.group(4).split())[:130])
print('units',u,'with holders',h)
