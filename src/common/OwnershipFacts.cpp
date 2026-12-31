#include "common/OwnershipFacts.hpp"
#include "common/BuiltinRegistry.hpp"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "ast/Node.hpp"
#include "sema/FieldSymbolAccessors.hpp"
#include "sema/IfaceBound.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Sendability.hpp"  // stdlibValueHolds
#include "sema/SubstArgs.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"
#include "sema/TypeResolution.hpp"

// #1414 Stage 4 Phase A — the shared ownership-facts core (see the header).
//
// The bodies below are the pre-refactor codegen predicates
// (Emitter::isFreshOwnedClassProducer / Emitter::isBuiltinOwnedTransferCall,
// LlvmBackend_Setup.cpp) relocated VERBATIM so both the ownership pass and the
// Emitter reach one copy.  Not one line of classification logic changed: this
// is a behaviour-preserving extraction, gated by the full suite.  The known
// drift (#1388 / #1415) is Phase B and is left untouched here.

namespace bezel::common {

// fix #3634 (§22.10 v0.180 / #3205, v0.286) — see the header declaration for
// the fact/mechanism argument. Relocated VERBATIM from codegen's
// `Emitter::isCapturedOwnedPrimaryParam` (LlvmBackend_impl.hpp), which is now
// a one-line delegating wrapper around this — the #2654 pattern. Not one
// token of the condition changed; this is a behaviour-preserving extraction.
bool isCapturedOwnedPrimaryParam(const sema::FieldSymbol* fs) {
    return fs->posParam && fs->parent &&
           fs->parent->kind == ast::TypeDeclKind::Class &&
           fs->posParam->modifier == "owned" && !fs->posParamInitRef;
}

// fix #7025 (follow-up, §8.7 / §27.6 / §28.2, v0.340): the ONE authority for
// "this expression is a method-group reference to a class's own
// compiler-generated `Dispose`". See the header declaration for the spec
// citations and the reason the shape needs its own recognizer (the generated
// member has no MethodDecl and no MethodSymbol, so sema binds nothing).
bool isGeneratedDisposeMethodRef(const ast::Expr* e, sema::SemaContext& ctx) {
    const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e);
    if (!ma || !ma->target) return false;
    if (ma->member != "Dispose") return false;
    // A real MethodSymbol (a user interface's declared `Dispose`, reached
    // through a user interface) is the ORDINARY §27.6 reference and keeps its
    // own thunk and its own capture bookkeeping.
    if (ctx.exprSymbol(*e)) return false;
    const sema::TypeRef* recvTy = ctx.exprType(*ma->target);
    if (!recvTy || recvTy->kind != sema::TypeRef::Kind::Named) return false;
    const sema::TypeSymbol* ts = recvTy->declaration;
    if (!ts || ts->kind != ast::TypeDeclKind::Class) return false;
    // §8.7: "Static classes, records, enums, choices, primitives, and inline
    // arrays do not implement `IDisposable`." A static class has no instance,
    // so no value of that type can reach here — but the check keeps the
    // predicate honest for the imported case, where the modifier list is not
    // carried over the module boundary.
    for (std::string_view mod : ts->modifiers)
        if (mod == "static") return false;
    return true;
}

// fix #7025 (follow-up, §27.6 / §28.2 / §28.6, v0.343): the STORAGE a
// method-group receiver denotes. See the header declaration for the contract.
//
// The FIXTURE: the explicit spelling `this.d` and the bare spelling `d` are
// the SAME storage — sema binds the SAME FieldSymbol to both — so the §28.2
// borrow fact must land on it for both. Before this, only the bare spelling
// was recorded (the receiver had to be an `IdentifierExpr`), and the explicit
// spelling took the eager-reclaim path at the explicit `Dispose()` — the
// measured heap-use-after-free: the group's capture (§27.6) pointed at a
// block the explicit dispose had already freed, and §28.2's "the receiver's
// block stays live until the holder's release point" did not hold.
sema::Symbol* methodGroupReceiverStorage(sema::SemaContext& ctx,
                                         const ast::Expr* recv) {
    if (!recv) return nullptr;
    if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(recv))
        return ctx.exprSymbol(*id);
    if (const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(recv)) {
        // `this.d` — the EXPLICIT spelling of the bare field read `d`. Sema
        // attaches the member's FieldSymbol to the MemberAccessExpr
        // (ExprTypecheck), which is the SAME symbol the bare spelling
        // resolves to — so the two spellings share one storage, and one fact.
        if (auto* fs = dynamic_cast<sema::FieldSymbol*>(ctx.exprSymbol(*ma)))
            return fs;
    }
    return nullptr;
}

// §28.9 "Trivial-dispose classes" (v0.286) — see the header. This is the
// pre-#3632 (TypeSymbol-only) entry point. It cannot read a field's RESOLVED
// TypeRef without a `SemaContext`, so its `owned`-field arm is the
// pre-recursive-clause reading: any non-static `owned` field disqualifies.
// That is the SAFE direction (a wrong "non-trivial" frees a no-op Dispose;
// a wrong "trivial" leaks, §6c), and it preserves byte-identical behaviour
// for every caller that does not opt into the new TypeRef+SemaContext
// overload below. The widening (issue 3632) lives in the TypeRef overload;
// callers that thread the active `SemaContext` see it; every existing
// caller keeps the conservative reading.
bool isNonTrivialDisposeClass(const sema::TypeSymbol* decl,
                              ImportedDisposeVerdict importedVerdict) {
    bool reject = false;
    std::unordered_set<const sema::TypeSymbol*> visitedBase;
    const std::size_t kMaxWalk = 4096;  // defensive; base chains are shallow
    std::size_t walked = 0;
    for (const sema::TypeSymbol* cur = decl; cur && !reject;) {
        if (++walked > kMaxWalk) break;
        if (!visitedBase.insert(cur).second) break;  // cycle guard (#1624)
        // fix #3191 (§3.6 / §28.9 / §21.9 / §2.8.2, family M2 of umbrella
        // #3152): an IMPORTED class's carried §3.6 verdict, consulted BEFORE the
        // member scan below — because for an imported class that scan cannot
        // succeed. A class's destructor is deliberately not part of the exported
        // member list (`convertMember`: "§13.3: not part of the public surface —
        // Dispose() is", and there is no `MetaMemberKind::Destructor`), and
        // `ModuleLoader` builds a `DestructorSymbol` on exactly one path — the
        // generic body re-parse. So EVERY non-generic imported class scanned as
        // "no destructor" and this function answered trivial-dispose for all of
        // them, whatever they declared.
        //
        // §2.8.2 requires the artifact interface to carry the §3.6 derived type
        // properties as "computed verdicts for non-generic public types",
        // naming trivial-dispose among them and stating the consequence of
        // omitting them: the consumer must "either reject imported types at
        // those rules or guess". The verdict is now carried
        // (MetaTypeDecl::nonTrivialDispose) and replayed by ModuleLoader, so the
        // question this function asks has an answer on the imported side rather
        // than a default.
        //
        // Checked PER LEVEL, not once at `decl`, which is what makes the
        // reachable shape work: a LOCAL `class Derived: Res` over an imported
        // `Res` has no destructor and no `owned` field of its own, so the
        // verdict must be found when the walk REACHES `Res`. The carried verdict
        // is itself the full recursive answer for the imported type, so the walk
        // is finished the moment it fires.
        //
        // Note the asymmetry this deliberately does NOT introduce: a `false`
        // verdict never short-circuits. Absent (a pre-#3191 artifact) and
        // "genuinely trivial" are the same read, and both must fall through to
        // the member scan, which still decides correctly for a local type and
        // degrades to exactly the pre-fix answer for a stale imported one.
        //
        // fix #3588 (§28.9 / §21.9, v0.286): `importedVerdict` gates ONLY this
        // arm — the structural member scan below runs either way, so a LOCAL
        // non-trivial-dispose class is classified identically for every
        // caller. See the header for which caller asks for `Ignore` and why.
        if (importedVerdict == ImportedDisposeVerdict::Consult &&
            cur->importedNonTrivialDispose) {
            reject = true;
            break;
        }
        for (sema::Symbol* m : cur->members) {
            if (dynamic_cast<sema::DestructorSymbol*>(m)) {
                reject = true;
                break;
            }
            auto* fs = dynamic_cast<sema::FieldSymbol*>(m);
            if (!fs) continue;
            // fix #2666 (§28.9 v0.237 / §15.1.1): an owning-inline-array
            // field — `[N owned]T?` or `[N owned]T`, an `ast::TypeKind::
            // InlineArray` whose `arrayOwned` flag is set — disqualifies
            // trivial-dispose per the spec's third arm. The ownedness lives
            // in the TYPE, not in `fs->modifiers`, so the `owned`-modifier
            // arm below does not see it. Read directly from the AST: a
            // primary-ctor parameter's TYPE lives at `fs->posParam->type`,
            // a body FieldDecl's TYPE at `fd->type`. The IMPORTED-class
            // short-circuit above (`importedNonTrivialDispose`) already
            // covers wire-side fidelity: the exporter runs this same
            // predicate, and the carried verdict is replayed at import.
            // fix #3650: the ONE both-sources field-declared-type accessor
            // (src/sema/FieldSymbolAccessors.hpp) replaces this file's own
            // copy of the AST cast — see that header for the full rationale.
            const ast::Type* fieldAstTy = sema::fieldDeclTypeOf(fs);
            if (fieldAstTy &&
                fieldAstTy->kind == ast::TypeKind::InlineArray &&
                fieldAstTy->arrayOwned) {
                reject = true;
                break;
            }
            if (fs->posParam) {
                // fix #3205 (§22.10 v0.254) / fix #3634: `isCapturedOwnedPrimaryParam`
                // (declared above) is the widened `!posParamInitRef`-only gate,
                // so a NEVER-referenced `owned` primary-ctor parameter is also
                // counted as non-trivial-dispose storage here. See that
                // predicate's declaration comment for the fact/mechanism
                // argument and #3205's four-case truth table. Walked AFTER the
                // inline-array arm above so a primary-ctor parameter whose type
                // is `[N owned]T?` is also caught (#2666); record positional
                // fields skip the inline-array leg via `fieldAstTy == null`
                // for the `record` parent (their type resolves to the
                // param's type, but the inline-array arm above rejects first
                // for owning records — rejected separately).
                //
                // Before #3634 this repeated the condition inline
                // (character-identical to codegen's own copy); it now calls
                // the ONE shared predicate both consumers share, so a future
                // widening of one edits both from a single site.
                if (isCapturedOwnedPrimaryParam(fs)) {
                    reject = true;
                    break;
                }
                continue;
            }
            // A `static owned` field (§22.12 rule 4) is disposed at
            // process-exit order (§22.13), not by this instance's Dispose()
            // — exclude it, or a class whose only `owned` member is static
            // would be wrongly classified non-trivial-dispose here.
            bool isStatic = false, isOwned = false;
            for (auto mod : fs->modifiers) {
                if (mod == "static") isStatic = true;
                if (mod == "owned") isOwned = true;
            }
            if (isOwned && !isStatic) {
                reject = true;
                break;
            }
        }
        sema::TypeSymbol* nextBase = nullptr;
        for (sema::TypeSymbol* b : cur->baseTypes)
            if (b && b->kind == ast::TypeDeclKind::Class) {
                nextBase = b;
                break;
            }
        cur = nextBase;
    }
    return reject;
}

namespace {

// fix #3632 (§28.9 v0.286, §3.6 rule 2): the §28.9 "no `owned` fields of
// NON-TRIVIAL-DISPOSE TYPE" recursive clause, walked coinductively.
//
// fix #11148 (§37.8 / §3.6 rule 2, v0.376): the walk became a MEMO walk.
// The old walk carried a PATH set of DECLARATIONS and re-walked a class once
// per PATH that reached it, so the work was exponential in the number of
// paths through the ownership graph (a set of N classes that own each other
// has exponentially many: #11148 measured N = 10 at 51.7 s and N = 12 as
// "not ended in 60 s"). The memo walks each NODE once per question and
// remembers its answer.
//
// WHY THE MEMO IS THE COINDUCTIVE ANSWER. §37.8 reads "Mutually-recursive
// `owned` trivial-dispose references are admitted; the property is evaluated
// coinductively (assume the types under test trivial-dispose, then check the
// rules)" — that is the GREATEST FIXED POINT of the trivial-dispose
// predicate, and the greatest fixed point of that predicate is exactly "NO
// DISQUALIFYING FACT IS REACHABLE FROM THE CLASS":
//
//   (a) the set S = {C : no fact is reachable from C} satisfies the rules —
//       a class of S has no fact of its own, and every `owned` field type of
//       a class of S is in S (a fact reachable from the field type would be
//       reachable from the class), so S is a fixed point;
//   (b) every fixed point T is contained in S — if C ∈ T and a fact F were
//       reachable from C, closure under the field relation puts F in T, while
//       the rules forbid a fact-bearing class from being trivial-dispose.
//
// S is therefore the greatest fixed point, and the memo computes it: a node's
// answer is "is a fact reachable from it", and reachability is answered by
// visiting each node once.
//
// THE PROVISIONAL ANSWER IS NOT STORED. A node that is still being decided
// answers "trivial-dispose" — the coinductive assumption — and that answer
// breaks the cycle; it is NOT the node's answer and is NOT written into the
// memo. The node's own answer is written when its exploration finishes, and
// for a class in a cycle with no reachable fact that answer is
// "trivial-dispose" — the §37.8 "mutually-recursive `owned` trivial-dispose
// references are admitted" case, the SAME answer the old path-set walk gave.
//
// §3.6 rule 2 — PER INSTANTIATION. The memo is keyed by the node: the
// DECLARATION plus the INSTANTIATION it was reached at, so `Holder<X>` and
// `Holder<Y>` are two nodes with two answers (the field's type is substituted
// per instantiation, §3.6 rule 2 / #2145 / #3632).
struct DisposeWalkMemo {
    // The node key: the declaration plus the IDENTITY of the instantiation's
    // argument list. The arguments are identified by the ARGUMENT LIST'S OWN
    // IDENTITY (the storage its `genericArgs` vector holds), not by a copy of
    // the arguments: a resolved TypeRef's argument list is fixed once
    // resolution is done, and the list's identity is stable for the
    // compilation — so two spellings of one instantiation share a key when
    // they are one TypeRef, and a spelling that resolved to its own TypeRef
    // gets its own entry (the same answer, computed once more — never a
    // different answer).
    //
    // §3.6 rule 2: `Holder<X>` and `Holder<Y>` are two nodes with two
    // answers (the field's type is substituted per instantiation, §3.6
    // rule 2 / #2145 / #3632), and the two hold different argument lists, so
    // the two keys differ ✓.
    struct Key {
        const sema::TypeSymbol* decl = nullptr;
        const void* args = nullptr;  // the genericArgs vector's storage
        bool operator==(const Key& o) const {
            return decl == o.decl && args == o.args;
        }
    };
    struct KeyHash {
        std::size_t operator()(const Key& k) const {
            std::size_t h = std::hash<const void*>{}(k.decl);
            h ^= std::hash<const void*>{}(k.args) + 0x9e3779b97f4a7c15ULL +
                 (h << 6) + (h >> 2);
            return h;
        }
    };
    // The DECIDED answers, and the nodes still being decided.
    std::unordered_map<Key, bool, KeyHash> decided;
    std::unordered_set<Key, KeyHash> inProgress;
};

// The node key of a TypeRef: the declaration plus the identity of its
// generic-argument list (see `DisposeWalkMemo::Key`).
DisposeWalkMemo::Key disposeNodeKey(const sema::TypeRef* rt) {
    DisposeWalkMemo::Key key;
    key.decl = rt->declaration;
    key.args = rt->genericArgs.empty()
                    ? nullptr
                    : static_cast<const void*>(rt->genericArgs.data());
    return key;
}

bool isNonTrivialDisposeClassImpl(
    const sema::TypeRef* rt,
    const sema::SemaContext& ctx,
    common::ImportedDisposeVerdict importedVerdict,
    DisposeWalkMemo& memo);

// §3.6 rule 2 / §9.7 / #2145: substitute a bare type-parameter field
// reference (`owned field: T`) through `decl`'s `genericParams` ×
// `rt->genericArgs` — the §28.9 example `OwningBox<T>` reads the field
// type as `T`, resolves the parameter via the holder's genericArgs, and
// classifies the substituted type (`OwningBox<Connection>` →
// non-trivial-dispose iff `Connection` is). Returns rt unchanged when
// the substitution does not apply (a concrete, non-parameter type —
// the immediate-fix shape `class K { owned inner: Inner? }`, where
// `Inner?` has a declaration and is not a bare parameter).
const sema::TypeRef* substitutedTrivialDisposeFieldType(
    const sema::TypeSymbol* decl,
    const sema::TypeRef* rt,
    const sema::TypeRef* fieldTy) {
    if (!decl || !fieldTy) return fieldTy;
    // Only a bare type-parameter reference (Named, declaration-null,
    // argument-less, head naming one of `decl`'s genericParams) needs
    // substitution; a concrete type is a no-op. The shape matches
    // `substitutedChoicePayloadType` (§35.4) and the §9.7 record walk's
    // bare-parameter recognizer (#2145).
    if (fieldTy->kind != sema::TypeRef::Kind::Named || fieldTy->declaration)
        return fieldTy;
    if (!fieldTy->astNode || !fieldTy->astNode->name ||
        fieldTy->astNode->name->parts.empty())
        return fieldTy;
    if (decl->genericParams.empty() || rt->genericArgs.size() != decl->genericParams.size())
        return fieldTy;
    const std::string_view head = fieldTy->headName();
    for (std::size_t i = 0; i < decl->genericParams.size(); ++i) {
        const sema::Symbol* gp = decl->genericParams[i];
        if (!gp || gp->name != head) continue;
        const sema::TypeRef* arg = rt->genericArgs[i];
        if (arg && arg != fieldTy) return arg;
        return fieldTy;  // uninstantiated — keep the conservative reading.
    }
    return fieldTy;
}

bool isNonTrivialDisposeClassImpl(
    const sema::TypeRef* rt,
    const sema::SemaContext& ctx,
    common::ImportedDisposeVerdict importedVerdict,
    DisposeWalkMemo& memo) {
    if (!rt) return false;
    if (rt->kind != sema::TypeRef::Kind::Named) return false;
    sema::TypeSymbol* decl = rt->declaration;
    if (!decl) return false;  // bare generic parameter — uninstantiated
    if (decl->kind != ast::TypeDeclKind::Class) return false;
    // fix #11148 (§37.8 / §3.6 rule 2, v0.376): the MEMO. The key is the
    // NODE — the declaration plus the instantiation it was reached at — so
    // `Holder<X>` and `Holder<Y>` are two nodes with two answers (§3.6
    // rule 2), and every node is walked ONCE per question instead of once
    // per path that reaches it (the old path set made the walk exponential:
    // #11148's N = 10 took 51.7 s).
    DisposeWalkMemo::Key key = disposeNodeKey(rt);
    auto decided = memo.decided.find(key);
    if (decided != memo.decided.end()) return decided->second;
    // THE PROVISIONAL ANSWER (the coinductive assumption, §37.8): this node
    // is still being decided, so it answers "trivial-dispose" to break the
    // cycle. It is NOT this node's answer and is NOT stored — the node's own
    // answer is stored when its exploration finishes, which for a class in a
    // cycle with no reachable fact is "trivial-dispose" (the §37.8
    // "mutually-recursive `owned` trivial-dispose references are admitted"
    // case, the same answer the old path-set walk gave).
    if (!memo.inProgress.insert(key).second) return false;
    bool reject = false;
    const std::size_t kMaxWalk = 4096;
    std::size_t walked = 0;
    // The BASE chain's own cycle guard: a base that is already on this
    // chain is a malformed base-type graph, and the members it would
    // contribute are already examined in the frame that named it. The set
    // starts EMPTY: the first step IS the class itself, and the frame that
    // named it has already examined its members.
    std::unordered_set<const sema::TypeSymbol*> baseChain;
    sema::TypeSymbol* cur = decl;
    while (cur && !reject) {
        if (!baseChain.insert(cur).second) break;
        if (++walked > kMaxWalk) break;
        // fix #3191: imported classes consult the carried §3.6 verdict FIRST.
        if (importedVerdict == common::ImportedDisposeVerdict::Consult &&
            cur->importedNonTrivialDispose) {
            reject = true;
            break;
        }
        for (sema::Symbol* m : cur->members) {
            if (dynamic_cast<sema::DestructorSymbol*>(m)) { reject = true; break; }
            auto* fs = dynamic_cast<sema::FieldSymbol*>(m);
            if (!fs) continue;
            // fix #2666 / §15.1.1: an owning-inline-array field disqualifies
            // — the AST `arrayOwned` flag is read directly (no ctx needed).
            // Gate the AST cast on `fs->decl != nullptr` (an IMPORTED field
            // symbol has decl == nullptr per ModuleLoader's policy, #3149).
            // Imports are already short-circuited above via the Consult arm
            // of `importedNonTrivialDispose` (the exporter runs the same
            // predicate and carries the verdict across the wire, #3191).
            // fix #3650 (closes issue 3651's interim SEAM-ACCESSOR marker):
            // the ONE both-sources field-declared-type accessor, same as the
            // legacy overload's arm above.
            const ast::Type* fieldAstTy = sema::fieldDeclTypeOf(fs);
            if (fieldAstTy && fieldAstTy->kind == ast::TypeKind::InlineArray &&
                fieldAstTy->arrayOwned) { reject = true; break; }
            if (fs->posParam) {
                // fix #3205 / §22.10: a captured `owned` primary-ctor parameter
                // disqualifies regardless of type — its generated capture field
                // walks in the generated Dispose (the #3634 fact/mechanism).
                if (fs->parent && fs->parent->kind == ast::TypeDeclKind::Class &&
                    fs->posParam->modifier == "owned" && !fs->posParamInitRef) {
                    reject = true;
                    break;
                }
                continue;
            }
            // A `static owned` field (§22.12 rule 4) is disposed at process
            // exit, not by this instance's Dispose — exclude (§22.13).
            bool isStatic = false, isOwned = false;
            for (auto mod : fs->modifiers) {
                if (mod == "static") isStatic = true;
                if (mod == "owned") isOwned = true;
            }
            if (!isOwned || isStatic) continue;
            // fix #3632 (§28.9 / §3.6 rule 2, v0.286): the recursive clause.
            // An `owned` field of TRIVIAL-dispose type does NOT disqualify —
            // the disposal cascade over it runs no user code, exactly what
            // §28.9 asserts. Resolve the field's TypeRef through ctx, apply
            // per-instantiation substitution when the field's declared type
            // is a bare `T` (a `OwningBox<T>` over `Connection` reads the
            // substituted `Connection`, not the uninstantiated `T`), and
            // recurse. The recursive call uses the field's resolved TypeRef
            // (it carries the substituted genericArgs for any nested generic
            // field type, the §9.7 / #2145 record-walk discipline).
            const sema::TypeRef* fieldTy =
                sema::storageComponentType(fs, ctx);
            if (!fieldTy) continue;  // unknown → conservative-skip (no false reject)
            fieldTy = substitutedTrivialDisposeFieldType(cur, rt, fieldTy);
            // Only class/interface TypeRefs count toward the §28.9. A record,
            // enum, primitive, function, unit, inline-array is OUT by kind;
            // a Nullable<Inner> reads as Inner (the nullable flag is on the
            // TypeRef) — the recursion into Inner decides its verdict; a
            // null fieldTy (unresolved) is conservative-skip.
            if (fieldTy->kind != sema::TypeRef::Kind::Named) continue;
            if (!fieldTy->declaration) {
                // fix #3647 (§28.9 / §3.6 rule 2, v0.286): `declaration ==
                // nullptr` here has TWO causes, not one. (a) a still-bare
                // parameter that did not resolve (the holder itself is
                // uninstantiated, or the substitution didn't apply) — truly
                // unknown, conservative-reject is right. (b) a substitution
                // that DID apply, onto a real, resolved stdlib builtin with
                // NO user TypeSymbol at all — `Random`, `StringBuilder`, the
                // borrowing collections (`TypeResolution_Names.cpp`'s
                // "nullary stdlib classes: no user TypeDecl" list) — which
                // is not unresolved, just symbol-less. Measured: `OwningBox
                // <Random>` (§28.9's own worked "trivial-dispose for generic
                // class instantiations" example, substituting the spec's
                // OwningBox<T> at the stdlib's own worked trivial-dispose
                // type) fell into the (a) branch and rejected, which is
                // wrong per §3.6 rule 2 — `Random` unambiguously classifies
                // trivial-dispose (§28.9's own "Standard library classes
                // that are trivial-dispose include Random" sentence).
                //
                // Case (b) is exactly the question
                // `MethodOwnership::localIsTrivialDisposeNewBinding`
                // (Ownership.cpp) already answers for a no-TypeSymbol
                // builtin at the §28.3 auto-drop gate — reuse its authority,
                // `common::isChainClaimedBuiltinHeadName`, rather than a
                // second table. That table names exactly the builtins with
                // NO user TypeDecl that are ALSO trivial-dispose (the eight
                // borrowing collections, §28.9/§28.11's "they do not own
                // their elements"; the five vtable-less builtins Random /
                // Atomic / AtomicInteger / Stopwatch / Buffer; StringBuilder,
                // fix #2269's own citation of this same §28.9 sentence) — the
                // Owning* variants are deliberately absent (they DO own
                // storage, §28.9's non-trivial worked example), so they
                // still fall through to the conservative reject below,
                // unchanged. A head name NOT on the table (including one
                // this compiler has no builtin-registry entry for at all)
                // stays the (a) conservative reject — this widens ONLY the
                // classes the existing authority already calls
                // trivial-dispose, never a class it does not name.
                if (!fieldTy->headName().empty() &&
                    common::isChainClaimedBuiltinHeadName(
                        fieldTy->headName())) {
                    continue;  // resolved, and trivial-dispose — not a reject
                }
                reject = true;
                break;
            }
            sema::TypeSymbol* fieldDecl = fieldTy->declaration;
            if (fieldDecl->kind != ast::TypeDeclKind::Class &&
                fieldDecl->kind != ast::TypeDeclKind::Interface) continue;
            if (isNonTrivialDisposeClassImpl(fieldTy, ctx, importedVerdict,
                                              memo)) {
                reject = true;
                break;
            }
        }
        sema::TypeSymbol* nextBase = nullptr;
        for (sema::TypeSymbol* b : cur->baseTypes)
            if (b && b->kind == ast::TypeDeclKind::Class) {
                nextBase = b;
                break;
            }
        cur = nextBase;
    }
    // The node's answer is now FINAL: store it (the memo is what makes the
    // walk linear — #11148) and leave the in-progress set. The provisional
    // answer this node gave to its own re-entry was never stored.
    memo.inProgress.erase(key);
    memo.decided.emplace(std::move(key), reject);
    return reject;
}

}  // namespace

