"""Add proposal 0220's counting pass to a scratch worktree of the compiler (never to the repository).

    python3 -I make_scan.py WORKTREE

It writes src/ownership/StageBScan.cpp, calls it beside the existing 28.7 pass, and gives Driver.cpp a `main` that
reads a list of program paths and checks each in a fork. Build the front end (common, support, lexer, parser, sema,
flow, ownership, module, driver, runtime), stub the two code-generation entry points, and link with libLLVM.

Output, tab separated: `U path ok|err borrows ends moves` per program and `S path ok|err line message` per use found.
A call does not end the window, it only sets the flag `c`, so the pass counts too much there. It does not follow a borrow
through a join of different sources, a record, a closure or a pattern, so it counts too little there.
"""
import sys
W=sys.argv[1].rstrip("/")+"/"
s=open(W+"src/ownership/Ownership_FieldWriteUse.cpp").read()
pre=s[s.index("#include <algorithm>"):s.index("// ---------------------------------------------------------------------------\n// The dataflow state.")]
util=s[s.index("const ast::Expr* peelBang"):s.index("// A primitive VALUE type")]
ref=s[s.index("bool isReferenceTyped"):s.index("struct PendingDiag")]
out=pre+util+ref+r'''
// Counting pass for proposal 0220 (upper bound). A place is a root plus owned fields.
struct Place { const void* root=nullptr; std::vector<const sema::FieldSymbol*> f;
  bool operator==(const Place& o) const { return root==o.root && f==o.f; } };
bool under(const Place& a,const Place& p){ return a.root==p.root && a.f.size()>=p.f.size() && std::equal(p.f.begin(),p.f.end(),a.f.begin()); }
struct Fact { Place p; std::string name,text; SourceLocation at; char dead=0; SourceLocation killAt; std::string how; std::string flags;
  bool operator==(const Fact& o) const { return dead ? dead==o.dead : (!o.dead && p==o.p); } };
struct State { bool reach=true; std::map<const ast::Node*,Fact> m;
  bool operator==(const State& o) const { return reach==o.reach && m==o.m; } };
void addFlag(Fact& f,char c){ if(f.flags.find(c)==std::string::npos) f.flags+=c; }
void join(State& a,const State& b){ if(!b.reach) return; if(!a.reach){a=b;return;}
  for(auto it=a.m.begin();it!=a.m.end();){ auto o=b.m.find(it->first);
    if(o==b.m.end()||!(o->second==it->second)) it=a.m.erase(it); else { for(char c:o->second.flags) addFlag(it->second,c); ++it; } } }
int nBorrow=0,nEnd=0,nMoveOut=0; bool counted=false;
class Scan { public:
  Scan(sema::SemaContext& c):ctx(c){}
  void run(const StmtList& b){ State st; block(b,st);
    std::stable_sort(pend.begin(),pend.end(),[](auto&a,auto&b){return a.off<b.off;});
    std::unordered_set<const ast::Node*> seen; for(auto& d:pend) if(seen.insert(d.key).second) ctx.diagnostics().report(Severity::Warning,d.loc,d.msg); }
 private:
  struct P{ const ast::Node* key; std::size_t off; SourceLocation loc; std::string msg; };
  sema::SemaContext& ctx; std::vector<P> pend; std::vector<std::vector<const ast::Node*>> scopes; 
  struct Loop{ std::vector<State> jumps; std::size_t depth; }; std::vector<Loop> loops;
  static bool ownedField(const sema::FieldSymbol& fs){ return !fs.posParam && fs.parent && fs.parent->kind==ast::TypeDeclKind::Class && hasModifier(fs,"owned") && !hasModifier(fs,"static"); }
  const void* rootOf(const sema::Symbol* s){ if(!s) return nullptr; if(dynamic_cast<const sema::LocalSymbol*>(s)) return s->decl; if(dynamic_cast<const sema::ParameterSymbol*>(s)) return s; return nullptr; }
  // the exact place `e` reads; false when none
  bool place(const ast::Expr* e,const State& st,Place& o,std::string& t,std::string* flags=nullptr){
    e=peelBang(e); if(!e) return false; static const int thisRoot=0;
    if(auto* id=dynamic_cast<const ast::IdentifierExpr*>(e)){
      if(id->name=="this"){ o=Place{&thisRoot,{}}; t="this"; return true; }
      const sema::Symbol* s=ctx.exprSymbol(*id);
      if(auto* fs=dynamic_cast<const sema::FieldSymbol*>(s)){ if(!ownedField(*fs)) return false; o=Place{&thisRoot,{fs}}; t=std::string(id->name); return true; }
      const void* r=rootOf(s); if(!r) return false;
      if(s->decl){ auto it=st.m.find(s->decl); if(it!=st.m.end()){ if(it->second.dead) return false; o=it->second.p; t=std::string(id->name); if(flags) *flags+=it->second.flags+"h"; return true; } }
      o=Place{r,{}}; t=std::string(id->name); return true; }
    if(auto* ma=dynamic_cast<const ast::MemberAccessExpr*>(e)){
      auto* fs=dynamic_cast<const sema::FieldSymbol*>(ctx.exprSymbol(*e)); if(!fs||!ownedField(*fs)) return false;
      if(!place(ma->target.get(),st,o,t,flags)) return false; o.f.push_back(fs); t+="."+std::string(ma->member); return true; }
    return false; }
  bool inside(const ast::Expr* e,const State& st,Place& o,std::string& t,std::string* fl){ bool first=true; for(e=peelBang(e);e;e=peelBang(e),first=false){ if(!first&&place(e,st,o,t,fl)) return !(o.f.empty()); 
      if(auto* x=dynamic_cast<const ast::MemberAccessExpr*>(e)) e=x->target.get(); else if(auto* x=dynamic_cast<const ast::CallExpr*>(e)){ e=x->callee.get(); if(auto* m=dynamic_cast<const ast::MemberAccessExpr*>(e)) e=m->target.get(); else return false; } else if(auto* x=dynamic_cast<const ast::IndexExpr*>(e)) e=x->target.get(); else return false; } return false; }
  static bool has(const Fact& f,char c){ return f.flags.find(c)!=std::string::npos; }
  void use(const ast::IdentifierExpr& id,State& st){ if(!st.reach) return; const sema::Symbol* s=ctx.exprSymbol(id); if(!s||!s->decl) return;
    auto it=st.m.find(s->decl); if(it==st.m.end()||!it->second.dead) return; Fact& f=it->second; if(has(f,'o')) return;
    pend.push_back({it->first,id.span.begin.offset,id.span.begin,std::string("STAGE-")+f.dead+" use of `"+f.name+"` (read `"+f.text+"` line "+std::to_string(f.at.line)+"); "+f.how+" line "+std::to_string(f.killAt.line)+" flags="+f.flags}); }
  void flagAll(State& st,char c){ for(auto& [k,f]:st.m) if(!f.dead) addFlag(f,c); }
  // the value at `p` was disposed at `loc`
  void kill(const Place& p,SourceLocation loc,const std::string& how,State& st){ if(!p.f.empty()) ++nEnd; for(auto it=st.m.begin();it!=st.m.end();){ Fact& f=it->second;
      if(!f.dead && under(f.p,p)){ if(f.p==p&&!has(f,'i')){ f.dead='B'; f.killAt=loc; f.how=how; ++it; } else it=st.m.erase(it); } else ++it; } }
  void transfer(const Place& p,SourceLocation loc,const std::string& how,State& st){ for(auto& [k,f]:st.m) if(!f.dead&&under(f.p,p)){ f.dead='A'; f.killAt=loc; f.how=how; } }
  void reroot(const Place& p,const Place& to,State& st,char fl){ if(!p.f.empty()) ++nMoveOut; for(auto& [k,f]:st.m) if(!f.dead&&under(f.p,p)){ std::vector<const sema::FieldSymbol*> v=to.f; v.insert(v.end(),f.p.f.begin()+p.f.size(),f.p.f.end()); f.p=Place{to.root,v}; addFlag(f,fl); } }
  // is `e` a move, and of what
  bool moved(const ast::Expr* e,bool marker,const State& st,Place& p){ e=peelBang(e); std::string t;
    if(auto* u=dynamic_cast<const ast::UnaryExpr*>(e)) if(u->op=="move") return place(u->operand.get(),st,p,t);
    if(marker) return place(e,st,p,t); return false; }
  void args(const std::vector<ast::CallArgument>& as,State& st){ for(auto& a:as) if(a.value){ 
      if(!a.modifier.empty()&&a.modifier!="scoped") if(auto* id=dynamic_cast<const ast::IdentifierExpr*>(a.value.get())){ drop(*id,st); continue; }
      ev(a.value.get(),st); } }
  void drop(const ast::IdentifierExpr& id,State& st){ const sema::Symbol* s=ctx.exprSymbol(id); if(s&&s->decl){ st.m.erase(s->decl); for(auto it=st.m.begin();it!=st.m.end();) if(!it->second.dead&&it->second.p.root==s->decl) it=st.m.erase(it); else ++it; } }
  void ev(const ast::Expr* e,State& st){ if(!e) return;
    if(auto* id=dynamic_cast<const ast::IdentifierExpr*>(e)){ use(*id,st); auto* s=ctx.exprSymbol(*id); if(s&&!rootOf(s)&&!dynamic_cast<const sema::FieldSymbol*>(s)) flagAll(st,'c'); return; }
    if(auto* u=dynamic_cast<const ast::UnaryExpr*>(e)) if(u->op=="move"){ ev(u->operand.get(),st); ev(u->replacement.get(),st); Place p; std::string t; if(place(u->operand.get(),st,p,t)) transfer(p,u->span.begin,"transfer of `"+t+"`",st); flagAll(st,'m'); return; }
    if(auto* m=dynamic_cast<const ast::MarkedTransferExpr*>(e)){ (void)m; flagAll(st,'m'); return; }
    if(auto* x=dynamic_cast<const ast::MemberAccessExpr*>(e)){ ev(x->target.get(),st); if(!dynamic_cast<const sema::FieldSymbol*>(ctx.exprSymbol(*e))) flagAll(st,'c'); return; }
    if(auto* x=dynamic_cast<const ast::CallExpr*>(e)){ ev(x->callee.get(),st); args(x->args,st); flagAll(st,'c');
      return; }
    if(auto* x=dynamic_cast<const ast::NullCondCallExpr*>(e)){ ev(x->callee.get(),st); args(x->args,st); flagAll(st,'c'); return; }
    if(auto* x=dynamic_cast<const ast::NewExpr*>(e)){ args(x->args,st); flagAll(st,x->args.empty()?'n':'c'); return; }
    if(auto* x=dynamic_cast<const ast::IndexExpr*>(e)){ ev(x->target.get(),st); args(x->indices,st); flagAll(st,'c'); return; }
    if(auto* be=dynamic_cast<const ast::BinaryExpr*>(e)){ ev(be->left.get(),st); ev(be->right.get(),st); return; }
    if(dynamic_cast<const ast::LambdaExpr*>(e)) flagAll(st,'l');
    forEachChild(*e,[&](const ast::Expr& c){ ev(&c,st); },[&](const ast::Stmt& s){ auto onE=[&](const ast::Expr& n){ if(auto* id=dynamic_cast<const ast::IdentifierExpr*>(&n)) use(*id,st); };
        auto onS=[&](const ast::Stmt& q){ if(auto* as=dynamic_cast<const ast::AssignmentStmt*>(&q)) if(auto* id=dynamic_cast<const ast::IdentifierExpr*>(as->target.get())) drop(*id,st); }; walkStmtDeep(s,onE,onS); });
    if(dynamic_cast<const ast::InterpolatedStringExpr*>(e)||dynamic_cast<const ast::CollectionLiteralExpr*>(e)) flagAll(st,'c'); }
  // a value goes to a fresh or rewritten place
  void endScope(const std::vector<const ast::Node*>& ds,State& st,SourceLocation loc){ for(auto it=ds.rbegin();it!=ds.rend();++it){ kill(Place{*it,{}},loc,"scope end of the taker declared",st); 
      for(auto j=st.m.begin();j!=st.m.end();) if(!j->second.dead&&j->second.p.root==*it) j=st.m.erase(j); else ++j; } }
  void block(const StmtList& b,State& st){ scopes.emplace_back(); for(auto& s:b) if(s) stmt(*s,st); auto ds=std::move(scopes.back()); scopes.pop_back(); if(st.reach&&!b.empty()) endScope(ds,st,b.back()?b.back()->span.end:SourceLocation{}); }
  void decl(const ast::Node& d,std::string_view name,const ast::Expr* init,bool marker,State& st){
    scopes.back().push_back(&d); st.m.erase(&d); if(!init) return; Place p;
    if(moved(init,marker,st,p)){ const ast::Expr* c=peelBang(init); if(auto* u=dynamic_cast<const ast::UnaryExpr*>(c)) ev(u->replacement.get(),st), c=u->operand.get(); if(auto* ma=dynamic_cast<const ast::MemberAccessExpr*>(peelBang(c))) ev(ma->target.get(),st); reroot(p,Place{&d,{}},st,'t'); return; }
    ev(init,st); if(!st.reach) return; std::string t,fl; if(!isReferenceTyped(ctx.exprType(*peelBang(init)))) return;
    if(!place(init,st,p,t,&fl)){ if(!inside(peelBang(init),st,p,t,&fl)) return; fl+='i'; }
    if(p.f.empty()&&fl.empty()) fl+='o';                      // a borrow of the binding itself: today's rules
    if(!p.f.empty()) ++nBorrow; Fact f; f.p=p; f.name=name; f.text=t; f.at=d.span.begin; f.flags=fl; if(p.f.size()>1) f.flags+='2'; st.m[&d]=f; }
  void assign(const ast::AssignmentStmt& as,State& st){ const ast::Expr* tg=as.target.get(); const ast::Expr* v=as.value.get();
    if(!tg||as.op!=":="){ ev(tg,st); ev(v,st); flagAll(st,'c'); return; }
    Place to; std::string t; std::string fl;
    auto* id=dynamic_cast<const ast::IdentifierExpr*>(tg); const sema::Symbol* s=id?ctx.exprSymbol(*id):nullptr; bool local=s&&rootOf(s);
    if(!local){ if(auto* ma=dynamic_cast<const ast::MemberAccessExpr*>(tg)) ev(ma->target.get(),st); else if(!id) ev(tg,st); }
    State before=st; Place src; std::string t2; bool mv=moved(v,as.valueHasOwnedMarker,st,src);
    if(local){ if(mv){ if(auto* u=dynamic_cast<const ast::UnaryExpr*>(peelBang(v))) ev(u->replacement.get(),st); static int hidden; reroot(src,Place{&hidden,{}},st,'t'); kill(Place{s->decl?(const void*)s->decl:(const void*)s,{}},as.span.begin,"overwrite of `"+std::string(id->name)+"`",st); reroot(Place{&hidden,{}},Place{s->decl?(const void*)s->decl:(const void*)s,{}},st,'t'); return; }
      ev(v,st); Place p; std::string tt,ff; bool pl=place(v,st,p,tt,&ff)&&isReferenceTyped(ctx.exprType(*peelBang(v))); 
      const void* r=s->decl?(const void*)s->decl:(const void*)s; auto own=st.m.find(s->decl); if(own==st.m.end()||s->decl==nullptr) kill(Place{r,{}},as.span.begin,"overwrite of `"+std::string(id->name)+"`",st);
      if(s->decl){ st.m.erase(s->decl); if(pl&&!(false)&&!(p.root==r)){ Fact f; f.p=p; f.name=std::string(id->name); f.text=tt; f.at=as.span.begin; f.flags=ff+"r"; st.m[s->decl]=f; } } return; }
    bool ok=place(tg,st,to,t)&&!to.f.empty();
    if(ok){ // a store into an owned field
      std::vector<const ast::Node*> vict; for(auto& [k,f]:st.m) if(!f.dead&&f.p==to) vict.push_back(k);
      if(!mv){ // a marker-free consume of a named owned local follows the value
        if(auto* vi=dynamic_cast<const ast::IdentifierExpr*>(peelBang(v))){ Place q; std::string z; if(place(vi,st,q,z)&&q.f.empty()&&q.root!=nullptr){ src=q; mv=true; use(*vi,st);} } if(!mv) ev(v,st); }
      else if(auto* u=dynamic_cast<const ast::UnaryExpr*>(peelBang(v))) ev(u->replacement.get(),st);
      static int hid; if(mv) reroot(src,Place{&hid,{}},st,'s');
      kill(to,as.span.begin,"write to `"+t+"`",st); flagAll(st,'d'); if(mv) reroot(Place{&hid,{}},to,st,'s'); return; }
    if(mv){ ev(v,st); return; }
    if(auto* vi=dynamic_cast<const ast::IdentifierExpr*>(peelBang(v))){ Place q; std::string z; use(*vi,st); if(place(vi,st,q,z)&&q.f.empty()){ // consumed only when the slot owns; count it as an upper bound
          for(auto& [k,f]:st.m) if(!f.dead&&under(f.p,q)) { f.dead='A'; f.killAt=as.span.begin; f.how="store of `"+z+"`"; addFlag(f,'?'); } } flagAll(st,'c'); return; }
    ev(v,st); flagAll(st,'c'); }
  bool dispose(const ast::Expr* e,Place& p,std::string& t,State& st){ if(auto* u=dynamic_cast<const ast::UnaryExpr*>(e)) if(u->op=="await") e=u->operand.get();
    const std::unique_ptr<ast::Expr>* cal=nullptr; if(auto* c=dynamic_cast<const ast::CallExpr*>(e)){ if(!c->args.empty()) return false; cal=&c->callee; } else if(auto* c=dynamic_cast<const ast::NullCondCallExpr*>(e)){ if(!c->args.empty()) return false; cal=&c->callee; } else return false;
    const ast::Expr* tg=nullptr; std::string_view m; if(auto* a=dynamic_cast<const ast::MemberAccessExpr*>(cal->get())){ tg=a->target.get(); m=a->member; } else if(auto* a=dynamic_cast<const ast::NullCondMemberExpr*>(cal->get())){ tg=a->target.get(); m=a->member; }
    if(!tg||(m!="Dispose"&&m!="DisposeAsync")) return false; ev(tg,st); return place(tg,st,p,t); }
  template<class F> void loop(State& st,F&& it){ const State entry=st; State head=entry; for(int r=0;;++r){ auto mk=pend.size(); loops.push_back({{},scopes.size()}); State back=head,ex; it(back,ex); Loop fr=std::move(loops.back()); loops.pop_back(); State nx=entry; join(nx,back); for(auto& c:fr.jumps) join(nx,c); if(nx==head||r>=16){ State o=ex; for(auto& b:fr.jumps) join(o,b); if(r>=16) o.m.clear(); st=o; return; } pend.resize(mk,P{}); head=nx; } }
  void stmt(const ast::Stmt& s,State& st){
    if(auto* x=dynamic_cast<const ast::LocalDecl*>(&s)){ decl(*x,x->name,x->initializer.get(),x->initializerHasOwnedMarker,st); return; }
    if(auto* x=dynamic_cast<const ast::LocalConstDecl*>(&s)){ decl(*x,x->name,x->value.get(),false,st); return; }
    if(auto* x=dynamic_cast<const ast::ExpressionStmt*>(&s)){ Place p; std::string t; State b=st; if(dispose(x->expr.get(),p,t,st)){ kill(p,x->span.begin,"disposal of `"+t+"`",st); flagAll(st,'d'); return; } ev(x->expr.get(),st); return; }
    if(auto* x=dynamic_cast<const ast::AssignmentStmt*>(&s)){ assign(*x,st); return; }
    if(auto* x=dynamic_cast<const ast::IncrementStmt*>(&s)){ ev(x->target.get(),st); return; }
    if(auto* x=dynamic_cast<const ast::DiscardStmt*>(&s)){ ev(x->value.get(),st); Place p; std::string t; const ast::Expr* v=peelBang(x->value.get()); if(auto* u=dynamic_cast<const ast::UnaryExpr*>(v)) if(u->op=="move"){ return; } if(dynamic_cast<const ast::IdentifierExpr*>(v)&&place(v,st,p,t)&&p.f.empty()) kill(p,x->span.begin,"discard of `"+t+"`",st); flagAll(st,'d'); return; }
    if(auto* x=dynamic_cast<const ast::ReturnStmt*>(&s)){ ev(x->value.get(),st); st.reach=false; return; }
    if(auto* x=dynamic_cast<const ast::ThrowStmt*>(&s)){ ev(x->value.get(),st); st.reach=false; return; }
    if(auto* x=dynamic_cast<const ast::YieldStmt*>(&s)){ ev(x->value.get(),st); flagAll(st,'c'); if(x->isBreak) st.reach=false; return; }
    if(dynamic_cast<const ast::BreakStmt*>(&s)||dynamic_cast<const ast::ContinueStmt*>(&s)){ for(auto& l:loops){ State j=st; for(std::size_t i=scopes.size();i>l.depth;--i) endScope(scopes[i-1],j,s.span.begin); l.jumps.push_back(j);} st.reach=false; return; }
    if(auto* x=dynamic_cast<const ast::IfStmt*>(&s)){ std::vector<State> es; ev(x->ifBranch.condition.get(),st); { State t=st; block(x->ifBranch.body,t); es.push_back(t);} for(auto& e:x->elifBranches){ ev(e.condition.get(),st); State t=st; block(e.body,t); es.push_back(t);} if(x->hasElse) block(x->elseBody,st); for(auto& t:es) join(st,t); return; }
    if(auto* x=dynamic_cast<const ast::WhileStmt*>(&s)){ loop(st,[&](State& c,State& e){ ev(x->condition.get(),c); e=c; block(x->body,c); }); return; }
    if(auto* x=dynamic_cast<const ast::ForStmt*>(&s)){ ev(x->iterable.get(),st); ev(x->withExpr.get(),st); flagAll(st,'c'); loop(st,[&](State& c,State& e){ e=c; block(x->body,c); }); return; }
    if(auto* x=dynamic_cast<const ast::DoEndBlock*>(&s)){ block(x->body,st); return; }
    if(auto* x=dynamic_cast<const ast::TryStmt*>(&s)){ State at=st; State n=st; block(x->body,n); std::unordered_set<const ast::Node*> bad; for(auto it=at.m.begin();it!=at.m.end();){ auto o=n.m.find(it->first); if(o==n.m.end()||!(o->second==it->second)) it=at.m.erase(it); else ++it; }
      for(auto& a:x->catches){ State t=at; ev(a.guard.get(),t); if(a.body) stmt(*a.body,t); join(n,t);} if(x->hasFinally) block(x->finallyBody,n); st=n; return; }
    if(auto* x=dynamic_cast<const ast::CaseStmt*>(&s)){ ev(x->scrutinee.get(),st); flagAll(st,'c'); std::vector<State> es; for(auto& a:x->arms){ State t=st; ev(a.guard.get(),t); if(a.bodyKind==ast::CaseArmBodyKind::Block) block(a.stmts,t); else ev(a.exprBody.get(),t); es.push_back(t);} for(auto& t:es) join(st,t); return; }
  }
};
} // namespace
void stageCounts(int* o){ o[0]=nBorrow;o[1]=nEnd;o[2]=nMoveOut; }
void stageBScan(const std::vector<std::unique_ptr<ast::Stmt>>& body, sema::SemaContext& ctx){
  Scan(ctx).run(body); auto ns=[](const ast::Stmt&){}; auto oe=[&](const ast::Expr& e){ if(auto* l=dynamic_cast<const ast::LambdaExpr*>(&e)) if(l->isBlockBody) Scan(ctx).run(l->stmts); };
  for(auto& s:body) if(s) walkStmtDeep(*s,oe,ns); }
} // namespace bezel::ownership
'''
open(W+"src/ownership/StageBScan.cpp","w").write(out)
f=W+"src/ownership/Ownership_FieldWriteUse.cpp"
if "stageBScan" not in s:
    s=s.replace("void checkUseAfterDominatingFieldWrite(\n","void stageBScan(const std::vector<std::unique_ptr<ast::Stmt>>&, sema::SemaContext&);\nvoid checkUseAfterDominatingFieldWrite(\n",1).replace("    FieldWriteUse(ctx, allowParamRoots).run(body);\n","    stageBScan(body, ctx);\n    FieldWriteUse(ctx, allowParamRoots).run(body);\n",1); open(f,"w").write(s)
