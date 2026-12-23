"""Join the pieces of programs that a test builds from a shared header, and wrap the conformance fragments (OUT/g2).

    python3 -I join_programs.py REPO OUT
"""
import re,subprocess,os,hashlib,sys
from multiprocessing import Pool
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'extract_programs.py')).read().split("seen={}")[0].replace("'g/'","'g2/'"))
def lits(t):
    out=[];cur=[]
    for m in tok.finditer(t):
        if m.group(2) is not None or m.group(3) is not None:
            cur.append(m.group(2) if m.group(2) is not None else re.sub(r'\\(.)',lambda k:esc.get(k.group(1),k.group(1)),m.group(3)))
        elif m.group(6) and cur: out.append(''.join(cur)); cur=[]
    if cur: out.append(''.join(cur))
    return out
def one(f):
    t=open(R+f,encoding='utf-8',errors='replace').read(); L=list(dict.fromkeys(x for x in lits(t) if '\n' in x)); r=[]
    H=[x for x in L if re.search(r'^\s*(//[^\n]*\n\s*)*module\s',x)]; F=[x for x in L if x not in H and re.search(r'\b(method|var|constructor|class|end)\b',x)]
    T=[x for x in F if re.match(r'\s*end\b',x)][:4]+['','end Program;\n','  end Main;\nend Program;\n','    return 0;\n  end Main;\nend Program;\n']
    n=0
    # only fragments that can matter: a move, a dispose or a store, after a borrow
    for x in F:
        if not re.search(r'\b(var|const)\s+\w+[^\n]*:=\s*[\w.!]*[A-Za-z_]\w*!?\s*;',x): continue
        for h in (H[:12] or ['module Conf;\n','module Conf;\npublic class Program\n','module Conf;\npublic class Program\n  public static method Main()\n']):
            for tl in T: r.append((f,h+x+tl)); n+=1
    return r
if __name__=='__main__':
    n=0;idx=open(B+'g2.idx','w');seen=set();fr=0
    with Pool(4) as p:
        for r in p.imap_unordered(one,fs,50):
            for f,s in r:
                h=hashlib.md5(s.encode()).hexdigest()[:16]
                if h in seen: continue
                seen.add(h); d=O+h[:2]; os.makedirs(d,exist_ok=True); open(d+'/'+h+'.bzl','w').write(s); idx.write(f'{h}\t{f}\n')
    pre=open(R+'tests/conformance/preamble.bzl').read(); C=R+'tests/conformance/cases/'
    for c in sorted(os.listdir(C)):
        b=open(C+c,errors='replace').read(); ms=re.match(r'((?:\s*(?:import|//)[^\n]*\n)*)',b).group(1); rest=b[len(ms):]
        if re.search(r'^\s*module ',b,re.M): continue
        v=[]
        for q in('',pre):
            v+=['module Conf;\n'+ms+q+rest,'module Conf;\n'+ms+q+'public class Program\n'+rest+'\nend Program;\n','module Conf;\n'+ms+q+'public class Program\n  public static async method M(): Task\n'+rest+'\n  end M;\nend Program;\n']
        for s in v:
            h=hashlib.md5(s.encode()).hexdigest()[:16]
            if h in seen: continue
            seen.add(h); d=O+h[:2]; os.makedirs(d,exist_ok=True); open(d+'/'+h+'.bzl','w').write(s); idx.write(f'{h}\tconf/{c}\n')
    print(len(seen))