// §37.8 — the TypeRef+SemaContext entry point. Used by callers that can
// resolve a field's RESOLVED TypeRef (and so do per-instantiation
// substitution for generics, §3.6 rule 2). Seeds a fresh MEMO for this
// question (fix #11148: the memo is per question — one question is one
// conjunction, so each node is walked once and its answer remembered). See
// the header for the rationale and the §3.6 / §37.8 / §21.9 /
// §22.15 / §28.3 call-site migration that must follow.
bool isNonTrivialDisposeClass(
    const sema::TypeRef* rt,
    const sema::SemaContext& ctx,
    ImportedDisposeVerdict importedVerdict) {
    DisposeWalkMemo memo;
    return isNonTrivialDisposeClassImpl(rt, ctx, importedVerdict, memo);
}

const ast::MethodDecl* calleeMethodDecl(const ast::CallExpr& call,
                                        const sema::SemaContext& ctx) {
    // The callee → MethodSymbol → user MethodDecl navigation.  A null callee, a
    // callee with no MethodSymbol (a builtin, or a call through a value /
    // function), or a MethodSymbol with no AST MethodDecl (an imported method —
    // §28.10 / #707) all yield null.
    //
    // fix #3189 (family M2 of umbrella #3152): this NO LONGER doubles as the
    // route to `returnOwned` — see the header. Its remaining callers either
    // dereference the node (a body scan, a modifier list, a generic-parameter
    // list) or use its null as "no user method here, run the builtin rule",
    // and those two readings cannot both be widened.
    if (!call.callee) return nullptr;
    auto* ms = dynamic_cast<sema::MethodSymbol*>(ctx.exprSymbol(*call.callee));
    if (!ms) return nullptr;
    return dynamic_cast<const ast::MethodDecl*>(ms->decl);
}

bool calleeReturnsOwned(const ast::CallExpr& call,
                        const sema::SemaContext& ctx) {
    // fix #3189 (§28.1 / §28.3 / §2.5, v0.254 — family M2 of umbrella #3152):
    // the both-sources route to the `owned`-return marker. See the header.
    if (!call.callee) return false;
    auto* ms = dynamic_cast<sema::MethodSymbol*>(ctx.exprSymbol(*call.callee));
    if (!ms) return false;
    return calleeReturnsOwned(*ms, ctx);
}

// fix #8255 / #11318 (§25 / §36.1 / §37.8, v0.377): the SYMBOL half of the
// same question — see the header.
bool calleeReturnsOwned(const sema::MethodSymbol& ms,
                        const sema::SemaContext& ctx) {
    return sema::methodReturnsOwned(ms, ctx);
}

bool isFreshOwnedClassProducer(const ast::Expr* e, const sema::SemaContext& ctx,
                               const TypeParamResolver& resolveParam) {
    // #1039 / #1053: a literal `new T(...)` or a call to a method declared to
    // return `owned T` — both transfer a fresh +1 the caller solely owns. A
    // call WITHOUT an `owned` return transfers no ownership: its result is a
    // BORROW (e.g. `return this.field`), and reclaiming it would free a value
    // owned elsewhere (use-after-free). `returnOwned` is the sound
    // discriminator. A variable / field / `this` / property receiver is
    // neither a NewExpr nor a call, so it is never a fresh producer.
    //
    // fix #3189 (§28.1/§28.3, v0.254, family M2 of umbrella #3152): the marker
    // is read through `calleeReturnsOwned`, which consults the imported
    // side table as well as the AST decl. The old
    // `calleeMethodDecl(*call, ctx)->returnOwned` answered "not a producer"
    // for EVERY method of a non-generic imported class, so the dozen codegen
    // disposal sites this predicate gates emitted no reclaim: measured,
    // `Lib.Make(i).v` in a 200-iteration loop leaked 3200 bytes in 200
    // allocations under LSan while its character-identical single-module twin
    // was clean. Nothing else disposes those temporaries — the leak IS the
    // proof there is no second owner to double-free.
    //
    // `resolveParam` is the documented shared resolver hook (see header); the
    // weakest-copy shape does not resolve the receiver type-parameter, so the
    // result is byte-identical to the pre-refactor codegen predicate.
    (void)resolveParam;
    if (!e) return false;
    bool producer = false;
    if (dynamic_cast<const ast::NewExpr*>(e)) {
        producer = true;
    } else if (auto* call = dynamic_cast<const ast::CallExpr*>(e)) {
        producer = calleeReturnsOwned(*call, ctx);
    } else if (auto* opMs = sema::userOperatorSymbol(ctx, e)) {
        // fix #8255 / #11318 (§25 / §36.1 / §37.8, v0.377): the OPERATOR
        // spelling of the `owned`-return row. §25: "Operators are declared as
        // `public static` methods using the `operator` keyword" — so `a + b`
        // over a type that declares `operator +` CALLS a method, and the
        // `owned`-return marker is read from that method exactly as it is for
        // a `M(x)` call. Before this the operator form was not a producer at
        // all: the callee is not a `CallExpr`, so the `call` arm above did not
        // fire, and the operator's `owned` result was classified as a BORROW —
        // the caller never disposed it, so the object leaked (MEASURED:
        // `(b - 7).N` over `operator -(a: Bag, n: int): owned Cell` leaked
        // 4800 bytes in 200 allocations over 200 evaluations, while the same
        // body as a static method was clean).
        //
        // The marker is read through the both-sources accessor
        // `sema::methodReturnsOwned`, which answers for an `ast::OperatorDecl`
        // as well as an `ast::MethodDecl` — so an IMPORTED operator's marker
        // (the wire bit) is read the same way an imported method's is.
        producer = sema::methodReturnsOwned(*opMs, ctx);
    }
    if (!producer) return false;
    // The receiver type must be a heap CLASS: records/structs are value types
    // with no heap block or vtable disposer; interfaces/enums are not `new`-of-
    // class temporaries.
    //
    // fix #3142 (§2.8.3 rule 4, v0.252): read the kind off the TypeSymbol, not
    // through `->decl`. `ModuleLoader` never assigns `Symbol::decl` (there is no
    // AST for a dependency's types), so the old cast was null for EVERY
    // imported type and the "conservatively excluded — leak, but sound"
    // reasoning below it silently applied to every `new ImportedClass()` in
    // temporary position: no §28.3 disposal obligation was registered and the
    // object LEAKED. `TypeSymbol::kind` carries the same fact on both sides —
    // `SymbolCollection::collectTypeDecl` locally, `fromMetaTypeDeclKind` at
    // `Loader::reconstructTypeSymbol`, ModuleLoader.cpp:793 —
    // `t->kind = fromMetaTypeDeclKind(td.kind);`; the NESTED-type-shell twin is
    // `registerNestedTypeShells` at :6207 —
    // `t->kind = fromMetaTypeDeclKind(ntd.kind);` — for an import.
    const sema::TypeRef* rt = ctx.exprType(*e);
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || !rt->declaration)
        return false;
    return rt->declaration->kind == ast::TypeDeclKind::Class;
}

// §28.3 K3.4 (v0.209, #2080; extended #4006/#4016) — see the header for the
// full rationale. A bare `move <identifier>` arm value: a UnaryExpr("move")
// whose operand is a plain identifier, nothing more.
bool isBareMoveArmValue(const ast::Expr& e) {
    const auto* ue = dynamic_cast<const ast::UnaryExpr*>(&e);
    return ue && ue->op == "move" &&
           dynamic_cast<const ast::IdentifierExpr*>(ue->operand.get());
}

namespace {

// fix #8060 (§28.3 producers table, the if/case arm-meet row; K7.1, v0.355):
// an arm that is a FRESH OWNED BUILTIN-COLLECTION producer -- a `new` of a
// builtin collection (`new OwningArray<Cell>()`, `new Array<int>()`, `new
// Dictionary<string, int>()`) or an `owned`-returning call whose result is
// one (`MkA(): owned OwningArray<Cell>`). The arm-meet row is "the meet of the
// arms' ownership states", and the `new` / `owned`-return rows of the same
// table make each of these an OWNED arm, so owned ⊓ owned = owned (K7.1).
//
// `isFreshOwnedClassProducer` cannot answer for these: it ends in
// `rt->declaration->kind == TypeDeclKind::Class`, and every builtin collection
// is declaration-less. So an if/case over two `new OwningArray<Cell>()` arms
// met to BORROWED here: the ownership pass's `producerState` called the
// construct a borrow, the binding carried no obligation, and the collection
// LEAKED (`var u := (case 1 of _ => new OwningArray<Cell>());` -- the header
// and its backing buffer, 208 bytes in 2 allocations per evaluation). The
// same classification made a NESTED owned-collection meet a borrow arm, so
// `(case i of 1 => (case i of _ => new OwningArray<Cell>()), _ => new
// OwningArray<Cell>())` was wrongly REJECTED as a mixed owned/borrowed meet.
//
// Narrow by construction: the result must be a declaration-less head in one
// of the two collection registries (the owning family and the plain borrowing
// family), so a user class (`isFreshOwnedClassProducer`'s population), a
// value-shaped builtin (no obligation) and the other heap builtins (Task,
// Shared, ... -- each with its own disposal regime) are untouched. The
// class-typed codegen consumers of the arm-meet predicate
// (`unwindOwnedLocalClass`, `usingVarOwnsClassObjectDynamically`) gate on a
// class/interface result type and so do not change; a collection-typed
// owned binding is disposed by its TYPE-keyed scope-end disposal.
bool isFreshOwnedBuiltinCollectionArm(const ast::Expr* e,
                                      const sema::SemaContext& ctx) {
    if (!e) return false;
    bool producer = false;
    if (dynamic_cast<const ast::NewExpr*>(e)) {
        producer = true;
    } else if (auto* call = dynamic_cast<const ast::CallExpr*>(e)) {
        producer = calleeReturnsOwned(*call, ctx);
    }
    if (!producer) return false;
    const sema::TypeRef* rt = ctx.exprType(*e);
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || rt->declaration)
        return false;
    const std::string_view head = rt->headName();
    return isOwningCollectionHead(head) || isPlainBuiltinCollectionHead(head);
}

// One arm of an if/case expression is an OWNED arm iff it is a fresh owned
// producer or a nested owned-meet if/case. // §28.3 arm-meet (v0.184, #1661)
bool armIsOwnedProducer(const ast::Expr* arm, const sema::SemaContext& ctx,
                        const TypeParamResolver& resolveParam) {
    if (!arm) return false;
    // §28.3 K3.4 (v0.209, #2080): a MARKED arm — `owned x`
    // (MarkedTransferExpr) or the spec's current canonical bare `move x`
    // spelling (isBareMoveArmValue, #4006/#4016) — is an OWNED arm: the
    // transfer hands over the binding's obligation on the selected path, so
    // the meet treats it exactly as a fresh producer (the arm-meet row's
    // marked-arm entry; the UNMARKED read stays a borrow arm, K3.13).
    if (dynamic_cast<const ast::MarkedTransferExpr*>(arm)) return true;
    if (isBareMoveArmValue(*arm)) return true;
    if (dynamic_cast<const ast::ConditionalExpr*>(arm) ||
        dynamic_cast<const ast::CaseExpr*>(arm))
        return conditionalCaseArmMeetIsOwned(*arm, ctx, resolveParam);
    if (isFreshOwnedClassProducer(arm, ctx, resolveParam)) return true;
    // fix #8060: the builtin-collection producers (see above).
    return isFreshOwnedBuiltinCollectionArm(arm, ctx);
}

// The shared arm-meet decision (see the header). Every non-absorbing arm must
// be an owned producer; at least one must exist.
bool armsMeetOwned(const std::vector<const ast::Expr*>& arms,
                   const sema::SemaContext& ctx,
                   const TypeParamResolver& resolveParam) {
    bool sawOwned = false;
    for (const ast::Expr* arm : arms) {
        if (!arm) return false;
        // A `throw` arm is bottom-typed and a `null`-literal arm has no value
        // to own — both absorb to the other arms' state (§28.3, §17.12).
        if (dynamic_cast<const ast::ThrowExpr*>(arm)) continue;
        if (dynamic_cast<const ast::NullLiteralExpr*>(arm)) continue;
        if (!armIsOwnedProducer(arm, ctx, resolveParam)) return false;
        sawOwned = true;
    }
    return sawOwned;
}

}  // namespace

bool conditionalCaseArmMeetIsOwned(const ast::Expr& e,
                                   const sema::SemaContext& ctx,
                                   const TypeParamResolver& resolveParam) {
    if (const auto* c = dynamic_cast<const ast::ConditionalExpr*>(&e))
        return armsMeetOwned({c->thenValue.get(), c->elseValue.get()}, ctx,
                             resolveParam);
    if (const auto* ce = dynamic_cast<const ast::CaseExpr*>(&e)) {
        std::vector<const ast::Expr*> arms;
        for (const ast::CaseArm& arm : ce->arms) {
            // A block-body arm's value expression is not structurally
            // inspectable here — bail conservatively to a borrow meet.
            if (arm.bodyKind != ast::CaseArmBodyKind::Expression) return false;
            arms.push_back(arm.exprBody.get());
        }
        if (arms.empty()) return false;
        return armsMeetOwned(arms, ctx, resolveParam);
    }
    return false;
}

bool isBorrowBearingBuiltinClassRef(const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || rt->declaration)
        return false;
    // `__Buffer<T>` is a heap pointer and a value type (§36.2 bars `owned`).
    if (sema::isValueBuiltinByName(rt->headName())) return false;
    return isBorrowBearingBuiltinClassHead(rt->headName()) ||
           isBuiltinExceptionName(rt->headName()) ||
           isFfiBufferBuiltinName(rt->headName());
}

// Does `rt` denote a class or interface value, the only results an `owned`
// return puts an obligation on?
static bool isClassLikeResult(const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return false;
    if (!rt->declaration) return isBorrowBearingBuiltinClassRef(rt);
    return !rt->declaration->isValueBuiltin &&
           (rt->declaration->kind == ast::TypeDeclKind::Class ||
            rt->declaration->kind == ast::TypeDeclKind::Interface);
}

const ast::Expr& builderFluentRoot(const ast::Expr& e,
                                   const sema::SemaContext& ctx) {
    const auto isBuilder = [&ctx](const ast::Expr& x) {
        const sema::TypeRef* t = ctx.exprType(x);
        return t && t->kind == sema::TypeRef::Kind::Named && !t->declaration &&
               t->headName() == "StringBuilder";
    };
    const ast::Expr* root = &e;
    while (auto* call = dynamic_cast<const ast::CallExpr*>(root)) {
        auto* ma =
            dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
        if (!ma || !ma->target || !isBuilder(*call) || !isBuilder(*ma->target))
            break;
        // A user extension method on StringBuilder is an ordinary call.
        if (dynamic_cast<sema::MethodSymbol*>(ctx.exprSymbol(*ma))) break;
        root = ma->target.get();
    }
    return *root;
}

bool producesFreshOwnedValue(const ast::Expr& e, const sema::SemaContext& ctx) {
    if (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(&e))
        return pb->operand && producesFreshOwnedValue(*pb->operand, ctx);
    // The atom classifies as its body does (§17.15); a clause's binding named
    // there is a read of that binding, a borrow.
    if (auto* atom = dynamic_cast<const ast::BindExpr*>(&e))
        return atom->body && producesFreshOwnedValue(*atom->body, ctx);
    // A cast names the object of its operand (§17.4). Over a fresh value no
    // other owner exists, so the cast hands that value on; over a named one
    // the operand is no producer and neither is the cast.
    if (auto* cast = dynamic_cast<const ast::TypeTestExpr*>(&e);
        cast && cast->op == "as")
        return cast->operand && producesFreshOwnedValue(*cast->operand, ctx);
    // The `Result` of an `OwningTask<T>` hands the result over to its reader
    // (§30.3), in the `.` and the `?.` spelling.
    if ((dynamic_cast<const ast::MemberAccessExpr*>(&e) ||
         dynamic_cast<const ast::NullCondMemberExpr*>(&e)) &&
        owningTaskResultReadClassifiesOwned(&e, ctx))
        return true;
    if (const ast::Expr& root = builderFluentRoot(e, ctx); &root != &e)
        return producesFreshOwnedValue(root, ctx);
    // A record or value builtin is a value: its `new` owes no disposal.
    if (dynamic_cast<const ast::NewExpr*>(&e))
        return isClassLikeResult(ctx.exprType(e));
    if (dynamic_cast<const ast::CollectionLiteralExpr*>(&e)) return true;
    // `arr[r]` is the `Slice(r): owned Array<T>` form (§15.6).
    if (auto* ix = dynamic_cast<const ast::IndexExpr*>(&e))
        return isBuiltinArrayRangeSliceIndex(*ix, ctx);
    if (dynamic_cast<const ast::MarkedTransferExpr*>(&e)) return true;
    const auto operatorReturnsOwned = [&ctx](const ast::Expr& op) {
        auto* ms = dynamic_cast<sema::MethodSymbol*>(ctx.exprSymbol(op));
        return ms && sema::methodReturnsOwned(*ms, ctx);
    };
    // A `move` of a borrow is rejected on its own (§37.3, §38.4).
    if (auto* ue = dynamic_cast<const ast::UnaryExpr*>(&e))
        return ue->op == "move" || operatorReturnsOwned(e);
    // K7: a join is owned when every arm that has a value is; a `null`
    // or `throw` arm absorbs (K7.5).
    const auto armsProduce = [&ctx](std::initializer_list<const ast::Expr*> arms,
                                    bool& saw) {
        for (const ast::Expr* arm : arms) {
            if (!arm) return false;
            if (dynamic_cast<const ast::ThrowExpr*>(arm) ||
                dynamic_cast<const ast::NullLiteralExpr*>(arm))
                continue;
            if (!producesFreshOwnedValue(*arm, ctx)) return false;
            saw = true;
        }
        return true;
    };
    if (auto* be = dynamic_cast<const ast::BinaryExpr*>(&e)) {
        if (be->op != "??") return operatorReturnsOwned(e);
        bool saw = false;
        return armsProduce({be->left.get(), be->right.get()}, saw) && saw;
    }
    if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(&e)) {
        bool saw = false;
        return armsProduce({c->thenValue.get(), c->elseValue.get()}, saw) && saw;
    }
    if (auto* cx = dynamic_cast<const ast::CaseExpr*>(&e)) {
        bool saw = false;
        for (const ast::CaseArm& arm : cx->arms)
            if (arm.bodyKind != ast::CaseArmBodyKind::Expression ||
                !armsProduce({arm.exprBody.get()}, saw))
                return false;
        return saw;
    }
    // Row 1's function-value cell, in the `f(..)` and `f?(..)` spellings.
    const auto functionValueReturnsOwned = [&ctx](const ast::Expr& callee) {
        const sema::TypeRef* fn = ctx.exprType(callee);
        return fn && fn->kind == sema::TypeRef::Kind::Function &&
               fn->funcReturnOwned;
    };
    if (auto* nc = dynamic_cast<const ast::NullCondCallExpr*>(&e))
        return nc->callee && functionValueReturnsOwned(*nc->callee);
    auto* call = dynamic_cast<const ast::CallExpr*>(&e);
    if (!call || !call->callee) return false;
    if (calleeReturnsOwned(*call, ctx) || builtinOwnedReturnOf(*call, ctx))
        return true;
    // §36.5 rows 2-3: a call of a mint-announcing declared type mints its
    // frame, the `Task` family and the eight iterable heads alike.
    //
    // fix #11548 (§2.7 rule 1, v0.377): a declared return type that names a
    // TYPE PARAMETER is not the always-available built-in it is spelled like.
    // §2.7 rule 1: "The type parameters in scope are among the types this
    // rule finds" — so inside `class G { method Go<Task>(x: Task): Task }` the
    // spelling `Task` is the METHOD'S OWN type parameter, the built-in
    // `Task` is shadowed, and §36.6's bare-type-parameter row governs the
    // call at every instantiation ("no type-keyed classification applies to
    // such a call at any instantiation"). The resolver's ORIGIN record
    // (`TypeRef::isResolvedTypeParam`, #8213) is what tells the built-in
    // from the type parameter of the same name — the SPELLING cannot.
    //
    // WITHOUT THIS the call's result counted as an owned/mint-announcing
    // frame, so the §28.8 owned-sink guard did not fire on
    // `Take(g.Go<Res>(c))`: the callee disposed a value it only borrows and
    // the caller's own `using var c` disposed it again (a double free —
    // MEASURED, a use-after-free under ASan and a segfault in the plain
    // build). // per §2.7 rule 1, §36.6, §28.8
    if (const ast::MethodDecl* md = calleeMethodDecl(*call, ctx)) {
        const sema::TypeRef* declared =
            md->returnType ? ctx.resolvedType(*md->returnType) : nullptr;
        return declared && declared->kind == sema::TypeRef::Kind::Named &&
               !declared->isResolvedTypeParam() &&
               (isTaskFamilyHead(declared->headName()) ||
                isIterableInterfaceHead(declared->headName()));
    }
    // `T.Deserialize(d)` is declared by the user's type, not by a built-in.
    if (!dynamic_cast<sema::MethodSymbol*>(ctx.exprSymbol(*call->callee)) &&
        isBuiltinOwnedTransferCall(*call, ctx))
        return isClassLikeResult(ctx.exprType(e));
    return functionValueReturnsOwned(*call->callee);
}

static const ast::Expr* throughForceUnwrap(const ast::Expr* e);

bool returnTypeAnnouncesTransfer(const sema::TypeRef* declared, bool isAsync) {
    if (!declared || declared->kind != sema::TypeRef::Kind::Named ||
        declared->declaration || declared->isResolvedTypeParam())
        return false;
    const std::string_view head = declared->headName();
    if (!isAsync) return isTaskFamilyHead(head) || isIterableInterfaceHead(head);
    if (!isTaskFamilyHead(head) || declared->genericArgs.empty()) return false;
    // `Object` "is a class" (§3.1), which its TypeRef records as a primitive.
    const sema::TypeRef* result = declared->genericArgs[0];
    return head == "OwningTask" || isClassLikeResult(result) ||
           (result && result->kind == sema::TypeRef::Kind::Primitive &&
            result->primitive == sema::PrimitiveType::Object);
}

const ast::IdentifierExpr* redundantlyMovedReturnOperand(
    const ast::Expr& value, const sema::SemaContext& ctx) {
    const auto* marked = dynamic_cast<const ast::UnaryExpr*>(&value);
    if (!marked || marked->op != "move" || !marked->operand) return nullptr;
    // The `!` is transparent to the marker (§17.8).
    const auto* named = dynamic_cast<const ast::IdentifierExpr*>(
        throughForceUnwrap(marked->operand.get()));
    const sema::Symbol* source = named ? ctx.exprSymbol(*named) : nullptr;
    return dynamic_cast<const sema::LocalSymbol*>(source) ||
                   dynamic_cast<const sema::ParameterSymbol*>(source)
               ? named
               : nullptr;
}

std::string redundantReturnMarkerMessage(std::string_view name,
                                         bool expressionBody) {
    return std::string("the `move` marker is redundant on ") +
           (expressionBody ? "an expression body" : "a `return` operand") +
           " — the owned return type already announces the ownership transfer; "
           "write `" +
           (expressionBody ? "=> " : "return ") + std::string(name) +
           "` without `move` (§38.1; K3.13 marker economy; K3.2 return; §17.8)";
}

// §36.4, stdlib §4.5 / §4.7 / §4.9 (#860): the built-in members with an
// `out owned` slot, and the slot's position. See the header.
bool builtinOutOwnedArg(const ast::Expr* callee, std::size_t argPos,
                        const sema::SemaContext& ctx) {
    const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(callee);
    if (!ma || !ma->target) return false;
    const sema::TypeRef* tt = ctx.exprType(*ma->target);
    // Built-in collections / handles resolve to a Named TypeRef with a null
    // declaration and carry the type name on the AST node. A user type (non-
    // null declaration) is handled by the declaration-based path instead.
    if (!tt || tt->kind != sema::TypeRef::Kind::Named || tt->declaration)
        return false;
    if (!tt->astNode || !tt->astNode->name ||
        tt->astNode->name->parts.empty())
        return false;
    const std::string_view cn = tt->headName();
    const std::string_view m = ma->member;
    // Owning collections — `where T: class`, so the moved-out element is
    // always a disposable reference type (stdlib §4.5 / §4.7 / §4.9).
    if (cn == "OwningStack"  && m == "TryPop")      return argPos == 0;
    if (cn == "OwningQueue"  && m == "TryDequeue")  return argPos == 0;
    // stdlib §4.5 / §4.7 (v0.171 #1336): OwningArray<T> and OwningLinkedList<T>
    // both declare TryPopFirst/TryPopLast(out owned item: T?) — out-owned at
    // arg 0. Fix #1466: OwningArray was missing here, so a PRE-DECLARED recipient
    // (`arr.TryPopLast(out item)`) was never marked Owned by markOutOwnedArgs
    // below — no scope-end reclaim armed for it, and an explicit `item?.Dispose()`
    // dispatched the destructor without reclaiming the heap block (a leak).
    if ((cn == "OwningLinkedList" || cn == "OwningArray") &&
        (m == "TryPopFirst" || m == "TryPopLast")) return argPos == 0;
    // NOTE: OwningSet<T>.TryTake and TryPop are NOT in builtinOutOwnedArg.
    // Their formal parameter is `out owned`, so `userOutOwned` in markOutOwnedArgsCore
    // handles them via the formal parameter check — builtinOutOwnedArg is redundant
    // and causes a spurious §28.3 auto-drop warning on pre-declared out recipients.
    // OwningDictionary<K,V>.TryPopValue(key, out owned value: V) — arg 1.
    if (cn == "OwningDictionary" && m == "TryPopValue") return argPos == 1;
    // Weak<T>.TryUpgrade has NO out parameter any more: fix #7508 (spec
    // §28.13, stdlib §2.16, v0.355) re-typed it as the Try shape-(b)
    // NULLABLE RETURN, `TryUpgrade(): owned Shared<T>?`, so the handle is
    // produced by the call's RESULT and the caller's binding owns it. The
    // old `out owned s: Shared<T>?` parameter (shape (a)) is not a member of
    // `Weak<T>` any more and sema rejects it, so there is nothing to model
    // here.
    // Channel<T>.TryReceive(out owned item: T?) — arg 0, but only when T is a
    // class/interface: for value-typed T and string the ownership modifiers
    // drop out (stdlib §6.9), so there is no owned-out transfer to model.
    if (cn == "Channel" && m == "TryReceive" && argPos == 0)
        return !tt->genericArgs.empty() && tt->genericArgs[0] &&
               tt->genericArgs[0]->declaration &&
               isClassLikeResult(tt->genericArgs[0]);
    return false;
}

