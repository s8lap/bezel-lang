"""Programs where a stored callback or `scoped` borrow is followed by a transfer in the same body."""
import re,os
R=['tests','examples']; reg=re.compile(r'\.Subscribe\(|\.Register\(|\+=\s*(async\s+)?lambda|\(scoped [a-z_]|\.Spawn\((async )?lambda|\.Add\(scoped|, scoped [a-z]\w*\)')
tr=re.compile(r'Domain\.Spawn\([^;]*move|\.Send(Async)?\([^;]*move|\.Write(Async)?\([^;]*move|\.TrySend\([^;]*move|Shared<[^;]*move')
n=b=0; hits=[]
for r in R:
    for d,_,fs in os.walk(r):
        for f in fs:
            if not f.endswith(('.bzl','.cpp','.h')): continue
            t=open(os.path.join(d,f),errors='replace').read()
            progs=[t] if f.endswith('.bzl') else re.findall(r'R"\w*\((.*?)\)\w*"',t,re.S)
            for p in progs:
                n+=1
                if not reg.search(p): continue
                b+=1
                # same body: split at method/constructor heads
                for body in re.split(r'\n\s*(?:public|private|static|protected|internal|override|async)[^\n]*(?:method|constructor)[^\n]*',p):
                    if reg.search(body):
                        m=reg.search(body); rest=body[m.start():]
                        if tr.search(rest): hits.append((os.path.join(d,f),tr.search(rest).group(0)[:90])); break
print(n,b,len(hits)); [print(*h) for h in hits]
