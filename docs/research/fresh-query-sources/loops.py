import re,os,subprocess,collections
# run from the repository root
fs=subprocess.run(['git','ls-files','*.bzl','*.cpp'],capture_output=True,text=True).stdout.split()
PROD=r'(?:Split|ToArray|ToList|Sorted|Reversed|ToSet|ToDictionary|ReadAllLines|GetFiles|GetDirectories|ToCharArray|ReadAllBytes|ReadAll|GetBytes|Slice)'
loop=re.compile(r'\bfor\s+(?:var\s+)?[\w,\s():]+?\s+in\s+((?:[^\n]|\n(?!\s*do\b))*?)\s+do\b')
def depth_split(e):
    # top-level postfix steps of a chain
    out=[];d=0;cur=''
    for ch in e:
        if ch in '([': d+=1
        if ch in ')]': d-=1
        if ch=='.' and d==0: out.append(cur);cur=''
        else: cur+=ch
    out.append(cur); return out
cnt=collections.defaultdict(collections.Counter); hits=collections.defaultdict(list)
for f in fs:
    t=open(f,errors='replace').read()
    g='study' if 'ergonomics-study' in f else 'rule corpus' if 'rules/cases' in f else 'doc corpus' if 'tests/conformance' in f else 'research' if f.startswith('docs/') else 'examples' if f.startswith('examples') else 'compiler tests'
    owned=set(re.findall(r'method\s+(\w+)(?:<[^>]*>)?\([^)]*\)\s*:\s*owned\b',t))
    for m in loop.finditer(t):
        e=m[1].strip()
        if len(e)>300: continue
        cnt[g]['loops']+=1
        s=depth_split(e); k=None
        for i,p in enumerate(s[:-1]):
            n=re.match(r'\s*(?:new\s+)?(\w+)',p); n=n and n[1]
            fresh= re.match(r'\s*new\s',p) or ('(' in p and (n in owned or re.fullmatch(PROD,n or '')))
            if fresh and s[i+1:]: k=i
        if k is not None:
            cnt[g]['temp then step']+=1; hits[g].append((f,e[:150].replace('\n',' ')))
        n=re.match(r'\s*(\w+)',s[-1]); 
        if '(' in s[-1] and n and (re.fullmatch(PROD,n[1]) or n[1] in owned): cnt[g]['owned result is the source']+=1
    for m in re.finditer(r'\bvar\s+(\w+)\s*(?::[^:=\n]*)?:=\s*([^;\n]*\)\s*);\s*(?://[^\n]*)?\n\s*for\s+var\s+\w+\s+in\s+(\w+)\.(\w+)\(',t):
        if m[1]==m[3] and len(re.findall(r'\b%s\b'%m[1],t[m.start():m.start()+1500]))==2: cnt[g]['named only for the loop']+=1; hits[g+' named'].append((f,m[0][:170].replace('\n',' ')))
for g in cnt: print(g,dict(cnt[g]))
for g in hits:
    print('##',g)
    for h in hits[g][:14]: print('  ',h[0][-70:],'|',h[1])