// §29.2, §37.4: is the source of this `for` an owning iterable
// (`IOwningEnumerable<T>`: `s.Drain()`), whose iteration variable is owned?
// The owning half of the iterator-format enumerable heads, the intersection
// of two registry predicates. // per #3419
bool iterableIsOwningEnumerable(const ast::ForStmt& fs,
                                const sema::SemaContext& ctx) {
    if (!fs.iterable) return false;
    const sema::TypeRef* tt = ctx.exprType(*fs.iterable);
    if (!tt || tt->kind != sema::TypeRef::Kind::Named) return false;
    std::string_view head;
    if (tt->astNode && tt->astNode->name && !tt->astNode->name->parts.empty())
        head = tt->headName();
    else if (!tt->importedName.empty())
        head = tt->importedName;
    return isIterFormatEnumerableHead(head) &&
           isOwningIterableInterfaceHead(head);
}

bool isBuiltinOwnedTransferCall(const ast::CallExpr& call,
                                const sema::SemaContext& ctx) {
    // §4.5/§4.7/§4.9/§4.11/§2.14/§29.1: builtin methods that TRANSFER an owned
    // class element to the caller. These have no MethodSymbol (sema sets no
    // exprSymbol on the builtin callee), so recognition keys on the callee name
    // plus — where a borrowing counterpart with the same name exists — an
    // OWNING receiver type (a borrowing Stack.Pop returns a BORROW; disposing
    // it would double-free). The receiver-name guards are per-method operand
    // pairings, not a reusable name table, so they stay inline here.
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma) return false;
    const auto& nm = ma->member;
    std::string_view rcn;
    if (ma->target) {
        const sema::TypeRef* rt = ctx.exprType(*ma->target);
        // #1462 / §27.8: see through a transparent type alias
        // (`type OA := OwningArray<R>`) — the alias-resolved TypeRef keeps the
        // use-site astNode (`OA`) for diagnostics, so a bare astNode read would
        // miss the owning-collection head and the popped element would never be
        // tracked Owned (no §28.3 auto-drop → leak).
        if (rt && !rt->aliasResolvedHead.empty())
            rcn = rt->aliasResolvedHead;
        else if (rt && rt->astNode && rt->astNode->name &&
                 !rt->astNode->name->parts.empty())
            rcn = rt->headName();
        else if (rt && !rt->importedName.empty())
            rcn = rt->importedName;
    }
    // §2.14: `T.Deserialize(d)` is a fresh owned producer for a class target
    // (the receiver is the TYPE, not a collection); a value-type target is
    // filtered out by the caller's class/interface-result guard.
    if (nm == "Deserialize")
        return true;
    // The removals and `TakeCurrent` hand over an element: the stdlib declares
    // them `owned T` on the owning heads and plain `T` on the borrowing twins
    // (`Stack.Pop`), whose result a caller must not dispose. Only a row of the
    // receiver's own head counts here. // per §5.11, #1388, #1349, #5361
    const BuiltinOwnedReturn* row =
        builtinOwnedReturn(rcn, nm, /*isStatic=*/false, {});
    if (row && row->head == rcn && row->result.empty())
        return true;
    return false;
}

// fix #2749 item 3 / #2767: a builtin INSTANCE-call callee is EITHER a
// `MemberAccessExpr` (`recv.M(..)`) OR a `NullCondMemberExpr` (`recv?.M(..)`).
// The two are SIBLING `Expr` kinds — not one a subclass of the other — that
// share identical `target`/`member` fields, so a `dynamic_cast<
// MemberAccessExpr*>`-only gate silently misses every `?.` spelling.
//
// This is sema's own precedent, added for #2581 for exactly this reason
// (`ExprTC::builtinInstanceCallee`, sema/ExprTypecheck_Calls.cpp) — duplicated
// rather than shared because that one is a file-local static inside the sema
// translation unit. Returns the (target, member) pair, or (nullptr, {}) when
// the callee is neither kind. Shared between `isOwningCollectionDrainAliasCall`
// (#2767) and `isBuiltinOwnedMaterializerCall` (#2749) so the two predicates
// cannot drift on the callee shape — a `?.`-widening in one but not the other
// would silently route `recv?.Drain()` through the disposal path while leaving
// `recv?.Split(",")` as a diagnostic gap (or vice versa). Defined here, ahead
// of both predicates, so they can use it without a forward declaration.
// // per §7.5, §21.1, §28.10, §28.11, §29.11, #2581, #2749, #2767
static std::pair<const ast::Expr*, std::string_view> builtinInstanceCallee(
    const ast::Expr* callee) {
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(callee))
        return {ma->target.get(), ma->member};
    if (auto* ncm = dynamic_cast<const ast::NullCondMemberExpr*>(callee))
        return {ncm->target.get(), ncm->member};
    return {nullptr, {}};
}

const BuiltinOwnedReturn* builtinOwnedReturnOf(const ast::CallExpr& call,
                                               const sema::SemaContext& ctx) {
    auto [target, member] = builtinInstanceCallee(call.callee.get());
    if (!target) return nullptr;
    // Sema resolves nothing on a built-in member's callee. A user method, and a
    // function-typed field or property of the same name, carry their own symbol
    // and are classified by their own declaration.
    const sema::Symbol* calleeSym = ctx.exprSymbol(*call.callee);
    if (dynamic_cast<const sema::MethodSymbol*>(calleeSym) ||
        dynamic_cast<const sema::FieldSymbol*>(calleeSym) ||
        dynamic_cast<const sema::PropertySymbol*>(calleeSym))
        return nullptr;
    const auto headOf = [](const sema::TypeRef& t) -> std::string_view {
        if (t.kind == sema::TypeRef::Kind::Primitive)
            return t.primitive == sema::PrimitiveType::String ? "String" : "";
        if (t.kind != sema::TypeRef::Kind::Named) return {};
        if (!t.headName().empty()) return t.headName();
        return t.declaration ? t.declaration->name : std::string_view();
    };
    // Both result shapes sema stamps: a syntactic head (`Array<T>`) and a
    // built-in declaration (`Stopwatch`).
    // Sema leaves `Subscribe` untyped on an event face, an event member and a
    // `SharedEventSource`. There the row alone decides: the one name that also
    // has an overload without `owned` (`Encoding.GetBytes`) is always typed.
    const sema::TypeRef* rt = ctx.exprType(call);
    const std::string_view result = rt ? headOf(*rt) : std::string_view();
    if (rt && result.empty()) return nullptr;
    // A row that names its result (`Subscription`, `Shared`) is decided by
    // that name. One whose result is a type parameter (`Pop(): owned T`) owns
    // only what `T` is here.
    const auto admitted =
        [&](const BuiltinOwnedReturn* row) -> const BuiltinOwnedReturn* {
        if (!row || !row->result.empty()) return row;
        const bool ownable =
            rt &&
            (isClassLikeResult(rt) ||
             (rt->kind == sema::TypeRef::Kind::Named && !rt->declaration &&
              (isTaskFamilyHead(rt->headName()) ||
               isIterableInterfaceHead(rt->headName()))));
        return ownable ? row : nullptr;
    };

    // `evt.Subscribe(h)` on an event member. // per §24, stdlib §6.5
    if (dynamic_cast<const sema::EventSymbol*>(ctx.exprSymbol(*target)))
        return admitted(
            builtinOwnedReturn("IEvent", member, /*isStatic=*/false, result));

    const sema::TypeRef* recv =
        sema::builtinMemberOwner(*call.callee, ctx.exprType(*target));
    const bool namesType =
        dynamic_cast<const sema::TypeSymbol*>(ctx.exprSymbol(*target)) || !recv;
    if (!namesType)
        return admitted(builtinOwnedReturn(headOf(*recv), member,
                                           /*isStatic=*/false, result));

    if (!rt) return nullptr;
    // A static member: the class name is the last component of the receiver in
    // each of `Stopwatch.`, `D.Stopwatch.` and `System.Diagnostics.Stopwatch.`.
    // A user type that took the name (§2.3) is classified by its own
    // declaration, on whichever component its symbol sits.
    std::string_view typeName;
    for (const ast::Expr* t = target; t;) {
        if (sema::isUserDeclaredTypeSym(ctx.exprSymbol(*t))) return nullptr;
        if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(t)) {
            if (typeName.empty()) typeName = id->name;
            break;
        }
        auto* inner = dynamic_cast<const ast::MemberAccessExpr*>(t);
        if (!inner) return nullptr;
        if (typeName.empty()) typeName = inner->member;
        t = inner->target.get();
    }
    return admitted(
        builtinOwnedReturn(typeName, member, /*isStatic=*/true, result));
}

bool isOwningCollectionDrainAliasCall(const ast::CallExpr& call,
                                      const sema::SemaContext& ctx) {
    // See the header contract. // per §28.10, §28.11, stdlib §4.5 v0.307,
    // #2146, #2767
    if (!call.args.empty()) return false;
    // fix #2767: the callee is EITHER `recv.M(..)` (MemberAccessExpr) OR
    // `recv?.M(..)` (NullCondMemberExpr) — the two are SIBLING Expr kinds, so
    // a `dynamic_cast<MemberAccessExpr*>`-only gate silently missed every
    // `?.` spelling and the §21.1 / §29.11 rejection of `const q :=
    // a?.Drain();` never fired. The shape is the same #2749 item 3 closed
    // for the builtin-materializer predicate (which is diagnostic-only) —
    // here the predicate ALSO feeds codegen's registerUsingDisposal /
    // registerIterableSourceDisposal (#2146's bz_array double-dispose SEGV)
    // and ownership::MethodOwnership's producerState Borrowed carve /
    // usingVarSourceIsBorrow, so widening has disposal consequences, not
    // diagnostic-only ones, and the narrowness premise (the `?.` form
    // attaches a MethodSymbol for user methods, none for builtins — same
    // `ExprTC::resolveNullCondMember` reasoning #2749 item 3 verified for
    // the materializer predicate) must apply unchanged. The shared
    // builtinInstanceCallee helper below is exactly that extraction;
    // re-using it keeps the two predicates from drifting on the callee
    // shape. // per §21.1 v0.201, §28.10, §28.11, §29.11, #2581, #2749, #2767
    auto [maTarget, mm] = builtinInstanceCallee(call.callee.get());
    if (!maTarget || mm != "Drain") return false;
    // The BUILTIN Drain only: a USER method named `Drain` resolves a
    // MethodSymbol on the callee and is classified by the ordinary user-call
    // rules (returnOwned / borrow-body scan), never by the alias fact. (The
    // `MethodSymbol` cast — not a bare non-null test — mirrors producerState's
    // builtin-transfer guard: sema may attach non-method symbols to a callee.
    // On the `?.` path, `ExprTC::resolveNullCondMember` attaches a
    // MethodSymbol for user methods and FieldSymbol for function-typed
    // fields, both excluded here on the same line that excludes their `.`
    // spellings — the narrowness #2749 measured and pinned for the
    // materializer predicate transfers unchanged to this predicate.)
    if (call.callee &&
        dynamic_cast<sema::MethodSymbol*>(ctx.exprSymbol(*call.callee)))
        return false;
    // Receiver type head must be an owning-collection (alias-resolved, the
    // same extraction as isBuiltinOwnedTransferCall above — #1462).
    std::string_view rcn;
    if (const sema::TypeRef* rt = ctx.exprType(*maTarget)) {
        if (!rt->aliasResolvedHead.empty())
            rcn = rt->aliasResolvedHead;
        else if (rt->astNode && rt->astNode->name &&
                 !rt->astNode->name->parts.empty())
            rcn = rt->headName();
        else if (!rt->importedName.empty())
            rcn = rt->importedName;
    }
    if (!isOwningCollectionHead(rcn)) return false;
    // The receiver must be a STABLE NAMED place — the alias's single owner is
    // then that place's owner. A DIRECT producer/temporary receiver keeps its
    // own (separate) obligation story (#2169) and is not recognized; the gate
    // is on the receiver form only — an index slot or field member-access is
    // recognized even over a temporary chain ROOT (see the header).
    const ast::Expr* recv = maTarget;
    if (dynamic_cast<const ast::IndexExpr*>(recv)) return true;
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(recv)) {
        sema::Symbol* s = ctx.exprSymbol(*id);
        return dynamic_cast<sema::LocalSymbol*>(s) != nullptr ||
               dynamic_cast<sema::ParameterSymbol*>(s) != nullptr ||
               dynamic_cast<sema::FieldSymbol*>(s) != nullptr;
    }
    if (auto* rma = dynamic_cast<const ast::MemberAccessExpr*>(recv))
        return dynamic_cast<sema::FieldSymbol*>(ctx.exprSymbol(*rma)) !=
               nullptr;
    return false;
}

bool isBuiltinOwnedMaterializerCall(const ast::CallExpr& call,
                                    const sema::SemaContext& ctx) {
    // See the header contract. // per §21.1 v0.201, stdlib §5 / §4.4 / §9.6,
    // #2709, #2749
    const BuiltinOwnedReturn* row = builtinOwnedReturnOf(call, ctx);
    return row && !row->isStatic &&
           (row->result == "Array" || row->result == "Set" ||
            row->result == "Dictionary");
}

// fix #8165 (§28.3 *Producers*, §28.3.8, §28.3.9, stdlib §9.6 / §5 / §4.4 /
// §2.6, v0.355): the stdlib members whose result is a FRESH OWNED borrowing
// `Array<T>` the binding solely owns — the member list of the ONE authority
// codegen's scope-end reclaim uses.
//
// WHY A SECOND LIST (and why this one, not `isBuiltinOwnedMaterializerCall`'s).
// `isBuiltinOwnedMaterializerCall` answers a DIFFERENT question — "does the
// STDLIB DECLARATION mark this return `owned`?" — and its own header says so
// ("Deliberately NOT unified with codegen's same-named recognizers … Sharing
// one list would fuse two questions with different answers"). This list
// answers the codegen question — "is this a fresh `Array<T>` whose disposal is
// the end of the binding's scope?" — and therefore matches codegen's
// `isFreshBorrowingArrayMaterializerLocal` / `isFreshOwnerlessArrayMaterializerExpr`
// (src/codegen/LlvmBackend_Setup.cpp) member for member. The differences are
// load-bearing in BOTH directions:
//
//   * `ToSet` / `ToDictionary` are in the stdlib-`owned` list but NOT here:
//     they are dict-backed, reclaimed on a different path, so a binding over
//     one is not scope-end-disposed by the borrowing-array reclaim;
//   * `GetBytes` / `ToBytes` likewise (their reclaim is the byte-buffer path);
// The stdlib declarations behind the list (each an `owned`-returning member
// whose result is a fresh `Array<T>`):
//   stdlib §5   ToArray
//   stdlib §4.4 Sorted, Reversed
//   stdlib §9.6 Split, ToCharArray
//   stdlib §2.6 ToByteArray
bool isFreshOwnedArrayMaterializerMember(std::string_view member) {
    return member == "ToArray" || member == "Sorted" ||
           member == "Reversed" || member == "Split" ||
           member == "ToByteArray" || member == "ToCharArray";
}

// fix #8165 (§28.3 *Producers*, §28.3.8, §28.3.9, stdlib §9.6, v0.355): is
// `call` a FRESH OWNED builtin `Array<T>` materializer call — the call form of
// the production whose value a binding solely owns and whose disposal is the
// end of that binding's scope?
//
// THE GATES, each with its reason:
//
//   (a) the callee names a member of `isFreshOwnedArrayMaterializerMember` —
//       the stdlib's `owned`-returning borrowing-`Array` materializers, in the
//       `.` and `?.` spellings (sibling `Expr` kinds with identical
//       `target`/`member` fields, so both are read; the `?(` invocation form
//       is NOT a member call and is not covered);
//
//   (b) the callee carries NO symbol — sema's builtin member-call typing path
//       lives entirely inside `if (!calleeSym)`
//       (sema/ExprTypecheck_Calls.cpp), so a user method of the same name (or
//       a function-typed FIELD named `Split`, which attaches a FieldSymbol)
//       is excluded. This is the same gate `isBuiltinOwnedMaterializerCall`
//       and codegen's `calleeResolvedBySema` use, for the same reason;
//
//   (c) the RESULT is a declaration-less builtin `Array<T>` — the borrowing
//       family whose scope-end reclaim frees the backing (and, for
//       `Array<string>`, each substring). The owning families
//       (`OwningArray<T>`) and the dict-/llist-backed ones are excluded by
//       the head test.
bool isFreshOwnedArrayMaterializerCall(const ast::CallExpr& call,
                                        const sema::SemaContext& ctx) {
    if (!call.callee) return false;
    std::string_view mm;
    if (const auto* ma =
            dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get())) {
        mm = ma->member;
    } else if (const auto* ncm =
                   dynamic_cast<const ast::NullCondMemberExpr*>(
                       call.callee.get())) {
        mm = ncm->member;
    } else {
        return false;
    }
    if (!isFreshOwnedArrayMaterializerMember(mm)) return false;
    // (b) the BUILTIN only: sema resolved nothing on the callee.
    if (ctx.exprSymbol(*call.callee) != nullptr) return false;
    // (c) the result must be a declaration-less builtin `Array<T>`.
    const sema::TypeRef* rt = ctx.exprType(call);
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || rt->declaration)
        return false;
    std::string_view head;
    if (!rt->aliasResolvedHead.empty())
        head = rt->aliasResolvedHead;
    else if (rt->astNode && rt->astNode->name && !rt->astNode->name->parts.empty())
        head = rt->headName();
    else if (!rt->importedName.empty())
        head = rt->importedName;
    return head == "Array";
}

bool isBuiltinBorrowReturningCall(const ast::CallExpr& call,
                                  const sema::SemaContext& ctx) {
    const ast::Expr* target = nullptr;
    std::string_view m;
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get())) {
        target = ma->target.get();
        m = ma->member;
    } else if (auto* ncm = dynamic_cast<const ast::NullCondMemberExpr*>(
                   call.callee.get())) {
        target = ncm->target.get();
        m = ncm->member;
    }
    if (!target) return false;
    if (ctx.exprSymbol(*call.callee)) return false;
    if (m == "GetOrNull" || m == "GetOrAdd" || m == "Get" || m == "Peek" ||
        m == "First" ||
        m == "FirstOrNull" || m == "Last" || m == "LastOrNull" ||
        m == "Single" || m == "SingleOrNull" || m == "ElementAt" ||
        m == "ElementAtOrNull" || m == "Min" || m == "Max" ||
        m == "MinOrNull" || m == "MaxOrNull")
        return true;
    if (m == "Pop" || m == "Dequeue") {
        // Receiver head, alias-resolved (#1462), as `checkDrainOnTemporary`.
        std::string_view rcn;
        if (const sema::TypeRef* rt = ctx.exprType(*target)) {
            if (!rt->aliasResolvedHead.empty())
                rcn = rt->aliasResolvedHead;
            else if (rt->astNode && rt->astNode->name &&
                     !rt->astNode->name->parts.empty())
                rcn = rt->headName();
        }
        return (m == "Pop" && rcn == "Stack") ||
               (m == "Dequeue" && rcn == "Queue");
    }
    return false;
}

static const ast::Expr* throughForceUnwrap(const ast::Expr* e) {
    while (const auto* bang = dynamic_cast<const ast::PostfixBangExpr*>(e))
        e = bang->operand.get();
    return e;
}

bool lendsIterable(const ast::Expr& e, const sema::SemaContext& ctx) {
    const ast::Expr* value = throughForceUnwrap(&e);
    if (const auto* read = dynamic_cast<const ast::IndexExpr*>(value)) {
        const sema::TypeRef* source = ctx.exprType(*read->target);
        return source && !source->declaration && !ctx.exprSymbol(*read) &&
               !isBuiltinArrayRangeSliceIndex(*read, ctx);
    }
    const ast::Expr* first = nullptr;
    const ast::Expr* second = nullptr;
    if (const auto* choice = dynamic_cast<const ast::ConditionalExpr*>(value)) {
        first = choice->thenValue.get();
        second = choice->elseValue.get();
    } else if (const auto* pick = dynamic_cast<const ast::BinaryExpr*>(value);
               pick && pick->op == "??") {
        first = pick->left.get();
        second = pick->right.get();
    }
    if (first && second) {
        const auto lent = [&](const ast::Expr& arm) {
            const sema::Symbol* named = ctx.exprSymbol(*throughForceUnwrap(&arm));
            return dynamic_cast<const sema::LocalSymbol*>(named) ||
                   dynamic_cast<const sema::ParameterSymbol*>(named) ||
                   dynamic_cast<const sema::FieldSymbol*>(named) ||
                   lendsIterable(arm, ctx);
        };
        return lent(*first) && lent(*second);
    }
    const auto* call = dynamic_cast<const ast::CallExpr*>(value);
    if (!call || !call->callee) return false;
    if (isBuiltinBorrowReturningCall(*call, ctx)) return true;
    const auto* method =
        dynamic_cast<const sema::MethodSymbol*>(ctx.exprSymbol(*call->callee));
    if (!method || sema::methodReturnsOwned(*method, ctx)) return false;
    const sema::TypeRef* declared = sema::methodReturnResolvedType(*method, ctx);
    return declared && declared->isResolvedTypeParam();
}

static bool passesOnFreshIterables(const ast::MethodDecl& method,
                                   const std::vector<ast::CallArgument>& args,
                                   const sema::SemaContext& ctx);

static bool passesOnFreshIterables(const ast::CallExpr& call, const sema::SemaContext& ctx) {
    const ast::MethodDecl* const method = calleeMethodDecl(call, ctx);
    return method && passesOnFreshIterables(*method, call.args, ctx);
}

// Whether every value that `e` may give is an iterable that a call just made.
static bool isFreshIterable(const ast::Expr* e, const sema::SemaContext& ctx) {
    const ast::Expr* const value = throughForceUnwrap(e);
    if (!value) return false;
    // A `throw` arm gives no value. // per §36.4
    if (dynamic_cast<const ast::ThrowExpr*>(value)) return true;
    if (const auto* atom = dynamic_cast<const ast::BindExpr*>(value))
        return isFreshIterable(atom->body.get(), ctx);
    if (const auto* choice = dynamic_cast<const ast::ConditionalExpr*>(value))
        return isFreshIterable(choice->thenValue.get(), ctx) &&
               isFreshIterable(choice->elseValue.get(), ctx);
    if (const auto* pick = dynamic_cast<const ast::BinaryExpr*>(value))
        return pick->op == "??" && isFreshIterable(pick->left.get(), ctx) &&
               isFreshIterable(pick->right.get(), ctx);
    if (const auto* sel = dynamic_cast<const ast::CaseExpr*>(value))
        return !sel->arms.empty() &&
               std::all_of(sel->arms.begin(), sel->arms.end(), [&](const ast::CaseArm& arm) {
                   return isFreshIterable(arm.exprBody.get(), ctx);
               });
    const auto* const call = dynamic_cast<const ast::CallExpr*>(value);
    const sema::TypeRef* const type = call ? ctx.exprType(*call) : nullptr;
    if (!type || !isIterableInterfaceHead(type->headName())) return false;
    return lendsIterable(*call, ctx) ? passesOnFreshIterables(*call, ctx)
                                     : call->callee && ctx.exprSymbol(*call->callee);
}

static bool mentionsTypeParameter(const sema::TypeRef* type) {
    if (!type) return false;
    return type->isResolvedTypeParam() || mentionsTypeParameter(type->arrayElement) ||
           mentionsTypeParameter(type->funcReturn) ||
           std::any_of(type->genericArgs.begin(), type->genericArgs.end(),
                       mentionsTypeParameter) ||
           std::any_of(type->funcParams.begin(), type->funcParams.end(),
                       [](const auto& p) { return mentionsTypeParameter(p.type); });
}

// The result of a bare type parameter comes from the arguments whose type mentions one,
// and from the receiver where the type parameter is the receiver's. // per §36.5, row 5
static bool passesOnFreshIterables(const ast::MethodDecl& method,
                                   const std::vector<ast::CallArgument>& args,
                                   const sema::SemaContext& ctx) {
    const sema::TypeRef* const result =
        method.returnType ? ctx.resolvedType(*method.returnType) : nullptr;
    if (!result || !result->isResolvedTypeParam() || method.params.size() != args.size())
        return false;
    const auto& marks = method.modifiers;
    if (std::find(marks.begin(), marks.end(), "static") == marks.end() &&
        std::none_of(method.genericParams.begin(), method.genericParams.end(),
                     [&](const ast::GenericParam& own) { return own.name == result->headName(); }))
        return false;
    bool any = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const ast::Param& formal = method.params[i];
        if (!args[i].name.empty() || !formal.type) return false;
        const sema::TypeRef* const type = ctx.resolvedType(*formal.type);
        if (!type) return false;
        if (!mentionsTypeParameter(type)) continue;
        if (!formal.modifier.empty() || !isFreshIterable(args[i].value.get(), ctx))
            return false;
        any = true;
    }
    return any;
}

bool leavesFreshIterable(const ast::Expr& argument, const ast::MethodDecl& method,
                         const std::vector<ast::CallArgument>& args,
                         const sema::SemaContext& ctx) {
    return isFreshIterable(&argument, ctx) && !passesOnFreshIterables(method, args, ctx);
}

bool lendsOwnedIterable(const ast::Expr& e, const sema::SemaContext& ctx) {
    return lendsIterable(e, ctx) && !isFreshIterable(&e, ctx);
}

// §28.8 / §28.3 *Producers* / stdlib §6.1, §7.3, §7.4, §8.1, §4.19 (fix #5284).
// See the header for the full recognition argument. // per §28.8, §28.3, §2.3,
// §2.7, stdlib §4.19/§6.1/§7.3/§7.4/§8.1
bool isBuiltinOwnedStaticFactoryCall(const ast::CallExpr& call,
                                     const sema::SemaContext& ctx) {
    // The Task family, the FFI buffers and the `T`-returning parsers have their
    // own arms in the callers.
    const BuiltinOwnedReturn* row = builtinOwnedReturnOf(call, ctx);
    return row && row->isStatic && !row->result.empty() &&
           !isTaskFamilyHead(row->result) && !isFfiBufferBuiltinName(row->result);
}

