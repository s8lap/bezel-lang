"""Write the programs that the C++ tests hold as string literals to OUT/g, one file each (index: OUT/g.idx).

    python3 -I extract_programs.py REPO OUT
"""
import re,subprocess,os,hashlib,sys
R=sys.argv[1].rstrip('/')+'/'; B=sys.argv[2].rstrip('/')+'/'; O=B+'g/'; os.makedirs(O,exist_ok=True)
fs=subprocess.run(['git','-C',R,'ls-files','tests/*.cpp','tests/*.hpp'],capture_output=True,text=True).stdout.split()
tok=re.compile(r'R"([A-Za-z_]*)\((.*?)\)\1"|"((?:[^"\\\n]|\\.)*)"|(//[^\n]*)|(\s+)|(.)',re.S)
esc={'n':'\n','t':'\t','"':'"','\\':'\\','r':'\r','0':'\0'}
seen={}; idx=open(B+'g.idx','w')
for f in fs:
    t=open(R+f,encoding='utf-8',errors='replace').read(); cur=[]; at=0
    def flush():
        global cur
        s=''.join(cur); cur=[]
        if '\n' in s and re.search(r'\bend\b',s) and re.search(r'\b(method|constructor|destructor|property)\b',s):
            if not re.search(r'^\s*module\s',s,re.M): s='module Conf;\n'+s
            h=hashlib.md5(s.encode()).hexdigest()[:16]
            if h not in seen: seen[h]=1; open(O+h+'.bzl','w').write(s); idx.write(f'{h}\t{f}:{t.count(chr(10),0,at)+1}\n')
    for m in tok.finditer(t):
        if m.group(2) is not None or m.group(3) is not None:
            if not cur: at=m.start()
            cur.append(m.group(2) if m.group(2) is not None else re.sub(r'\\(.)',lambda k:esc.get(k.group(1),k.group(1)),m.group(3)))
        elif m.group(6): flush()
    flush()
print(len(seen))
