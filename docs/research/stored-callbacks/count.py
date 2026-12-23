"""Method bodies where a stored callback or `scoped` borrow is followed by a `move` or a `return` of a name."""
import re,os
reg=re.compile(r'\.Subscribe\(|\.Register\(|\+=\s*(async\s+)?lambda|\+=\s*(this\.)?[A-Z]\w*;|\(scoped [a-z_]\w*[),]|\.Spawn\((async )?lambda|\.Add\(scoped|, scoped [a-z]\w*\)|new \w+(<[^>]*>)?\((async )?lambda')
decl=re.compile(r'(?:constructor|method)[^\n]*\bscoped [a-z_]\w*:')
tr=re.compile(r'\bmove [a-z_][\w]*\.[\w.!]+|\bmove _\w+|\bmove \w+|\breturn [a-z_]\w*;')
n=b=0;h={'field':[], 'local':[], 'return':[]};mreg=0
for r in ['tests','examples']:
  for d,_,fs in os.walk(r):
    for f in fs:
      if not f.endswith(('.bzl','.cpp','.h')): continue
      t=open(os.path.join(d,f),errors='replace').read()
      for p in ([t] if f.endswith('.bzl') else re.findall(r'R"\w*\((.*?)\)\w*"',t,re.S)):
        n+=1
        seen=set()
        for body in re.split(r'\n\s*(?:public|private|static|protected|internal|override|async)[^\n]*(?:method|constructor)[^\n]*',p):
          m=reg.search(body)
          if not m: continue
          b+=1
          rest=body[m.end():]
          for x in tr.finditer(rest):
            k='return' if x.group(0).startswith('return') else ('field' if re.match(r'move (_|\w+\.)',x.group(0)) else 'local')
            if k not in seen:
              seen.add(k); h[k].append((os.path.join(d,f),x.group(0)))
print(n,b,{k:len(v) for k,v in h.items()})
for x in h['field']: print('F',*x)
for x in h['local'][:60]: print('L',*x)
for x in h["return"]: print("R",*x)