bool isBuiltinArrayRangeSliceIndex(const ast::IndexExpr& ix,
                                   const sema::SemaContext& ctx) {
    // See the header contract. // per §28.3 producers "Range slice" row, §15.6,
    // §21.1, v0.240, #2749 item 2
    if (!ix.target) return false;
    const sema::TypeRef* rt = ctx.exprType(*ix.target);
    // (a) The RECEIVER must be a declaration-less builtin `Array` head with a
    // generic argument — the exact shape sema's own range-slice arm requires
    // (`ExprTypecheck_Exprs.cpp`: `tt->kind == Named && !tt->declaration &&
    // tt->astNode && !tt->astNode->name->parts.empty()`, then
    // `cn == "Array"`). `declaration == nullptr` is what makes this BUILTIN-only:
    // a user type — including a user class that shadows the name `Array`, and
    // any user type with a range-taking indexer — carries a declaration and is
    // excluded here. `OwningArray<T>` is excluded by the head (§15.6 rejects
    // slicing on it outright, and that rejection stands on its own); so are the
    // span families, whose stdlib `Slice` overloads return span heads rather
    // than owned arrays and whose range index sema types as the ELEMENT.
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || rt->declaration)
        return false;
    if (!rt->astNode || !rt->astNode->name || rt->astNode->name->parts.empty())
        return false;
    if (rt->headName() != "Array") return false;
    if (rt->genericArgs.empty() || !rt->genericArgs[0]) return false;
    // (b) The index must be a RANGE, in either of the two forms sema accepts: a
    // syntactic range literal `arr[0..2]`, or a `Range`-typed value
    // `var r := 0..2; arr[r]` (#1079). A single-element read `arr[i]` is
    // §28.3's *indexer* row — a Borrow, which §21.1 admits verbatim
    // ("Admitted: […] and **borrows**") — and must keep compiling as a `const`
    // initializer.
    if (ix.indices.empty() || !ix.indices[0].value) return false;
    const ast::Expr* idx = ix.indices[0].value.get();
    if (!dynamic_cast<const ast::RangeExpr*>(idx)) {
        const sema::TypeRef* it = ctx.exprType(*idx);
        if (!it || it->kind != sema::TypeRef::Kind::Named || !it->declaration ||
            !it->declaration->isBuiltinRangeSym())
            return false;
    }
    // (c) And sema must in fact have typed the whole index expression as the
    // RECEIVER'S OWN TypeRef object. WITHIN the receiver family (a) selects
    // — Named, declaration-less, head `Array` — that is the range-slice arm's
    // signature: it is the only arm there writing `tt` itself rather than a
    // derived TypeRef (`tt->genericArgs[0]` / `[1]`), which cannot alias `tt`.
    // ⚠ NOT unique across ALL IndexExpr arms: primitiveTypeRef is INTERNED, so
    // the string range-slice arm collides too — harmless only because (a)
    // rejects a Kind::Primitive receiver first. See the header.
    //
    // ★ The real work (c) does is NOT excluding a `Span<Array<int>>` element
    // read — (a) already gates on the RECEIVER's head, so a span receiver never
    // reaches (c). It is that sema tests the Range index by SYMBOL IDENTITY
    // (`it->declaration == builtinClassSym("Range")`, ExprTypecheck_Exprs.cpp
    // :1574) while (b) below tests by NAME STRING — so (b) is strictly WIDER
    // than sema's arm, and a USER type named `Range` passes (b) but not sema.
    // (c) catches exactly that, failing open. Load-bearing; the earlier stated
    // reason was wrong. It is a cross-check on (a)+(b), not a substitute: if sema ever
    // stops setting this arm's type by identity the predicate goes SILENT
    // (accepting), never over-wide.
    return ctx.exprType(ix) == rt;
}

bool isEventSubscribeCall(const ast::CallExpr& call,
                          const sema::SemaContext& ctx) {
    // See the header contract. // per §21.1 v0.286, stdlib §2.11 / §6.5, #3694
    const BuiltinOwnedReturn* row = builtinOwnedReturnOf(call, ctx);
    return row && row->member == "Subscribe";
}

// Recursively scan every `return EXPR;` reachable in statement `s` (the same
// statement forms that can carry a nested return as
// MethodOwnership::scanReturnsForWrapperReceiverBorrow, Ownership_Checks.cpp —
// a nested closure carries its body as an Expr, never spliced into the Stmt
// list, so it is structurally never descended into here). `sawReturn` records
// whether any return was seen at all; `allFresh` is cleared the moment a
// return whose value is not a fresh owned producer is found. Once `allFresh`
// is false the walk short-circuits. // fix #1499 (mirrors §28.3 callee scan)
void scanReturnsAllFreshOwned(const ast::Stmt* s, const sema::SemaContext& ctx,
                              const TypeParamResolver& resolveParam,
                              bool& sawReturn, bool& allFresh) {
    if (!s || !allFresh) return;
    if (const auto* rs = dynamic_cast<const ast::ReturnStmt*>(s)) {
        sawReturn = true;
        // A borrow return (`return _shared;`, `return p;`, `return this;`,
        // `return this.f;`, `return alias;`) is NOT a fresh owned producer, so
        // it clears allFresh — the whole method is then not a fresh-owned
        // factory and the call stays a borrow (§28.10; the #1499 regression).
        if (!rs->value ||
            !isFreshOwnedClassProducer(rs->value.get(), ctx, resolveParam))
            allFresh = false;
        return;
    }
    if (const auto* is = dynamic_cast<const ast::IfStmt*>(s)) {
        for (auto& b : is->ifBranch.body)
            scanReturnsAllFreshOwned(b.get(), ctx, resolveParam, sawReturn,
                                     allFresh);
        for (auto& br : is->elifBranches)
            for (auto& b : br.body)
                scanReturnsAllFreshOwned(b.get(), ctx, resolveParam, sawReturn,
                                         allFresh);
        for (auto& b : is->elseBody)
            scanReturnsAllFreshOwned(b.get(), ctx, resolveParam, sawReturn,
                                     allFresh);
        return;
    }
    if (const auto* ws = dynamic_cast<const ast::WhileStmt*>(s)) {
        for (auto& b : ws->body)
            scanReturnsAllFreshOwned(b.get(), ctx, resolveParam, sawReturn,
                                     allFresh);
        return;
    }
    if (const auto* fs = dynamic_cast<const ast::ForStmt*>(s)) {
        for (auto& b : fs->body)
            scanReturnsAllFreshOwned(b.get(), ctx, resolveParam, sawReturn,
                                     allFresh);
        return;
    }
    if (const auto* d = dynamic_cast<const ast::DoEndBlock*>(s)) {
        for (auto& b : d->body)
            scanReturnsAllFreshOwned(b.get(), ctx, resolveParam, sawReturn,
                                     allFresh);
        return;
    }
    if (const auto* ts = dynamic_cast<const ast::TryStmt*>(s)) {
        for (auto& b : ts->body)
            scanReturnsAllFreshOwned(b.get(), ctx, resolveParam, sawReturn,
                                     allFresh);
        for (auto& c : ts->catches)
            scanReturnsAllFreshOwned(c.body.get(), ctx, resolveParam, sawReturn,
                                     allFresh);
        for (auto& b : ts->finallyBody)
            scanReturnsAllFreshOwned(b.get(), ctx, resolveParam, sawReturn,
                                     allFresh);
        return;
    }
    if (const auto* cs = dynamic_cast<const ast::CaseStmt*>(s)) {
        for (auto& arm : cs->arms)
            for (auto& a : arm.stmts)
                scanReturnsAllFreshOwned(a.get(), ctx, resolveParam, sawReturn,
                                         allFresh);
        return;
    }
    // ExpressionStmt / AssignmentStmt / DiscardStmt / YieldStmt (iterator
    // methods are handled by the for-loop desugaring, not this rule) /
    // IncrementStmt / BreakStmt / ContinueStmt / ThrowStmt / LocalDecl: none
    // can carry a nested `return` of the enclosing method.
}

bool staticFactoryReturnsFreshOwned(const ast::MethodDecl& md,
                                    const sema::TypeRef* resultTy,
                                    const sema::SemaContext& ctx,
                                    const TypeParamResolver& resolveParam) {
    // (1) STATIC only. §28.3: an INSTANCE method's non-`owned` class return has
    // a structural source (the receiver), so it is a borrow — never covered by
    // the sourceless-return rule.
    bool isStatic = false;
    for (std::string_view mod : md.modifiers)
        if (mod == "static") { isStatic = true; break; }
    if (!isStatic) return false;
    // (2) The resolved result must be a plain class/interface. A value-builtin
    // (DateTime/Guid/TimeSpan/…) carries kind==Class but has no disposal
    // obligation (mirrors the sibling isClassOrInterfaceResult guards).
    if (!resultTy || resultTy->kind != sema::TypeRef::Kind::Named ||
        !resultTy->declaration)
        return false;
    if (resultTy->declaration->isValueBuiltin) return false;
    if (resultTy->declaration->kind != ast::TypeDeclKind::Class &&
        resultTy->declaration->kind != ast::TypeDeclKind::Interface)
        return false;
    // §28.6 / §5.11: an owning-collection / owning-wrapper name-head result
    // carries its OWN, more specific documented-source borrow assumption (the
    // `Owning*` name denotes ELEMENT ownership, orthogonal to the container
    // `owned` qualifier). Excluded here so the two rules never fight over the
    // same call; a fresh owning value must be returned through an `owned`
    // return type (§28.3 borrow-lifetime rules), enforced at the definition.
    if (isOwningTypeHead(resultTy->headName())) return false;
    // (3) The DISTINGUISHING check (the #1499 soundness core): classify owned
    // ONLY when EVERY return path produces a fresh owned value. A borrow on any
    // path (a field read like `_shared`, a parameter, `this`, a plain alias)
    // leaves the call a borrow — never disposed by the caller (§28.10). An
    // abstract/iterator/no-return body (sawReturn stays false) is likewise not
    // a fresh-owned factory.
    bool sawReturn = false;
    bool allFresh = true;
    if (md.bodyKind == ast::MethodBodyKind::Expression) {
        sawReturn = md.exprBody != nullptr;
        allFresh = md.exprBody &&
                   isFreshOwnedClassProducer(md.exprBody.get(), ctx,
                                             resolveParam);
    } else {
        for (auto& s : md.stmts)
            scanReturnsAllFreshOwned(s.get(), ctx, resolveParam, sawReturn,
                                     allFresh);
    }
    return sawReturn && allFresh;
}

// fix #4360 (§28.3, v0.298): true if `e` is `self` or a chain from `self`
// (e.g., `self`, `self.field`, `self.field.nested`). Used to exclude
// instance methods whose return has a structural borrow relationship to the
// receiver — such a return is a borrow, never an instance factory.
// Only bare `this` is self-derived. `this.field` reads (even of owned fields)
// are NOT self-derived: reading an owned field is a move of the owned value,
// transferring ownership to the caller — the method IS a factory.
namespace {
bool isSelfDerived(const ast::Expr* e) {
    if (!e) return false;
    // `this` (bare IdentifierExpr) is self-derived — returning the receiver
    // itself transfers no new allocation; the caller already has the object.
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(e))
        return id->name == "this";
    // `this.field` / `this.field.nested` reads are NOT self-derived:
    // reading an owned field moves the owned value out (ownership transfer),
    // reading a borrow field copies the borrow reference — in either case the
    // method can be a factory (caller receives owned or borrowed from the
    // read, not from self directly).
    return false;
}

// Scans all return statements in `s` and returns true if any return is
// self-derived. Mirrors scanReturnsAllFreshOwned's statement-type coverage.
bool anyReturnIsSelfDerived(const ast::Stmt* s) {
    if (!s) return false;
    if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(s)) {
        return isSelfDerived(rs->value.get());
    }
    // Descend using the same statement types scanReturnsAllFreshOwned covers.
    if (const auto* is = dynamic_cast<const ast::IfStmt*>(s)) {
        for (auto& b : is->ifBranch.body)
            if (anyReturnIsSelfDerived(b.get())) return true;
        for (auto& br : is->elifBranches)
            for (auto& b : br.body)
                if (anyReturnIsSelfDerived(b.get())) return true;
        for (auto& b : is->elseBody)
            if (anyReturnIsSelfDerived(b.get())) return true;
        return false;
    }
    if (const auto* ws = dynamic_cast<const ast::WhileStmt*>(s)) {
        for (auto& b : ws->body)
            if (anyReturnIsSelfDerived(b.get())) return true;
        return false;
    }
    if (const auto* fs = dynamic_cast<const ast::ForStmt*>(s)) {
        for (auto& b : fs->body)
            if (anyReturnIsSelfDerived(b.get())) return true;
        return false;
    }
    if (const auto* d = dynamic_cast<const ast::DoEndBlock*>(s)) {
        for (auto& b : d->body)
            if (anyReturnIsSelfDerived(b.get())) return true;
        return false;
    }
    if (const auto* ts = dynamic_cast<const ast::TryStmt*>(s)) {
        for (auto& b : ts->body)
            if (anyReturnIsSelfDerived(b.get())) return true;
        for (auto& c : ts->catches)
            if (anyReturnIsSelfDerived(c.body.get())) return true;
        for (auto& b : ts->finallyBody)
            if (anyReturnIsSelfDerived(b.get())) return true;
        return false;
    }
    if (const auto* cs = dynamic_cast<const ast::CaseStmt*>(s)) {
        for (auto& arm : cs->arms)
            for (auto& a : arm.stmts)
                if (anyReturnIsSelfDerived(a.get())) return true;
        return false;
    }
    return false;
}
}  // namespace

bool instanceFactoryReturnsFreshOwned(const ast::MethodDecl& md,
                                    const sema::TypeRef* resultTy,
                                    const sema::SemaContext& ctx,
                                    const TypeParamResolver& resolveParam) {
    // (1) INSTANCE only (non-static). Static methods are handled by
    // staticFactoryReturnsFreshOwned.
    bool isStatic = false;
    for (std::string_view mod : md.modifiers)
        if (mod == "static") { isStatic = true; break; }
    if (isStatic) return false;
    // (2) The resolved result must be a plain class/interface. A value-builtin
    // carries no disposal obligation; an owning-wrapper/owning-collection head
    // is excluded separately below.
    if (!resultTy || resultTy->kind != sema::TypeRef::Kind::Named ||
        !resultTy->declaration)
        return false;
    if (resultTy->declaration->isValueBuiltin) return false;
    if (resultTy->declaration->kind != ast::TypeDeclKind::Class &&
        resultTy->declaration->kind != ast::TypeDeclKind::Interface)
        return false;
    if (isOwningTypeHead(resultTy->headName())) return false;
    // (3) Every return path must produce a fresh owned value, AND none of
    // the returns may be self-derived. A self-derived return
    // (`return self;`, `return self.field;`) has the receiver as a
    // structural source and is a borrow — the caller already has a borrow of
    // the same object, so treating the call as owned would be a double-free.
    bool sawReturn = false;
    bool allFresh = true;
    bool anySelfDerived = false;
    if (md.bodyKind == ast::MethodBodyKind::Expression) {
        sawReturn = md.exprBody != nullptr;
        allFresh = md.exprBody &&
                   isFreshOwnedClassProducer(md.exprBody.get(), ctx,
                                             resolveParam);
        anySelfDerived = isSelfDerived(md.exprBody.get());
    } else {
        for (auto& s : md.stmts) {
            scanReturnsAllFreshOwned(s.get(), ctx, resolveParam, sawReturn,
                                     allFresh);
            if (anyReturnIsSelfDerived(s.get())) anySelfDerived = true;
        }
    }
    return sawReturn && allFresh && !anySelfDerived;
}

namespace {

// The three TypeRef name fallbacks shared by the builtin-type matchers
// (mirrors MethodOwnership's own `builtinTypeRefNameHead`,
// Ownership_Checks.cpp — that copy is a private `namespace {}`-local helper
// with no free-function form to share, so this scoped duplicate exists only
// so `isBorrowBearingRecordOrSpan` below can name a Named TypeRef's builtin
// head without depending on the ownership pass, which is a layer ABOVE
// common/): builtin TypeSymbol declaration name, annotation AST name,
// imported name.
std::string_view borrowSpanNameHead(const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return {};
    if (rt->declaration) return rt->declaration->name;
    if (rt->astNode && rt->astNode->name && !rt->astNode->name->parts.empty())
        return rt->headName();
    return rt->importedName;
}

// Mirrors MethodOwnership::isBorrowableType (Ownership_Checks.cpp), used here
// only for the InlineArray element-type leg of the record-field
// classification (`recordFieldTypeIsBorrowCarryingCommon`, below) — true when
// `rt` is a class/interface reference (the only element kind an inline-array
// field can hold that itself carries a borrow).
bool isReferenceTypeForRecordField(const sema::TypeRef* rt) {
    if (!rt) return true;  // unknown → conservative
    switch (rt->kind) {
        case sema::TypeRef::Kind::Primitive:
            return rt->primitive == sema::PrimitiveType::Object;
        case sema::TypeRef::Kind::Function:
            return false;
        case sema::TypeRef::Kind::Named:
            return sema::isLendingReferenceType(rt);
        case sema::TypeRef::Kind::Error:
            return true;  // unresolved → conservative
        default:
            return false;  // Unit, InlineArray, enum, record
    }
}

// §9.7: true when `rt` is itself a borrow-bearing record (recursion target of
// the field walk below). `seen` is the #1611 cycle guard —
// the set of TypeRefs on the CURRENT DFS path (inserted on entry, erased on
// exit), keyed on the visited TypeRef (not the TypeDecl: two distinct
// INSTANTIATIONS of one generic record on a chain —
// `Wrap<Wrap<ArraySpan<int>>>`, #2145 — are distinct classification subjects,
// while a genuinely cyclic chain revisits the SAME cached field TypeRef,
// `SemaContext::resolvedType` being per-node, so termination is preserved;
// path — not visited-set — semantics so one field TypeRef shared by SIBLING
// frames re-classifies under each frame's own env, the #2145 diamond). `env`
// is the #2145 instantiation-site substitution environment for the record's
// bare-parameter fields; null reproduces the declaration-site behaviour.
// `choiceSeen` (#2159) is the shared cycle guard for the record↔choice mutual
// recursion §9.7 transitivity opens (a record field of choice type consults the
// choice classifier, whose payloads may recurse back into a record): the set of
// choice TypeRef INSTANTIATIONS on the CURRENT classification path. Null at a
// pure-record entry point (no choice frame open yet).
//
// fix #3144 (family F9 of #3152): the guard's key must be an identity both an
// imported and a local choice have. An IMPORTED choice has no `ast::TypeDecl`
// at all, so a TypeDecl-keyed path set could not even represent it — every
// imported frame would have hashed to the same null key and the guard would
// have fired on the FIRST nested imported choice, silently reporting it
// value-like.
//
// fix #3933 (§35.11/§35.4, v0.295): the key was `sema::TypeSymbol*` — the bare
// generic DECLARATION, shared by every instantiation of one generic choice
// (`Pair<int>`, `Pair<Box>`, `Pair<Pair<Box>>` all point at the same `Pair`
// TypeSymbol). Classifying `Pair<Pair<Box>>` inserts `Pair`'s decl, then
// recurses into the INNER `Pair<Box>` instantiation while still on that
// stack frame — same decl, so the guard fired as a false "self-referential
// cycle" for a legitimate, non-recursive nesting at a DIFFERENT type
// argument. Re-keyed on the `sema::TypeRef*` instantiation itself (the `rt`
// each recursive call already carries, exactly the identity
// `isBorrowBearingRecordCommon`'s own `seen` guard below uses for the same
// record↔record problem, #2145) — two different instantiations of the same
// generic choice no longer collide, while a genuine same-instantiation cycle
// (independently rejected by §35.1/§9's no-self-containment rule; this guard
// only defends against it) still terminates.
bool isBorrowBearingRecordCommon(
    const sema::TypeRef* rt, sema::SemaContext& ctx,
    std::unordered_set<const sema::TypeRef*>& seen, const RecordSubstEnv* env,
    std::unordered_set<const sema::TypeRef*>* choiceSeen = nullptr);

// The §35.4 choice-classification core (defined below near classifyChoiceType),
// forward-declared here so the record field walk can consult it for a Choice-
// kind field (§9.7 transitivity, #2159). Shares the `choiceSeen` path set so the
// record↔choice mutual recursion terminates.
//
// `memo` (fix #4140+#4125+#4145+#4112, family J §2.6, v0.298): an OPTIONAL
// per-`classifyChoiceType`-call classification cache keyed on the
// INSTANTIATED `TypeRef*` (not the bare `TypeSymbol*`). Lookup happens BEFORE
// the cycle guard — a fully-classified `rt` from earlier in the same call
// returns its cached verdict without re-walking its cases. The cache
// collapses the residual ~N^2 of #4145's deep linear nesting to O(N)
// (every nested choice is classified at most once per call) and is the
// structural fix for #4112's masked bug (the unmarked-payload walk now
// reaches the §28.1 erasure oracle via the delegation below, and the
// cache prevents the exponential re-walk the broken-by-design delegation
// would otherwise produce). The cycle guard (insert on entry, erase on
// exit, return `ValueLike` on cycle) is the SEPARATE mechanism that bounds
// the recursion on self-/mutually-referential types — it catches the
// in-progress case the cache cannot, because the cache only stores FINAL
// verdicts, never the cycle guard's `ValueLike`.  // per §35.1, §35.4, §28.1
//
// fix #6166 (§35.11, v0.338): the cache is keyed on the INSTANTIATION BEING
// CLASSIFIED — the type as written plus the type it denotes under `env`
// (`choiceClassMemoKey` below) — not on the `TypeRef*`. "Classification is
// evaluated **per instantiation**", and a pointer is not an instantiation in
// either direction: a DECLARED payload type (`x: InnerU<T>`) is one TypeRef
// shared by every instantiation of its choice, with a different verdict under
// each env, while `substitutedChoicePayloadType` hands out the same
// instantiation under a fresh TypeRef on every call.
struct ChoiceClassMemo {
    // Lookup-only (never iterated), so the unordered map cannot introduce
    // ordering nondeterminism.
    std::unordered_map<std::string, ChoiceClassification> byInstantiation;
};

std::optional<ChoiceClassification> classifyChoiceCore(
    const sema::TypeRef* rt, sema::SemaContext& ctx,
    const RecordSubstEnv* env,
    std::unordered_set<const sema::TypeRef*>& choiceSeen,
    ChoiceClassMemo* memo =
        nullptr);

// §28.1 (v0.226, #2130): the file-local `owned`-marker erasure oracle impl,
// forward-declared here so classifyChoiceCore's owning leg can thread its
// in-flight `choiceSeen` AND its per-call `memo` (family J §2.6, v0.298)
// through the choice↔choice recursion an `owned`-typed payload opens.
// Defined alongside classifyChoiceCore below. The public
// `ownedMarkerActiveOnInstantiatedType` entry seeds a fresh `choiceSeen`
// and passes a null `memo` (its queries are isolated, not nested inside
// a `classifyChoiceType` call).
bool ownedMarkerActiveOnInstantiatedTypeImpl(
    const sema::TypeRef* ft, sema::SemaContext& ctx,
    std::unordered_set<const sema::TypeRef*>& choiceSeen,
    ChoiceClassMemo* memo =
        nullptr);

// §9.7's borrow-carrying-field kinds, applied to one resolved field type in
// the substitution environment `env` (which governs `ft`'s OWN bare-parameter
// mentions). Split out of the walker (from the former lambda) because a
// substituted field type must be re-classified in the environment carried by
// its substitution entry, not the visiting record's. // per §9.7, #2145
bool recordFieldTypeIsBorrowCarryingCommon(
    const sema::TypeRef* ft, sema::SemaContext& ctx,
    std::unordered_set<const sema::TypeRef*>& seen, const RecordSubstEnv* env,
    std::unordered_set<const sema::TypeRef*>* choiceSeen = nullptr) {
    if (!ft) return false;
    // §9.7 transitivity / §4.14 / §4.15 (#2127): a builtin span VIEW field
    // (Span / ReadOnlySpan / ArraySpan / ReadOnlyArraySpan) carries a borrow
    // of its backing Array / OwningBuffer but has no user Record TypeDecl, so
    // neither the isValueBuiltin/null-declaration bail nor the user-Record
    // recurse below fires for it — recognize it by name-head (mirrors
    // MethodOwnership::isBuiltinSpanTypeRef, Ownership_Checks.cpp, so the
    // declaration-site and instantiation-site checks classify identically,
    // #1595). // per §9.7
    //
    // fix #11548 (§2.7 rule 1, v0.377): a field whose type is a TYPE
    // PARAMETER named after a span is not a span view — the resolver's
    // origin record decides (see `isBuiltinSpanViewType`), so the field
    // falls through to the bare-type-parameter leg below.
    if (isBuiltinSpanViewType(ft)) return true;
    if (ft->kind == sema::TypeRef::Kind::Primitive &&
        ft->primitive == sema::PrimitiveType::Object)
        return true;
    switch (ft->kind) {
        case sema::TypeRef::Kind::Named: {
            // A record of the standard library has no declaration to walk.
            if (const auto holds = sema::stdlibValueHolds(ft)) {
                if (*holds != sema::StdlibValueHolds::TypeArguments)
                    return *holds == sema::StdlibValueHolds::Borrow;
                return std::any_of(
                    ft->genericArgs.begin(), ft->genericArgs.end(),
                    [&](const sema::TypeRef* arg) {
                        return recordFieldTypeIsBorrowCarryingCommon(
                            arg, ctx, seen, env, choiceSeen);
                    });
            }
            if (!ft->declaration) {
                // §9.7 / §30.1 (#2145): a bare type-parameter field of a
                // generic record — resolve through the instantiation-site
                // environment and classify the SUBSTITUTED type in its own
                // environment. Unresolvable (no env / uninstantiated) stays
                // not-borrow-carrying, the declaration-site conservative
                // reading (§30.1 defers those to the instantiation-site
                // re-check).
                const RecordSubstEnv::Entry sub =
                    resolveRecordFieldSubst(ft, env);
                if (sub.ty && sub.ty != ft)
                    return recordFieldTypeIsBorrowCarryingCommon(
                        sub.ty, ctx, seen, sub.env, choiceSeen);
            }
            // §9.7: "a reference type (class or interface ...)", a built-in one
            // included. #10886
            if (sema::isLendingReferenceType(ft)) return true;
            if (!ft->declaration || ft->declaration->isValueBuiltin) return false;
            if (ft->declaration->kind == ast::TypeDeclKind::Record)
                return isBorrowBearingRecordCommon(ft, ctx, seen, env,
                                                   choiceSeen);
            // §9.7 transitivity (v0.226, #2159): "Its type is another borrow-
            // bearing record, or a borrow-bearing choice (§35.4) (transitivity)."
            // A CHOICE-kind field makes the record borrow-bearing iff that choice
            // is borrow-bearing AT THIS instantiation — consult the §35.4
            // classifier, threading the record's env (so a generic choice field
            // whose args are the record's parameters — `Holder<T>(K: Opt<T>)` —
            // resolves through the record's substitution) and the shared
            // `choiceSeen` path set (so the record↔choice mutual recursion this
            // leg opens terminates). An OWNING choice payload cannot appear in a
            // record (§9.7 records have no owned fields; §15.3/§35.4 owning
            // choices are move-only and may not be a record field — rejected
            // separately), so only the borrow-bearing verdict matters here.
            if (ft->declaration->kind == ast::TypeDeclKind::Choice) {
                std::unordered_set<const sema::TypeRef*> localChoiceSeen;
                auto& cs = choiceSeen ? *choiceSeen : localChoiceSeen;
                auto cls = classifyChoiceCore(ft, ctx, env, cs);
                return cls && *cls == ChoiceClassification::BorrowBearing;
            }
            return false;  // enum
        }
        case sema::TypeRef::Kind::InlineArray: {
            if (!ft->arrayElement || ft->arrayOwned) return false;
            // §9.7: "an inline array whose element type is a reference type" —
            // resolve a bare-parameter ELEMENT through the environment first
            // (`[N]T` at `T := C` is an inline array of references). // #2145
            const sema::TypeRef* el =
                resolveRecordFieldSubst(ft->arrayElement, env).ty;
            const sema::TypeRef* elTy = el ? el : ft->arrayElement;
            // fix #5627 (§9.7, v0.326): the element might be a record whose
            // fields make it borrow-carrying (§9.7 transitivity). The existing
            // isReferenceTypeForRecordField check covers Class/Interface; add
            // the Record case.
            if (isReferenceTypeForRecordField(elTy)) return true;
            if (elTy->kind == sema::TypeRef::Kind::Named &&
                elTy->declaration &&
                elTy->declaration->kind == ast::TypeDeclKind::Record) {
                std::unordered_set<const sema::TypeRef*> localSeen;
                return isBorrowBearingRecordCommon(elTy, ctx, localSeen, env,
                                                  choiceSeen);
            }
            return false;
        }
        default:
            return false;  // Primitive, Unit, Function, Error
    }
}

bool isBorrowBearingRecordCommon(
    const sema::TypeRef* rt, sema::SemaContext& ctx,
    std::unordered_set<const sema::TypeRef*>& seen, const RecordSubstEnv* env,
    std::unordered_set<const sema::TypeRef*>* choiceSeen) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || !rt->declaration)
        return false;
    // fix #3145 (§2.8.3 rule 4, v0.252): the record test and the field walk both
    // come off the TypeSymbol. This used to cast `rt->declaration->decl` to an
    // `ast::TypeDecl` and walk THAT — null for every imported type, so the walk
    // ran over no fields at all and the function returned its empty-walk default,
    // "not borrow-bearing". §9.7's dangling-borrow REJECT is built on this
    // predicate, so it silently did not fire across a module boundary: an
    // accepted program that the spec requires be rejected. Measured — the same
    // `new Holder(new Res(1), 7)` is rejected when `Holder` is local and compiles
    // clean when it is imported.
    const sema::TypeSymbol* ts = rt->declaration;
    if (ts->kind != ast::TypeDeclKind::Record) return false;
    if (!seen.insert(rt).second) return false;

    // §9.7 / §30.1 (#2145): this instantiation's substitution environment for
    // the field walk below (empty → declaration-site behaviour). The symbol
    // overload reads `TypeSymbol::genericParams`, which carries the parameter
    // names on both sides.
    RecordSubstEnv myEnv;
    seedRecordSubstEnv(*ts, *rt, env, myEnv);
    const RecordSubstEnv* fieldEnv = myEnv.map.empty() ? nullptr : &myEnv;

    // §9.1 positional fields and §9.2 body fields in one walk — they are all
    // FieldSymbols on both sides, and `static` is excluded inside the helper
    // (positional fields are never static, so this is exactly the old pair of
    // loops). The field's declared type comes from `storageComponentType`, the
    // one accessor that consults the positional Param, then the body FieldDecl,
    // then the importer's side table.
    const bool carrying = sema::anyRecordStorageField(
        ts, ctx, [&](const sema::Symbol*, const sema::TypeRef* ft) {
            return ft && recordFieldTypeIsBorrowCarryingCommon(
                             ft, ctx, seen, fieldEnv, choiceSeen);
        });
    // PATH semantics, not visited-set memoization: un-mark on exit so a
    // SIBLING field can re-classify the same field TypeRef under its OWN
    // substitution env — one shared `NRec<X>` node reached through both
    // `PairR<int>` and `PairR<Res>` frames must answer per-frame, or the
    // benign-first walk vacuously classifies the borrow-carrying sibling
    // (#2145 diamond). Termination is unaffected: a genuinely cyclic chain
    // still repeats a TypeRef on the CURRENT path and is cut above.
    // // per §9.7, #1611, #2145
    seen.erase(rt);
    return carrying;
}