g=W+"src/driver/Driver.cpp"; d=open(g).read()
if "scanMain" not in d:
    i=d.index("std::vector<SourceLocation> collectScopedAwaitBindSites("); j=d.index("\n}\n",i)+3
    b=d[i:j].replace("std::vector<SourceLocation> collectScopedAwaitBindSites(","std::vector<Diagnostic> scanUnit(",1).replace("std::vector<SourceLocation> sites;","std::vector<Diagnostic> sites;")
    b=b.replace("if (!unit || scratch.hasErrors()) return sites;","if (!unit || scratch.hasErrors()) return scratch.diagnostics();")
    k=b.index("    for (const Diagnostic& d : scratch.diagnostics())"); b=b[:k]+"    return scratch.diagnostics();\n}\n"
    d=d[:j]+b+d[j:]
    d+='''
#include <fstream>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>
// scanMain LIST: one path per line; each is checked in a fork.
namespace bezel::ownership { void stageCounts(int*); }
int main(int argc,char** argv){ std::ifstream l(argv[1]); std::string p; while(std::getline(l,p)){ std::cout.flush(); pid_t c=fork(); if(c==0){ alarm(20); std::ifstream f(p); std::stringstream ss; ss<<f.rdbuf(); std::string src=ss.str(); auto ds=bezel::scanUnit(src,{}); int e=0; std::string first; for(auto& d:ds) if(d.severity==bezel::Severity::Error){ if(!e) first=d.message; ++e; }
   std::cout<<"U\\t"<<p<<"\\t"<<(e?"err":"ok"); { int c[3]; bezel::ownership::stageCounts(c); std::cout<<"\\t"<<c[0]<<"\\t"<<c[1]<<"\\t"<<c[2]; } std::cout<<"\\n"; if(e&&argc>2) std::cout<<"E\\t"<<first.substr(0,160)<<"\\n"; for(auto& d:ds) if(d.message.rfind("STAGE-",0)==0) std::cout<<"S\\t"<<p<<"\\t"<<(e?"err":"ok")<<"\\t"<<d.location.line<<"\\t"<<d.message<<"\\n"; std::cout.flush(); _exit(0);} int w; waitpid(c,&w,0); if(w) std::cout<<"X\\t"<<p<<"\\t"<<w<<"\\n"; } }
'''
    open(g,"w").write(d)