// §28.3 (v0.194, #1801) helpers for the bare-type-parameter source set. Kept in
// this shared core so the ownership pass reaches ONE copy.

// Mirrors MethodOwnership::isBorrowableType (Ownership_Checks.cpp): true when a
// resolved argument type is a borrow-bearing class/interface reference. A
// value type, a value-builtin, a function value, `string`/`Object`
// (runtime-managed primitives), and a bare generic-param arg type (null
// declaration) are NOT borrowable — such an argument carries no lifetime
// constraint into the result (§28.3: "any argument … whose substituted type is
// a value or runtime-managed type[] contributes no constraint"). Unknown /
// unresolved → conservative (borrowable, so the source is kept).
bool bareArgIsBorrowable(const sema::TypeRef* rt) {
    if (!rt) return true;  // unknown → conservative
    switch (rt->kind) {
        case sema::TypeRef::Kind::Primitive:
        case sema::TypeRef::Kind::Function:
            return false;
        case sema::TypeRef::Kind::Named:
            if (!rt->declaration) return false;  // bare generic param
            if (rt->declaration->isValueBuiltin) return false;
            return rt->declaration->kind == ast::TypeDeclKind::Class ||
                   rt->declaration->kind == ast::TypeDeclKind::Interface;
        case sema::TypeRef::Kind::Error:
            return true;  // unresolved → conservative
        default:
            return false;  // Unit, InlineArray, enum, record
    }
}

// The identifier root of an access chain (`buf.f[i].g` → `buf`, a bare `a` →
// `a`) resolved to its symbol — mirrors MethodOwnership::identifierRoot +
// ctx.exprSymbol, replicated here (that peel is an ownership-pass member, a
// layer above common/). Null for a non-identifier-rooted expression.
sema::Symbol* bareRootSymbolOf(const ast::Expr& e, const sema::SemaContext& ctx) {
    const ast::Expr* cur = &e;
    while (cur) {
        if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(cur))
            return ctx.exprSymbol(*id);
        if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(cur))
            cur = ma->target.get();
        else if (auto* nm = dynamic_cast<const ast::NullCondMemberExpr*>(cur))
            cur = nm->target.get();
        else if (auto* c = dynamic_cast<const ast::CallExpr*>(cur))
            cur = c->callee.get();
        else if (auto* ix = dynamic_cast<const ast::IndexExpr*>(cur))
            cur = ix->target.get();
        else
            return nullptr;
    }
    return nullptr;
}

// §28.3: does the declared parameter type `t` MENTION the returned type
// parameter `name`? A bare `T`, and any nesting that reaches it (`List<T>`,
// `[N]T`, `(T) -> ()`), qualifies — so an argument that carries `T` as an
// element/component is a source of the returned `T`.
bool bareTypeMentionsParam(const ast::Type& t, std::string_view name) {
    if (t.kind == ast::TypeKind::Named && t.name &&
        t.name->parts.size() == 1 && t.name->parts[0] == name)
        return true;
    for (const auto& ga : t.genericArgs)
        if (ga && bareTypeMentionsParam(*ga, name)) return true;
    if (t.arrayElement && bareTypeMentionsParam(*t.arrayElement, name))
        return true;
    if (t.funcReturn && bareTypeMentionsParam(*t.funcReturn, name)) return true;
    for (const auto& fp : t.funcParams)
        if (fp.type && bareTypeMentionsParam(*fp.type, name)) return true;
    return false;
}

// The single-part head name of a method's declared return type, or empty.
std::string_view bareReturnHead(const ast::MethodDecl& md) {
    if (md.returnType && md.returnType->name &&
        md.returnType->name->parts.size() == 1)
        return md.returnType->name->parts[0];
    return {};
}

}  // namespace

// fix #3145 (§9.7 / §30.1 / §2.8.3 rule 4, v0.252): the SYMBOL-side seeding.
// `TypeSymbol::genericParams` carries the parameter names on both sides (they
// are `GenericParamSymbol`s, whose `name` is the Symbol's own), so this needs no
// AST and no new metadata — the audit's family F6 records the same for the other
// 22 generic-parameter readers. Semantics are otherwise identical to the AST
// overload below, including the arity-mismatch behaviour.
void seedRecordSubstEnv(const sema::TypeSymbol& ts, const sema::TypeRef& rt,
                        const RecordSubstEnv* incoming, RecordSubstEnv& out) {
    if (ts.genericParams.empty() || rt.genericArgs.empty()) return;
    const std::size_t n =
        std::min(ts.genericParams.size(), rt.genericArgs.size());
    for (std::size_t i = 0; i < n; ++i) {
        const sema::TypeRef* arg = rt.genericArgs[i];
        const sema::Symbol* gp = ts.genericParams[i];
        if (!arg || !gp) continue;
        out.map.emplace(gp->name, resolveRecordFieldSubst(arg, incoming));
    }
}

void seedRecordSubstEnv(const ast::TypeDecl& decl, const sema::TypeRef& rt,
                        const RecordSubstEnv* incoming, RecordSubstEnv& out) {
    // per §9.7 / §30.1 (#2145) — see the header contract. Arity mismatch (an
    // ill-formed instantiation under error recovery) seeds only the pairable
    // prefix; the unseeded params classify as uninstantiated (conservative).
    if (decl.genericParams.empty() || rt.genericArgs.empty()) return;
    const std::size_t n =
        std::min(decl.genericParams.size(), rt.genericArgs.size());
    for (std::size_t i = 0; i < n; ++i) {
        const sema::TypeRef* arg = rt.genericArgs[i];
        if (!arg) continue;
        // An argument that is itself a bare parameter of the ENCLOSING frame
        // (`Inner<T>` inside `Outer<T>`'s body) resolves through `incoming`
        // now, so the entry always carries the outermost known substitution.
        out.map.emplace(decl.genericParams[i].name,
                        resolveRecordFieldSubst(arg, incoming));
    }
}

RecordSubstEnv::Entry resolveRecordFieldSubst(const sema::TypeRef* ft,
                                              const RecordSubstEnv* env) {
    // per §9.7 / §30.1 (#2145) — see the header contract. A bare parameter is
    // a declaration-less, argument-less Named TypeRef (mirrors
    // ExprTypecheck::substituteReturnType's bare-param recognizer); whether
    // its head is a PARAM (vs a null-declaration builtin such as `Array`) is
    // decided by the env lookup itself — only in-scope param names are keys.
    if (ft && env && ft->kind == sema::TypeRef::Kind::Named &&
        !ft->declaration && ft->genericArgs.empty()) {
        auto it = env->map.find(borrowSpanNameHead(ft));
        if (it != env->map.end() && it->second.ty) return it->second;
    }
    return {ft, env};
}

// fix #11548 (§2.7 rule 1, v0.377): the ONE home of "is this resolved type
// one of the four builtin SPAN VIEWS?".  See the header for the rule (a type
// parameter SHADOWS the always-available built-in of the same name, so a type
// parameter named `ArraySpan` is not the span view) and for the resolver's
// ORIGIN record being what decides it. // per §2.7 rule 1, §4.14, §4.15, §9.7
bool isBuiltinSpanViewType(const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return false;
    // The type parameter the resolver bound this spelling to is NOT the
    // built-in of the same name (§2.7 rule 1, #8213).
    if (rt->isResolvedTypeParam()) return false;
    const std::string_view n = borrowSpanNameHead(rt);
    return n == "Span" || n == "ReadOnlySpan" ||
           n == "ArraySpan" || n == "ReadOnlyArraySpan";
}

bool isCancellationTokenType(const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named ||
        rt->isResolvedTypeParam())
        return false;
    if (rt->declaration)
        return rt->declaration->isValueBuiltin &&
               rt->declaration->name == "CancellationToken";
    return borrowSpanNameHead(rt) == "CancellationToken";
}

bool recordFieldIsBorrowCarrying(const sema::TypeRef* ft,
                                 sema::SemaContext& ctx,
                                 const RecordSubstEnv* env) {
    std::unordered_set<const sema::TypeRef*> seen;
    return recordFieldTypeIsBorrowCarryingCommon(ft, ctx, seen, env);
}

bool isBorrowBearingRecord(const sema::TypeRef* rt, sema::SemaContext& ctx) {
    std::unordered_set<const sema::TypeRef*> seen;
    return isBorrowBearingRecordCommon(rt, ctx, seen, /*env=*/nullptr);
}

bool isBorrowBearingRecordOrSpan(const sema::TypeRef* rt,
                                 sema::SemaContext& ctx) {
    if (!rt) return false;
    // Builtin span VIEWS carry a borrow of their backing Array/OwningBuffer
    // but have no user Record TypeDecl, so the record walk below misses them.
    // CancellationToken (§30.8) is a value builtin with no Record decl and is
    // not in this list — correctly not flagged; likewise the string-backed
    // spans (runtime-managed `string`, §9.7).
    //
    // fix #11548 (§2.7 rule 1, v0.377): a TYPE PARAMETER of a span's name is
    // not the span view — the resolver's origin record decides, not the
    // spelling (see `isBuiltinSpanViewType`).
    if (isBuiltinSpanViewType(rt)) return true;
    // fix #5627 (§9.7, v0.326): an inline array of borrow-bearing records
    // is borrow-carrying. §9.7: "a borrow-bearing inline array (one whose element
    // type is a reference type or a borrow-bearing record …)" applies element-
    // wise, so [1]Str2 (where Str2 has a Box field) carries a borrow of Box.
    // Without this, isBorrowBearingRecordOrSpan returned false for InlineArray
    // kind. // per §9.7, v0.326
    if (rt->kind == sema::TypeRef::Kind::InlineArray && !rt->arrayOwned &&
        rt->arrayElement) {
        const sema::TypeRef* el = rt->arrayElement;
        // Class/interface element → borrow-carrying
        if (isReferenceTypeForRecordField(el)) return true;
        // Record element → check if the record is borrow-bearing
        if (el->kind == sema::TypeRef::Kind::Named &&
            (!el->declaration ||
             el->declaration->kind == ast::TypeDeclKind::Record))
            return isBorrowBearingRecordOrSpan(el, ctx);
        return false;
    }
    // A built-in without a declaration: the entry record, whose fields are its
    // type arguments.
    if (sema::stdlibValueHolds(rt) == sema::StdlibValueHolds::TypeArguments)
        return recordFieldIsBorrowCarrying(rt, ctx, /*env=*/nullptr);
    return isBorrowBearingRecord(rt, ctx);
}

// §4.16 + §9.7 (v0.307, issue #4751): classify a TypeRef as the
// `IReadOnlySpan<TElement>` interface. The interface is an alias-target
// for the borrowing span family (Span / ReadOnlySpan / ArraySpan /
// ReadOnlyArraySpan); an alias declaration (`type Al := IReadOnlySpan<int>`)
// must read the same as the bare interface, mirroring `isIReadOnlySpanType`
// in `LlvmBackend_impl.hpp` (#4583 alias-blind read). The branch checks
// `declaration` first (the §27.8 alias-resolution result) and falls through
// to `astNode->name->parts[0]` only when `declaration` is null (the
// not-yet-resolved shape). Both legs read identically for a bare
// `IReadOnlySpan<int>` (the alias-tail is read off `headName()` after
// resolution), so a non-aliased program reaches the `declaration` leg;
// aliased programs reach the `astNode` leg until resolution populates
// `declaration`. The spelling "IReadOnlySpan" is reserved for the stdlib's
// read-only span interface (§4.16) — no user code can name its own type
// with that head.
bool isIReadOnlySpanType(const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return false;
    if (rt->declaration && rt->declaration->name == "IReadOnlySpan")
        return true;
    if (rt->astNode && rt->astNode->name &&
        !rt->astNode->name->parts.empty() &&
        rt->astNode->name->parts[0] == "IReadOnlySpan")
        return true;
    return false;
}

// §35.4 (v0.200, #2045): the choice classification — see the header comment
// on `classifyChoiceType` for the full contract. The file-local `classifyChoice
// Core` recursion helper takes the cycle-guard `choiceSeen` set the public
// entrypoint seeds — a `const ast::TypeDecl*` PATH set over the CHOICE decls on
// the current classification chain (insert on entry, erase on exit). Since §9.7
// transitivity makes the record field walk consult the choice classifier for a
// Choice-kind field (#2159), that same `choiceSeen` set is threaded THROUGH the
// record walk (as its `choiceSeen` parameter) so the record↔choice mutual
// recursion terminates on a value cycle (already rejected by §35.1/§9, defended
// here). The record walk keeps its own TypeRef-keyed guard for record-record
// cycles.
namespace {

// §35.4 / §15.3: a payload field's resolved type is a MOVE-ONLY VALUE TYPE
// — an owning inline array (`[N owned]T`) or another owning choice (reached
// transitively). Owns cases is what makes a choice owning; value types that
// are NOT move-only (records, value-like choices, enums, primitives) do not.
//
// fix #4140+#4125+#4112 (family J §2.6, v0.298): the choice arm DELEGATES
// to `classifyChoiceCore` rather than re-walking the nested choice's cases
// by hand. The two reasons are separate:
//
//   (i) §28.1 erasure oracle application (#4112, the still-reproducing
//       member). The hand-rolled walk below used to check
//       `pf.modifier == "owned"` unconditionally and return `true` — but
//       §28.1 erases the marker at value-type instantiations, so a
//       `D<int>` reached through an unmarked payload of an enclosing
//       choice wrongly classified as Owning when reached DIRECTLY it
//       classified as ValueLike (same choice, same instantiation, two
//       different answers). Delegating to `classifyChoiceCore` routes
//       the decision through `ownedMarkerActiveOnInstantiatedTypeImpl` /
//       `substitutedChoicePayloadType`, the SAME machinery the direct
//       classify path uses, so the two cannot disagree.
//
//   (ii) `choiceSeen` threading (#4140). The pre-fix code seeded a fresh
//        `nestedChoiceSeen` for every recursive classifyChoiceCore call,
//        severing the path-guard chain the surrounding classifyChoiceCore
//        call was maintaining. So a choice reached through this unmarked-
//        payload leg could not detect it was already being classified on
//        the current path, and a mutually-recursive UNMARKED choice pair
//        recursed without limit (78,510 frames in the #4140 stack). The
//        fix threads the AMBIENT `choiceSeen` — mirroring what
//        `payloadFieldTypeIsBorrowCarrying`'s own Choice-kind arm
//        (two paragraphs below) already does — so a re-entry on the
//        current path terminates via the cycle guard with `ValueLike`.
//
// `seen` keys on the INSTANTIATION (`const sema::TypeRef*`, fix #4125,
// mirroring #3933's same re-keying for `classifyChoiceCore`'s own
// `choiceSeen` guard). The bare-declaration keying used to collide `D<int>`
// and `D<Widget>` in a SINGLE sibling-loop guard, so the first sibling
// erased the second's verdict regardless of order (§3.6 rule 1 forbids).
//
// `memo` is the optional per-call classification cache on `classifyChoiceCore`.
// Threaded through so the delegated classify benefits from the same memo
// (and the cache records the verdict of THIS classify through the same
// path). Without it the delegation would re-classify the same nested
// choice at every distinct enclosing site — the structural source of the
// pre-#4125 exponential #4145. // per §35.1, §35.4, §28.1, v0.298
bool payloadFieldTypeIsMoveOnly(
    const sema::TypeRef* ft,
    sema::SemaContext& ctx,
    std::unordered_set<const sema::TypeRef*>& seen,
    std::unordered_set<const sema::TypeRef*>& choiceSeen,
    ChoiceClassMemo* memo =
        nullptr) {
    if (!ft) return false;
    // §15.3: an owning inline array is a move-only value type. We do NOT
    // require `arraySizeValue >= 0` here (unlike MethodOwnership::
    // isMoveOnlyInlineArrayType) — the size-fold check is the ownership
    // pass's slot-allocation concern, not the type-property classification.
    // A payload declared `[N owned]T` is owning regardless of whether N
    // folds yet; if N never folds the ownership pass rejects the program
    // separately.
    if (ft->kind == sema::TypeRef::Kind::InlineArray && ft->arrayOwned)
        return true;
    if (ft->kind != sema::TypeRef::Kind::Named || !ft->declaration) return false;
    if (ft->declaration->kind != ast::TypeDeclKind::Choice) return false;
    // fix #4140: delegate to the shared, per-instantiation-aware core
    // (which already threads `choiceSeen` and consults the §28.1 erasure
    // oracle through `substitutedChoicePayloadType` /
    // `ownedMarkerActiveOnInstantiatedTypeImpl`). Passing the AMBIENT
    // `choiceSeen` (NOT a fresh `nestedChoiceSeen`) is what closes the
    // pre-#4140 stack-overflow — the re-entry on the current path
    // terminates in the cycle guard at `classifyChoiceCore`'s head with
    // `ValueLike`, exactly as the existing `payloadFieldTypeIsBorrowCarrying`
    // Choice arm already does for the borrow leg.
    //
    // fix #3144 (family F9 of #3152): the case walk in
    // `classifyChoiceCore` is SYMBOL-side, so a nested IMPORTED owning-choice
    // payload correctly classifies via the exported payload list — the old
    // hand-rolled `dynamic_cast<const ast::TypeDecl*>` walk here answered
    // "not move-only" for every imported choice and broke disposal.
    if (!seen.insert(ft).second) return false;
    auto verdict = classifyChoiceCore(ft, ctx, /*env=*/nullptr, choiceSeen, memo);
    return verdict && *verdict == ChoiceClassification::Owning;
}

// §35.4 / §9.7: a payload field's resolved type is BORROW-CARRYING under
// §9.7's definition (verbatim with "record" read as "record or choice" per
// §35.4): a plain (unmarked) class/interface reference field (nullable
// or not); an inline array of reference-typed elements; a borrow-bearing
// record; or transitively a borrow-bearing choice. The caller has already
// checked the field is NOT `owned`-marked (owning is decided first).
//
// `memo` (fix #4140+#4125+#4145+#4112, family J §2.6, v0.298): threaded
// through the Choice arm's delegated `classifyChoiceCore` so the borrow
// leg benefits from the SAME per-call classification cache the owning
// leg now consults. Together they collapse the deep-linear-chain case
// (#4145) from ~N^2 classifyChoiceCore invocations to O(N), and stop
// the unmarked-payload walk from re-classifying the same nested choice
// at every distinct enclosing site.
bool payloadFieldTypeIsBorrowCarrying(
    const sema::TypeRef* ft,
    sema::SemaContext& ctx,
    std::unordered_set<const sema::TypeRef*>& choiceSeen,
    const RecordSubstEnv* env,
    ChoiceClassMemo* memo =
        nullptr) {
    if (!ft) return false;
    if (ft->kind == sema::TypeRef::Kind::Named && !ft->declaration) {
        // §35.11 / §9.7 / §30.1 (v0.226, #2183): a bare (unmarked)
        // type-parameter payload — resolve through the instantiation env and
        // classify the SUBSTITUTED type in its own env, exactly as the §9.7
        // record field walk does (#2145). `Opt<int>` → int (a value, not
        // borrow), `Opt<ArraySpan<int>>` → span (borrow), `Opt<Res>` → class
        // (borrow).
        const RecordSubstEnv::Entry sub = resolveRecordFieldSubst(ft, env);
        if (sub.ty && sub.ty != ft)
            return payloadFieldTypeIsBorrowCarrying(sub.ty, ctx, choiceSeen,
                                                    sub.env, memo);
    }
    // §9.7 for the records of the standard library, declaration-less or with a
    // compiler-made symbol whose kind reads `Class` (#11090).
    if (const auto holds = sema::stdlibValueHolds(ft)) {
        if (*holds != sema::StdlibValueHolds::TypeArguments)
            return *holds == sema::StdlibValueHolds::Borrow;
        return std::any_of(
            ft->genericArgs.begin(), ft->genericArgs.end(),
            [&](const sema::TypeRef* arg) {
                return payloadFieldTypeIsBorrowCarrying(arg, ctx, choiceSeen,
                                                        env, memo);
            });
    }
    switch (ft->kind) {
        case sema::TypeRef::Kind::Named: {
            if (!ft->declaration) {
                // §37.8 / §35.4 rule 3 / §9.7 (v0.375): a payload whose
                // declared type is a RUNTIME-MANAGED reference type (`Type`)
                // is classification-neutral: it holds no borrow ("runtime-
                // managed values have unbounded lifetime by construction",
                // §9.7), so it neither makes the choice hold borrows (§35.4)
                // nor bars it from being sendable (§35.12). §35.4 says so
                // of the runtime-managed set in as many words: "Payloads
                // whose declared types are runtime-managed reference types
                // (`string`, `Type`, function types) are classification-
                // neutral — and neutral for holds-borrows".
                //
                // The reading is the ONE both walks share — the §30.14
                // sendability rule and this §35.4 walk — so the payload's
                // own sendability and its borrow-carrying cannot disagree
                // about the same type (#11090's mechanism, extended).
                if (sema::isRuntimeManagedBuiltinReference(ft)) return false;
                // A built-in class, or a parameter that nothing here
                // resolves: no env, or a still-generic use whose
                // substituted type is itself a bare parameter. The latter
                // keeps the conservative reading: it MIGHT carry a borrow
                // (the documented uninstantiated-template posture, which
                // per-instantiation reclassification can only RELAX).
                return true;
            }
            if (ft->declaration->kind == ast::TypeDeclKind::Class ||
                ft->declaration->kind == ast::TypeDeclKind::Interface)
                return true;
            if (ft->declaration->kind == ast::TypeDeclKind::Record) {
                // §9.7 transitivity: a borrow-bearing record payload. Thread the
                // env (its own bare-parameter fields resolve through it, #2145)
                // and the choice PATH set as the record walk's `choiceSeen`
                // guard, so a record field of choice type (#2159) that reaches
                // back into a choice on the current path terminates.
                std::unordered_set<const sema::TypeRef*> recSeen;
                return isBorrowBearingRecordCommon(ft, ctx, recSeen, env,
                                                   &choiceSeen);
            }
            if (ft->declaration->kind == ast::TypeDeclKind::Choice) {
                // §35.4 transitivity: a payload that is itself a borrow-
                // bearing choice. Classify at THIS instantiation (env-threaded,
                // #2183) via the shared core, which continues the `choiceSeen`
                // path guard and consults the per-call memo.
                auto cls = classifyChoiceCore(ft, ctx, env, choiceSeen, memo);
                return cls && *cls == ChoiceClassification::BorrowBearing;
            }
            return false;  // enum
        }
        case sema::TypeRef::Kind::InlineArray: {
            // §9.7: an inline-array field with reference-typed elements is
            // borrow-carrying; `arrayOwned` would have made it owning (decided
            // before this leg). Resolve a bare-parameter ELEMENT through the env
            // first (`[N]T` at `T := C` is an array of references). // #2183
            if (!ft->arrayElement || ft->arrayOwned) return false;
            const sema::TypeRef* el =
                resolveRecordFieldSubst(ft->arrayElement, env).ty;
            return isReferenceTypeForRecordField(el ? el : ft->arrayElement);
        }
        case sema::TypeRef::Kind::Primitive:
            // §35.4: "a payload declared `Object` or an interface type is
            // borrow-carrying". #5879
            return ft->primitive == sema::PrimitiveType::Object;
        default:
            return false;  // Unit, Function, Error
    }
}

// fix #6166 (§35.1, v0.338): true iff choice declaration `start` reaches itself
// through the choice-typed payloads that it and the choices it names DECLARE
// (type arguments are not followed). These are the edges the owning leg of
// `classifyChoiceCore` recurses along without consuming a type argument, so a
// declaration that answers true can be re-entered at a new instantiation
// forever (`choice G<T> X(v: G<Inner<T>>)`). Every such declaration violates
// §35.1 ("A choice payload field may not, directly or transitively through
// value-typed components ..., have the declaring choice's own type") and is
// diagnosed by `Resolver::checkChoiceSelfContainment`, whose walk is a
// superset of this one (it also follows records and inline arrays, which the
// owning leg does not enter).
bool choiceDeclarationNamesItselfByValue(
    const sema::TypeSymbol* start, const sema::TypeSymbol* cur,
    sema::SemaContext& ctx, std::unordered_set<const sema::TypeSymbol*>& seen) {
    for (const sema::ChoiceCaseSymbol* ccs : sema::choiceCasesOf(cur)) {
        if (!ccs || !ccs->caseDecl) continue;
        for (const auto& pf : ccs->caseDecl->payload) {
            if (!pf.type) continue;
            const sema::TypeRef* ft = ctx.resolvedType(*pf.type);
            if (!ft || ft->kind != sema::TypeRef::Kind::Named ||
                !ft->declaration ||
                ft->declaration->kind != ast::TypeDeclKind::Choice)
                continue;
            if (ft->declaration == start) return true;
            if (seen.insert(ft->declaration).second &&
                choiceDeclarationNamesItselfByValue(start, ft->declaration,
                                                    ctx, seen))
                return true;
        }
    }
    return false;
}

// fix #6166 (§35.4 rule 1, §35.11, v0.338): how a SUBSTITUTED choice payload
// of the owning leg relates to the instantiations being classified on the
// current path.
//
// `substitutedChoicePayloadType` allocates a fresh TypeRef per call, so the
// pointer-keyed `choiceSeen` guard never recognises a payload instantiation
// that is already on the path. The lookup is therefore STRUCTURAL
// (`sema::typeRefEqual`: declaration + type arguments), i.e. keyed on the
// instantiation §35.11 classifies ("Classification is evaluated per
// instantiation"), not on the declaration: `InnerU<Own>` reached from
// `InnerU<InnerU<Own>>` shares the declaration and is a DIFFERENT
// instantiation, which is classified by recursion (the #3933 false cycle,
// reopened by a declaration-keyed test, made `InnerU<InnerU<Own>>` copyable).
//
//  * Cycle — the edge adds nothing (the reading the pointer guard gives a
//    re-entry). Two shapes, both §35.1 violations, so neither occurs in a
//    program that compiles:
//      - the SAME instantiation is on the path;
//      - a different instantiation of a declaration that names itself by
//        value (`choiceDeclarationNamesItselfByValue`): polymorphic recursion
//        (`G<int>` -> `G<Inner<int>>` -> ...), which produces a new
//        instantiation at every step, so no instantiation-keyed test stops it.
//        This is the reading the declaration-site walk gave such a choice
//        before #6048, kept so the §35.1 diagnostic is still what the user
//        sees.
//  * Limit — `kMaxEmbeddedSameDeclarationOnPath` instantiations of the
//    payload's declaration are on the path, EACH of which embeds in the
//    payload (`typeRefEmbeds`: it can be obtained from the payload by deleting
//    type constructors), and the declaration does not name itself. This is the
//    signature of a GROWING instantiation closure, the one §14.6 rejects at
//    the declaration (`E<T>` holding `D<E<Inner<T>>>`: `E<int>`,
//    `E<Inner<int>>`, `E<Inner<Inner<int>>>`, ...), which must still terminate
//    here because classification is queried before that diagnostic stops the
//    compilation. It is what makes the walk terminate with no assumption about
//    the program: a path that never repeats an instantiation visits some
//    declaration without end, and among infinitely many finite types over the
//    program's finitely many type constructors some are embedded in later
//    ones without end (Kruskal's tree theorem), so the count is reached.
//    The count is an implementation limit, not a spec rule, and reaching it is
//    REPORTED (`reportChoiceClassificationLimit`) — it is never answered with
//    a classification the program then silently compiles under.
//  * Classify — anything else: a genuinely different instantiation, classified
//    by recursion. In particular no number of DISTINCT declarations on a path
//    is ever counted: `choice A0 X(v: Opt<A1>), N;` ... `A39` puts forty
//    instantiations of `Opt` on one path, none embedded in another, and every
//    one is classified (a count of same-declaration instantiations alone made
//    that chain owning past thirty-two). A re-entry through type arguments
//    (`InnerU<InnerU<...<int>>>` at any depth) shrinks the type, so the
//    on-path instantiations are LARGER than the payload and none embeds in it.
enum class ChoicePathEdge { Classify, Cycle, Limit };

constexpr std::size_t kMaxEmbeddedSameDeclarationOnPath = 32;

// The components of `t` that are themselves types: type arguments, an inline
// array's element, a function type's parameters and result.
void typeRefComponents(const sema::TypeRef* t,
                       std::vector<const sema::TypeRef*>& out) {
    for (const sema::TypeRef* arg : t->genericArgs) out.push_back(arg);
    if (t->arrayElement) out.push_back(t->arrayElement);
    for (const auto& fp : t->funcParams) out.push_back(fp.type);
    if (t->funcReturn) out.push_back(t->funcReturn);
}

// True iff `a` and `b` have the same outermost type constructor.
bool typeRefSameConstructor(const sema::TypeRef* a, const sema::TypeRef* b) {
    if (a->kind != b->kind || a->nullable != b->nullable) return false;
    switch (a->kind) {
        case sema::TypeRef::Kind::Primitive:
            return a->primitive == b->primitive;
        case sema::TypeRef::Kind::Named:
            return a->declaration == b->declaration &&
                   (a->declaration || a->headName() == b->headName()) &&
                   a->genericArgs.size() == b->genericArgs.size();
        case sema::TypeRef::Kind::Unit:
            return true;
        case sema::TypeRef::Kind::InlineArray:
            return a->arrayOwned == b->arrayOwned &&
                   a->arraySizeValue == b->arraySizeValue;
        case sema::TypeRef::Kind::Function:
            return a->funcParams.size() == b->funcParams.size() &&
                   a->funcReturnOwned == b->funcReturnOwned;
        default:
            return false;  // Error
    }
}

// True iff `small` embeds in `big`: `small` is `big` with zero or more type
// constructors deleted (each replaced by one of its own components). Equal
// types embed in each other. Memoized per (small, big) pair: unmemoized, a
// failing comparison of two depth-n nestings retries every alignment of one
// against the other (a binomial number of them).
using TypeRefEmbedMemo =
    std::unordered_map<const sema::TypeRef*,
                       std::unordered_map<const sema::TypeRef*, bool>>;

bool typeRefEmbedsMemo(const sema::TypeRef* small, const sema::TypeRef* big,
                       TypeRefEmbedMemo& memo) {
    if (!small || !big) return false;
    auto& row = memo[small];
    if (auto it = row.find(big); it != row.end()) return it->second;
    std::vector<const sema::TypeRef*> bigParts;
    typeRefComponents(big, bigParts);
    bool result = false;
    if (typeRefSameConstructor(small, big)) {
        std::vector<const sema::TypeRef*> smallParts;
        typeRefComponents(small, smallParts);
        result = smallParts.size() == bigParts.size();
        for (std::size_t i = 0; result && i < smallParts.size(); ++i)
            result = typeRefEmbedsMemo(smallParts[i], bigParts[i], memo);
    }
    for (std::size_t i = 0; !result && i < bigParts.size(); ++i)
        result = typeRefEmbedsMemo(small, bigParts[i], memo);
    // `memo[small]` again: the recursion may have rehashed the outer map.
    memo[small][big] = result;
    return result;
}

bool typeRefEmbeds(const sema::TypeRef* small, const sema::TypeRef* big) {
    TypeRefEmbedMemo memo;
    return typeRefEmbedsMemo(small, big, memo);
}

ChoicePathEdge choicePayloadPathEdge(
    const sema::TypeRef* payloadTy, sema::SemaContext& ctx,
    const std::unordered_set<const sema::TypeRef*>& choiceSeen) {
    if (!payloadTy || payloadTy->kind != sema::TypeRef::Kind::Named ||
        !payloadTy->declaration ||
        payloadTy->declaration->kind != ast::TypeDeclKind::Choice)
        return ChoicePathEdge::Classify;
    // The set is unordered; every answer below is order-independent (an
    // existence test and a count).
    std::size_t sameDeclaration = 0;
    std::size_t embedded = 0;
    for (const sema::TypeRef* onPath : choiceSeen) {
        if (onPath->declaration != payloadTy->declaration) continue;
        if (onPath == payloadTy || sema::typeRefEqual(onPath, payloadTy))
            return ChoicePathEdge::Cycle;
        ++sameDeclaration;
        if (typeRefEmbeds(onPath, payloadTy)) ++embedded;
    }
    if (sameDeclaration == 0) return ChoicePathEdge::Classify;
    std::unordered_set<const sema::TypeSymbol*> declSeen;
    if (choiceDeclarationNamesItselfByValue(payloadTy->declaration,
                                            payloadTy->declaration, ctx,
                                            declSeen))
        return ChoicePathEdge::Cycle;
    return embedded >= kMaxEmbeddedSameDeclarationOnPath
               ? ChoicePathEdge::Limit
               : ChoicePathEdge::Classify;
}

// fix #6166: the `Limit` edge, reported. Once per declaration: classification
// is queried from many sites and the path reaches the limit from each.
void reportChoiceClassificationLimit(const sema::TypeRef* payloadTy,
                                     sema::SemaContext& ctx) {
    const std::string msg =
        std::string("choice `") + std::string(payloadTy->declaration->name) +
        "` is reached through more than " +
        std::to_string(kMaxEmbeddedSameDeclarationOnPath) +
        " instantiations of itself, each nested in the next, while "
        "classifying a choice that holds it: the implementation limit on an "
        "instantiation chain that keeps growing (§14.6, §35.4)";
    for (const auto& d : ctx.diagnostics().diagnostics())
        if (d.message == msg) return;
    ctx.diagnostics().report(Severity::Error, payloadTy->declaration->declLoc,
                             msg);
}

// fix #6166 (§35.11, v0.338): the per-call cache's key — see `ChoiceClassMemo`.
// `appendChoiceMemoKey` spells a type structurally; with `resolve` it first
// follows a bare type parameter through `env` (and on through the env its
// substitution carries), so the spelling is that of the type DENOTED.
void appendChoiceMemoKey(std::string& out, const sema::TypeRef* t,
                         const RecordSubstEnv* env, bool resolve) {
    for (int hop = 0; resolve && t && hop < 64; ++hop) {
        if (t->kind != sema::TypeRef::Kind::Named || t->declaration) break;
        const RecordSubstEnv::Entry sub = resolveRecordFieldSubst(t, env);
        if (!sub.ty || sub.ty == t) break;
        t = sub.ty;
        env = sub.env;
    }
    if (!t) {
        out += '~';
        return;
    }
    if (t->nullable) out += '?';
    switch (t->kind) {
        case sema::TypeRef::Kind::Primitive:
            out += 'p';
            out += std::to_string(static_cast<int>(t->primitive));
            break;
        case sema::TypeRef::Kind::Unit:
            out += 'u';
            break;
        case sema::TypeRef::Kind::Named:
            if (t->declaration) {
                out += 'd';
                out += std::to_string(
                    reinterpret_cast<std::uintptr_t>(t->declaration));
            } else {
                out += 'g';  // a type parameter nothing here substitutes
                out += t->headName();
            }
            if (!t->genericArgs.empty()) {
                out += '<';
                for (const sema::TypeRef* arg : t->genericArgs) {
                    appendChoiceMemoKey(out, arg, env, resolve);
                    out += ',';
                }
                out += '>';
            }
            break;
        case sema::TypeRef::Kind::InlineArray:
            out += t->arrayOwned ? "[o" : "[b";
            out += std::to_string(t->arraySizeValue);
            if (t->arraySizeValue < 0) {
                out += '@';  // unfolded size: only the same node is the same
                out += std::to_string(
                    reinterpret_cast<std::uintptr_t>(t->arraySize));
            }
            out += ':';
            appendChoiceMemoKey(out, t->arrayElement, env, resolve);
            out += ']';
            break;
        default:
            // Function / Error: no leg of the classification looks inside one,
            // so its identity is all the key needs.
            out += 'x';
            out += std::to_string(reinterpret_cast<std::uintptr_t>(t));
            break;
    }
}

// The verdict of `classifyChoiceCore(rt, env)` is a function of two readings
// of `rt`: AS WRITTEN (the owning leg substitutes payloads from
// `rt->genericArgs` and does not consult `env`) and AS DENOTED under `env`
// (the borrow leg resolves bare parameters through it). Both are in the key.
std::string choiceClassMemoKey(const sema::TypeRef* rt,
                               const RecordSubstEnv* env) {
    std::string key;
    appendChoiceMemoKey(key, rt, nullptr, /*resolve=*/false);
    key += '|';
    if (env) appendChoiceMemoKey(key, rt, env, /*resolve=*/true);
    return key;
}

// §35.4 (v0.200, #2045; env-threaded v0.226, #2183): the classification core.
// `choiceSeen` is the shared CHOICE PATH guard (also threaded through the
// record walk for the §9.7 record↔choice mutual recursion, #2159). `env` is the
// optional incoming substitution env for `rt`'s own bare-parameter arguments.
//
// fix #3144 (family F9 of umbrella #3152): the whole walk is SYMBOL-side. It
// used to open with
//
//     const auto* decl = dynamic_cast<const ast::TypeDecl*>(rt->declaration->decl);
//     if (!decl) return std::nullopt;
//
// which is null for EVERY imported type, so this answered `nullopt` — "not a
// choice at all" — for every imported choice. That is the audit's third
// taxonomy shape: not a wrong predicate, but a correct predicate fed an EMPTY
// SOURCE. MEASURED consequence (two-module build, LSan, 200 iterations): 199 of
// 200 `owned` payloads of an imported owning choice were never disposed, while
// the identical program in one module leaked nothing.
std::optional<ChoiceClassification> classifyChoiceCore(
    const sema::TypeRef* rt, sema::SemaContext& ctx,
    const RecordSubstEnv* env,
    std::unordered_set<const sema::TypeRef*>& choiceSeen,
    ChoiceClassMemo* memo) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || !rt->declaration)
        return std::nullopt;
    if (rt->declaration->kind != ast::TypeDeclKind::Choice)
        return std::nullopt;
    // fix #4140+#4125+#4145+#4112 (family J §2.6, v0.298): per-call
    // classification cache lookup (BEFORE the cycle guard). A
    // fully-classified `rt` from earlier in this same `classifyChoiceType`
    // call returns its cached verdict without re-walking its cases —
    // collapsing the deep linear nesting (#4145) from ~N^2 to O(N), and
    // letting `payloadFieldTypeIsMoveOnly`'s Choice arm reach the §28.1
    // erasure oracle (#4112) without paying a 2^N re-walk (#4145
    // exponential). The cache stores only FINAL verdicts from completed
    // classifications — the cycle guard's `ValueLike` (below) is never
    // cached, so a re-entry from a NEW path that hits the cache gets the
    // RIGHT answer, not the cycle-edge's conservative stand-in. // per
    // §35.1, §35.4, §28.1, v0.298
    //
    // fix #6166 (§35.11, v0.338): keyed on the instantiation, not the
    // `TypeRef*` (`ChoiceClassMemo`). The pointer key answered a DECLARED
    // payload type (`x: InnerU<T>`, one TypeRef for every instantiation of
    // its choice) with whichever env's verdict was stored first — `W<int>`
    // (payload `InnerU<InnerU<T>>`) borrow-bearing off the env-less entry, a
    // choice holding `Two<int>` and `Two<Res>` value-like off the `T := int`
    // entry — and never recognised a substituted payload at all.
    std::string memoKey;
    if (memo) {
        memoKey = choiceClassMemoKey(rt, env);
        auto it = memo->byInstantiation.find(memoKey);
        if (it != memo->byInstantiation.end()) return it->second;
    }
    const sema::TypeSymbol* decl = rt->declaration;
    const std::vector<const sema::ChoiceCaseSymbol*> cases =
        sema::choiceCasesOf(decl);
    // §35.1: "A choice declares at least one case." A Choice-kinded symbol with
    // ZERO cases is therefore not a well-formed choice — it is a choice this
    // compilation cannot see the cases of. Two shapes reach here: a STALE
    // dependency artifact compiled before #3144 put the case list on the wire,
    // and a local declaration that failed to parse (already diagnosed).
    //
    // Answer `nullopt` — "no verdict" — rather than letting the empty walk fall
    // through to ValueLike. This is the exact conservative degradation the
    // pre-#3144 code produced for every imported choice, so a stale artifact
    // keeps its old (safe) behaviour rather than acquiring a NEW wrong answer:
    // `Sendability.cpp`'s §35.12 gate reads a ValueLike verdict as "now walk the
    // payloads", and with no payloads to walk that would silently answer
    // SENDABLE for an owning choice whose payloads were never examined. A reject
    // is recoverable; a data race is not.
    if (cases.empty()) return std::nullopt;

    // #2159 cycle guard (PATH semantics): a choice INSTANTIATION already being
    // classified on the current path — reached only through a record↔choice
    // value cycle, itself rejected by §35.1/§9's no-self-containment rule,
    // defended here — contributes no new borrow information; treat it as
    // value-like FOR THIS EDGE and stop. Erased on exit so a SIBLING component
    // re-classifies it under its own env (the #2145 diamond, applied to
    // choices).
    //
    // fix #3933 (§35.11/§35.4, v0.295): keyed on `rt` (the instantiation),
    // not `decl` (the bare declaration) — see the header comment on
    // `isBorrowBearingRecordCommon` above for the false-cycle this used to
    // produce for a generic choice nested in itself at a DIFFERENT type
    // argument (`Pair<Pair<Box>>`, `Pair<Pair<int>>`).
    //
    // fix #4140: the cycle guard is also what closes the §35.1 self-
    // containment diagnostic's "report the existing diagnostic and stop"
    // requirement — a re-entry on the current path terminates here with
    // `ValueLike`, exactly as #4140's body requested, without any further
    // classification attempt. DO NOT cache this `ValueLike`: a sibling or
    // follow-up classification from a DIFFERENT path must get the real
    // verdict, which the memo would otherwise mask. // per §35.1, v0.298
    if (!choiceSeen.insert(rt).second)
        return ChoiceClassification::ValueLike;

    // §9.7 / §35.4 / §30.1 (#2183): this instantiation's substitution env for
    // the borrow leg's bare-parameter payloads, seeded from the choice's generic
    // params × rt->genericArgs and composed through the incoming `env` (so a
    // generic choice field of a generic record — `Holder<T>(K: Opt<T>)` at
    // `Holder<int>` — resolves `Opt<T>`'s `T` to `int`). Empty → the
    // conservative declaration-site reading.
    RecordSubstEnv myEnv;
    seedRecordSubstEnv(*decl, *rt, env, myEnv);
    const RecordSubstEnv* fieldEnv = myEnv.map.empty() ? nullptr : &myEnv;

    const ChoiceClassification verdict = [&]() -> ChoiceClassification {
        // §35.4: OWNING — any case has an ACTIVE `owned` marker (per the
        // §28.1 per-instantiation erasure oracle) or a move-only value-typed
        // payload. The `owned`-marker leg threads the in-flight `choiceSeen`
        // path guard through the file-local oracle impl so the choice↔choice
        // cycle an `owned`-typed payload opens (an `owned` slot whose
        // instantiated type is itself a choice — #2130) terminates; PATH
        // semantics (insert on entry, erase on exit) mean any entry pushed by
        // the recursive descent is gone before the borrow leg runs. The
        // move-only leg keeps its OWN accumulator (`owningSeen` never recurses
        // into a record and shares no path with the borrow leg).
        //
        // fix #4125 (v0.295): `owningSeen` keyed on `const sema::TypeRef*`
        // (instantiation), not `TypeSymbol*` declaration — distinct
        // instantiations of a shared generic declaration (`D<int>` and
        // `D<Widget>` both point at the same `D` symbol) must not collide in
        // a guard whose job is bounding SIBLING deduplication within one
        // caller's cases loop, not memoizing across unrelated instantiations.
        //
        // fix #4140+#4112: `payloadFieldTypeIsMoveOnly`'s Choice arm now
        // threads the ambient `choiceSeen` (cycle guard continuity) and the
        // per-call `memo` (cache continuity), and delegates to
        // `classifyChoiceCore` for the §28.1 erasure-aware decision. The
        // sibling `seen` parameter is the second cycle guard scoped to THIS
        // caller's cases loop only, mirroring the pre-existing
        // `payloadFieldTypeIsBorrowCarrying` Choice-arm threading.
        std::unordered_set<const sema::TypeRef*> owningSeen;
        owningSeen.insert(rt);
        for (const sema::ChoiceCaseSymbol* ccs : cases) {
            if (!ccs->caseDecl) continue;
            for (const auto& pf : ccs->caseDecl->payload) {
                if (!pf.type) continue;
                if (pf.modifier == "owned") {
                    const sema::TypeRef* ownedTy =
                        substitutedChoicePayloadType(pf, decl, rt, ctx);
                    // fix #6166: same instantiation-keyed path lookup as the
                    // unmarked payload below.
                    const ChoicePathEdge ownedEdge =
                        choicePayloadPathEdge(ownedTy, ctx, choiceSeen);
                    if (ownedEdge == ChoicePathEdge::Limit) {
                        reportChoiceClassificationLimit(ownedTy, ctx);
                        return ChoiceClassification::Owning;
                    }
                    if (ownedEdge == ChoicePathEdge::Cycle) continue;
                    if (ownedMarkerActiveOnInstantiatedTypeImpl(
                            ownedTy, ctx, choiceSeen, memo))
                        return ChoiceClassification::Owning;
                    continue;  // erased → a value / runtime-managed slot.
                }
                // fix #6048 (§35.4, §35.11, v0.338): an unmarked payload that is
                // itself a generic choice (`v: Inner<T>`) is classified AT THIS
                // instantiation. The unsubstituted `Inner<T>` carries the bare
                // parameter as its argument, which the §28.1 erasure oracle
                // reads conservatively (owning), so `W<int>` came out Owning
                // though `Inner<int>` is value-like.
                //
                // fix #6166: the substituted payload is then looked up on the
                // path BY INSTANTIATION (`choicePayloadPathEdge` above), never
                // by declaration.
                const sema::TypeRef* payloadTy =
                    substitutedChoicePayloadType(pf, decl, rt, ctx);
                const ChoicePathEdge edge =
                    choicePayloadPathEdge(payloadTy, ctx, choiceSeen);
                if (edge == ChoicePathEdge::Limit) {
                    reportChoiceClassificationLimit(payloadTy, ctx);
                    return ChoiceClassification::Owning;
                }
                if (edge == ChoicePathEdge::Cycle) continue;
                if (payloadFieldTypeIsMoveOnly(payloadTy, ctx, owningSeen,
                                               choiceSeen, memo))
                    return ChoiceClassification::Owning;
            }
        }
        // §35.4: BORROW-BEARING — any case has a plain (unmarked) borrow-
        // carrying payload field under §9.7's definition, classified AT THIS
        // instantiation via `fieldEnv` (#2183).
        for (const sema::ChoiceCaseSymbol* ccs : cases) {
            if (!ccs->caseDecl) continue;
            for (const auto& pf : ccs->caseDecl->payload) {
                if (!pf.type) continue;
                if (pf.modifier == "owned") continue;
                if (payloadFieldTypeIsBorrowCarrying(ctx.resolvedType(*pf.type),
                                                     ctx, choiceSeen, fieldEnv,
                                                     memo))
                    return ChoiceClassification::BorrowBearing;
            }
        }
        // §35.4: VALUE-LIKE.
        return ChoiceClassification::ValueLike;
    }();
    choiceSeen.erase(rt);
    // fix #4140+#4125+#4145+#4112 (family J §2.6, v0.298): cache the FINAL
    // verdict so subsequent classifications of the SAME instantiation in
    // THIS call return the cached answer instead of re-walking cases. The
    // cycle guard's `ValueLike` is intentionally NOT cached (handled above,
    // before this cache write). // per §35.1, §35.4, §28.1, v0.298
    if (memo) memo->byInstantiation[memoKey] = verdict;
    return verdict;
}

// §28.1 (v0.226, #2130): file-local impl of the per-instantiation `owned`
// marker erasure oracle that THREADS the choice-decl cycle guard, so the
// choice↔choice recursion this oracle opens (an `owned` payload slot whose
// instantiated type is itself a choice — `choice L Cons(owned t: L)` —
// recurses ownedMarkerActiveOnInstantiatedTypeImpl -> classifyChoiceCore ->
// (owning leg) -> ownedMarkerActiveOnInstantiatedTypeImpl) terminates on a
// self- or mutually-referential choice. The public entrypoint below seeds a
// fresh guard for an isolated query; the choice classifier passes its OWN
// in-flight `choiceSeen` so the guard carries across the pair (the bug, per
// the issue body: the public entrypoint created a fresh set per invocation,
// so the guard never fired across ownedMarkerActiveOnInstantiatedType <->
// classifyChoiceType and the stack overflowed). PATH semantics — insert on
// entry, erase on exit — match classifyChoiceCore, so sibling payload
// frames re-classify under their own env (the #2145 diamond).
bool ownedMarkerActiveOnInstantiatedTypeImpl(
    const sema::TypeRef* ft, sema::SemaContext& ctx,
    std::unordered_set<const sema::TypeRef*>& choiceSeen,
    ChoiceClassMemo* memo) {
    if (!ft) return true;  // unknown → conservative (owning)
    switch (ft->kind) {
        case sema::TypeRef::Kind::InlineArray:
            // §15.3: an owning inline array (`[N owned]T`) is a move-only
            // owning value type; a non-owning array carrying the marker is
            // rejected at the declaration (§28.1), so it never reaches here.
            return ft->arrayOwned;
        case sema::TypeRef::Kind::Named: {
            if (!ft->declaration) {
                // A bare generic parameter still uninstantiated, OR a builtin
                // whose Named TypeRef carries declaration=null. Value-type
                // builtins (DateTime/Guid/…) erase the marker; the class /
                // interface builtins (Array<T>, Task, …) and a still-generic
                // bare parameter are conservatively owning (§28.1's erasure is
                // a per-INSTANTIATION property — an unresolved parameter keeps
                // the marker's owning intent).
                return !sema::isValueBuiltinByName(ft->headName());
            }
            if (ft->declaration->isValueBuiltin) return false;
            switch (ft->declaration->kind) {
                case ast::TypeDeclKind::Class:
                case ast::TypeDeclKind::Interface:
                    return true;  // owning heap reference (vtable disposal)
                case ast::TypeDeclKind::Choice: {
                    // A nested choice: the marker is active only when that
                    // choice is itself owning at this instantiation. Thread
                    // the in-flight `choiceSeen` so the choice↔choice cycle
                    // this opens terminates (#2130). Thread `memo` (null
                    // from the public isolated query, populated from
                    // `classifyChoiceCore`'s per-call cache) so a nested
                    // choice reached through the owned-marker walk shares
                    // the SAME cache as the surrounding classifyChoiceType
                    // call — otherwise the same TypeRef would classify
                    // twice on the same path (#4145's exponential source).
                    // // per §28.1, #2130, #4140+#4125 (family J §2.6,
                    // v0.298)
                    auto v = classifyChoiceCore(ft, ctx, /*env=*/nullptr,
                                                choiceSeen, memo);
                    return v && *v == ChoiceClassification::Owning;
                }
                default:  // Record, Enum
                    return false;
            }
        }
        default:
            // Primitive (incl. `string`/`Object`, runtime-managed), Unit,
            // Function, Error — the marker erases to a value / runtime-managed
            // slot.
            return false;
    }
}

}  // namespace

bool ownedMarkerActiveOnInstantiatedType(const sema::TypeRef* ft,
                                         sema::SemaContext& ctx) {
    // Public entry: an isolated per-instantiation query with no in-flight
    // classification path, so seed a fresh cycle guard. The choice-side
    // recursion (an `owned` payload whose type is a choice) consults the
    // file-local impl directly with the classifier's threaded `choiceSeen`,
    // which is where the #2130 cycle guard fires. The `memo` parameter is
    // NOT threaded here — this is a stand-alone isolated query, and
    // sharing a cache with an unrelated classifyChoiceType call would
    // conflate scopes.
    //
    // fix #4140+#4125+#4145+#4112 (family J §2.6, v0.298): the public
    // entry's isolated `choiceSeen` means each public call gets its own
    // cycle guard, which is the right semantics for an isolated query.
    // // per §28.1, #2130, v0.298
    std::unordered_set<const sema::TypeRef*> choiceSeen;
    return ownedMarkerActiveOnInstantiatedTypeImpl(ft, ctx, choiceSeen);
}

const sema::TypeRef* substitutedChoicePayloadType(
    const ast::Param& pf, const sema::TypeSymbol* decl, const sema::TypeRef* rt,
    sema::SemaContext& ctx) {
    if (!pf.type) return nullptr;
    sema::TypeRef* ftTemplate = ctx.resolvedType(*pf.type);
    if (!ftTemplate) return nullptr;
    // fix #3144 (family F9 of #3152): `decl` is the choice's `TypeSymbol`, not
    // its `ast::TypeDecl`, which is null for every imported choice.
    return sema::typeAtInstantiation(ftTemplate, decl, rt, ctx);
}

bool choicePayloadEndsWalk(const sema::TypeRef* payload, sema::SemaContext& ctx,
                           const std::unordered_set<const sema::TypeRef*>& path) {
    return choicePayloadPathEdge(payload, ctx, path) != ChoicePathEdge::Classify;
}

std::optional<ChoiceClassification> classifyChoiceType(
    const sema::TypeRef* rt, sema::SemaContext& ctx,
    const RecordSubstEnv* env) {
    // Public entry point: seed a fresh CHOICE PATH guard AND a fresh
    // per-call classification memo, then delegate to the shared core.
    //
    // `env` (default null) supplies substitutions for `rt`'s own bare-
    // parameter arguments when this choice is a component of an enclosing
    // generic type (#2183). Concrete `rt->genericArgs` are threaded regardless.
    //
    // fix #4140+#4125+#4145+#4112 (family J §2.6, v0.298): the memo is
    // PER CALL — two back-to-back `classifyChoiceType` calls on the same
    // TypeRef each get their own scope (no cross-call leakage, no
    // stale-cache risk if intervening sema mutations re-classify the
    // type). The memo lives in stack storage; no static/global state.
    // // per §35.1, §35.4, §28.1, v0.298
    std::unordered_set<const sema::TypeRef*> choiceSeen;
    ChoiceClassMemo memo;
    return classifyChoiceCore(rt, ctx, env, choiceSeen, &memo);
}

// per §15.3 (#3775): see the header comment for the contract. Promoted
// verbatim from the previously TU-local `static bool isMoveOnlyValueType`
// in sema/ExprTypecheck.cpp (#2912) — same two structural facts, same
// `kindOut` spellings — so the §8.6 boxing check and the new §28.11
// collection-element check share one decision instead of two drifting
// copies (CLAUDE.md §6 / LANE_RULES §6).
bool isMoveOnlyValueType(const sema::TypeRef* t, sema::SemaContext& ctx,
                         const char*& kindOut) {
    if (!t) return false;
    if (t->kind == sema::TypeRef::Kind::InlineArray && t->arrayOwned) {
        kindOut = "an owning inline array";
        return true;
    }
    if (t->kind == sema::TypeRef::Kind::Named && t->declaration &&
        t->declaration->kind == ast::TypeDeclKind::Choice) {
        auto verdict = classifyChoiceType(t, ctx);
        if (verdict && *verdict == ChoiceClassification::Owning) {
            kindOut = "an owning-classified choice";
            return true;
        }
    }
    return false;
}

bool declaredReturnIsBareTypeParam(const ast::MethodDecl& md,
                                   const sema::SemaContext& ctx) {
    // `owned T` is the ordinary ownership-transferring return (§28.8), not a
    // bare parameter — it is classified Owned, outside this rule.
    if (md.returnOwned) return false;
    if (!md.returnType) return false;
    // A bare type parameter resolves to a Named TypeRef with a NULL declaration
    // (TypeResolution_Names.cpp's isGeneric branch). Nullability is stripped —
    // the `nullable` flag lives on the TypeRef, not the head — so `T?` qualifies.
    const sema::TypeRef* rt = ctx.resolvedType(*md.returnType);
    if (!rt || rt->kind != sema::TypeRef::Kind::Named ||
        rt->declaration != nullptr)
        return false;
    // Distinguish a bare type parameter from a 0-arity builtin (`Task`, `Object`
    // via its class form, …), which ALSO resolves to a null-declaration Named
    // ref: require the head to be one of `md`'s own (method-level) generic
    // parameters. The enclosing-type-parameter case is matched at the call site
    // (the caller has the callee symbol's parent type). // per §28.3, v0.194
    const std::string_view head = bareReturnHead(md);
    if (head.empty()) return false;
    for (const ast::GenericParam& g : md.genericParams)
        if (g.name == head) return true;
    return false;
}

std::vector<sema::Symbol*> bareTypeParamCallSourceRoots(
    const ast::CallExpr& ce, const ast::MethodDecl& md,
    const sema::SemaContext& ctx) {
    std::vector<sema::Symbol*> roots;
    const std::string_view retParam = bareReturnHead(md);
    if (retParam.empty()) return roots;

    bool isStatic = false;
    for (std::string_view m : md.modifiers)
        if (m == "static") { isStatic = true; break; }

    // Receiver source: for an instance / extension callee the returned borrow
    // may alias the receiver (§28.3 "the call's receiver … together with …").
    // A STATIC call has no value receiver — its callee target is a type name,
    // never a consumable binding — so it contributes none.
    if (!isStatic && ce.callee)
        if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(ce.callee.get()))
            if (ma->target)
                if (sema::Symbol* s = bareRootSymbolOf(*ma->target, ctx))
                    roots.push_back(s);

    // Positional plain (non-`owned`) parameters whose declared type mentions the
    // returned parameter; keep only borrowable arguments. `owned` and `out`
    // parameters are never sources (the former is consumed into the callee and
    // dies there; the latter is an output). Named/discard/out-of-range args are
    // skipped (positional keying only, §28.3).
    for (std::size_t i = 0; i < md.params.size(); ++i) {
        const ast::Param& p = md.params[i];
        if (p.modifier.find("owned") != std::string_view::npos) continue;
        if (p.modifier.find("out") != std::string_view::npos) continue;
        if (!p.type || !bareTypeMentionsParam(*p.type, retParam)) continue;
        if (i >= ce.args.size()) continue;
        const ast::CallArgument& arg = ce.args[i];
        if (arg.isDiscard || !arg.value || !arg.name.empty()) continue;
        if (!bareArgIsBorrowable(ctx.exprType(*arg.value))) continue;
        if (sema::Symbol* s = bareRootSymbolOf(*arg.value, ctx))
            roots.push_back(s);
    }
    return roots;
}

// §17.15 (v0.216, #2098): peel a binding atom to its body, transitively —
// the atom's value/type/ownership classification is the body's (§28.3
// producers row; the atom is not a join). See the header.
const ast::Expr* peelBindAtomToBody(const ast::Expr* e) {
    while (const auto* bx = dynamic_cast<const ast::BindExpr*>(e)) {
        if (!bx->body) break;
        e = bx->body.get();
    }
    return e;
}

bool bindClauseIsOwnedProduction(const ast::LocalDecl& clause,
                                 const sema::SemaContext& ctx,
                                 const TypeParamResolver& resolveParam) {
    // K3.4: the marked binding transfer `var y := owned x;` — the binding
    // adopts the moved source's obligation (§28.3 v0.180 #1962, admitted
    // inside the atom per §17.15).
    if (clause.initializerHasOwnedMarker) return true;
    const ast::Expr* init = peelBindAtomToBody(clause.initializer.get());
    if (!init) return false;
    // A `new T(...)` of a non-value kind. Mirrors producerState's NewExpr arm
    // (Ownership.cpp): a record/enum/choice construction is a plain value
    // with no obligation; the value builtins (DateTime/TimeSpan/Guid/
    // CancellationToken/DateOnly/TimeOnly) likewise; every other `new` —
    // user classes AND the builtin heap types registerUsingDisposal knows
    // (collections, Channel, Stopwatch, CTS, …) — is a fresh owned
    // production. // per §28.3
    if (auto* ne = dynamic_cast<const ast::NewExpr*>(init)) {
        const sema::TypeRef* rt =
            ne->type ? ctx.resolvedType(*ne->type) : ctx.exprType(*init);
        if (rt && rt->kind == sema::TypeRef::Kind::Named) {
            if (rt->declaration &&
                rt->declaration->kind != ast::TypeDeclKind::Class &&
                rt->declaration->kind != ast::TypeDeclKind::Interface)
                return false;  // value kind: no obligation
            if (rt->declaration && rt->declaration->isValueBuiltin)
                return false;
            if (!rt->declaration && rt->astNode && rt->astNode->name &&
                rt->astNode->name->parts.size() == 1) {
                std::string_view n = rt->headName();
                if (n == "DateTime" || n == "TimeSpan" || n == "Guid" ||
                    n == "CancellationToken" || n == "DateOnly" ||
                    n == "TimeOnly")
                    return false;  // value builtin (§2.5 / #434 / #1357)
            }
        }
        return true;
    }
    if (auto* call = dynamic_cast<const ast::CallExpr*>(init)) {
        // An `owned`-returning user call whose result is a heap class
        // (#1817's value-erasure gate holds: isFreshOwnedClassProducer
        // requires a class-declared result), or a builtin owned-transfer
        // call (Pop/Dequeue/TakeCurrent/… on an owning receiver).
        if (isFreshOwnedClassProducer(init, ctx, resolveParam)) return true;
        if (isBuiltinOwnedTransferCall(*call, ctx)) return true;
        return false;
    }
    // An owned-meet if/case expression (§28.3 arm-meet, #1661).
    if (dynamic_cast<const ast::ConditionalExpr*>(init) ||
        dynamic_cast<const ast::CaseExpr*>(init))
        return conditionalCaseArmMeetIsOwned(*init, ctx, resolveParam);
    return false;
}

namespace {

// §17.15 (#2098): does `e` contain a K3 consume of the visible binding
// `name`? See bindClauseConsumedInAtom's header comment for the closed
// shape set and the shadowing/lambda rules. With `unconditionalOnly`
// (#2080 F2 — the expression-body staged checks), only consumes on the
// STRAIGHT-LINE evaluation count: if/case ARM positions are skipped
// (conditions, scrutinees, and guards still evaluate unconditionally and
// are scanned), so a conditional consume is distinguishable structurally.
bool exprConsumesBinding(const ast::Expr* e, std::string_view name,
                         bool unconditionalOnly = false);

// True when `e` is (possibly a `!`-wrapped) identifier naming `name`.
bool isBindingIdent(const ast::Expr* e, std::string_view name) {
    if (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(e))
        e = pb->operand.get();
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
    return id && id->name == name;
}

bool argsConsumeBinding(const std::vector<ast::CallArgument>& args,
                        std::string_view name, bool unconditionalOnly) {
    for (const auto& a : args) {
        if (!a.value) continue;
        // The call-site transfer marker `M(owned x)` (§22.3 / K3.3).
        if (a.modifier == "owned" && isBindingIdent(a.value.get(), name))
            return true;
        if (exprConsumesBinding(a.value.get(), name, unconditionalOnly))
            return true;
    }
    return false;
}

bool exprConsumesBinding(const ast::Expr* e, std::string_view name,
                         bool unconditionalOnly) {
    if (!e) return false;
    // §28.3 K3.4 (v0.209, #2080): the marked ARM transfer `owned x` — a K3
    // consuming position wherever an if/case arm admits it.
    if (auto* mt = dynamic_cast<const ast::MarkedTransferExpr*>(e))
        return mt->name == name;
    if (auto* call = dynamic_cast<const ast::CallExpr*>(e)) {
        // Explicit `x.Dispose()` (K3.9; the `x!.Dispose()` spelling too).
        if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(
                call->callee.get())) {
            if (ma->member == "Dispose" && isBindingIdent(ma->target.get(), name))
                return true;
        }
        if (call->callee &&
            exprConsumesBinding(call->callee.get(), name, unconditionalOnly))
            return true;
        return argsConsumeBinding(call->args, name, unconditionalOnly);
    }
    if (auto* nc = dynamic_cast<const ast::NullCondCallExpr*>(e)) {
        // `x?.Dispose()` — callee is a NullCondMemberExpr.
        if (auto* nm = dynamic_cast<const ast::NullCondMemberExpr*>(
                nc->callee.get())) {
            if (nm->member == "Dispose" && isBindingIdent(nm->target.get(), name))
                return true;
        }
        if (nc->callee &&
            exprConsumesBinding(nc->callee.get(), name, unconditionalOnly))
            return true;
        return argsConsumeBinding(nc->args, name, unconditionalOnly);
    }
    if (auto* ne = dynamic_cast<const ast::NewExpr*>(e))
        return argsConsumeBinding(ne->args, name, unconditionalOnly);
    if (auto* te = dynamic_cast<const ast::ThrowExpr*>(e)) {
        // `throw x` in expression position (K3.8 / K4.2's announced kill).
        if (isBindingIdent(te->operand.get(), name)) return true;
        return exprConsumesBinding(te->operand.get(), name, unconditionalOnly);
    }
    if (auto* ue = dynamic_cast<const ast::UnaryExpr*>(e)) {
        // `move x` — the owning-collection whole transfer (§28.6/#1107).
        if (ue->op == "move" && isBindingIdent(ue->operand.get(), name))
            return true;
        return exprConsumesBinding(ue->operand.get(), name, unconditionalOnly);
    }
    if (auto* bx = dynamic_cast<const ast::BindExpr*>(e)) {
        // A nested atom: a clause's marked transfer `var y := owned x;`
        // consumes the outer binding; a nested clause REBINDING the name
        // shadows it for the remainder of that nested atom.
        for (const auto& cl : bx->clauses) {
            if (!cl) continue;
            if (cl->initializerHasOwnedMarker &&
                isBindingIdent(cl->initializer.get(), name))
                return true;
            if (exprConsumesBinding(cl->initializer.get(), name,
                                    unconditionalOnly))
                return true;
            if (cl->name == name) return false;  // shadowed from here on
        }
        return exprConsumesBinding(bx->body.get(), name, unconditionalOnly);
    }
    if (dynamic_cast<const ast::LambdaExpr*>(e)) {
        // A closure consuming a captured owned binding is rejected by the
        // §28.3 v0.184 (#1958) machinery (wired for atom clauses in
        // processBindAtom), so it cannot occur in an accepted program — and
        // a lambda parameter of the same name shadows its body anyway.
        return false;
    }
    if (auto* be = dynamic_cast<const ast::BinaryExpr*>(e))
        return exprConsumesBinding(be->left.get(), name, unconditionalOnly) ||
               exprConsumesBinding(be->right.get(), name, unconditionalOnly);
    if (auto* cd = dynamic_cast<const ast::ConditionalExpr*>(e)) {
        if (exprConsumesBinding(cd->condition.get(), name, unconditionalOnly))
            return true;
        if (unconditionalOnly) return false;  // arm positions are conditional
        return exprConsumesBinding(cd->thenValue.get(), name, false) ||
               exprConsumesBinding(cd->elseValue.get(), name, false);
    }
    if (auto* ce = dynamic_cast<const ast::CaseExpr*>(e)) {
        if (exprConsumesBinding(ce->scrutinee.get(), name, unconditionalOnly))
            return true;
        for (const auto& arm : ce->arms) {
            if (arm.guard &&
                exprConsumesBinding(arm.guard.get(), name, unconditionalOnly))
                return true;
            if (!unconditionalOnly &&
                arm.bodyKind == ast::CaseArmBodyKind::Expression &&
                exprConsumesBinding(arm.exprBody.get(), name, false))
                return true;
        }
        return false;
    }
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e))
        return exprConsumesBinding(ma->target.get(), name, unconditionalOnly);
    if (auto* nm = dynamic_cast<const ast::NullCondMemberExpr*>(e))
        return exprConsumesBinding(nm->target.get(), name, unconditionalOnly);
    if (auto* ix = dynamic_cast<const ast::IndexExpr*>(e)) {
        if (exprConsumesBinding(ix->target.get(), name, unconditionalOnly))
            return true;
        for (const auto& a : ix->indices)
            if (a.value &&
                exprConsumesBinding(a.value.get(), name, unconditionalOnly))
                return true;
        return false;
    }
    if (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(e))
        return exprConsumesBinding(pb->operand.get(), name, unconditionalOnly);
    if (auto* tt = dynamic_cast<const ast::TypeTestExpr*>(e))
        return exprConsumesBinding(tt->operand.get(), name, unconditionalOnly);
    if (auto* is = dynamic_cast<const ast::InterpolatedStringExpr*>(e)) {
        for (const auto& p : is->parts)
            if (p.expr &&
                exprConsumesBinding(p.expr.get(), name, unconditionalOnly))
                return true;
        return false;
    }
    if (auto* we = dynamic_cast<const ast::WithExpr*>(e)) {
        if (exprConsumesBinding(we->source.get(), name, unconditionalOnly))
            return true;
        for (const auto& ia : we->assigns)
            if (ia.value &&
                exprConsumesBinding(ia.value.get(), name, unconditionalOnly))
                return true;
        return false;
    }
    if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(e)) {
        for (const auto& k : cl->keys)
            if (k && exprConsumesBinding(k.get(), name, unconditionalOnly))
                return true;
        for (const auto& v : cl->elements)
            if (v && exprConsumesBinding(v.get(), name, unconditionalOnly))
                return true;
        return false;
    }
    if (auto* re = dynamic_cast<const ast::RangeExpr*>(e))
        return exprConsumesBinding(re->lo.get(), name, unconditionalOnly) ||
               exprConsumesBinding(re->hi.get(), name, unconditionalOnly) ||
               exprConsumesBinding(re->step.get(), name, unconditionalOnly);
    // Literals / identifiers / typeof / nameof / default — no consume.
    return false;
}

}  // namespace

namespace {
bool bindClauseConsumedInAtomImpl(const ast::BindExpr& bx,
                                  std::size_t clauseIdx,
                                  bool unconditionalOnly) {
    if (clauseIdx >= bx.clauses.size() || !bx.clauses[clauseIdx]) return false;
    std::string_view name = bx.clauses[clauseIdx]->name;
    if (name.empty()) return false;
    // The binding scopes over the LATER clauses' initializers and the body
    // (§17.15); a later clause rebinding the name shadows it from the end of
    // that clause on.
    for (std::size_t i = clauseIdx + 1; i < bx.clauses.size(); ++i) {
        const auto& cl = bx.clauses[i];
        if (!cl) continue;
        if (cl->initializerHasOwnedMarker &&
            isBindingIdent(cl->initializer.get(), name))
            return true;
        if (exprConsumesBinding(cl->initializer.get(), name,
                                unconditionalOnly))
            return true;
        if (cl->name == name) return false;  // shadowed from here on
    }
    return exprConsumesBinding(bx.body.get(), name, unconditionalOnly);
}
}  // namespace

bool bindClauseConsumedInAtom(const ast::BindExpr& bx, std::size_t clauseIdx) {
    return bindClauseConsumedInAtomImpl(bx, clauseIdx,
                                        /*unconditionalOnly=*/false);
}

// §17.15 / K7.4 (#2080 F2): the STRAIGHT-LINE variant — true only when a K3
// consume of the clause is spelled on the atom's unconditional evaluation
// (if/case ARM positions excluded; conditions/scrutinees/guards included).
// consumedInAtom && !consumedUnconditionally structurally identifies a
// CONDITIONAL consume — the shape the first landing rejects — without the
// dataflow, so the expression-body path enforces the same bound.
bool bindClauseConsumedUnconditionally(const ast::BindExpr& bx,
                                       std::size_t clauseIdx) {
    return bindClauseConsumedInAtomImpl(bx, clauseIdx,
                                        /*unconditionalOnly=*/true);
}

bool bindClauseNeedsAtomDisposal(const ast::BindExpr& bx,
                                 std::size_t clauseIdx,
                                 const sema::SemaContext& ctx,
                                 const TypeParamResolver& resolveParam) {
    if (clauseIdx >= bx.clauses.size() || !bx.clauses[clauseIdx]) return false;
    return bindClauseIsOwnedProduction(*bx.clauses[clauseIdx], ctx,
                                       resolveParam) &&
           !bindClauseConsumedInAtom(bx, clauseIdx);
}

namespace {

// §29.8 / §30.1 (#973a): the scan behind stateMachineOwnedParamIsFrameNullable.
//
// DENY-BY-DEFAULT, unlike every other walker in the tree (CaptureWalker &c.,
// which silently ignore an unrecognised node). Here an unrecognised node could
// HIDE a discharge of the parameter, and a hidden discharge is a double-free —
// so `ok` is cleared on any node kind the scan does not enumerate, and the
// caller then keeps the §28.3 reject. Every `return` below is reached only
// after the node's children have been visited or the node has been proved
// child-free.
struct FrameNullableParamScan {
    const sema::SemaContext& ctx;
    const sema::Symbol* param;
    bool ok = true;

    // Is `e` a bare identifier naming the tracked parameter?
    bool isParamRef(const ast::Expr* e) const {
        auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
        if (!id) return false;
        return ctx.exprSymbol(*id) == param;
    }

    // Is `e` a CALL-SITE TRANSFER of the tracked parameter — the argument
    // expression `move p` at a callee `owned` parameter position?
    //
    // #973a / §A.4 (proposal 0090, v0.246): the transfer marker at an argument
    // position is `move x`, part of the argument EXPRESSION. The bare-`owned`
    // `ArgModifiers` alternative was DELETED from the grammar, so the old
    // `a.modifier == "owned" && isParamRef(a.value)` test is dead for every
    // spelled program — which is why the `conditional_owned_argument_admitted`
    // row fell back to the §28.3 "would be dropped here" reject on a program
    // Appendix A.4 admits. This is the MoveExpr spelling of the same form.
    //
    // The admission is sound because the nulling premise is discharged in
    // codegen: buildOrderedArgs' transferredOwnedArgSlots now unwraps the
    // MoveExpr to its operand identifier and records the FRAME capture slot via
    // nullStateMachineOwnedParamCapture, so the frame's teardown disposal skips
    // the transferred parameter on the path that adopts it and disposes it on
    // the path that does not — exactly once either way. // per §29.8 / §30.1
    bool isParamMoveTransfer(const ast::Expr* e) const {
        auto* u = dynamic_cast<const ast::UnaryExpr*>(e);
        if (!u || u->op != "move") return false;
        return isParamRef(u->operand.get());
    }

    // An argument at a transfer position: either the surviving `move p`
    // spelling or the legacy bare-`owned` modifier form (kept so the scan does
    // not lose an admission if the modifier is ever reintroduced).
    bool isTransferArg(const ast::CallArgument& a) const {
        return (a.modifier == "owned" && isParamRef(a.value.get())) ||
               isParamMoveTransfer(a.value.get());
    }

    // finally-body walker: deny ANY occurrence of the parameter (borrow or
    // discharge). The outer stmt()/expr() allow a bare identifier only in
    // specific safe positions (the marked-adoption RHS, `p.F` borrow read);
    // from the §29.8 / §30.1 viewpoint a finally-body occurrence is at best a
    // false-positive (a borrow read that the frame doesn't double-free) and
    // at worst a duplicate-discharge (a marked adoption the iterator's
    // re-driven finally chains would lower twice). Either way, conservatively
    // reject. // per §29.8 / §30.1
    void finallyStmt(const ast::Stmt* s) {
        if (!ok || !s) return;
        if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(s)) {
            if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(es->expr.get())) {
                if (ctx.exprSymbol(*id) == param) ok = false;
                return;
            }
            // Any expression-level occurrence of the parameter (member access,
            // call argument, etc.) inside finally: deny.
            finallyExpr(es->expr.get());
            return;
        }
        if (auto* ld = dynamic_cast<const ast::LocalDecl*>(s)) {
            if (ld->initializer) {
                if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(ld->initializer.get())) {
                    if (ctx.exprSymbol(*id) == param) ok = false;
                    return;
                }
                finallyExpr(ld->initializer.get());
            }
            return;
        }
        if (auto* ts = dynamic_cast<const ast::TryStmt*>(s)) {
            for (auto& b : ts->body) finallyStmt(b.get());
            for (auto& ca : ts->catches) {
                if (ca.body) finallyStmt(ca.body.get());
            }
            for (auto& b : ts->finallyBody) finallyStmt(b.get());
            return;
        }
        if (auto* is = dynamic_cast<const ast::IfStmt*>(s)) {
            for (auto& b : is->ifBranch.body) finallyStmt(b.get());
            for (auto& br : is->elifBranches)
                for (auto& b : br.body) finallyStmt(b.get());
            for (auto& b : is->elseBody) finallyStmt(b.get());
            return;
        }
        if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s)) {
            for (auto& b : ws->body) finallyStmt(b.get());
            return;
        }
        if (auto* fs = dynamic_cast<const ast::ForStmt*>(s)) {
            for (auto& b : fs->body) finallyStmt(b.get());
            return;
        }
        if (auto* d = dynamic_cast<const ast::DoEndBlock*>(s)) {
            for (auto& b : d->body) finallyStmt(b.get());
            return;
        }
        if (auto* r = dynamic_cast<const ast::ReturnStmt*>(s)) {
            finallyExpr(r->value.get());
            return;
        }
        if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(s)) {
            finallyExpr(as->target.get());
            finallyExpr(as->value.get());
            return;
        }
        if (auto* ds = dynamic_cast<const ast::DiscardStmt*>(s)) {
            finallyExpr(ds->value.get());
            return;
        }
        if (auto* ys = dynamic_cast<const ast::YieldStmt*>(s)) {
            finallyExpr(ys->value.get());
            return;
        }
        if (auto* es = dynamic_cast<const ast::ThrowStmt*>(s)) {
            finallyExpr(es->value.get());
            return;
        }
        if (auto* inc = dynamic_cast<const ast::IncrementStmt*>(s)) {
            finallyExpr(inc->target.get());
            return;
        }
        if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(s)) {
            finallyExpr(lc->value.get());
            return;
        }
        // Any other shape — deny conservatively.
        ok = false;
    }

    void finallyExpr(const ast::Expr* e) {
        if (!ok || !e) return;
        if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(e)) {
            if (ctx.exprSymbol(*id) == param) ok = false;
            return;
        }
        if (auto* m = dynamic_cast<const ast::MemberAccessExpr*>(e)) {
            finallyExpr(m->target.get()); return;
        }
        if (auto* m = dynamic_cast<const ast::NullCondMemberExpr*>(e)) {
            finallyExpr(m->target.get()); return;
        }
        if (auto* c = dynamic_cast<const ast::CallExpr*>(e)) {
            finallyExpr(c->callee.get());
            for (auto& a : c->args) finallyExpr(a.value.get());
            return;
        }
        if (auto* c = dynamic_cast<const ast::NullCondCallExpr*>(e)) {
            finallyExpr(c->callee.get());
            for (auto& a : c->args) finallyExpr(a.value.get());
            return;
        }
        if (auto* b = dynamic_cast<const ast::BinaryExpr*>(e)) {
            finallyExpr(b->left.get()); finallyExpr(b->right.get()); return;
        }
        if (auto* u = dynamic_cast<const ast::UnaryExpr*>(e)) {
            finallyExpr(u->operand.get()); return;
        }
        if (auto* p = dynamic_cast<const ast::PostfixBangExpr*>(e)) {
            finallyExpr(p->operand.get()); return;
        }
        if (auto* t = dynamic_cast<const ast::TypeTestExpr*>(e)) {
            finallyExpr(t->operand.get()); return;
        }
        if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(e)) {
            finallyExpr(c->condition.get()); finallyExpr(c->thenValue.get());
            finallyExpr(c->elseValue.get()); return;
        }
        if (auto* t = dynamic_cast<const ast::ThrowExpr*>(e)) {
            finallyExpr(t->operand.get()); return;
        }
        if (auto* r = dynamic_cast<const ast::RangeExpr*>(e)) {
            finallyExpr(r->lo.get()); finallyExpr(r->hi.get());
            finallyExpr(r->step.get()); return;
        }
        if (auto* n = dynamic_cast<const ast::NewExpr*>(e)) {
            for (auto& a : n->args) finallyExpr(a.value.get()); return;
        }
        if (auto* ix = dynamic_cast<const ast::IndexExpr*>(e)) {
            finallyExpr(ix->target.get());
            for (auto& a : ix->indices) finallyExpr(a.value.get());
            return;
        }
        if (auto* ise = dynamic_cast<const ast::InterpolatedStringExpr*>(e)) {
            for (auto& part : ise->parts) finallyExpr(part.expr.get());
            return;
        }
        // Any other shape — deny conservatively.
        ok = false;
    }

    void expr(const ast::Expr* e) {
        if (!ok || !e) return;
        if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(e)) {
            // A bare read reached here through a position the allowlist below
            // did not clear — treat it as a possible discharge.
            if (ctx.exprSymbol(*id) == param) ok = false;
            return;
        }
        if (auto* m = dynamic_cast<const ast::MemberAccessExpr*>(e)) {
            // (b) `p.F` / `p.M(...)` — a borrow read of the parameter's
            // storage. `p.Dispose()` IS a discharge (and now also nulls the
            // frame capture slot, #2310 / §29.8 / §30.1), so it IS admitted.
            if (isParamRef(m->target.get())) {
                if (m->member == "Dispose") return;  // form 1 — admitted
                return;  // borrow read of a field/property/method
            }
            expr(m->target.get());
            return;
        }
        if (auto* m = dynamic_cast<const ast::NullCondMemberExpr*>(e)) {
            // (c) `p?.Dispose()` — the §7.5 null-conditional Dispose form.
            // Same lowering family as form 1; admitted. // per §29.8 / §30.1
            if (isParamRef(m->target.get())) {
                if (m->member == "Dispose") return;  // form 1 — admitted
                return;
            }
            expr(m->target.get());
            return;
        }
        if (auto* c = dynamic_cast<const ast::CallExpr*>(e)) {
            expr(c->callee.get());
            // An ARGUMENT position is a possible transfer (`M(owned p)`, or a
            // callee `owned` parameter). #2310: the call-site lowering
            // (`buildOrderedArgs` / the owning-collection transfer paths) now
            // nulls the frame capture slot BESIDE the alloca, so an
            // `M(owned p)` or owning-collection `Add(owned p)` transfer IS
            // admitted. Borrow-position arguments still fall through to
            // expr() below, which rejects a bare `p` there (a borrow is fine
            // but isn't a discharge — so it doesn't move ownership and the
            // scan has nothing to admit).
            for (auto& a : c->args) {
                if (isTransferArg(a)) {
                    // form 3 / form 5 — a call-site ownership transfer of the
                    // parameter: the surviving `move p` spelling (§A.4,
                    // proposal 0090, v0.246) or the legacy bare-`owned`
                    // modifier. User-method call, owning-collection
                    // Add/Insert/Set.
                    continue;
                }
                if (!a.modifier.empty()) {
                    expr(a.value.get());  // other modifiers (`out`, `ref`,
                                          // `scoped`, …) — generic walk
                    continue;
                }
                // Bare positional argument — check whether the callee parameter
                // is itself declared `owned` (the implicit-transfer case for a
                // bare `p` passed to `M(p: owned T)`). Reaching into the call
                // site's parameter list would require plumbing through the
                // enclosing call, which the scan does not have at expr() level;
                // the lower-level helper handles the frame-null, but a bare `p`
                // here would otherwise slip through as a borrow read. Deny.
                expr(a.value.get());
            }
            return;
        }
        if (auto* c = dynamic_cast<const ast::NullCondCallExpr*>(e)) {
            expr(c->callee.get());
            // Same argument-position rule as CallExpr above (#2310 / #973a:
            // a call-site transfer is admitted).
            for (auto& a : c->args) {
                if (isTransferArg(a)) continue;
                if (!a.modifier.empty()) { expr(a.value.get()); continue; }
                expr(a.value.get());
            }
            return;
        }
        if (auto* ix = dynamic_cast<const ast::IndexExpr*>(e)) {
            expr(ix->target.get());
            for (auto& a : ix->indices) expr(a.value.get());
            return;
        }
        if (auto* b = dynamic_cast<const ast::BinaryExpr*>(e)) {
            expr(b->left.get()); expr(b->right.get()); return;
        }
        if (auto* u = dynamic_cast<const ast::UnaryExpr*>(e)) {
            expr(u->operand.get()); return;
        }
        if (auto* p = dynamic_cast<const ast::PostfixBangExpr*>(e)) {
            expr(p->operand.get()); return;
        }
        if (auto* t = dynamic_cast<const ast::TypeTestExpr*>(e)) {
            expr(t->operand.get()); return;
        }
        if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(e)) {
            expr(c->condition.get()); expr(c->thenValue.get());
            expr(c->elseValue.get()); return;
        }
        if (auto* t = dynamic_cast<const ast::ThrowExpr*>(e)) {
            expr(t->operand.get()); return;
        }
        if (auto* r = dynamic_cast<const ast::RangeExpr*>(e)) {
            expr(r->lo.get()); expr(r->hi.get()); expr(r->step.get()); return;
        }
        if (auto* n = dynamic_cast<const ast::NewExpr*>(e)) {
            // #2310 / #973a / §29.8 / §30.1 (form 6): `new Ctor(move p)` —
            // same argument-position rule as CallExpr above.
            for (auto& a : n->args) {
                if (isTransferArg(a)) continue;
                if (!a.modifier.empty()) { expr(a.value.get()); continue; }
                expr(a.value.get());
            }
            return;
        }
        if (auto* is = dynamic_cast<const ast::InterpolatedStringExpr*>(e)) {
            for (auto& part : is->parts) expr(part.expr.get());
            return;
        }
        if (dynamic_cast<const ast::IntLiteralExpr*>(e) ||
            dynamic_cast<const ast::FloatLiteralExpr*>(e) ||
            dynamic_cast<const ast::StringLiteralExpr*>(e) ||
            dynamic_cast<const ast::CharLiteralExpr*>(e) ||
            dynamic_cast<const ast::BoolLiteralExpr*>(e) ||
            dynamic_cast<const ast::NullLiteralExpr*>(e))
            return;  // child-free leaves
        // Anything else (lambdas, `case`/`when` expressions, binding atoms,
        // marked transfers, collection literals, `with`, …) may hide a
        // discharge in a position this scan does not model.
        ok = false;
    }

    void stmt(const ast::Stmt* s) {
        if (!ok || !s) return;
        if (auto* ld = dynamic_cast<const ast::LocalDecl*>(s)) {
            // (a) the MARKED adoption `var y := owned p;` / `using var y :=
            // owned p;` — the admitted discharge form. Its lowering nulls the
            // frame capture slot beside the caller's alloca.
            if (ld->initializerHasOwnedMarker &&
                isParamRef(ld->initializer.get()))
                return;
            expr(ld->initializer.get());
            return;
        }
        if (auto* lc = dynamic_cast<const ast::LocalConstDecl*>(s)) {
            expr(lc->value.get()); return;
        }
        if (auto* r = dynamic_cast<const ast::ReturnStmt*>(s)) {
            expr(r->value.get()); return;
        }
        if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(s)) {
            expr(es->expr.get()); return;
        }
        if (auto* ts = dynamic_cast<const ast::ThrowStmt*>(s)) {
            expr(ts->value.get()); return;
        }
        if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(s)) {
            // #2310 / §29.8 / §30.1 (form 4): `y := owned p` — the
            // assignment-position `owned` marker. The assignment-statement
            // lowering (LlvmBackend_Stmts.cpp ~L744) already nulls the alloca,
            // and `nullTransferredOwnedLocalSlot` (called from there) now also
            // nulls the frame capture slot. Admitted.
            if (as->valueHasOwnedMarker && isParamRef(as->value.get())) {
                // Target still walked: a `y := owned p` whose target is the
                // parameter itself (a self-assignment `p := owned p`) is
                // rejected by sema upstream; this admission only fires for a
                // target distinct from the parameter.
                return;
            }
            expr(as->target.get()); expr(as->value.get()); return;
        }
        if (auto* inc = dynamic_cast<const ast::IncrementStmt*>(s)) {
            expr(inc->target.get()); return;
        }
        if (auto* ds = dynamic_cast<const ast::DiscardStmt*>(s)) {
            // #2310 / §29.8 / §30.1 (form 2): `_ := p` — the §17.13 consuming
            // discard. Lowering now nulls the frame capture slot beside the
            // alloca (#973a residual). Admitted.
            return;
        }
        if (auto* ys = dynamic_cast<const ast::YieldStmt*>(s)) {
            expr(ys->value.get()); return;   // `yield return p` → reject
        }
        if (auto* is = dynamic_cast<const ast::IfStmt*>(s)) {
            expr(is->ifBranch.condition.get());
            for (auto& b : is->ifBranch.body) stmt(b.get());
            for (auto& br : is->elifBranches) {
                expr(br.condition.get());
                for (auto& b : br.body) stmt(b.get());
            }
            for (auto& b : is->elseBody) stmt(b.get());
            return;
        }
        if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s)) {
            expr(ws->condition.get());
            for (auto& b : ws->body) stmt(b.get());
            return;
        }
        if (auto* fs = dynamic_cast<const ast::ForStmt*>(s)) {
            expr(fs->iterable.get()); expr(fs->withExpr.get());
            for (auto& b : fs->body) stmt(b.get());
            return;
        }
        if (auto* d = dynamic_cast<const ast::DoEndBlock*>(s)) {
            for (auto& b : d->body) stmt(b.get());
            return;
        }
        if (dynamic_cast<const ast::BreakStmt*>(s) ||
            dynamic_cast<const ast::ContinueStmt*>(s))
            return;  // child-free
        if (auto* ts = dynamic_cast<const ast::TryStmt*>(s)) {
            // #2310 / §29.8 / §30.1 (#973a residual): descend into the try body
            // and each catch arm normally — a discharge in either is admitted (the
            // matching lowering sites null the frame slot beside the alloca).
            // Deny only an occurrence inside the finally body: a marked adoption
            // spelled in a `finally` is lowered TWICE — once on the body's own path
            // and once more when the iterator's Dispose re-runs the pending
            // finally chains for a suspended state — and reasoning about which of
            // those two runs owns the value is a separate piece of work. The
            // catch arm `when` guard is descended into as an expr; the arm body
            // is descended into as a stmt (exactly the same walk the IfStmt branch
            // above uses for its condition / body).
            for (auto& b : ts->body) stmt(b.get());
            for (auto& ca : ts->catches) {
                expr(ca.guard.get());
                if (ca.body) stmt(ca.body.get());
            }
            if (!ts->hasFinally) return;
            // finally body: only an occurrence of the parameter as a discharge is
            // a problem; a borrow read is fine. Match the same sentinel the
            // existing deny rules use (treat any occurrence of the parameter as a
            // possible discharge, so the rest of the scan continues to flag
            // it).
            for (auto& b : ts->finallyBody) {
                finallyStmt(b.get());
                if (!ok) return;
            }
            return;
        }
        // A `case` / anything else. `case` arms and binding atoms are denied
        // for the deny-what-is-not-modelled reason (each is a false reject of a
        // possibly valid program, never a miscompile). // per §29.8 / §30.1
        ok = false;
    }
};

}  // namespace

bool stateMachineOwnedParamIsFrameNullable(
    const sema::SemaContext& ctx, const sema::Symbol* param,
    const std::vector<std::unique_ptr<ast::Stmt>>& body) {
    if (!param) return false;
    FrameNullableParamScan scan{ctx, param};
    for (const auto& s : body) {
        scan.stmt(s.get());
        if (!scan.ok) return false;
    }
    return scan.ok;
}

// fix #8137 (§30.3 / §28.3 / §30.5, v0.355) — see the header declaration.
// The `Result` read of a Pattern B `OwningTask<T>` TRANSFERS ownership of the
// task's result to the reader, so the reader owns the heap object and must
// dispose it exactly once.
//
// The receiver gate is the `OwningTask` HEAD (§30.3's Pattern B container), read
// the same way the rest of the compiler reads a builtin head: a Named TypeRef
// with NO declaration (a USER class named `OwningTask` has a declaration and
// does not qualify) whose syntactic head is "OwningTask". The NULLABLE
// receiver is admitted: `o?.Result` over an `OwningTask<Cell>?` performs the
// very access `o.Result` performs (§7.5) and yields the NULLABLE of the member
// type — the transfer included.
//
// The class/interface gate is on the READ'S result type, so it is exactly the
// question codegen's dynamic scope-end disposal asks.
bool isOwningTaskResultRead(const ast::Expr* e,
                             const sema::SemaContext& ctx) {
    if (!e) return false;
    const ast::Expr* recv = nullptr;
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e)) {
        if (ma->member != "Result" || !ma->target) return false;
        recv = ma->target.get();
    } else if (auto* nm = dynamic_cast<const ast::NullCondMemberExpr*>(e)) {
        if (nm->member != "Result" || !nm->target) return false;
        recv = nm->target.get();
    } else {
        return false;
    }
    const sema::TypeRef* rt = ctx.exprType(*recv);
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || rt->declaration)
        return false;
    if (!rt->astNode || !rt->astNode->name || rt->astNode->name->parts.empty())
        return false;
    return rt->headName() == "OwningTask";
}

bool owningTaskResultReadOwnsClassResult(
    const ast::Expr* e, const sema::SemaContext& ctx,
    const TypeParamResolver& resolveParam) {
    if (!isOwningTaskResultRead(e, ctx)) return false;
    const sema::TypeRef* resTy = ctx.exprType(*e);
    if (!resTy) return false;
    if (resolveParam) resTy = resolveParam(resTy);
    // A built-in value type's symbol has kind `Class` too; its read copies.
    if (!resTy || resTy->kind != sema::TypeRef::Kind::Named ||
        !resTy->declaration || resTy->declaration->isValueBuiltin)
        return false;
    return resTy->declaration->kind == ast::TypeDeclKind::Class ||
           resTy->declaration->kind == ast::TypeDeclKind::Interface;
}

// fix-forward #8137 (§28.7 / §28.3 / §30.3, v0.355) — the CLASSIFICATION form,
// see the header. No resolver: this is the ownership pass's view of the read,
// and every codegen gate that classifies on its own calls THIS form, so the
// classification and the disposal emitted for it cannot drift.
// // per §28.3, §28.7, v0.355, #8137
bool owningTaskResultReadClassifiesOwned(const ast::Expr* e,
                                         const sema::SemaContext& ctx) {
    return owningTaskResultReadOwnsClassResult(e, ctx, TypeParamResolver{});
}

// fix #10123 (stdlib §4.9, §28.5, v0.363) — see the header declaration.
//
// The §4.9 `DrainedEntry<K, V>` is a stdlib CLASS with an OWNED `Value`
// field, but it is LOWERED as the by-value `{K, V}` struct, so it has no
// user TypeDecl. The declaration-shaped class tests (the ownership pass's
// `move` arm, codegen's owned-parameter / owned-field / owning-element
// arms) therefore never see it — and the entry's owned `V` leaks.
//
// The written-vs-synthetic carve-out: a USER class named `DrainedEntry` keeps
// its declaration and is excluded (the same carve-out every other
// DrainedEntry site makes).
//
// fix-forward #10123 (§7.2 / stdlib §4.9, v0.363): the NULLABLE spelling
// (`DrainedEntry<K, V>?`) is NOT this predicate's subject either. The
// predicate's consumers all read the entry's BY-VALUE `{K, V}` layout — the
// two fields the discharge protocol GEPs into — and the nullable spelling is
// §7.2's optional VALUE type, whose lowering is the TAGGED carrier (not the
// bare `{K, V}`), so the protocol's field[1] load reads the carrier's tag /
// the NEXT slot's payload as the entry's owned `V` pointer and dereferences
// it. MEASURED on the #10123 fix's own tree: `OwningArray<DrainedEntry<string,
// R>?>` compiled and ran on the base (leaking) and CRASHED under ASan with
// `heap-buffer-overflow` on the fix — the fix's own element walk striding 16
// bytes over 8-byte slots.
//
// The exclusion is the SAME carve-out `Emitter::isDictEntryRecordTy` makes for
// the nullable `DictionaryEntry` ("the nullable form's LLVM layout is the
// tagged `{i8 hasValue; {K, V}}` struct, NOT the bare `{K, V}` this
// predicate's components describe"). Excluding it here restores the BASE's
// behaviour for every nullable spelling of the entry — a leak, never a wild
// pointer — and leaves the four non-nullable shapes of #10123 fixed.
// per §4.9, §7.2, v0.363
bool isDrainedEntryClassType(const sema::TypeRef* t) {
    if (!t || t->kind != sema::TypeRef::Kind::Named) return false;
    if (t->declaration) return false;
    if (t->headName() != "DrainedEntry") return false;
    if (t->genericArgs.size() < 2) return false;
    // The NULLABLE spelling — §7.2's optional value type, whose layout is
    // NOT the by-value `{K, V}` struct this predicate's consumers read.
    if (t->nullable) return false;
    return true;
}

namespace {

// Does this expression, which is no join, lend its object? The producers are
// `producesFreshOwnedValue`'s to name: `new`, `move`, a call or an operator
// that announces `owned` (by its declaration, its function type or the stdlib
// table). What follows them is special to a source. The answer before this
// function was "a producer" for all that named no local, parameter, field or
// property, and it stays that for a form with no line here: only what is
// KNOWN to lend says yes.
bool sourceLeafLends(const ast::Expr* e, const sema::SemaContext& ctx,
                     const TypeParamResolver& resolveParam) {
    if (producesFreshOwnedValue(*e, ctx)) return false;
    // A member read lends what its place holds, a declared member and a
    // built-in one (`node.Value`, an entry's `Value`, `en.Current`, the
    // `Result` of a `Task<T>`). One hands its object over: the `Result` of an
    // `OwningTask<T>` (§30.3), a producer above where `T` is a class as
    // written; at an instantiation the resolver says what `T` is.
    if (dynamic_cast<const ast::MemberAccessExpr*>(e) ||
        dynamic_cast<const ast::NullCondMemberExpr*>(e))
        return !owningTaskResultReadOwnsClassResult(e, ctx, resolveParam);
    if (dynamic_cast<const ast::IdentifierExpr*>(e)) {
        const sema::Symbol* sym = ctx.exprSymbol(*e);
        if (dynamic_cast<const sema::LocalSymbol*>(sym) ||
            dynamic_cast<const sema::ParameterSymbol*>(sym) ||
            dynamic_cast<const sema::FieldSymbol*>(sym) ||
            dynamic_cast<const sema::PropertySymbol*>(sym))
            return true;
    }
    // An element of a collection (`coll[i]`) is lent by the collection.
    if (dynamic_cast<const ast::IndexExpr*>(e)) return true;
    // `await` of a `Task<T>` lends the result that the task keeps.
    if (auto* ue = dynamic_cast<const ast::UnaryExpr*>(e);
        ue && ue->op == "await" && ue->operand) {
        const sema::TypeRef* taskTy = ctx.exprType(*ue->operand);
        if (taskTy && taskTy->headName() == "Task") return true;
    }
    // A call that is no producer announces no `owned` (§36.5 rows 4 and 5):
    // a declared method, a function value (`f(x)`, `f?(x)`), and a built-in
    // member (`recv.M(..)`, `recv?.M(..)`: the stdlib table has no `owned`
    // for it). They lend.
    const ast::Expr* callee = nullptr;
    if (auto* call = dynamic_cast<const ast::CallExpr*>(e))
        callee = call->callee.get();
    else if (auto* ncall = dynamic_cast<const ast::NullCondCallExpr*>(e))
        callee = ncall->callee.get();
    if (callee) {
        if (dynamic_cast<const sema::MethodSymbol*>(ctx.exprSymbol(*callee)))
            return true;
        const sema::TypeRef* calleeTy = ctx.exprType(*callee);
        // Not so a function value whose inferred return slot sema could not
        // decide (`TypeRef::inferredReturnNotDecided`, #11323).
        if (calleeTy && calleeTy->kind == sema::TypeRef::Kind::Function)
            return !calleeTy->returnSlotNotDecided();
        if (dynamic_cast<const ast::MemberAccessExpr*>(callee) ||
            dynamic_cast<const ast::NullCondMemberExpr*>(callee))
            return true;
    }
    // No line: not decided here, and as before.
    return false;
}

}  // namespace

// See the header. An arm that gives no value (`null`, `throw`) says nothing
// (K7.5).
void forEachValueLeaf(const ast::Expr* e, const sema::SemaContext& ctx,
                      const std::function<void(const ast::Expr&)>& fn) {
    for (;;) {
        if (auto* bang = dynamic_cast<const ast::PostfixBangExpr*>(e))
            e = bang->operand.get();
        else if (auto* as = dynamic_cast<const ast::TypeTestExpr*>(e);
                 as && as->op == "as")
            e = as->operand.get();
        else if (auto* atom = dynamic_cast<const ast::BindExpr*>(e))
            e = atom->body.get();
        else
            break;
    }
    if (!e || dynamic_cast<const ast::NullLiteralExpr*>(e) ||
        dynamic_cast<const ast::ThrowExpr*>(e))
        return;
    if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(e)) {
        forEachValueLeaf(c->thenValue.get(), ctx, fn);
        forEachValueLeaf(c->elseValue.get(), ctx, fn);
        return;
    }
    if (auto* ce = dynamic_cast<const ast::CaseExpr*>(e)) {
        for (const ast::CaseArm& arm : ce->arms)
            if (arm.bodyKind == ast::CaseArmBodyKind::Expression)
                forEachValueLeaf(arm.exprBody.get(), ctx, fn);
        return;
    }
    if (auto* be = dynamic_cast<const ast::BinaryExpr*>(e);
        be && be->op == "??") {
        auto* op = dynamic_cast<sema::MethodSymbol*>(ctx.exprSymbol(*be));
        if (!op || !op->isOperator) {
            forEachValueLeaf(be->left.get(), ctx, fn);
            forEachValueLeaf(be->right.get(), ctx, fn);
            return;
        }
    }
    fn(*e);
}

bool everyValueLeaf(const ast::Expr* e, const sema::SemaContext& ctx,
                    const std::function<bool(const ast::Expr&)>& holds) {
    bool any = false;
    bool every = true;
    forEachValueLeaf(e, ctx, [&](const ast::Expr& leaf) {
        any = true;
        every = every && holds(leaf);
    });
    return any && every;
}

// See the header. Sema refuses a join of an owned arm with a borrowed one, so
// one arm that lends decides.
bool sourceExprProducesItsObject(const ast::Expr* e,
                                 const sema::SemaContext& ctx,
                                 const TypeParamResolver& resolveParam) {
    bool lends = false;
    forEachValueLeaf(e, ctx, [&](const ast::Expr& leaf) {
        if (sourceLeafLends(&leaf, ctx, resolveParam)) lends = true;
    });
    return !lends;
}

}  // namespace bezel::common
