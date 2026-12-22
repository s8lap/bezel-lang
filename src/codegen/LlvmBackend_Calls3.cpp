#include "codegen/LlvmBackend_impl.hpp"
#include "codegen/RefCounting.hpp"
#include "codegen/TypeIdentity.hpp"
#include "codegen/TypeInstantiator.hpp"
#include "codegen/WitnessResolver.hpp"
#include "codegen/LlvmBackend_CompareTo.hpp"  // fix #9444 / #9976: the ONE `CompareTo`
                                    // overload lookup — "the overload whose parameter IS
                                    // the declaring type" (§14.2 rule 2 / §22.6)
#include "codegen/LlvmBackend_CompareToOverload.hpp"  // fix #9974: bezel::codegen::classCompareToOverload
                                                        // — the CLASS element's self-typed `CompareTo`
#include "sema/Sendability.hpp"  // #5305: isAggregateChannelElement — §30.14 aggregate channel element
#include "sema/BuiltinValueTypes.hpp"  // isStdlibGuidType — §2.6's built-in Guid
#include "sema/EnumerableElem.hpp"  // fix #9491: sema::userEnumerableElemType — the ONE
                                    // "user type implements IEnumerable<T>" recognizer
#include "common/OwnershipFacts.hpp"  // §30.11: isFreshOwnedClassProducer — the false-path operand gate
#include "common/AwaitScan.hpp"  // forEachSyncSubExpr — F5 #4694 stored-GroupBy use walk

namespace bezel::codegen {
// ===========================================================================
// stdlib §5: deferred (lazy) LINQ operators.
//
// LINQ operators do no work until enumerated. Each operator lowers to a call
// into the runtime lazy-enumerator family (bz_lazy_*). Closures (predicates,
// selectors, key functions) are bridged to the type-erased runtime via small
// trampoline functions emitted here.
// ===========================================================================

// The byte size of an element of LLVM type `ty` as stored in a type-erased
// array slot (mirrors collectionElemSize's element-size choices).
// per §9 (bug D): pass the DataLayout so that a record StructType returns its
// actual allocation size instead of the hardcoded 8.
// fix #6273 (§15.1.2, v0.338): the ArrayType arm is the same defect in the
// lazy (LINQ) element-size ladder — an `[N]T` inline-array element lowers to
// `[N x T]`, which matched no scalar case and no StructType, so it took the
// `return 8` fall-through and every lazy pipeline over `Array<[N]T>` mixed an
// 8-byte stride with a 12/16-byte element. See `collectionElemSize`'s comment
// for the measurement and the boundary.
static int64_t lazyElemSize(llvm::Type* ty, const llvm::DataLayout& dl) {
    if (!ty) return 8;
    if (ty->isIntegerTy(32) || ty->isFloatTy()) return 4;
    if (ty->isIntegerTy(1) || ty->isIntegerTy(8)) return 1;
    if (ty->isIntegerTy(16)) return 2;
    if (ty->isStructTy() || ty->isArrayTy())
        return (int64_t)dl.getTypeAllocSize(ty);
    return 8;  // i64 / double / pointer (string, class)
}

// fix #7160 (§27.6 / stdlib §5, v0.343): the RESULT type of a §5 callback
// argument — a projection selector, a predicate, a key function, a combiner.
//
// A lambda carries a Function TypeRef whose `funcReturn` is its result type,
// and so does the QUALIFIED method-reference spelling (`C.M` / `obj.M`):
// sema types that one in `resolveMemberAccess`. The BARE spelling (`M`) — the
// one §27.6 forms as "a reference to a method" — carries NO Function TypeRef
// at all: sema's call-resolution slice leaves the expression untyped, and
// fix #4897 (v0.307) synthesized the missing type only inside
// `checkAssignable`, so it never reached the expression.
//
// The consequence was a MIS-SIZED type-erased slot. §5's `Select<U>(selector:
// (T) -> U)` sizes the lazy element slot from the selector's RESULT type; with
// no type to read, the lowering fell back to `i32`, so a `string` projection
// got a 4-byte slot (`bz_lazy_new`'s `e->cur = malloc(esz)`) while the
// consumer read the element as an 8-byte pointer — an out-of-bounds READ of
// size 8 (ASan: heap-buffer-overflow), and the trampoline called the closure
// with an `i32` result type, truncating the returned pointer.
//
// Recover the result type from the METHOD the reference names. §27.6's
// target-typed overload selection may have chosen an overload other than the
// one `exprSymbol` bound (fix #5019); the selection's choice wins when it
// published one.
sema::TypeRef* linqSelectorResultType(sema::SemaContext& ctx,
                                      const ast::Expr* arg) {
    if (!arg) return nullptr;
    if (sema::TypeRef* t = ctx.exprType(*arg))
        if (t->kind == sema::TypeRef::Kind::Function && t->funcReturn)
            return t->funcReturn;
    sema::MethodSymbol* ms =
        dynamic_cast<sema::MethodSymbol*>(ctx.exprSymbol(*arg));
    if (!ms) return nullptr;
    if (sema::MethodSymbol* chosen = ctx.methodRefSelectedOverload(*arg))
        ms = chosen;
    // The declared result: §2.5's BOTH-SOURCES accessor — the AST return type
    // for a method of this module, the loader's side table for an imported one
    // (`sema::methodReturnResolvedType`, #4988's consolidation; reading
    // `ms->decl` here would be a class-3 AST-gated read — #3152).
    return sema::methodReturnResolvedType(*ms, ctx);
}

bool Emitter::isLazyEnumerableType(const sema::TypeRef* rt) {
    // The lazy LINQ sentinel: a Named TypeRef with no declaration and no
    // astNode, carrying the element type as genericArgs[0]. Produced only by
    // the LINQ-operator typing in ExprTypecheck_Calls.cpp.
    //
    // §2.5 / §29.3 (issue #495): a TypeRef reconstructed from module metadata
    // for a builtin interface (IEnumerable<T>, IAsyncEnumerable<T>, etc.) has
    // the SAME shape — Named, no declaration, no astNode — but carries the
    // type name in importedName (set by ModuleLoader).  Exclude those from the
    // lazy-LINQ path so they fall through to lowerIEnumerableBuiltinFor /
    // lowerIAsyncEnumerableFor, which use the correct vtable protocol (Current
    // returns the element value directly, not a pointer to it).
    return rt && rt->kind == sema::TypeRef::Kind::Named && !rt->declaration &&
           !rt->astNode && !rt->genericArgs.empty() && rt->importedName.empty();
}

// fix #10158 (§28.9 / §28.14 / stdlib §5, v0.361): is argument `ai` of `call`
// the CALLBACK of a LAZY LINQ operator — one whose returned QUERY VALUE
// retains the callback until enumeration?
//
// stdlib §5 (*Callback retention*): "A predicate/selector/key/combiner passed
// to a **lazy** operator that takes one — `Where`, `Select`, `SelectMany`,
// `TakeWhile`, `SkipWhile`, `OrderBy`, `OrderByDescending`, `ThenBy`,
// `ThenByDescending`, `GroupBy`, `Zip` — is **retained by the returned query
// value until enumeration**, not just for the duration of the call." That is
// the normative instance of §28.14's *Call-bounded × deferred activation*
// frame-residence rule (a lazy query operator's query value is a
// deferred-activation frame). So the query value holds a REFERENCE OF ITS OWN
// on the callback, and the callback's SOURCE (a bound local) keeps its own
// reference and gives it back at its scope end.
//
// THE LIST IS THE LAZY LOWERING'S OWN LIST: the eleven names below are
// exactly the operators whose callback the lazy lowering hands to a node
// (`bz_lazy_where` / `bz_lazy_select` / `bz_lazy_orderby_key` /
// `bz_lazy_takewhile` / `bz_lazy_skipwhile` / `bz_lazy_selectmany` /
// `bz_lazy_zip` / `bz_lazy_thenby_key` / `bz_lazy_groupby`).
//
// `GroupBy` is in the list, but its node is built by a DIFFERENT path
// (`lowerGroupByMaterialize`, which threads the closure through
// `bz_lazy_groupby`'s own `own_closure` argument). So for `GroupBy` the two
// halves of this fix are asked at two different places: the escape walk asks
// THIS predicate (the callback position is a reference-taking site), and the
// lowering asks the node's own path — which knows whether the node is the
// DEFERRED one (the node outlives the call: it takes a reference of its own)
// or the EAGER one (the materialization runs inside the call: the local's
// scope-end release is the only discharge). Both halves agree on the same
// question — "does the node outlive the call?" — so the reference counts
// balance.
//
// The RESULT TYPE is the discriminator: the §5 operator typing gives every
// lazy operator a lazy-enumerable sentinel result (`makeLazyEnumerable`), so a
// USER class that declares its own `Select` / `Where` member — whose result
// is the user's own type — is excluded. That is the conservative direction
// (the position stays an escape: a leak, never an early release).
bool Emitter::isLazyLinqCallbackArg(const ast::CallExpr& call,
                                    std::size_t ai) const {
    if (!call.callee) return false;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return false;
    const std::string_view m = ma->member;
    // The callback's argument index: `Zip`'s COMBINER is the second
    // argument; every other operator's callback is the first.
    std::size_t cbIndex = 0;
    if (m == "Zip") {
        cbIndex = 1;
    } else if (m == "Where" || m == "Select" || m == "SelectMany" ||
               m == "TakeWhile" || m == "SkipWhile" || m == "OrderBy" ||
               m == "OrderByDescending" || m == "ThenBy" ||
               m == "ThenByDescending" || m == "GroupBy") {
        cbIndex = 0;
    } else {
        return false;
    }
    if (ai != cbIndex) return false;
    return isLazyEnumerableType(ctx_.exprType(call));
}

// issue #995 / stdlib §5 / §29: a VTABLE-BACKED `IEnumerable<T>` receiver — an
// interface-typed local/param/field (`var e: IEnumerable<int> := …`) or a
// yield-method result bound to such a type. Unlike the lazy-LINQ sentinel
// (isLazyEnumerableType: declaration-less, NO astNode, NO importedName), this
// type carries the interface name in an astNode (local annotation) or in
// importedName (cross-module). Its runtime value is the iterator-vtable object
// ([0]=td,[1]=Dispose,[2]=MoveNext,[3]=Current,[4]=GetEnumerator — §29.11),
// NOT a bz_lazy_t* or a bz_array_t*. LINQ terminals/operators and the lazy
// for-in were built only for the lazy sentinel, so such a receiver silently
// fell through to a wrong path and returned garbage (the #995 miscompile).
// Recognise it here so lowerToLazyEnumerator can materialize it into a concrete
// Array<T> (driving the vtable protocol once) and the rest of the lazy
// machinery composes uniformly. EXCLUDES the array/llist/dict/set/range/lazy
// cases (those carry a declaration or take a dedicated wrap path) and the
// richer list interfaces (IReadOnlyList/IList — array-backed, indexer-bearing,
// NOT vtable objects) and the polymorphic collection interfaces
// (IReadOnlyCollection/ICollection/IOwningCollection — diagnosed, #853).
bool Emitter::isVtableBackedIEnumerableType(const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named || rt->declaration)
        return false;
    if (rt->genericArgs.empty() || !rt->genericArgs[0]) return false;
    // Must carry a name source other than the lazy sentinel's empty shape.
    std::string_view n = builtinTypeName(rt);
    if (n.empty()) return false;
    // Only the pure iteration interfaces the for-in builtin path drives through
    // the iterator vtable (slot-1 Dispose, slot-4 GetEnumerator). These are
    // implemented uniformly by the yield-iterator / array-wrapper / user-class
    // -wrapper producers (§29.11), so the vtable read is always in-bounds.
    // fix #3419 (§29.2, v0.283): read the shared head classifier.
    return common::isSyncIterFormatEnumerableHead(n);
}

// stdlib §5 (#755): the ELEMENT TypeRef of an `IGrouping<TKey, T>` receiver —
// genericArgs[1]. `IGrouping<TKey, T> : IEnumerable<T>` (stdlib §5's
// `IGrouping<TKey, T>`),
// so the §5 LINQ surface resolves on it by inheritance; but unlike every other
// enumerable receiver the compiler recognises, its ELEMENT type is the SECOND
// generic argument (the first is the key). Every consumer that reads
// `recvTy->genericArgs[0]` for an element type would therefore read TKey.
//
// IGrouping is a compiler-known builtin (common/BuiltinRegistry.cpp) with no
// user declaration; its TypeRef reaches codegen in three shapes — a
// declaration-less astNode (inferred/annotated local), a builtin TypeSymbol
// whose `decl` is null, or an `importedName` set by ModuleLoader — matching
// the recognizers already used at the GroupBy sites in LlvmBackend_Calls.cpp
// and LlvmBackend_ElementPolicy.cpp.
const sema::TypeRef* Emitter::iGroupingElemTypeRef(const sema::TypeRef* rt) {
    if (!rt || rt->kind != sema::TypeRef::Kind::Named) return nullptr;
    std::string_view hn;
    if (rt->declaration) {
        if (rt->declaration->decl) return nullptr;  // a real user type
        hn = rt->declaration->name;
    } else if (rt->astNode && rt->astNode->name &&
               !rt->astNode->name->parts.empty()) {
        hn = rt->headName();
    } else if (!rt->importedName.empty()) {
        hn = rt->importedName;
    } else {
        return nullptr;
    }
    if (hn != "IGrouping") return nullptr;
    if (rt->genericArgs.size() < 2 || !rt->genericArgs[1]) return nullptr;
    return rt->genericArgs[1];
}

// stdlib §5 (#755) / §4.4: a synthesized `Array<T>` TypeRef over `elem`. An
// `IGrouping<TKey, T>`'s members live in a concrete `bz_array_t*` the grouping
// owns; restating the receiver TYPE as that element array lets the whole
// array-receiver lowering — every §5 terminal together with its spec-mandated
// faults (`Single()` → InvalidOperationException unless exactly one,
// `ElementAt(i)` → IndexOutOfRangeException, `First`/`Last` → empty fault) —
// apply verbatim, instead of a hand-rolled per-name duplicate that reproduced
// none of them (#2265). Construction mirrors builtinByteArrayTypeRef.
sema::TypeRef* Emitter::elementArrayTypeRef(const sema::TypeRef* elem) {
    static const ast::Type* kArrayAstNode = []() -> ast::Type* {
        auto* qn = new ast::QualifiedName;
        qn->parts.push_back("Array");
        auto* t = new ast::Type;
        t->kind = ast::TypeKind::Named;
        t->name.reset(qn);
        return t;
    }();
    auto* tr = ctx_.makeTypeRef();
    tr->kind = sema::TypeRef::Kind::Named;
    tr->declaration = nullptr;
    tr->astNode = kArrayAstNode;
    tr->genericArgs.push_back(const_cast<sema::TypeRef*>(elem));
    return tr;
}

// issue #343 / §8.3: trampoline matching the runtime's generic-dict hash fn
// pointer `uint64_t(const void* key)`. The runtime stores raw record bytes; we
// reinterpret the byte pointer as a record-struct pointer, load the value, and
// run the synthesized GetHashCode (emitRecordHashCode, §9.1/§9.2). The i32 hash
// is zero-extended to i64 (the runtime keeps the low 32 bits for bucketing).
// #5997 / §3.6 (v0.338): see the declaration in LlvmBackend_impl.hpp.
bool Emitter::userValueEqualityPair(const sema::TypeSymbol* ts,
                                    llvm::Function*& eqFn,
                                    llvm::Function*& hashFn) {
    eqFn = nullptr;
    hashFn = nullptr;
    if (!ts) return false;
    sema::MethodSymbol* eqMs = nullptr;
    sema::MethodSymbol* hashMs = nullptr;
    bool eqPlain = false;
    for (sema::Symbol* sym : ts->members) {
        auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
        if (!ms || ms->isOperator || symbol_queries::isStaticMethod(ms)) continue;
        if (ms->name == "Equals" && ms->params.size() == 1) {
            // Only the own-type form `Equals(other: T)` is the §3.6 pair; an
            // `Equals(other: int)` (IEquatable<int>-style) is not.
            auto* ps = dynamic_cast<sema::ParameterSymbol*>(ms->params[0]);
            const sema::TypeRef* pt =
                !ps ? nullptr
                    : (ps->declType ? ctx_.resolvedType(*ps->declType)
                                    : ps->resolvedDeclType);
            if (pt && pt->kind == sema::TypeRef::Kind::Named && !pt->nullable &&
                pt->declaration == ts) {
                // fix #6263 (§9.2, v0.338): the own-typed `Equals(other: T)` is
                // "the one member that fills the kind's `Object` slot"; a
                // mode-only overload (`Equals(ref other: T)`) or one carrying
                // a default is not that member. Prefer the plain candidate
                // regardless of declaration order; with only a moded one
                // declared, keep it (the caller's shape check then declines).
                bool plain = ps->modifier.empty() && !ps->hasDefault;
                if (plain || !eqPlain) eqMs = ms;
                if (plain) eqPlain = true;
            }
        } else if (ms->name == "GetHashCode" && ms->params.empty()) {
            hashMs = ms;
        }
    }
    if (!eqMs || !hashMs) return false;
    // #6089 / §3.6, §8.3 (v0.338): a GENERIC type's pair is the instantiation's
    // own functions. The caller's trampoline holds the instantiation's
    // substitution (RecordSubstGuard / the choice guard), so
    // buildSpecializedMethodFn lowers `Equals`/`GetHashCode` for THAT
    // instantiation on demand, keyed by its substitution (the same accessor a
    // direct `g.Equals(h)` call uses). A template body in methodFns_ is not a
    // call target for a generic type, so the non-generic lookup below would
    // always decline it. A declined specialization returns false (the
    // structural fallback, as before).
    if (!ts->genericParams.empty()) {
        CallableInfo eci;
        CallableInfo hci;
        if (!callableInfo(eqMs, eci) || !callableInfo(hashMs, hci)) return false;
        // `other` is the value by value (as a direct `a.Equals(b)` passes it),
        // so the specialization spills the struct; a ptr here made the body
        // read the pointer's bytes as the record's fields (measured: every
        // field-reading pair answered false inside the trampoline).
        llvm::Type* valueTy =
            ts->kind == ast::TypeDeclKind::Choice
                ? static_cast<llvm::Type*>(choiceStruct(ts))
                : static_cast<llvm::Type*>(recordStruct(ts));
        eqFn = buildSpecializedMethodFn(eqMs, eci, {ptrTy(), valueTy});
        hashFn = buildSpecializedMethodFn(hashMs, hci, {ptrTy()});
        if (!eqFn || !hashFn) {
            eqFn = nullptr;
            hashFn = nullptr;
            return false;
        }
        return true;
    }
    auto eit = methodFns_.find(eqMs);
    auto hit = methodFns_.find(hashMs);
    if (eit == methodFns_.end() || hit == methodFns_.end()) return false;
    eqFn = eit->second;
    hashFn = hit->second;
    return true;
}

llvm::Function* Emitter::buildRecordHashTrampoline(const sema::TypeSymbol* rec) {
    llvm::StructType* st = recordStruct(rec);
    auto* fty = llvm::FunctionType::get(i64(), {ptrTy()}, false);
    auto* fn = llvm::Function::Create(fty, llvm::Function::InternalLinkage,
                                      "bz$reckey$hash", module_.get());
    auto savedIP = builder_.saveIP();
    llvm::Function* savedFn = currentFn_;
    currentFn_ = fn;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entry);
    // #5997 / §3.6: a declared pair is the record's hash. The key's stored
    // bytes are the `this` a user method takes (records are passed by spilled
    // pointer), so no load/spill is needed.
    llvm::Function* userEq = nullptr;
    llvm::Function* userHash = nullptr;
    llvm::Value* h = nullptr;
    if (userValueEqualityPair(rec, userEq, userHash))
        h = builder_.CreateCall(userHash->getFunctionType(), userHash,
                                {fn->getArg(0)});                // i32
    else {
        llvm::Value* rv = builder_.CreateLoad(st, fn->getArg(0), "key.rec");
        h = emitRecordHashCode(rv, rec);                          // i32
    }
    builder_.CreateRet(builder_.CreateZExt(h, i64()));
    builder_.restoreIP(savedIP);
    currentFn_ = savedFn;
    return fn;
}

// issue #343 / §8.3: trampoline matching the runtime's generic-dict equality fn
// pointer `bool(const void* a, const void* b)`. Loads both record values and
// runs the synthesized structural equality (emitStructEquality, §9.1/§9.2),
// which compares string fields by content (#346) consistent with the hash.
llvm::Function* Emitter::buildRecordEqTrampoline(const sema::TypeSymbol* rec) {
    llvm::StructType* st = recordStruct(rec);
    auto* fty = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()}, false);
    auto* fn = llvm::Function::Create(fty, llvm::Function::InternalLinkage,
                                      "bz$reckey$eq", module_.get());
    auto savedIP = builder_.saveIP();
    llvm::Function* savedFn = currentFn_;
    currentFn_ = fn;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entry);
    // #5997 / §3.6: a declared pair is the record's equality, consistent with
    // the declared hash (buildRecordHashTrampoline).
    llvm::Function* userEq = nullptr;
    llvm::Function* userHash = nullptr;
    if (userValueEqualityPair(rec, userEq, userHash)) {
        // Equals(other: T): `this` is the first key's stored bytes; the second
        // parameter is the record value, or a pointer to it, per its lowering.
        llvm::Value* other = fn->getArg(1);
        if (!userEq->getFunctionType()->getParamType(1)->isPointerTy())
            other = builder_.CreateLoad(st, fn->getArg(1), "eq.b");
        builder_.CreateRet(builder_.CreateCall(userEq->getFunctionType(), userEq,
                                               {fn->getArg(0), other}));  // i1
    } else {
        llvm::Value* a = builder_.CreateLoad(st, fn->getArg(0), "eq.a");
        llvm::Value* b = builder_.CreateLoad(st, fn->getArg(1), "eq.b");
        builder_.CreateRet(emitStructEquality(a, b, st, rec));  // i1
    }
    builder_.restoreIP(savedIP);
    currentFn_ = savedFn;
    return fn;
}

// §35.7 (v0.200, #2047): choice-key hash trampoline `uint64_t(const void*)`.
// The runtime stores the choice value's bytes; reinterpret the byte pointer as a
// pointer to the choice struct, load it, and run the §35.7 tag + active-payload
// hash (emitChoiceHashCode). Mirrors buildRecordHashTrampoline. The caller
// installs the key's instantiation subst so choiceStruct here is the specialized
// layout and emitChoiceHashCode folds each payload by its concrete type.
llvm::Function* Emitter::buildChoiceHashTrampoline(const sema::TypeSymbol* cho) {
    llvm::StructType* st = choiceStruct(cho);
    auto* fty = llvm::FunctionType::get(i64(), {ptrTy()}, false);
    auto* fn = llvm::Function::Create(fty, llvm::Function::InternalLinkage,
                                      "bz$chokey$hash", module_.get());
    auto savedIP = builder_.saveIP();
    llvm::Function* savedFn = currentFn_;
    currentFn_ = fn;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entry);
    // #5997 / §3.6: a declared pair is the choice's hash (see the record twin).
    llvm::Function* userEq = nullptr;
    llvm::Function* userHash = nullptr;
    llvm::Value* h = nullptr;
    if (userValueEqualityPair(cho, userEq, userHash))
        h = builder_.CreateCall(userHash->getFunctionType(), userHash,
                                {fn->getArg(0)});                // i32
    else {
        llvm::Value* cv = builder_.CreateLoad(st, fn->getArg(0), "key.cho");
        h = emitChoiceHashCode(cv, cho);                          // i32
    }
    builder_.CreateRet(builder_.CreateZExt(h, i64()));
    builder_.restoreIP(savedIP);
    currentFn_ = savedFn;
    return fn;
}

// §35.7 (v0.200, #2047): choice-key equality trampoline
// `bool(const void* a, const void* b)`. Loads both choice values and runs the
// §35.7 tag + active-payload equality (emitChoiceEquality — consistent with the
// hash, and comparing a string payload by content). Mirrors
// buildRecordEqTrampoline.
llvm::Function* Emitter::buildChoiceEqTrampoline(const sema::TypeSymbol* cho) {
    llvm::StructType* st = choiceStruct(cho);
    auto* fty = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()}, false);
    auto* fn = llvm::Function::Create(fty, llvm::Function::InternalLinkage,
                                      "bz$chokey$eq", module_.get());
    auto savedIP = builder_.saveIP();
    llvm::Function* savedFn = currentFn_;
    currentFn_ = fn;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entry);
    // #5997 / §3.6: a declared pair is the choice's equality (see the record twin).
    llvm::Function* userEq = nullptr;
    llvm::Function* userHash = nullptr;
    if (userValueEqualityPair(cho, userEq, userHash)) {
        llvm::Value* other = fn->getArg(1);
        if (!userEq->getFunctionType()->getParamType(1)->isPointerTy())
            other = builder_.CreateLoad(st, fn->getArg(1), "eq.b");
        builder_.CreateRet(builder_.CreateCall(userEq->getFunctionType(), userEq,
                                               {fn->getArg(0), other}));  // i1
    } else {
        llvm::Value* a = builder_.CreateLoad(st, fn->getArg(0), "eq.a");
        llvm::Value* b = builder_.CreateLoad(st, fn->getArg(1), "eq.b");
        builder_.CreateRet(emitChoiceEquality(a, b, cho));  // i1
    }
    builder_.restoreIP(savedIP);
    currentFn_ = savedFn;
    return fn;
}

// issues D3 / D8 / §4.8 / §4.10: decide whether a Dictionary key / Set element
// at generic-arg index `idx` needs the generic-key runtime backing, and if so
// return its resolved TypeRef and the per-key byte count.
//
//   Dictionary (isSet=false): a string key keeps the bz_dict_*_str fast path
//     (returns null). Every other hashable key — primitives, enums,
//     records (§4.8: "K must provide consistent Equals and GetHashCode") — uses
//     the generic path. The stored key bytes are the key's natural LLVM layout.
//   Set (isSet=true): the array backing cannot deduplicate (§4.10), so ALL
//     element types route through the generic hash table — including strings.
//
// `*byteSize` receives the stored key/element byte count (the LLVM alloc size
// of the key type: 8 for a string pointer, 4 for an int, sizeof(record), …).
// stdlib §4.10 (#351/#389): lower a dict-backed Set's set-algebra op. `other` is
// snapshotted into a malloc'd array of element-byte-blob pointers (the shape
// bz_dict_keys_gen produces), then folded into/against self by the runtime
// (bz_set_algebra_gen, which frees the snapshot). Two snapshot sources:
//   * a same-typed dict-backed Set `other` → bz_dict_keys_gen on its table (#370)
//   * a non-Set IEnumerable<T> `other` (e.g. an Array<T> source) → enumerate via
//     the lazy enumerator (#326) and collect each element via
//     bz_set_collect_enumerator.
// Either way the element type must match self's (same LLVM type + record-ness) so
// the snapshot bytes are layout-compatible with self's keys. Returns nullptr
// (caller defers) only on an element-type mismatch.
llvm::Value* Emitter::tryLowerSetAlgebra(std::string_view method,
                                         llvm::Value* selfTbl,
                                         const ast::Expr& otherExpr,
                                         const sema::TypeRef* selfElemRef,
                                         bool elemIsRecord) {
    if (!selfElemRef) return nullptr;
    auto* otherTy = ctx_.exprType(otherExpr);

    // Determine `other`'s element type and whether it is a same-typed dict-backed
    // Set (whose key table we can snapshot directly) or some other IEnumerable<T>.
    // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
    // (astNode-less, head in `importedName`) must match the same arm.
    bool otherIsSet = otherTy && !otherTy->declaration &&
                      (otherTy->headName() == "Set" ||
                       otherTy->headName() == "OwningSet") &&
                      genericBackingType(otherTy, 0, /*isSet=*/true, nullptr);

    const sema::TypeRef* otherElem =
        (otherTy && !otherTy->genericArgs.empty()) ? otherTy->genericArgs[0]
                                                    : nullptr;
    if (!otherElem) return nullptr;
    if (lowerTypeRef(otherElem) != lowerTypeRef(selfElemRef))
        return nullptr;  // element LLVM-type mismatch → defer
    if ((hashKeyRecordOfRef(otherElem) != nullptr) != elemIsRecord)
        return nullptr;  // record-ness mismatch → defer

    // Build the snapshot (keys: void**, n: i64) of `other`'s elements.
    auto* keysOutSlot = entryAlloca(ptrTy());
    auto* cntSlot     = entryAlloca(i64());
    if (otherIsSet) {
        llvm::Value* otherTbl = lowerExpr(otherExpr);
        if (!otherTbl) return nullptr;
        auto* keysFn = runtime_.declare("bz_dict_keys_gen", llvm::Type::getVoidTy(llvm_),
                                        {ptrTy(), ptrTy(), ptrTy()});
        builder_.CreateCall(keysFn, {otherTbl, keysOutSlot, cntSlot});
    } else {
        // Non-Set IEnumerable<T>: drain the lazy enumerator into the snapshot.
        // The enumerator's per-element byte stride (collectionElemSize) must
        // equal self's key_size, so the snapshot bytes are layout-compatible
        // with self's keys; they agree for primitives/enums/strings and for
        // records that fit the array stride. If they differ — a record wider
        // than the array's element stride, an independent Array<T>-storage
        // limitation — defer rather than read past the enumerator's buffer.
        uint64_t ksz = 0;
        genericBackingType(otherTy, 0, /*isSet=*/true, &ksz);  // self.key_size
        if ((int64_t)ksz != collectionElemSize(otherTy)) return nullptr;
        sema::TypeRef* enumElemRef = nullptr;
        llvm::Value* lazy = lowerToLazyEnumerator(otherExpr, enumElemRef);
        if (!lazy) return nullptr;
        auto* collectFn = runtime_.declare("bz_set_collect_enumerator",
            llvm::Type::getVoidTy(llvm_), {ptrTy(), i64(), ptrTy(), ptrTy()});
        builder_.CreateCall(collectFn,
            {lazy, builder_.getInt64((int64_t)ksz), keysOutSlot, cntSlot});
    }
    llvm::Value* keysArr = builder_.CreateLoad(ptrTy(), keysOutSlot);  // void**
    llvm::Value* cnt     = builder_.CreateLoad(i64(), cntSlot);

    // Map the method to the runtime op code and fold.
    int32_t op = method == "UnionWith"     ? 0
               : method == "ExceptWith"    ? 1
               : method == "IntersectWith" ? 2
               : method == "IsSubsetOf"    ? 3
               : /* IsSupersetOf */          4;
    bool isQuery = (op == 3 || op == 4);
    auto* foldFn = runtime_.declare("bz_set_algebra_gen", i32(),
                                    {ptrTy(), ptrTy(), i64(), i32()});
    llvm::Value* r = builder_.CreateCall(foldFn,
        {selfTbl, keysArr, cnt, builder_.getInt32(op)}, "set.algebra");
    if (isQuery)
        return builder_.CreateTrunc(r, i1(), "set.algebra.r");
    return llvm::ConstantInt::get(i32(), 0);  // unit result for mutators
}

const sema::TypeSymbol* Emitter::hashKeyRecordOfRef(const sema::TypeRef* ref) {
    if (const sema::TypeSymbol* rec = recordTypeOfRef(ref)) return rec;
    if (!ref || ref->nullable || ref->kind != sema::TypeRef::Kind::Named ||
        !ref->declaration)
        return nullptr;
    const sema::TypeSymbol* ts = ref->declaration;
    if (ts->kind != ast::TypeDeclKind::Record) return nullptr;
    // per §9.2 / §25.2: the declared `=`/`<>` pair (with `Equals(T)` and
    // `GetHashCode`, co-declared by sema) is this record's equality.
    // per §3.6 / App. C (v0.340, #6745): so is a declared own-typed
    // `Equals` with `GetHashCode`, with or without the overload.
    return (sema::recordHasUserDeclaredEquality(ts) ||
            sema::recordDeclaresUserEqualsPair(ts, ctx_))
               ? ts : nullptr;
}

const sema::TypeRef* Emitter::genericBackingType(const sema::TypeRef* collTy,
                                                 unsigned idx, bool isSet,
                                                 uint64_t* byteSize) {
    if (!collTy || collTy->genericArgs.size() <= idx) return nullptr;
    const sema::TypeRef* ty = collTy->genericArgs[idx];
    if (!ty) return nullptr;
    // fix #567 / §14.1: inside a monomorphized generic body the key/element
    // genericArg is still the bare type parameter (`K` / `T`). Resolve it to the
    // concrete substituted type so eligibility + the hash/eq trampolines follow
    // the CONCRETE key/element's contract (§8.3), not the placeholder's string
    // fast path — which mismatches the caller's concrete dispatch (malformed IR /
    // segfault). No-op outside a generic body or for a concrete genericArg.
    ty = resolveTypeParamRef(ty);
    using K = sema::TypeRef::Kind;
    bool isString = ty->kind == K::Primitive &&
                    ty->primitive == sema::PrimitiveType::String && !ty->nullable;
    // Dictionary: string keys keep their dedicated fast path (bz_dict_*_str).
    if (!isSet && isString) return nullptr;
    // fix #567 / §14.1: a still-UNRESOLVED type parameter (a single-part Named
    // with no `declaration`, e.g. `K`/`T` with no active binding — the
    // UNSPECIALIZED template body emitted by emitFunctionBody) routes through the
    // generic-key hash path, NOT the string fast path. The template body is dead
    // (only monomorphized specializations are called), but it must still pass IR
    // verification; the placeholder lowers consistently to i32, so the i32-keyed
    // generic trampolines (store i32 / hash i32 / compare i32) produce valid IR,
    // whereas the string fast path would GEP the i32 key as a %bz.string pointer
    // (malformed IR). Every real call site sees the concrete substituted key.
    if (ty->kind == K::Named && !ty->declaration && ty->astNode &&
        ty->astNode->name && ty->astNode->name->parts.size() == 1) {
        if (byteSize) {
            llvm::Type* lt = lowerTypeRef(ty);  // i32 placeholder
            *byteSize = lt ? module_->getDataLayout().getTypeAllocSize(lt)
                           : (uint64_t)8;
        }
        return ty;
    }
    // fix #10831 (§14.1 / §15.4 / §2.8.2, v0.363): the SAME arm for an
    // IMPORTED type-parameter placeholder. A generic METHOD's formal that
    // mentions the METHOD's own type parameter crosses the boundary as a
    // metadata-built TypeRef with NO astNode and NO declaration — the name
    // rides on `importedName` (`T`) — so the arm above (which reads
    // `ty->astNode`) declined it and the collection was classified as NOT
    // generic-backed.
    //
    // THE DEFECT (MEASURED on r30-c1 @ 56532d8a9, a REAL two-module build).
    // The library
    //
    //     public static method S<T>(s: Set<T>, y: T): int
    //
    // called as `L.S([1], 2)` — §15.4 admits a collection literal at a `Set`
    // formal, and the one-module twin compiles and prints `7` — was REFUSED
    // across the boundary by the imported call arm's own error ("a collection
    // literal `[...]` cannot target the imported parameter type here"), because
    // `materializeHeapSetLiteral` had no path: `genericBackingType` returned
    // null for the placeholder element, so the set fell to the array-backed
    // shape, which declines a non-class element.
    //
    // WHY THE GENERIC PATH IS THE RIGHT ONE (MEASURED, not assumed). The
    // library's own exported symbol for that method is the UNSPECIALIZED
    // template `bz$Lib.L9006$S$Set_3c_T_3e__2c_T`, and its body reads the
    // formal through `bz_dict_count` — the callee's `Set<T>` formal IS the
    // generic-dict-backed set, exactly the object this placeholder path
    // builds. The same-module twin of an unspecialized template body reaches
    // this very arm (its `T` keeps an astNode), so the imported channel now
    // takes the SAME path the local one takes.
    //
    // `isBareTypeParamRef` is the ONE existing predicate for "this Named
    // reference is a bare type parameter": it already covers the local
    // `astNode` shape AND the imported `importedName` shape, and it excludes
    // the built-in names (so an imported `Array<int>` element is not mistaken
    // for a placeholder). The arm above is kept verbatim for the local shape;
    // this arm ADDS the imported one, so no local verdict changes.
    if (isBareTypeParamRef(ty)) {
        if (byteSize) {
            llvm::Type* lt = lowerTypeRef(ty);  // i32 placeholder
            *byteSize = lt ? module_->getDataLayout().getTypeAllocSize(lt)
                           : (uint64_t)8;
        }
        return ty;
    }
    // Eligible generic-backed types: a record (existing path) or a non-nullable
    // primitive/enum scalar (D3) — plus string for sets (D8). Nullable keys and
    // other shapes are not wired here.
    bool eligible = false;
    if (recordTypeOfRef(ty)) eligible = true;
    // fix #6219 (§3.6, §9.2, §25.2, v0.338): a Dictionary key / Set element
    // that is a body record declaring its own equality. The positional
    // spelling of the same declarations is `recordTypeOfRef`-eligible above;
    // the body spelling is not auto-bearing, so a Dictionary key fell to the
    // STRING fast path and GEP'd the record as a `%bz.string` (IR
    // verification failure), and a `Set<T>` element fell to the array-backed
    // scan, which compares records structurally and ignores the declared
    // `Equals` (measured: `Count` 3 after adding 5, 15, 6 under `X mod 10`).
    // The sorted containers' identity is `CompareTo` (stdlib §4.17/§4.18).
    else if (!ty->nullable && hashKeyRecordOfRef(ty) &&
             !(collTy && (collTy->headName() == "SortedDictionary" ||
                          collTy->headName() == "SortedSet")))
        eligible = true;
    else if (isString) eligible = true;  // set element only (dict returned above)
    else if (!ty->nullable && ty->kind == K::Primitive &&
             ty->primitive != sema::PrimitiveType::String &&
             ty->primitive != sema::PrimitiveType::Object)
        // fix #685 / §4.4 / §8.3: decimal is a 16-byte struct but has well-defined
        // value equality (bz_decimal_cmp) and hash (bz_decimal_hash — normalized so
        // 1.0m == 1.00m).  Allow decimal as a generic-backed key/set-element.
        eligible = true;  // int/long/bool/char/byte/short/uint/.../float/double/decimal
    else if (!ty->nullable && ty->kind == K::Named && ty->declaration &&
             ty->declaration->kind == ast::TypeDeclKind::Enum)
        eligible = true;  // enum key/element (lowers to i32; value-compared)
    else if (!ty->nullable && ty->kind == K::InlineArray && !ty->arrayOwned &&
             ty->arrayElement &&
             // #6238: only a plain-value element (no string / reference);
             // see inlineArrayElementIsPlainValue.
             inlineArrayElementIsPlainValue(ty) &&
             !(collTy && (collTy->headName() == "SortedDictionary" ||
                          collTy->headName() == "SortedSet")))
        // fix #5882 (§3.6 / §8.3 / §15.1.2, v0.338): a non-owning inline
        // array `[N]T` / `[N]T?` is hashable ("Element-by-element value
        // equality (§15.1.2)", "Hash combining element hashes in slot
        // order"), so it is a legal key/element. Its stored bytes are the
        // `[N x T]` aggregate; buildValueHashTrampoline folds the slots via
        // emitValueHashCode and buildValueEqTrampoline compares them via
        // emitValueEquality. Returning null here sent the key to the STRING
        // fast path, which GEPs the aggregate as a `%bz.string` (IR verifier
        // failure for a dictionary; a silently wrong array-backed `Set`).
        // The sorted containers stay out: their identity is `CompareTo`
        // (stdlib §4.17 / §4.18) and an inline array has none, so they keep
        // their existing `where K: IComparable<K>` rejection.
        eligible = true;
    else if (!ty->nullable && ty->kind == K::Named && ty->declaration &&
             ty->declaration->kind == ast::TypeDeclKind::Choice)
        // §35.7 (#2047): a value-like auto-hashable choice key/element
        // (sema rejects a non-value-like one). Stored as the choice struct's
        // bytes; hashed/compared by tag + active payload (build*ChoiceTrampoline).
        eligible = true;
    else if (!ty->nullable && hasObjectHeaderEquality(ty) &&
             (!isSet || (collTy && collTy->headName() == "SortedSet")))
        // fix #2773 (rows A3/A4) / §3.6 / §8.3 / stdlib §4.8: a DICTIONARY key
        // that carries the §8.3 object header — a class, an interface, or
        // `Object`. §3.6's hashable row admits "every type except (a) a
        // record that is neither auto-hashable nor declares user
        // equality, and (b) a choice that is not value-like
        // auto-hashable", and sema's isEqualityBearing admits a class
        // and an interface as a hash-container key verbatim ("class (reference
        // identity), interface, enum — all bear consistent Equals/
        // GetHashCode"), so the shape is legal and REACHABLE, not latent.
        //
        // Such a key has a perfectly good generic backing: the stored key bytes
        // are the reference itself (pointer-sized, held by BORROW — stdlib §4.8
        // "A class-typed key/element is held by borrow", and §4.9's
        // `Add(key: K, owned value: V)` marks only the VALUE owned, so there is
        // no key-disposal obligation to express), and its hash/equality are
        // §8.3's `Equals`/`GetHashCode` pair, which buildValueEqTrampoline /
        // buildValueHashTrampoline emit via the object vtable.
        //
        // Returning null here instead sent the key to the STRING fast path,
        // which GEPs the object as a `%bz.string`. Measured on
        // `new Dictionary<Box,int>().Add(b, 10)`: SEGV in
        // `bz_dict_contains_str` → `fnv1a`. The `GetEnumerator` sites
        // (LlvmBackend_Assign.cpp, LlvmBackend_Calls2.cpp) already classified
        // such a dictionary GENERIC-mode — they use a real TypeRef string test
        // — so BUILD mode and READ mode disagreed; converging on generic is
        // what makes the two agree.
        //
        // `isSet` is excluded deliberately for `Set<T>`/`OwningSet<T>`: a
        // class/interface SET element keeps its ARRAY-backed linear-scan
        // machinery (emitArrayBackedSetInsert, #1070), a separate and
        // working design.
        //
        // fix #2773 (B1) / stdlib §4.18 (v0.286): `SortedSet<T>` is the ONE
        // exception, named explicitly (`collTy->headName() == "SortedSet"`)
        // rather than lifting the `isSet` guard wholesale — `Set`/
        // `OwningSet` must NOT widen here (that would switch their whole
        // class-element representation from array- to dict-backed, a blast
        // radius no test in this fix measures). Unlike `Set`, `SortedSet`
        // has NO array-backed fallback at all — "SortedSet is hash-backed or
        // it is nothing" (`narrow #3428`'s own commit body) — so before this
        // line a class/interface `SortedSet<T>` could not be constructed at
        // all (#3428 made that a truthful `stdlib §4.18: ... not yet
        // implemented` rejection rather than the old #2974 degrade). What
        // changed since #3428: `buildObjectCompareToThunk` (`fix #3488`'s
        // lift of the #1195/#2768 `Array.Sort` thunks) now gives every
        // class/interface element with a dispatchable `CompareTo` a
        // `CompareTo`-through-the-vtable comparator, so #3428's objection —
        // "there is no such comparator in this compiler" — no longer holds
        // for an element that actually declares one. `lowerNew` narrows the
        // #3428 rejection to fire only when `buildObjectCompareToThunk`
        // returns null (§4.18's `where T: IComparable<T>` going unchecked for
        // a builtin generic is #3490's open question, unaffected by this fix).
        eligible = true;
    // fix #3740 (stdlib §4.18 / §14.2, v0.291): a SortedSet<T> RECORD element
    // that is NOT auto-hashable (`recordTypeOfRef` above already excluded it
    // — §3.6/§9.2: an explicit field declaration, not an auto-property, that
    // is not `equality skip`ped) but DOES declare a dispatchable
    // single-parameter `CompareTo` (§14.2's `IComparable<T>` shape) — the
    // value-type analogue of the class/interface exception immediately
    // above. Named explicitly to
    // `SortedSet` for the identical reason that one is: `Set<T>`/
    // `OwningSet<T>` must not widen (no test here measures that blast
    // radius), and unlike a plain hashable record (routed through
    // `recordTypeOfRef` and structural §9.1/§9.2 Equals/GetHashCode),
    // `SortedSet<T>`'s membership is `CompareTo`-equality, not structural
    // equality, per stdlib §4.18 ("Two elements are the same element exactly
    // when CompareTo returns 0" — the same rule §4.17 states for
    // `SortedDictionary`'s key). `recordHasDispatchableCompareTo` is a PURE
    // predicate (no IR side effects), mirroring `hasObjectHeaderEquality`
    // above: the side-effecting half (actually building the comparator) is
    // `buildRecordCompareToThunk`, called only by an actual consumer
    // (`buildSortedObjectKeyIdentity`, from `lowerNew`'s allocation path).
    // fix #3948 (stdlib §4.17, v0.294): `SortedDictionary<K, V>` KEY twin of
    // the `SortedSet<T>` ELEMENT exception immediately above — a record KEY
    // that is NOT auto-hashable (`recordTypeOfRef` excluded it above) but
    // DOES declare a dispatchable single-parameter `CompareTo` (§4.17's
    // `where K: IComparable<K>` shape). Before this line the `isSet` gate
    // kept this branch from firing for the KEY side (#3740 named `SortedSet`
    // explicitly for the same reason, never widening to the dictionary
    // family), so a `SortedDictionary<Cmp, V>` returned nullptr here and the
    // downstream diagnostic (LlvmBackend_Calls.cpp's `isDict` block, fix
    // #3865) reported `"not yet supported in codegen"` — the legal-key
    // shape the issue's own commit body records as a distinct diagnostic
    // from the false "does not implement IComparable" claim an actual
    // non-comparable record gets. Soundness is preserved by the existing
    // downstream: `lowerNew` (LlvmBackend_Exprs2.cpp) ALREADY calls
    // `buildSortedObjectKeyIdentity` for `colName == "SortedDictionary"`
    // (line 5557-5558), which itself ALREADY tries `buildRecordCompareToThunk`
    // for the `!recordTypeOfRef(keyTy)` shape (line 1083), so this branch's
    // eligibility widening and that comparator builder land together as
    // #3740's own fix insisted on — widening eligibility WITHOUT that
    // thunk would route through `buildValueHashTrampoline` /
    // `buildValueEqTrampoline`'s STRUCTURAL pair (silent-wrong-identity
    // regression; same shape #3740's commit body warned against for the
    // SortedSet ELEMENT case). Named explicitly to `SortedDictionary` for
    // the same reason `SortedSet` is: `Dictionary`/`OwningDictionary` must
    // NOT widen here (their stored identity is §8.3's `Equals`/`GetHashCode`
    // per §4.8/§4.9, not `CompareTo`-equality — §4.17's rule for
    // SortedDictionary is the strict exception), and the `recordTypeOfRef`
    // path immediately above already covers an AUTO-HASHABLE record (which
    // may or may not also declare CompareTo) without a behavior change.
    else if (!isSet && collTy && collTy->headName() == "SortedDictionary" &&
             !ty->nullable && recordHasDispatchableCompareTo(ty))
        eligible = true;
    else if (isSet && collTy && collTy->headName() == "SortedSet" &&
             !ty->nullable && recordHasDispatchableCompareTo(ty))
        eligible = true;
    if (!eligible) return nullptr;
    if (byteSize) {
        llvm::Type* lt = lowerTypeRef(ty);
        *byteSize = lt ? module_->getDataLayout().getTypeAllocSize(lt)
                       : (uint64_t)8;
    }
    return ty;
}

// issues D3 / D8 / §8.3: generic-dict hash trampoline `uint64_t(const void*)`
// over an arbitrary hashable value type. The runtime stores the key's
// natural bytes; the trampoline reinterprets the byte pointer as a pointer to
// the key's LLVM type, loads the value, and runs the same hash the language
// uses for the type — emitValueHashCode (§8.3): a string folds its code points
// (#346 content hash), a record folds its field hashes, a scalar derives an i32
// from its bits. The i32 is zero-extended (the runtime keeps the low 32 bits).
llvm::Function* Emitter::buildValueHashTrampoline(const sema::TypeRef* ty) {
    // A record key reuses the existing record trampoline (tested path).
    if (const sema::TypeSymbol* rec = hashKeyRecordOfRef(ty)) {
        // issue #462 / §14.1: a GENERIC record key (`Dictionary<Box<string>, V>`)
        // needs the specialized struct layout + concrete per-field hashing inside
        // the trampoline. A no-op for a non-generic record key.
        RecordSubstGuard keySubst(this, ty);
        return buildRecordHashTrampoline(rec);
    }
    // §35.7 (#2047): a value-like CHOICE key hashes by tag + active payload;
    // install the instantiation subst so a generic choice key uses its
    // specialized layout + concrete per-payload hashing (a no-op if non-generic).
    if (ty->kind == sema::TypeRef::Kind::Named && ty->declaration &&
        ty->declaration->kind == ast::TypeDeclKind::Choice) {
        RecordSubstGuard keySubst(this, ty);
        return buildChoiceHashTrampoline(ty->declaration);
    }
    // fix #6207 (spec §8.3 body-only-record row / stdlib §9.8, v0.338): `Range<T>`
    // is the compiler-intrinsic RECORD stdlib §9.8 declares, so §8.3's
    // body-only-record row gives it "property-by-property value equality" and
    // hash "of the same". `recordTypeOfRef` does not see it as a record — the
    // `Class`-stamped builtin stub `builtinClassSym("Range")` hands out is
    // `TypeDeclKind::Class`, not `TypeDeclKind::Record` — so this arm is where a
    // `Range<T>` KEY gets its §8.3 pair, and it must sit BEFORE the
    // `hasObjectHeaderEquality` arm below. That predicate tests only
    // `kind == Class || kind == Interface`, and a `Range<T>` TypeRef KEEPS its
    // builtin declaration (ExprTypecheck_Exprs.cpp and TypeResolution_Names.cpp
    // both re-attach `builtinClassSym("Range")`, where most other value builtins
    // resolve with `declaration = nullptr`), so without this arm the key is
    // classified as a REFERENCE and `lowerObjectGetHashCode` reads word 0 of the
    // `{i64,i64,i64,i8}` range storage as a vtable pointer.
    //
    // MEASURED (issue #6207): `Dictionary<Range<int>, int>` compiled with no
    // diagnostic and SEGV'd (rc 139) in `bz_obj_is_string` at address `0x1` for
    // `1..5`, `0x7` for `7..9`, `0x3` for `3..4` — the faulting address is
    // exactly that range's `Start`, i.e. a fully-initialised integer dereferenced
    // as an object pointer.
    //
    // The body is `emitRangeStorageHash`, the ONE definition fix #4126 introduced
    // for this type and already shares with the direct `r.GetHashCode()` member
    // (`lowerValueSemMethodOn`, LlvmBackend_Calls2.cpp) and the box vtable thunk
    // (`ensureRangeBoxVtable`), so the boxed, unboxed and dictionary-key spellings
    // cannot drift and §8.3's "if `a.Equals(b)` then `a.GetHashCode() =
    // b.GetHashCode()`" holds across all three by construction. §8.3's
    // order-sensitivity requirement ("the combining function **must be
    // order-sensitive**"; plain XOR does not satisfy it) is `emitRangeStorageHash`'s
    // own rotate-before-XOR combiner.
    if (isRangeType(ty)) {
        llvm::Type* rlt = lowerTypeRef(ty);
        auto* rfty = llvm::FunctionType::get(i64(), {ptrTy()}, false);
        auto* rfn = llvm::Function::Create(
            rfty, llvm::Function::InternalLinkage, "bz$valkey$hash", module_.get());
        auto savedIPr = builder_.saveIP();
        llvm::Function* savedFnr = currentFn_;
        currentFn_ = rfn;
        builder_.SetInsertPoint(llvm::BasicBlock::Create(llvm_, "entry", rfn));
        llvm::Value* rv = builder_.CreateLoad(rlt, rfn->getArg(0), "key.rngval");
        llvm::Value* rh = emitRangeStorageHash(rv);
        builder_.CreateRet(builder_.CreateZExt(rh, i64()));
        builder_.restoreIP(savedIPr);
        currentFn_ = savedFnr;
        return rfn;
    }
    llvm::Type* lt = lowerTypeRef(ty);
    auto* fty = llvm::FunctionType::get(i64(), {ptrTy()}, false);
    auto* fn = llvm::Function::Create(fty, llvm::Function::InternalLinkage,
                                      "bz$valkey$hash", module_.get());
    // fix #2773 (rows A3/A4) / §8.3: a class/interface/`Object` key hashes by
    // its §8.3 pair — the user's `GetHashCode` override when declared, else the
    // ASSIGNED identity hash ("identity hashes are assigned, not derived …
    // never expose addresses"). lowerObjectGetHashCode is that dispatch, and is
    // the hash half of the same vtable pair buildValueEqTrampoline dispatches
    // equality through, so `a.Equals(b)` ⇒ equal hashes holds in the table.
    if (hasObjectHeaderEquality(ty)) {
        auto savedIP2 = builder_.saveIP();
        llvm::Function* savedFn2 = currentFn_;
        currentFn_ = fn;
        builder_.SetInsertPoint(llvm::BasicBlock::Create(llvm_, "entry", fn));
        llvm::Value* k = builder_.CreateLoad(ptrTy(), fn->getArg(0), "objkey");
        llvm::Value* oh = lowerObjectGetHashCode(k);
        builder_.CreateRet(oh ? builder_.CreateZExt(oh, i64())
                              : builder_.CreatePtrToInt(k, i64()));
        builder_.restoreIP(savedIP2);
        currentFn_ = savedFn2;
        return fn;
    }
    auto savedIP = builder_.saveIP();
    llvm::Function* savedFn = currentFn_;
    currentFn_ = fn;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entry);
    llvm::Value* v = builder_.CreateLoad(lt, fn->getArg(0), "key.val");
    // per §10.5 (v0.183): an enum key hashes via a user `GetHashCode(): int` if
    // declared, else by its underlying integer (§8.3). Non-enum keys:
    // emitValueHashCode hashes a string by content, a scalar by its bits.
    llvm::Value* h =
        (ty->kind == sema::TypeRef::Kind::Named && ty->declaration &&
         ty->declaration->kind == ast::TypeDeclKind::Enum)
            ? emitEnumHashCode(v, ty->declaration)
            : emitValueHashCode(v, ty);                    // i32
    builder_.CreateRet(builder_.CreateZExt(h, i64()));
    builder_.restoreIP(savedIP);
    currentFn_ = savedFn;
    return fn;
}

// issues D3 / D8 / §8.3: generic-dict equality trampoline
// `bool(const void* a, const void* b)` over an arbitrary hashable value
// type. Loads both keys from their byte pointers and compares them by the
// language's equality for the type: string content (emitStringEq, §4.6),
// structural record equality (emitStructEquality, §9.1/§9.2 — consistent with
// the hash), or an integer/float compare for primitives/enums.
llvm::Function* Emitter::buildValueEqTrampoline(const sema::TypeRef* ty) {
    if (const sema::TypeSymbol* rec = hashKeyRecordOfRef(ty)) {
        // issue #462 / §14.1: a GENERIC record key needs the specialized struct
        // layout + concrete per-field equality inside the trampoline. A no-op for
        // a non-generic record key.
        RecordSubstGuard keySubst(this, ty);
        return buildRecordEqTrampoline(rec);
    }
    // §35.7 (#2047): a value-like CHOICE key compares by tag + active payload,
    // under the instantiation subst (consistent with buildChoiceHashTrampoline).
    if (ty->kind == sema::TypeRef::Kind::Named && ty->declaration &&
        ty->declaration->kind == ast::TypeDeclKind::Choice) {
        RecordSubstGuard keySubst(this, ty);
        return buildChoiceEqTrampoline(ty->declaration);
    }
    llvm::Type* lt = lowerTypeRef(ty);
    auto* fty = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()}, false);
    auto* fn = llvm::Function::Create(fty, llvm::Function::InternalLinkage,
                                      "bz$valkey$eq", module_.get());
    auto savedIP = builder_.saveIP();
    llvm::Function* savedFn = currentFn_;
    currentFn_ = fn;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entry);
    using K = sema::TypeRef::Kind;
    // fix #685 / §4.4 / §8.3: decimal trampoline — load the two structs directly
    // from the byte pointers and call bz_decimal_cmp (normalized equality).
    bool isDecimal = ty && ty->kind == K::Primitive &&
                     ty->primitive == sema::PrimitiveType::Decimal && !ty->nullable;
    if (isDecimal) {
        // The key bytes are the raw %bz.decimal struct bytes; ptr arg is the key ptr.
        auto* cmpFn = runtime_.declare("bz_decimal_cmp", i32(), {ptrTy(), ptrTy()});
        llvm::Value* cmp = builder_.CreateCall(cmpFn,
            {fn->getArg(0), fn->getArg(1)}, "dec.eq.cmp");
        llvm::Value* eq = builder_.CreateICmpEQ(cmp, llvm::ConstantInt::get(i32(), 0));
        builder_.CreateRet(eq);
        builder_.restoreIP(savedIP);
        currentFn_ = savedFn;
        return fn;
    }
    llvm::Value* a = builder_.CreateLoad(lt, fn->getArg(0), "eq.a");
    llvm::Value* b = builder_.CreateLoad(lt, fn->getArg(1), "eq.b");
    bool isString = ty->kind == K::Primitive &&
                    ty->primitive == sema::PrimitiveType::String;
    // fix #2773 (rows A3/A4) / §8.3 / §8.4: a class/interface/`Object` key
    // compares by its §8.3 pair — "For classes, `=` always invokes `Equals`.
    // … classes customize equality by overriding `Equals`" — so dispatch the
    // vtable slot rather than falling to the plain pointer ICmp below, which
    // would silently ignore an override the hash trampoline DOES honour and
    // break §8.3's hash/equality agreement inside the table.
    // fix #6207 (spec §8.3 body-only-record row / stdlib §9.8, v0.338): the
    // equality half of `buildValueHashTrampoline`'s Range arm above, and it must
    // precede the `hasObjectHeaderEquality` dispatch below for the same reason —
    // that predicate classifies the `Class`-stamped `Range` builtin stub as a
    // reference. `emitRangeStorageEquals` is the ONE definition #4126 introduced,
    // already shared with the direct `r.Equals(other)` member and the box vtable
    // thunk, so the hash and equality halves read the same pair and §8.3's law
    // holds across the boxed, unboxed and dictionary-key spellings.
    if (isRangeType(ty)) {
        builder_.CreateRet(emitRangeStorageEquals(a, b));
        builder_.restoreIP(savedIP);
        currentFn_ = savedFn;
        return fn;
    }
    llvm::Value* eq =
        hasObjectHeaderEquality(ty) ? lowerObjectEquals(a, b) : nullptr;
    if (eq) {
        // (dispatched above)
    } else if (isString)
        eq = emitStringEq(a, b);                           // §4.6 content compare
    else if (lt->isFloatingPointTy()) {
        // fix #4586 / §4.3.1 (v0.306): a `double`/`float` DICT/SET KEY must
        // compare by the SAME reflexive `=` the language gives floats —
        // "NaN = NaN is true" — not raw IEEE `oeq`, which is false for
        // NaN-vs-NaN and would make `Set<double>.Contains`/
        // `Dictionary<double, V>.ContainsKey` answer false for a key the
        // scalar `=` operator (and §4.3.1's own rationale) say is present.
        // Mirrors the scalar `=` lowering (LlvmBackend_Exprs.cpp, `op == "="`)
        // and emitValueEquality's float arm (fix #1165, LlvmBackend_Layout.cpp):
        // oeq(a,b) OR (isNaN(a) AND isNaN(b)); ±0.0 stay equal because oeq is
        // already true for them. This trampoline previously used raw
        // `FCmpOEQ`, unlike the struct/array arm below which already routes
        // through emitValueEquality — so a `Guid` key got the reflexive rule
        // for free while a bare `double`/`float` key did not.
        llvm::Value* ieee_eq  = builder_.CreateFCmpOEQ(a, b, "feq");
        llvm::Value* a_is_nan = builder_.CreateFCmpUNO(a, a, "anan");
        llvm::Value* b_is_nan = builder_.CreateFCmpUNO(b, b, "bnan");
        llvm::Value* both_nan = builder_.CreateAnd(a_is_nan, b_is_nan, "abnan");
        eq = builder_.CreateOr(ieee_eq, both_nan, "feq_ref");
    } else if (lt->isStructTy() || lt->isArrayTy())
        // per §9.6 / stdlib §2.6 (#1464): a STRUCT- or ARRAY-shaped key — a
        // value-builtin like `Guid` ({i64,i64}), or an inline-array key —
        // compares STRUCTURALLY (field/bytewise), not via a raw ICmp on a
        // struct/array operand. `ICmpInst` accepts only int/ptr operands, so a
        // struct reaching `CreateICmpEQ` tripped `ICmpInst::AssertOK`. Route
        // through the canonical per-value equality helper (the same one the `=`
        // operator and record-field equality use), which recurses into the
        // struct's fields (guid → two i64 compares) — consistent with the hash
        // trampoline's structural fold.
        eq = emitValueEquality(a, b, ty);
    else if (ty->kind == K::Named && ty->declaration &&
             ty->declaration->kind == ast::TypeDeclKind::Enum)
        // per §10.5 (v0.183): an enum key compares via a user `Equals(E): bool`
        // if declared, else by underlying-integer equality (§8.3).
        eq = emitEnumEquals(a, b, ty->declaration);
    else if (isDateTimeValueRef(ty))
        // per stdlib §2.5 (#7716): tick equality, the Kind bits cleared --
        // the hash half (emitValueHashCode) clears them too.
        eq = emitValueEquality(a, b, ty);
    else
        eq = builder_.CreateICmpEQ(a, b);                  // int/bool/char/ptr
    builder_.CreateRet(eq);
    builder_.restoreIP(savedIP);
    currentFn_ = savedFn;
    return fn;
}

// fix #3488 / stdlib §4.17 / spec §14.2 (v0.283): the `int cmp(const void* a,
// const void* b)` thunk for a REFERENCE key/element, where `a`/`b` point at the
// stored key BYTES — for a class or interface key those bytes are the reference
// itself, so each argument is a `ptr*` and the thunk loads through it. The body
// dispatches the type's own `IComparable<T>.CompareTo`, which is what stdlib
// §4.17 names as the ordering authority: "Ordering is defined by `K`'s
// `IComparable<K>.CompareTo`".
//
// ⚠ THIS IS NOT A NEW CAPABILITY. #3428's commit body and #3488/#3489 both state
// that "there is no `CompareTo`-through-the-vtable comparator anywhere in the
// compiler". That was measured wrong: `Array<T>.Sort()` has built exactly this
// thunk since #1195 (`bz$classcmp$<C>`, class element) and #2768
// (`bz$ifacecmp$<I>`, interface element, via ensureIfaceCmpThunk), with the
// IDENTICAL `i32 (ptr, ptr)` slot-address ABI `buildSortedKeyComparator` needs.
// What was missing was the wiring, not the comparator. This function is the
// Sort() builder LIFTED OUT so that every caller shares one thunk per type —
// per the standing rule that a second spelling of an existing decision is the
// dominant defect generator here, the Sort() arm calls this rather than
// carrying its own copy, and so (since `narrow #3488`) does `Array<T>.Sorted()`,
// which had carried a THIRD, verbatim inline copy that #3488's own body
// asserted did not exist.
//
// Null for a reference type with no dispatchable `CompareTo`: `Object` (no
// declaration to search), and a class or interface that declares none. §4.17
// constrains `K: IComparable<K>`, but nothing checks that constraint for a
// builtin generic (#3490), so this arm is reachable and its callers must treat
// null as "not orderable" exactly as they already do for a record key.
llvm::Function* Emitter::buildObjectCompareToThunk(const sema::TypeRef* ty) {
    if (!ty || !hasObjectHeaderEquality(ty)) return nullptr;
    // `Object` is Kind::Primitive here — it has no declaration to search for a
    // `CompareTo`, and spec §8.1's declaration of it lists none (v0.283:
    // `GetType`/`Equals`/`GetHashCode`/`ToString`/`ReferenceEquals`, and
    // nothing else). An earlier revision of this line cited "stdlib §2.1" for
    // that fact; stdlib §2.1 is `Console`. The claim was right, the authority
    // was not.
    if (ty->kind != sema::TypeRef::Kind::Named || !ty->declaration) return nullptr;

    if (ty->declaration->kind == ast::TypeDeclKind::Interface) {
        // #2768's thunk, selected by the exact §14.2 rule-3 constraint
        // (selfComparableIfaceCompareTo) and dispatched through the §13 itable.
        if (sema::MethodSymbol* ifm = selfComparableIfaceCompareTo(ty))
            return ensureIfaceCmpThunk(ty->declaration, ifm);
        return nullptr;
    }

    // fix #9974 (spec §14.2 *Interface conformance* rule 2, §22.6, §11.2,
    // v0.361; stdlib §2.8 / §4.4): the overload whose parameter IS the
    // element type, NOT the first member of the name. `findMethodByName`
    // returns the first `CompareTo` it meets, and overloads are legal
    // (§22.6), so a `CompareTo(other: int)` declared before
    // `CompareTo(other: C)` was dispatched in the class thunk's place: the
    // `int` overload's ABI is `int CompareTo(ptr, i32)`, so the thunk
    // called it with the ELEMENT POINTER where the callee wanted an `i32`
    // and the IR verifier ABORTED the compiler. The `vtableSlot_` lookup
    // below follows the CHOSEN symbol, so the virtual arm dispatches the
    // self-typed overload's own slot.
    sema::MethodSymbol* cmpMs = classCompareToOverload(
        ctx_, ty->declaration,
        [&](sema::MethodSymbol* m) { return methodFns_.count(m) != 0; },
        [&](const sema::TypeSymbol* d) {
            return witnesses_->findMethodByName(d, "CompareTo");
        });
    if (!cmpMs || cmpMs->params.size() != 1) return nullptr;

    // fix #3512 (spec §2.8.3 rule 3, v0.283): the cache key is the
    // MODULE-QUALIFIED name, matching `ensureIfaceCmpThunk`'s interface arm
    // above (`bz$ifacecmp$` + mangledTypeName) and every other `bz$`/`vt$`/
    // `td$` symbol since #1488. It was #1195's UNQUALIFIED
    // `ty->declaration->name` until #3512: rule 3 states that "Two modules each
    // declaring a public type of the same name declare two unrelated types",
    // and two such types collapsed to ONE `bz$classcmp$Ord` here — so the
    // comparator built for whichever type reached this function FIRST was then
    // handed the other type's instances. Measured on 06551dd: two modules each
    // declaring `public class Ord: IComparable<Ord>` with OPPOSITE `CompareTo`
    // both sorted ascending (`Array.Sort`, `Array.Sorted` and
    // `SortedDictionary` iteration/`FirstKey`/`LastKey` alike), and with
    // DIFFERING FIELD LAYOUTS (a leading `string` against a leading `int`) the
    // shared thunk read one type's field at the other's offset and the program
    // SEGV'd (rc=139).
    //
    // The `SortedDictionary` half is why this is not merely an ordering bug:
    // `buildSortedObjectKeyIdentity` names its identity function after this one
    // (`bz$sortedobjkey$eq$` + this name), so the collision decided MAP
    // MEMBERSHIP too — the repro raised `ArgumentException` from an `Add` of a
    // key that was not present, §4.17's duplicate-key tier fired on two
    // distinct keys. Qualifying here fixes both, and the identity function
    // inherits the qualified name for free.
    //
    // Sharing is preserved exactly where it was intended: one thunk per TYPE,
    // so a program that both sorts an `Array<Ord>` and iterates a
    // `SortedDictionary<Ord, V>` still emits ONE.
    //
    // fix #3530 (§14.1 / §2.8.3 rules 3-4 / stdlib §4.4, v0.283): a CONSTRUCTED
    // generic class needs BOTH halves of rule 3's identity for a constructed
    // type — "a constructed generic type is identified by its generic's
    // identity plus the identities of its arguments" — and #3512/#3529 supplied
    // only the generic's half. `Array<Box<int>>` and `Array<Box<long>>` in one
    // program both mangled to `bz$classcmp$M.Box` and shared ONE thunk.
    // `gpNames.size() == genericArgs.size()` is the same concrete-instantiation
    // test RecordSubstGuard applies (LlvmBackend_Layout.cpp); a NON-generic
    // class fails it and keeps the pre-#3530 name byte-for-byte.
    const std::vector<std::string_view> gpNames =
        sema::genericParamNames(ty->declaration);
    const bool genericInst =
        !gpNames.empty() && gpNames.size() == ty->genericArgs.size();

    // Each argument is composed through the ACTIVE OUTER substitution FIRST,
    // via `TypeInstantiator::substitute` — the SAME call the sibling
    // generic-receiver site makes (LlvmBackend_Calls2.cpp, the #2192/#3020
    // arm), deliberately rather than a second spelling of it. Inside a
    // specialization of an OUTER generic, `Array<Box<T>>`'s argument is still
    // the bare parameter `T`, a TypeRef whose structural key ("UT<>;") is
    // identical for EVERY binding, so keying on the raw argument would rebuild
    // one level down exactly the collapse this fix removes — and in the
    // REGRESSION direction, because pre-#3530 every binding ran the placeholder
    // template while post-#3530 the first would mint a correct specialization
    // that the rest silently inherit.
    //
    // ⚠ A SHALLOW resolution is not enough, which is why this is not
    // `resolveTypeParamRef`: that helper returns its argument unchanged the
    // moment `declaration` is non-null, so it answers the same TypeRef for
    // `Box<Pair<T>>` at every binding of `T` (no recursion into a CONSTRUCTED
    // argument's own arguments), and it drops the `?` that `appendDescKey`
    // deliberately encodes, collapsing `Box<T?>` onto `Box<T>`.
    // `TypeInstantiator::substitute` does both — see its #2057 recursion arm
    // and its "Preserve `T?` nullability of the placeholder occurrence" copy —
    // and #2192/#3020 record that this exact collapse class ("collapsed every
    // `A<U>` onto ONE shared (erased) descriptor") already shipped once.
    //
    // An EMPTY outer environment (the ordinary top-level case) makes this the
    // identity, so a program with no enclosing generic is byte-identical.
    std::vector<const sema::TypeRef*> instArgs;
    if (genericInst) {
        instArgs.reserve(ty->genericArgs.size());
        for (const sema::TypeRef* a : ty->genericArgs)
            instArgs.push_back(
                types_->substitute(a, genericSubstSemaTy_));
    }

    std::string thunkName =
        std::string("bz$classcmp$") + type_identity::mangledTypeName(ty->declaration);
    for (const sema::TypeRef* a : instArgs)
        thunkName += "$" + descReadableMangle(a);

    // The cache is keyed on the STRUCTURAL identity (`descIdentityKey` — the
    // recursive encoding the per-monomorphization runtime descriptors and
    // buildSpecializedMethodFn's #1947 key already share), NOT on the emitted
    // name: `descReadableMangle` is explicitly cosmetic (it renders a type by
    // its SIMPLE name and lets LLVM uniquify a clash), so two distinct
    // instantiations can mangle alike — `Box<Outer1.Ord>` and `Box<Outer2.Ord>`,
    // the §11.6 shape #3529 fixed for the enclosing-type path — and a
    // name-keyed `getFunction` would then hand the second the first's thunk.
    // For a non-generic class `instArgs` is empty, so the key is that class's
    // declaration alone and the pre-#3530 sharing (one thunk per type across
    // Sort/Sorted/SortedDictionary) is preserved exactly.
    const std::string thunkKey = type_identity::descIdentityKey(ty->declaration, instArgs);
    if (auto cit = classCmpThunks_.find(thunkKey); cit != classCmpThunks_.end())
        return cit->second;

    auto* thunkTy = llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
    auto* fn = llvm::Function::Create(thunkTy, llvm::Function::InternalLinkage,
                                      thunkName, module_.get());
    // Publish BEFORE the body below can build a specialization: that emits a
    // whole method body, which may itself sort an `Array<Self>` and re-enter
    // here for the same type. (The pre-#3530 body emitted nothing, so the
    // pre-#3530 `getFunction` check could sit after the Create.)
    classCmpThunks_[thunkKey] = fn;
    auto* bb = llvm::BasicBlock::Create(llvm_, "entry", fn);
    // A LOCAL IRBuilder, not `builder_`: the thunk is emitted in the middle of
    // another function's lowering, and touching `builder_`/`currentFn_` here
    // would drag `propagateBB_`/`unwindTarget_` with it (the hazard
    // rejectUnimplementedComparerCtor documents for the comparer trampolines).
    llvm::IRBuilder<> thunkB(bb);
    llvm::Value* aPtr = thunkB.CreateLoad(ptrTy(), &*fn->arg_begin());
    llvm::Value* bPtr = thunkB.CreateLoad(ptrTy(), &*std::next(fn->arg_begin()));
    auto* cmpToTy = llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
    llvm::Value* result = nullptr;
    auto vsIt = vtableSlot_.find(cmpMs);
    if (vsIt != vtableSlot_.end()) {
        // Virtual dispatch through the receiver's vtable (field 0), per §12.
        llvm::Value* vtable = thunkB.CreateLoad(ptrTy(), aPtr);
        llvm::Value* slotPtr =
            thunkB.CreateGEP(ptrTy(), vtable, {thunkB.getInt32(vsIt->second)});
        llvm::Value* fnPtr = thunkB.CreateLoad(ptrTy(), slotPtr);
        result = thunkB.CreateCall(cmpToTy, fnPtr, {aPtr, bPtr});
    } else {
        auto fnIt = methodFns_.find(cmpMs);
        // findMethodByName already demands `methodFns_.count(ms)`, so the miss
        // arm is unreachable; keep it well-formed rather than trusting that.
        if (fnIt == methodFns_.end()) {
            classCmpThunks_.erase(thunkKey);
            fn->eraseFromParent();
            return nullptr;
        }
        // fix #3530 (§14.1 / stdlib §4.4, v0.283): for a GENERIC class,
        // `methodFns_[cmpMs]` is the UNSPECIALIZED TEMPLATE — the body emitted
        // with every type parameter at its placeholder lowering (`T` -> i32),
        // which the emitter itself documents as "never the call target — every
        // call binds the concrete substitution and routes to a specialization"
        // (emittingGenericTemplateBody_, LlvmBackend_impl.hpp). Calling it here
        // read every field of a `Box<long>` at the `Box<int>` OFFSETS: measured
        // on e57a1eb, `class Box<T>` with `Lead: T; V: int` had the template
        // load `V` at +0x10 (Lead as i32) where the instantiation's own
        // `Box$CompareTo$spec` loads it at +0x18, so `CompareTo` compared the
        // low half of `Lead` instead of `V` and `Array<Box<long>>.Sort()`
        // returned the array in INSERTION order with nothing diagnosed —
        // a stdlib §4.4 "in place" natural-order sort silently not performed.
        // The VIRTUAL arm above was already correct (the per-instantiation
        // `vt$<C>$specN` carries the specialized method), which is why only a
        // non-virtual `CompareTo` was affected.
        // fix #3566 (second shape, stdlib §4.17 / §2.8.3 rule 4, v0.306): the
        // `genericInst` gate asks whether the ELEMENT type is a constructed
        // generic, which is the right question only while the `CompareTo`
        // being specialized is declared by that element type. A NON-generic
        // class over a generic base — `class DPlain: GBase<long>` — has no
        // generic params of its own, so `genericInst` is false and the
        // placeholder template was called: measured `first=3 last=2 count=3`
        // (insertion order) on the identical `SortedDictionary` repro. The
        // layout that matters belongs to `GBase<long>`, not to `DPlain`.
        // `specializedClassCompareToFn` resolves the base's parameters from
        // the base CLAUSE in that case, so the element type need not be
        // generic at all; `instArgs` and `gpNames` are both empty here, which
        // its own `instArgs.size() != gpNames.size()` guard admits, and the
        // thunk name and cache key (`descIdentityKey(decl, {})`) are the
        // pre-#3530 one-thunk-per-type form, unchanged.
        llvm::Function* target = nullptr;
        if (genericInst || (cmpMs->parent && ty->declaration &&
                            cmpMs->parent != ty->declaration))
            target = specializedClassCompareToFn(ty, cmpMs, gpNames, instArgs,
                                                 fnIt->second);
        if (!target) target = fnIt->second;
        result = thunkB.CreateCall(target->getFunctionType(), target,
                                   {aPtr, bPtr});
    }
    thunkB.CreateRet(result);
    return fn;
}


// fix #3530 (§14.1 / §2.8.3 rule 4 monomorphization, v0.283): the
// `CompareTo` body MONOMORPHIZED for one concrete instantiation of a generic
// class, for buildObjectCompareToThunk to call in place of the placeholder
// template. Null when the shape is not one this thunk's ABI can carry, in
// which case the caller keeps the pre-#3530 template call — a fallback that is
// no worse than the behaviour it replaces and cannot introduce a new mis-typed
// call.
//
// The substitution install is the same param<->arg binding RecordSubstGuard and
// the generic-class RECEIVER path (LlvmBackend_Layout.cpp's computed-accessor
// prolog, #3143) perform, and it consumes the caller's ALREADY-COMPOSED
// `instArgs` — the `TypeInstantiator::substitute` results that also keyed the
// thunk's name and cache entry — so the name, the cache key and the emitted
// body cannot disagree about which instantiation this is. RecordSubstGuard
// itself is not reused: it deliberately admits only Record and Choice
// declarations, and widening its kind filter would change every one of its
// dozen existing call sites that can be handed a class TypeRef.
llvm::Function* Emitter::specializedClassCompareToFn(
        const sema::TypeRef* ty, sema::MethodSymbol* ms,
        const std::vector<std::string_view>& gpNames,
        const std::vector<const sema::TypeRef*>& instArgs,
        llvm::Function* templateFn) {
    // fix #3566 (stdlib §4.17 / spec §2.8.3 rule 4 / §14.1, v0.306) — AN
    // INHERITED `CompareTo` IS NOW SPECIALIZED, not declined.
    //
    // `findMethodByName` walks the base chain, so `ms` can belong to a BASE
    // class whose body reads the BASE's type-parameter names — while `gpNames`
    // are the DERIVED class's. For `class GBase<T>` / `class Derived<U>:
    // GBase<U>`, installing {"U" -> long} leaves `GBase`'s `T` unbound, so the
    // "specialization" lowered `GBase`'s `T`-typed fields at the i32
    // placeholder and came out INSTRUCTION-IDENTICAL to the template. #3530
    // therefore silently did nothing for that shape, and #3566 declined it
    // outright rather than emit a body that was still effectively a template.
    //
    // MEASURED consequence of the decline (on integration HEAD 00e10c0e, the
    // issue's own repro): `SortedDictionary<Derived<long>, int>` with keys
    // inserted 3, 1, 2 printed `first=3 last=2 count=3` — insertion order, i.e.
    // the comparator answered garbage for every pair. stdlib §4.17 makes
    // `K`'s `IComparable<K>.CompareTo` the ordering authority AND the key
    // identity ("two keys are the same key exactly when `CompareTo` returns
    // 0"), so a comparator reading the wrong field offsets decides both
    // ITERATION ORDER and MAP MEMBERSHIP. Silent wrong answer, rc=0.
    //
    // THE FIX is the one #3566 proposes, and it reuses the walk that already
    // exists rather than adding a second spelling of it (LANE_RULES §6):
    // `computeAncestorGenericSubst` walks `ty->declaration`'s base chain up to
    // `ms->parent`, composing each level's `baseTypeRefs[i]->genericArgs`
    // through the substitution built so far, and fills both maps keyed by the
    // ANCESTOR's parameter names. It is the same authority `fieldAddr`'s
    // inherited-field branch uses (#2840/#585), so the body is lowered against
    // exactly the offsets the field reads use. It is called BEFORE the new maps
    // are installed, so its own seed composes through the still-active outer
    // substitution (the transitive `Outer<X>` case, #2202).
    //
    // The thunk NAME and CACHE KEY keep using the DERIVED class's `instArgs`
    // — correct, because the thunk is per derived instantiation; only the
    // substitution the BODY is built under moves to the base's names.
    if (!ms->parent || !ty->declaration) return nullptr;
    const bool inheritedCompareTo = (ms->parent != ty->declaration);
    // The thunk loads two `ptr`s and calls `i32 (ptr, ptr)`. The TEMPLATE's
    // own shape decides whether the specialization can carry that call.
    //
    // fix #10020 (spec §14.1 *Instantiation and its site* / §14.2 *Interface
    // conformance* rule 1, stdlib §4.4 / §2.8, v0.361): a `CompareTo(other:
    // T)` declared by a GENERIC base and INHERITED by the element lowers its
    // parameter to the i32 PLACEHOLDER in the erased template, while the
    // SPECIALIZATION at the element's own instantiation takes the BOUND type
    // — a class, hence a `ptr`. So the placeholder shape is ADMITTED here,
    // and the SPECIALIZATION's own shape — re-derived under the ancestor
    // substitution, and checked after the body is built — is what decides.
    // That is the same discipline #8272's collection path uses: the
    // ordering call must reach `B2<Item2>.CompareTo(other: Item2)`, never
    // the erased `B2<T>.CompareTo(other: T)`.
    //
    // The `other: Self` shape (a class-typed parameter) lowers to a `ptr` in
    // the template exactly as in the specialization, so it is unaffected.
    llvm::FunctionType* tft = templateFn ? templateFn->getFunctionType()
                                         : nullptr;
    if (!tft || tft->getNumParams() != 2 || tft->isVarArg() ||
        !tft->getReturnType()->isIntegerTy(32) ||
        !tft->getParamType(0)->isPointerTy())
        return nullptr;
    const bool templateTakesPointer = tft->getParamType(1)->isPointerTy();
    // The placeholder shape is only meaningful for an INHERITED member of a
    // GENERIC base: that is the shape whose compiled body IS the erased
    // template, and whose specialization the ancestor substitution composes.
    // A member the element declares ITSELF, and a member of a non-generic
    // base, are declined here exactly as before.
    if (!templateTakesPointer &&
        (!inheritedCompareTo || sema::genericParamCount(ms->parent) == 0))
        return nullptr;
    if (symbol_queries::isStaticMethod(ms)) return nullptr;  // `this` is the thunk's first arg

    CallableInfo ci;
    if (!callableInfo(ms, ci)) return nullptr;  // abstract / no AST body

    if (instArgs.size() != gpNames.size()) return nullptr;
    auto savedSubst = genericSubst_;
    auto savedSemaTy = genericSubstSemaTy_;
    std::unordered_map<std::string_view, llvm::Type*> newSubst;
    std::unordered_map<std::string_view, const sema::TypeRef*> newSema;
    if (inheritedCompareTo) {
        // fix #3566: the body reads the DECLARING BASE's parameter names.
        // `computeAncestorGenericSubst` re-derives them POSITIONALLY from each
        // base clause, so a renamed parameter (`Derived<U>: GBase<U>`, body
        // reading `T`) resolves exactly as an identically-spelled one does; a
        // shared spelling never reaches it by name. It returns false when the
        // ancestor is non-generic or the chain could not pin every parameter —
        // and in both cases declining is still the honest answer: the template
        // is then either already correct (nothing to substitute) or we cannot
        // prove what to substitute, which is #3530's own "no worse than the
        // behaviour it replaces" fallback.
        if (!computeAncestorGenericSubst(ty, ms->parent, newSubst, newSema))
            return nullptr;
    } else {
        // Both halves come from the caller's composed `instArgs`, in the
        // lockstep order the sibling site uses (`newSubst[p] =
        // lowerTypeRef(argSema); newSema[p] = argSema;`), so the LLVM and sema
        // maps cannot desync — the desync #3020 records as corrupting the
        // buildSpecializedMethodFn cache key.
        for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
            newSubst[gpNames[gi]] = lowerTypeRef(instArgs[gi]);
            newSema[gpNames[gi]] = instArgs[gi];
        }
    }
    if (!templateTakesPointer) {
        // fix #10020: the DECLARED parameter must be the ANCESTOR's own type
        // parameter — `CompareTo(other: T)` in `class B2<T>` — so that the
        // ancestor substitution binds it and the specialization's parameter
        // is the BOUND type. A parameter of any other declared type
        // (`other: int`) does not move under the substitution, so the
        // specialization would be built with a `ptr` parameter its body does
        // not read as one; declining HERE (before the body is emitted) leaves
        // the pre-#10020 behaviour untouched rather than emitting a body
        // whose shape does not match its call.
        //
        // The check reads the DECLARATION's spelling (`ci.params`), not a
        // second resolution of it: the parameter's type must be spelled as
        // one of the ancestor's OWN type parameters, and the substitution's
        // LLVM half must lower that parameter to a POINTER — the thunk calls
        // the comparator with the ELEMENT POINTER.
        std::string_view declaredParamTypeParam;
        if (ci.params && ci.params->size() == 1) {
            const ast::Type* pt = (*ci.params)[0].type.get();
            if (pt && pt->kind == ast::TypeKind::Named && !pt->nullable &&
                pt->name && pt->name->parts.size() == 1)
                declaredParamTypeParam = pt->name->parts[0];
        }
        bool isAncestorTypeParam = false;
        for (std::string_view n : sema::genericParamNames(ms->parent))
            if (n == declaredParamTypeParam) { isAncestorTypeParam = true; break; }
        if (!isAncestorTypeParam) return nullptr;
        auto lit = newSubst.find(declaredParamTypeParam);
        if (lit == newSubst.end() || !lit->second->isPointerTy())
            return nullptr;
    }
    genericSubst_ = std::move(newSubst);
    genericSubstSemaTy_ = std::move(newSema);
    // buildSpecializedMethodFn caches on (ms, subst, identity keys, paramTys),
    // so an instantiation whose `CompareTo` was already specialized for an
    // ordinary source-level call is REUSED rather than emitted twice; it also
    // saves and restores the whole builder/state-machine context itself, which
    // is what makes it safe to call from the middle of another body's lowering.
    llvm::Function* specFn =
        buildSpecializedMethodFn(ms, ci, {ptrTy(), ptrTy()});
    genericSubst_ = std::move(savedSubst);
    genericSubstSemaTy_ = std::move(savedSemaTy);
    if (!specFn) return nullptr;
    // The RETURN type is the one shape the template pre-check cannot settle: it
    // is re-derived from the declared return type UNDER the substitution, so a
    // `CompareTo(): T` bound to `long` is `i32` on the template and `i64` here.
    // The PARAMETER shapes are settled the same way for the fix #10020
    // placeholder shape — the specialization's own parameters are what the
    // thunk's call must match — so unlike the `other: Self` shape (whose
    // parameter does not move under the substitution, and is therefore settled
    // by the template pre-check above) this check necessarily runs AFTER the
    // body is built, and declining leaves an unused internal function in the
    // module (harmless — nothing references it — but it is not the "no dead
    // body" the parameter pre-check gives).
    llvm::FunctionType* sft = specFn->getFunctionType();
    if (sft->getNumParams() != 2 || !sft->getReturnType()->isIntegerTy(32) ||
        !sft->getParamType(0)->isPointerTy() ||
        !sft->getParamType(1)->isPointerTy())
        return nullptr;
    return specFn;
}

// fix #9444 (spec §14.2 *Interface conformance* rule 2 and §22.6, v0.361;
// stdlib §2.8): the `IComparable<T>.CompareTo` lookup this file's comparator thunks share
// with the SELECTOR `Min`/`Max` arm — `selfCompareToOverload` — lives in
// LlvmBackend_CompareTo.hpp: ONE spelling of "the overload whose parameter IS
// the declaring type", so the thunks and the selector arm cannot disagree
// (fix #9976, which found the selector arm still holding its own copy).

// fix #3740 (stdlib §4.18 / §14.2, v0.291): is `ty` a RECORD that declares a
// dispatchable single-parameter `CompareTo`? A PURE predicate (no IR side
// effects — mirrors `hasObjectHeaderEquality`'s role for the class/interface
// exception in `genericBackingType`). Deliberately independent of
// `recordTypeOfRef`, which requires the record to be auto-hashable (§9.2): a
// non-auto-hashable record (e.g. one with an explicit field declaration, not
// an auto-property) can still be `IComparable<T>`-ordered — stdlib §4.18
// requires only `T: IComparable<T>`, not hashability — so this predicate must
// admit exactly the shape `recordTypeOfRef` excludes.
//
// review fix (#3740, silent-wrong-identity finding): a GENERIC record is
// EXCLUDED here too, matching `buildRecordCompareToThunk`'s own exclusion —
// the two must agree, because this predicate is `genericBackingType`'s
// ELIGIBILITY gate and the thunk is the only thing that can make that
// eligibility SOUND. Before this line, a non-auto-hashable generic record
// with `CompareTo` was eligibility-wise ADMITTED here while the thunk
// builder declined it: `genericBackingType` returned non-null, `lowerNew`
// built the dict table via `buildValueHashTrampoline`/`buildValueEqTrampoline`
// (the STRUCTURAL fallback, since `recordTypeOfRef` also declines a
// non-auto-hashable record), `buildSortedObjectKeyIdentity` then found
// `buildRecordCompareToThunk` null (generic) and left that structural pair
// UNCHANGED — so the SortedSet silently ordered/deduped by STRUCTURAL
// equality instead of `CompareTo`-equality. MEASURED: a
// `record BadG<T>: IComparable<BadG<T>>` with a class-typed `Item: R` field
// and a `Payload: T` field, `CompareTo` comparing only `Item.V` — two
// elements with equal `Item.V` but different `Payload` landed as TWO
// entries (`Count` == 2) where §4.18 ("adding an equal element leaves the
// set unmodified") requires ONE. That is a loud-crash-to-quiet-wrong-answer
// regression relative to the pre-#3740 behavior (a compiler abort), which
// this project treats as strictly worse than the crash it replaced. With
// this exclusion, `genericBackingType` declines a generic record exactly as
// it did before #3740, and the pre-existing loud paths (the #2974
// construction-time degrade, or — for a borrowed-parameter receiver with no
// construction — the residual malformed-IR crash #3865 already tracks for
// every non-eligible record shape) fire instead of a silent wrong answer.
// Monomorphizing a generic record's `CompareTo` (`buildRecordCompareThunk`
// learning to handle it, the alternative this fix declines) is a
// self-contained follow-up, not attempted here: no test in this lane
// exercises it, and the conservative, narrow fix is to keep the two
// predicates in agreement rather than teach the thunk a new capability.
bool Emitter::recordHasDispatchableCompareTo(const sema::TypeRef* ty) const {
    if (!ty || ty->kind != sema::TypeRef::Kind::Named || !ty->declaration ||
        ty->declaration->kind != ast::TypeDeclKind::Record)
        return false;
    if (!sema::genericParamNames(ty->declaration).empty()) return false;
    // fix #9444: the overload that takes the record itself, not the first
    // `CompareTo` by name.
    return selfCompareToOverload(ctx_, ty->declaration,
                                 [&](sema::MethodSymbol* m) {
                                     return methodFns_.count(m) != 0;
                                 }) != nullptr;
}

// fix #3740 (stdlib §4.18 / §14.2, v0.291): the record analogue of
// `buildObjectCompareToThunk` above — a `CompareTo`-dispatch comparator thunk
// `int cmp(const void* a, const void* b)` for a RECORD element/key. Unlike a
// class/interface key (whose stored bytes ARE the reference, so the ABI is
// `ptr*` and the caller/callee spill through an extra indirection), a
// record's stored key/element bytes are its own INLINE struct value — the
// same layout `buildRecordHashTrampoline`/`buildRecordEqTrampoline` read — so
// `a`/`b` here are direct pointers to the record and no vtable dispatch
// applies: records are not polymorphic (CG29). `this` passes by pointer
// (§9.4/CG29, forwarded unchanged — `a` is already that address) and the
// second operand by value (loaded from `b`), the identical receiver/argument
// shape `Math.Min`'s pre-existing record-`CompareTo` dispatch builds inline
// (`comparableCompareTo`/`emitCompareToCmp`, LlvmBackend_Calls.cpp) — reused
// here as one shared thunk rather than re-derived per call site.
//
// A LOCAL IRBuilder, not `builder_` — mirrors `buildObjectCompareToThunk`:
// this thunk is built mid-lowering of another function, and touching
// `builder_`/`currentFn_` would drag `propagateBB_`/`unwindTarget_` with it
// (the same hazard `rejectUnimplementedComparerCtor` documents for the
// comparer trampolines). A DIRECT call to the compiled body, not
// `emitMethodCall`, for the identical reason.
//
// Null for a non-record, a record with no single-parameter `CompareTo`, or a
// GENERIC record — monomorphizing a generic record's `CompareTo` the way
// `specializedClassCompareToFn` does for a generic class is deliberately out
// of scope here (no test in this fix exercises it); the caller treats null as
// "not orderable", exactly as it already does for every other reference-type
// residual (#3490). The generic exclusion lives SOLELY in
// `recordHasDispatchableCompareTo` (the entry gate immediately below) —
// review fix (#3740): this function used to carry its OWN second copy of
// that same exclusion, and the eligibility predicate `genericBackingType`
// consults did NOT share it, so a generic record was ADMITTED at
// eligibility while DECLINED here — a silent-wrong-identity gap (see that
// predicate's comment). One spelling, not two, is what keeps them agreeing.
llvm::Function* Emitter::buildRecordCompareToThunk(const sema::TypeRef* ty) {
    if (!recordHasDispatchableCompareTo(ty)) return nullptr;
    const sema::TypeSymbol* rec = ty->declaration;
    // fix #9444 (§14.2 rule 2 / §22.6, v0.360): the overload whose parameter
    // IS the record, not the first `CompareTo` by name.
    sema::MethodSymbol* cmpMs = selfCompareToOverload(
        ctx_, rec,
        [&](sema::MethodSymbol* m) { return methodFns_.count(m) != 0; });
    if (!cmpMs) return nullptr;
    auto fnIt = methodFns_.find(cmpMs);
    // `findMethodByName` already demands `methodFns_.count(ms)`; kept
    // well-formed rather than trusting that (mirrors buildObjectCompareToThunk).
    if (fnIt == methodFns_.end()) return nullptr;

    std::string thunkName = std::string("bz$reccmp$") + type_identity::mangledTypeName(rec);
    if (auto* existing = module_->getFunction(thunkName)) return existing;

    llvm::StructType* st = recordStruct(rec);
    auto* fty = llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
    auto* fn = llvm::Function::Create(fty, llvm::Function::InternalLinkage,
                                      thunkName, module_.get());
    auto* bb = llvm::BasicBlock::Create(llvm_, "entry", fn);
    llvm::IRBuilder<> thunkB(bb);
    llvm::Value* thisPtr = &*fn->arg_begin();
    llvm::Value* bVal =
        thunkB.CreateLoad(st, &*std::next(fn->arg_begin()), "cmp.b");
    llvm::Value* result =
        thunkB.CreateCall(fnIt->second, {thisPtr, bVal}, "cmp.result");
    thunkB.CreateRet(result);
    return fn;
}

// fix #8652 (spec §10.5 *Ordering*, stdlib §4.4 / §2.8, v0.360): the ENUM
// analogue of `buildRecordCompareToThunk` above — a `CompareTo`-dispatch
// comparator thunk `int cmp(const void* a, const void* b)` for an ENUM
// element/key.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §10.5 *Ordering* (v0.360): "An enum has no intrinsic ordering. […]
//     An enum that wants an order states it: at the use, by comparing the
//     underlying values explicitly (`int(a) < int(b)`); on the type, by
//     declaring the four-operator group, whose bodies are the order; or, for
//     interface-constrained generics such as `Sort` and `OrderBy`, by
//     implementing `IComparable<E>` as above." — so an enum that implements
//     `IComparable<E>` and declares the member (spec §10.4's
//     `enum Priority: IComparable<Priority>` example) is ordered by THAT
//     member wherever an `IComparable<T>` order is required — `Sort()`,
//     `Sorted()` and `OrderBy` alike.
//   * stdlib §4.4 declares, on `Array<T>`:
//         public method Sort() where T: IComparable<T>;                  // in place
//         public method Sorted(): owned Array<T> where T: IComparable<T>; // fresh copy
//     and states of the parameterless natural-order form: "for a concrete
//     element type the natural-order comparer is that type's own `CompareTo`
//     (for example `int.CompareTo`)".
//   * stdlib §2.8 declares `IComparable<T>`, which gives that member its
//     meaning: "`a.CompareTo(b)` returns a
//     negative number if `a < b`, zero if equal, a positive number if
//     `a > b`".
//
// THE ABI. An enum is a VALUE type whose representation IS its underlying
// integer (§10.3, CG24/CG30): the element slot holds that integer INLINE and
// an enum's instance methods take the enum VALUE as `this` (CG30 / §10.3 —
// the method declaration in `LlvmBackend_Setup.cpp`), so the thunk loads both
// operands out of their slots and calls the compiled body DIRECTLY. No
// vtable dispatch applies: enums are not polymorphic (CG29), and spec §10.4
// requires the enum ITSELF to declare the interface's members, so there is no
// inherited `CompareTo` to dispatch to.
//
// ONE spelling: the LINQ `OrderBy`/`ThenBy` key path (#8384) and the
// `Array<T>.Sort()` / `Array<T>.Sorted()` element path (#8652) share this
// builder, exactly as `buildObjectCompareToThunk` / `buildRecordCompareToThunk`
// are shared — a second spelling of one decision is this codebase's dominant
// defect generator (narrow #3488's own note). The thunk's name is
// MODULE-QUALIFIED (§2.8.3 rule 3 — `mangledTypeName`), so two modules'
// same-named enums do not collapse onto one thunk.
//
// Null for a non-enum, a NULLABLE enum (its slot holds the §19.3 nullable
// CARRIER — `{i8 hasValue; T value}` — not the value, so there is no
// single-width value to load), an enum that declares no single-parameter
// `CompareTo`, and an enum whose `CompareTo` does not take the enum itself.
llvm::Function* Emitter::buildEnumCompareToThunk(const sema::TypeRef* ty) {
    if (!ty || ty->kind != sema::TypeRef::Kind::Named || !ty->declaration ||
        ty->declaration->kind != ast::TypeDeclKind::Enum)
        return nullptr;
    if (ty->nullable) return nullptr;
    const sema::TypeSymbol* en = ty->declaration;
    // fix #9444 (§14.2 rule 2 / §22.6, v0.360): the overload whose parameter
    // IS the enum, not the first `CompareTo` by name (for an `int`-backed
    // enum `CompareTo(other: int)` and `CompareTo(other: E)` share a lowered
    // signature, so the ABI check below cannot tell them apart).
    sema::MethodSymbol* cmpMs = selfCompareToOverload(
        ctx_, en,
        [&](sema::MethodSymbol* m) { return methodFns_.count(m) != 0; });
    if (!cmpMs) return nullptr;
    auto fnIt = methodFns_.find(cmpMs);
    if (fnIt == methodFns_.end() || !fnIt->second) return nullptr;
    llvm::Type* et = enumLlvmType(en);
    llvm::FunctionType* cft = fnIt->second->getFunctionType();
    // The COMPILED signature IS the §2.8 shape check: an enum's `this` is the
    // enum VALUE and its one operand is the enum VALUE, so a `CompareTo` whose
    // parameter is some OTHER type does not match the interface's member
    // (spec §14.2 *Interface conformance* rule 2) and does not compile to this
    // signature — it is declined here rather than called with the wrong ABI.
    if (!et || cft->getNumParams() != 2 || cft->getParamType(0) != et ||
        cft->getParamType(1) != et || !cft->getReturnType()->isIntegerTy(32))
        return nullptr;
    std::string name = std::string("bz$enumcmp$") + type_identity::mangledTypeName(en);
    if (llvm::Function* existing = module_->getFunction(name))
        return existing;
    auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
    auto* fn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                      name, module_.get());
    auto* bb = llvm::BasicBlock::Create(llvm_, "entry", fn);
    // A LOCAL IRBuilder, not `builder_` — mirrors `buildObjectCompareToThunk`
    // and `buildRecordCompareToThunk`: the thunk is built mid-lowering of
    // another function, and touching `builder_`/`currentFn_` here would drag
    // `propagateBB_`/`unwindTarget_` with it (the hazard
    // `buildObjectCompareToThunk`'s own comment records).
    llvm::IRBuilder<> eb(bb);
    llvm::Value* av = eb.CreateLoad(et, fn->getArg(0), "ka");
    llvm::Value* bv = eb.CreateLoad(et, fn->getArg(1), "kb");
    eb.CreateRet(eb.CreateCall(fnIt->second, {av, bv}, "cmp.result"));
    return fn;
}

// fix #8140 (stdlib §5.1 / §2.8, spec §14.1 / §14.2, v0.355): the
// comparator thunk for a GENERIC RECORD element — the record analogue of
// `specializedClassCompareToFn` (the generic CLASS's monomorphized
// `CompareTo`).
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §5.1 (v0.355) declares the no-selector form as
//         public extension IEnumerable<T> where T: IComparable<T>
//           public method Min(): T;              // InvalidOperationException if empty
//           public method Max(): T;              // InvalidOperationException if empty
//     so the no-selector `Min()`/`Max()` orders by the ELEMENT's own
//     `IComparable<T>.CompareTo` (stdlib §2.8: `method CompareTo(other: T):
//     int;`).
//   * spec §14.2 *Interface conformance* rule 2 (v0.355) admits a RECORD that
//     lists the interface in its inheritance clause and declares the matching
//     members — so a GENERIC record `W<T>: IComparable<W<T>>` conforms at
//     EVERY instantiation, and `Array<W<string>>.Min()` is a legal call.
//   * spec §14.1 *Instantiation and its site* (v0.355): "An instantiation of a
//     generic declaration is the constructed type or constructed member
//     obtained by substituting type arguments for its type parameters" — so
//     the `CompareTo` that orders `W<string>` is the one MONOMORPHIZED at
//     `W<string>`, reading the element at `W<string>`'s own layout.
//
// THE DEFECT. `buildRecordCompareToThunk` above DECLINES a generic record —
// its gate `recordHasDispatchableCompareTo` excludes one ("Monomorphizing a
// generic record's `CompareTo` … is a self-contained follow-up, not attempted
// here") — so the no-selector `Min()`/`Max()` arm fell through to the NUMERIC
// path, which compares the element (a struct) against an `i32` accumulator:
//     Both operands to ICmp instruction are not of the same type!
//       %25 = icmp slt %"record.W$spec0" %22, i32 %24
// and the compiler ABORTED ("IR verification failed (malformed IR emitted)")
// on a program stdlib §5.1 admits.
//
// THE FIX. Monomorphize the record's `CompareTo` at the element's own
// instantiation and order through it. The monomorphization is NOT a new
// mechanism: this asks `buildSpecializedMethodFn` — the ONE generic-method
// instantiation path — for the body under the substitution, exactly as
// `specializedClassCompareToFn` does for a generic CLASS (which is why the
// class analogue exists at all: #3530's `methodFns_[cmpMs]` is the ERASED
// TEMPLATE, whose `T`-typed fields sit at the placeholder offsets).
//
// ⚠ SCOPE. This builder serves the no-selector `Min()`/`Max()` arm ONLY.
// `buildRecordCompareToThunk` and `recordHasDispatchableCompareTo` are
// UNCHANGED, so the sorted-collection family keeps its measured behaviour for
// a generic record (#3740's eligibility agreement) and this fix cannot move
// it.
//
// A LOCAL IRBuilder, not `builder_` — the same discipline
// `buildRecordCompareToThunk` above uses: this thunk is built mid-lowering
// of another function, and touching `builder_`/`currentFn_` here would drag
// `propagateBB_`/`unwindTarget_` with it.
llvm::Function* Emitter::buildGenericRecordCompareToThunk(
        const sema::TypeRef* ty) {
    if (!ty || ty->kind != sema::TypeRef::Kind::Named || ty->nullable)
        return nullptr;
    const sema::TypeSymbol* rec = ty->declaration;
    if (!rec || rec->kind != ast::TypeDeclKind::Record) return nullptr;
    // A GENERIC record only: a non-generic one is `buildRecordCompareToThunk`'s
    // shape (and that builder's thunk is already correct), so this one
    // declines it rather than minting a second thunk for the same type.
    const std::vector<std::string_view> gpNames =
        sema::genericParamNames(rec);
    if (gpNames.empty() || gpNames.size() != ty->genericArgs.size())
        return nullptr;
    // fix #9444 (§14.2 rule 2 / §22.6, v0.360): the overload whose parameter
    // IS the record (`CompareTo(other: W<T>)`), not the first by name. The
    // helper already checks the §2.8 shape the `formal` test below used to.
    sema::MethodSymbol* cmpMs = selfCompareToOverload(
        ctx_, rec,
        [&](sema::MethodSymbol* m) { return methodFns_.count(m) != 0; });
    if (!cmpMs) return nullptr;
    if (symbol_queries::isStaticMethod(cmpMs)) return nullptr;  // `this` is the thunk's first arg
    // The §2.8 `IComparable<T>` shape: the single parameter must BE the record
    // (`CompareTo(other: W<T>)`), because the thunk's second operand is the
    // record's own bytes, passed BY VALUE (§9.4/CG29). A `CompareTo` whose
    // parameter is some OTHER type does not match the interface's member
    // (spec §14.2 rule 2: the record must "declare matching members"), and
    // lowering it through this ABI would type the callee's parameter wrongly
    // — so it is declined here, exactly as a record with no `CompareTo` at
    // all is.
    const auto* ps =
        dynamic_cast<const sema::ParameterSymbol*>(cmpMs->params[0]);
    if (!ps) return nullptr;
    const sema::TypeRef* formal = ps->declType
                                      ? ctx_.resolvedType(*ps->declType)
                                      : ps->resolvedDeclType;
    if (!formal || formal->nullable ||
        formal->kind != sema::TypeRef::Kind::Named ||
        formal->declaration != rec)
        return nullptr;
    CallableInfo ci;
    if (!callableInfo(cmpMs, ci)) return nullptr;  // abstract / no AST body

    // The type arguments, composed through the ACTIVE OUTER substitution
    // FIRST — the same `TypeInstantiator::substitute` the sibling class thunk
    // uses (#2192/#3020): inside a specialization of an OUTER generic, `W<T>`'s
    // argument is still the bare parameter `T`, whose structural key is
    // identical for EVERY binding.
    std::vector<const sema::TypeRef*> instArgs;
    instArgs.reserve(ty->genericArgs.size());
    for (const sema::TypeRef* a : ty->genericArgs)
        instArgs.push_back(types_->substitute(a, genericSubstSemaTy_));

    // The cache key is the STRUCTURAL identity (`descIdentityKey`), not the
    // emitted name: `descReadableMangle` is cosmetic, so two distinct
    // instantiations can mangle alike and a name-keyed lookup would hand the
    // second the first's thunk.
    const std::string thunkKey = type_identity::descIdentityKey(rec, instArgs);
    auto kit = genericRecCmpThunks_.find(thunkKey);
    if (kit != genericRecCmpThunks_.end()) return kit->second;

    // Install the substitution and ask the ONE generic-method instantiation
    // path for the `CompareTo` body at this instantiation. The LLVM and sema
    // maps are filled in lockstep (the sibling site's discipline), so they
    // cannot desync.
    auto savedSubst = genericSubst_;
    auto savedSema = genericSubstSemaTy_;
    std::unordered_map<std::string_view, llvm::Type*> newSubst;
    std::unordered_map<std::string_view, const sema::TypeRef*> newSema;
    for (std::size_t gi = 0; gi < gpNames.size(); ++gi) {
        newSubst[gpNames[gi]] = lowerTypeRef(instArgs[gi]);
        newSema[gpNames[gi]] = instArgs[gi];
    }
    genericSubst_ = std::move(newSubst);
    genericSubstSemaTy_ = std::move(newSema);
    // The element's OWN struct at this instantiation (§14.1) — the same one
    // the Min/Max arm loads the element at (`lowerTypeRef` of the element
    // TypeRef installs the same substitution and asks `recordStruct` for the
    // same per-field-type-vector cached struct).
    llvm::StructType* elemSt = recordStruct(rec);
    // `this` by pointer (§9.4/CG29) and the second operand BY VALUE — the
    // record method's own ABI, the one `buildRecordCompareToThunk` above
    // calls.
    llvm::Function* specFn =
        buildSpecializedMethodFn(cmpMs, ci, {ptrTy(), elemSt});
    genericSubst_ = std::move(savedSubst);
    genericSubstSemaTy_ = std::move(savedSema);
    if (!specFn) return nullptr;

    // The thunk: `int cmp(const void* a, const void* b)` — the SAME ABI as
    // `buildRecordCompareToThunk` above (a record's stored bytes ARE its own
    // inline struct value, so `a`/`b` are DIRECT pointers to the record: no
    // vtable dispatch applies — records are not polymorphic (CG29)).
    std::string thunkName = std::string("bz$reccmp$") + type_identity::mangledTypeName(rec);
    for (const sema::TypeRef* a : instArgs)
        thunkName += "$" + descReadableMangle(a);
    auto* fty = llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
    auto* fn = llvm::Function::Create(fty, llvm::Function::InternalLinkage,
                                      thunkName, module_.get());
    genericRecCmpThunks_[thunkKey] = fn;
    auto* bb = llvm::BasicBlock::Create(llvm_, "entry", fn);
    llvm::IRBuilder<> thunkB(bb);
    llvm::Value* thisPtr = &*fn->arg_begin();
    llvm::Value* bVal =
        thunkB.CreateLoad(elemSt, &*std::next(fn->arg_begin()), "cmp.b");
    llvm::Value* result =
        thunkB.CreateCall(specFn, {thisPtr, bVal}, "cmp.result");
    thunkB.CreateRet(result);
    return fn;
}

// fix #3488 / stdlib §4.17 (v0.283): the stored-identity pair for a REFERENCE
// key of a `SortedDictionary<K, V>`.
//
// §4.17 states the rule outright — "Two keys are the same key exactly when
// `CompareTo` returns `0`" — and names the ordering authority in the same
// paragraph: "Ordering is defined by `K`'s `IComparable<K>.CompareTo`". The
// generic-key table's ordinary pair for a class/interface key is #2773's §8.3
// `Equals`/`GetHashCode`, i.e. REFERENCE identity, so `Ord(5)` and a second
// `Ord(5)` were stored as two distinct keys: `TryAdd` of the second returned
// `true` and `Count` reached 2, where §4.17 makes them one key (and v0.282's
// `Add` must raise `ArgumentException`).
//
// The equality half is exactly `CompareTo(a, b) == 0`, dispatched through the
// same thunk that orders the collection, so membership and iteration order can
// never disagree.
//
// ⚠ THE HASH HALF IS DELIBERATELY CONSTANT, AND THAT IS A RECORDED TRADE, NOT
// AN OVERSIGHT. A hash table's contract is `eq(a, b) ⇒ hash(a) == hash(b)`.
// For a reference key there is NO derivable hash consistent with
// `CompareTo`-equality: two `CompareTo`-equal instances are distinct objects
// with distinct §8.3 identity hashes, and `CompareTo` exposes no key material
// to fold. So the only pair that satisfies the table's contract AND §4.17's
// identity rule is (constant, `CompareTo == 0`). That is CORRECT — every key
// lands in one probe cluster and `dict_find_gen`'s linear probe then decides
// by `eq_fn`, which is precisely §4.17's rule — but it makes §4.17's
// "Point operations … are **O(log n)**" clause O(n) for a reference key.
// Satisfying that clause needs the comparator-keyed ordered backing §4.17's own
// "owning sorted collections ride the self-hosted-collections work" note
// defers, and #3489 specifies;
// filed as a follow-up rather than attempted here. The alternative on offer was
// leaving the collection SILENTLY wrong (unsorted iteration, a SEGV on
// `FirstKey`, and duplicate keys) — a complexity clause is the cheaper thing to
// owe.
//
// Scalar, string, record, enum and choice keys never reach here: they keep
// their existing §8.3 pair, whose hash IS consistent with their value equality,
// and their O(1) probe.
bool Emitter::buildSortedObjectKeyIdentity(const sema::TypeRef* keyTy,
                                           llvm::Function*& hashOut,
                                           llvm::Function*& eqOut) {
    llvm::Function* cmp = buildObjectCompareToThunk(keyTy);
    // fix #3740 (stdlib §4.18, v0.291): a non-auto-hashable RECORD element
    // shares the identical "no hash consistent with CompareTo-equality"
    // problem a reference key has (this function's own header comment above)
    // — `buildObjectCompareToThunk` is null for EVERY record (it only ever
    // inspects a class/interface), so try the record analogue next.
    //
    // fix #3987 (stdlib §4.17/§4.18, v0.295): this used to gate the record
    // fallback on `!recordTypeOfRef(keyTy)` — "NARROW to exactly the shape
    // `genericBackingType`'s eligibility branch admits: an AUTO-HASHABLE
    // record that ALSO implements `CompareTo` keeps its EXISTING structural
    // §9.1/§9.2 identity unchanged". That restraint (matching #3740's own,
    // for a DIFFERENT — non-hashable — record shape) is itself the bug:
    // §4.17/§4.18 state the SOLE membership rule as `CompareTo`-equality,
    // unconditionally, with no carve-out for a record that also happens to
    // be hashable — hashability (§3.6/§9.2) is a distinct property. MEASURED
    // (issue 3987's own repro, `SortedSet<P>` with `P` auto-hashable +
    // `CompareTo`): `s.Add(new P(1,2)); s.Add(new P(1,3));` — CompareTo-equal
    // (`X` matches) but structurally distinct (`Y` differs) — landed as
    // `Count == 2` where §4.18 ("adding an equal element leaves the set
    // unmodified") requires `1`. `buildRecordCompareToThunk` already gates on
    // `recordHasDispatchableCompareTo` internally, so dropping the
    // `!recordTypeOfRef` guard here is a no-op for a record with no
    // `CompareTo` (cmp stays null, structural pair unchanged — the #3947
    // rejection at every member catches that shape) and ONLY changes the
    // auto-hashable-WITH-`CompareTo` shape to the CompareTo-based identity
    // §4.17/§4.18 actually specify.
    if (!cmp) cmp = buildRecordCompareToThunk(keyTy);
    // Null for `Object`, for a reference type that declares no `CompareTo`
    // — §4.17 constrains `K: IComparable<K>`, but nothing checks that for a
    // builtin generic (#3490), so such a key stays on today's §8.3 pair rather
    // than acquiring a new rejection this lane did not measure — and for a
    // record with no dispatchable `CompareTo` (same #3490-shaped residual).
    if (!cmp) return false;

    static const char* kHashName = "bz$sortedobjkey$hash";
    llvm::Function* hashFn = module_->getFunction(kHashName);
    if (!hashFn) {
        auto* hty = llvm::FunctionType::get(i64(), {ptrTy()}, false);
        hashFn = llvm::Function::Create(hty, llvm::Function::InternalLinkage,
                                        kHashName, module_.get());
        llvm::IRBuilder<> hb(llvm::BasicBlock::Create(llvm_, "entry", hashFn));
        hb.CreateRet(hb.getInt64(0));
    }

    std::string eqName = std::string("bz$sortedobjkey$eq$") + cmp->getName().str();
    llvm::Function* eqFn = module_->getFunction(eqName);
    if (!eqFn) {
        auto* ety = llvm::FunctionType::get(i1(), {ptrTy(), ptrTy()}, false);
        eqFn = llvm::Function::Create(ety, llvm::Function::InternalLinkage,
                                      eqName, module_.get());
        llvm::IRBuilder<> eb(llvm::BasicBlock::Create(llvm_, "entry", eqFn));
        // Both args are pointers to the stored key BYTES — for a reference key
        // that is a `ptr*`, which is the comparator thunk's own ABI, so they
        // forward unchanged.
        llvm::Value* c = eb.CreateCall(cmp->getFunctionType(), cmp,
                                       {&*eqFn->arg_begin(),
                                        &*std::next(eqFn->arg_begin())});
        eb.CreateRet(eb.CreateICmpEQ(c, llvm::ConstantInt::get(i32(), 0)));
    }

    hashOut = hashFn;
    eqOut   = eqFn;
    return true;
}

// fix #1426 / stdlib §4.17–§4.18: Build a comparison thunk for SortedDictionary
// FirstKey/LastKey, SortedSet First/Last, and sorted-snapshot iteration.
// Signature: int cmp(const void* a, const void* b)
//   a, b = direct pointers to key bytes (NOT void** of void*).
// Returns null for unsupported key types (record, decimal, unresolved param).
// Supported: integer types (i32, i64, i8, i16, i1), float/double, and (fix
// #8263) the built-in `Guid`, whose §2.6 order is the runtime's
// `bz_guid_compare` over the 16 canonical bytes.
// String-key SortedDictionary uses a dedicated bz_sort_kv_str/bz_dict_min_key_str
// path and does NOT use this comparator.
llvm::Function* Emitter::buildSortedKeyComparator(const sema::TypeRef* keyTy) {
    if (!keyTy) return nullptr;
    llvm::Type* kllvm = lowerTypeRef(keyTy);
    if (!kllvm) return nullptr;

    // fix #8263 (stdlib §2.6 / §4.17 / §4.18, v0.355): a `Guid` key/element
    // is stored INLINE as a 16-byte `{i64,i64}` struct (§2.6), so it fits NONE
    // of the scalar arms below (its LLVM type is a struct, not an integer and
    // not a float) — and before this arm it fell through to the
    // `else return nullptr` arm. EVERY consumer of this comparator then
    // silently degraded:
    //   * `SortedSet<Guid>` / `SortedDictionary<Guid, V>` iteration fell back
    //     to the UNSORTED insertion-order snapshot, violating §4.18's
    //     "iteration in ascending order" and §4.17's "iteration visits
    //     entries in ascending key order";
    //   * `.First` / `.Last` / `.FirstKey` / `.LastKey` were REFUSED with a
    //     diagnostic claiming `Guid` does not implement `IComparable<Guid>`
    //     — which §2.6 declares it DOES
    //     (`public record Guid: IComparable<Guid>, IEquatable<Guid>`).
    //
    // §2.6's order is "lexicographic over the 16 canonical big-endian bytes",
    // and the runtime's `bz_guid_compare` IS that comparison: a `memcmp` over
    // the 16 raw bytes, and those raw bytes ARE the canonical bytes (the
    // parse path memcpy's the 16 canonical bytes into the struct in order —
    // `guid_parse_str` in src/runtime/bezel_runtime_decimal_guid.cpp). It is
    // the SAME function the `Guid.CompareTo` member dispatches to (fix
    // #8048's own comment records that), so the collection's order and the
    // member's order cannot drift apart.
    //
    // The ABI matches exactly: `bz_sort_kv_gen` / `bz_sort_keys_gen` call
    // `cmp(a, b)` with `a` / `b` = DIRECT pointers to the key bytes — the
    // same 16 bytes the hash/equality trampolines read, because the generic
    // key table stores a `Guid` key as its 16 raw bytes — which is precisely
    // `bz_guid_compare(const bz_guid_t*, const bz_guid_t*)`'s ABI.
    //
    // The internal name is `bz$guidcmp` — THE SAME function the
    // `Array<Guid>.Sort()` / `Sorted()` path (fix #8237) builds — so a module
    // that both sorts an `Array<Guid>` and iterates a `SortedSet<Guid>`
    // emits ONE Guid comparator.
    //
    // A NULLABLE `Guid?` is NOT matched (`isStdlibGuidType` excludes it, per
    // spec §14.2's non-null rule) and is deliberately NOT ordered here: a
    // `Guid?` element is stored as the nullable CARRIER (`{i8 hasValue;
    // Guid}`), whose bytes are NOT the Guid's 16 canonical bytes, so
    // `bz_guid_compare` would compare the flag and the padding. The
    // `SortedSet<Guid?>` shape is a separate defect (it is admitted although
    // `Array<Guid?>.Sort()` is refused for the very same bound, and its
    // membership is broken independently of the order).
    if (sema::isStdlibGuidType(resolveTypeParamRef(keyTy))) {
        if (llvm::Function* existing = module_->getFunction("bz$guidcmp"))
            return existing;
        auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
        auto* fn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                          "bz$guidcmp", module_.get());
        auto* bb = llvm::BasicBlock::Create(llvm_, "entry", fn);
        // A LOCAL IRBuilder, not `builder_`: this thunk is emitted in the
        // middle of another function's lowering, and touching `builder_` /
        // `currentFn_` here would drag `propagateBB_` / `unwindTarget_` with
        // it (the same hazard `buildObjectCompareToThunk`'s own comment
        // records).
        llvm::IRBuilder<> guidB(bb);
        auto* runtimeCmp =
            runtime_.declare("bz_guid_compare", i32(), {ptrTy(), ptrTy()});
        guidB.CreateRet(guidB.CreateCall(runtimeCmp,
                                          {fn->getArg(0), fn->getArg(1)}));
        return fn;
    }

    // fix #8816 (stdlib §9.6 / §4.18, spec §14.2, v0.359): a `string`
    // element/key IS orderable — stdlib §9.6 declares
    //
    //     public class String: IEnumerable<char>, IComparable<string>, IEquatable<string>
    //       public method CompareTo(other: string): int;  // satisfies IComparable<string>
    //
    // so `SortedSet<string>` is a LEGAL instantiation of stdlib §4.18's
    //
    //     public class SortedSet<T>: IReadOnlyCollection<T> where T: IComparable<T>
    //
    // and §4.18's `public pure readonly property First: T;` (least) and
    // `Last: T` (greatest) MUST be admitted. Before this arm a `string`
    // element fell through to the `else return nullptr` at the end of this
    // function — a string lowers to a POINTER, so it is neither an integer
    // nor a float; it is not a class/interface (`hasObjectHeaderEquality`
    // reads `PrimitiveType::Object` only); and it is not a record — so
    // every consumer of this comparator reported "the element type does not
    // implement `IComparable<T>`" about a type the stdlib declares
    // `IComparable<string>` (issue #8816: `SortedSet<string>.First`/`.Last`,
    // BOTH spellings, were refused).
    //
    // THE STORAGE. A `SortedSet<string>` is backed by the GENERIC-key hash
    // table (fix #2550): each element is a malloc(8) buffer holding the
    // `bz_string_struct*` POINTER — the keys are pointers, not chars. So
    // this comparator's `const void*` arguments point at an 8-byte slot
    // holding the string pointer; ONE ptrTy-load per argument recovers the
    // `bz_string_struct*` (a DOUBLE load would read the string's DATA
    // field — the #2550 regression), and the relation is
    // `bz_str_compare_cp`, the §9.6 ordinal code-point relation
    // `string.CompareTo` IS (fix #4487/#4495) — the SAME runtime call the
    // `CompareTo` member dispatches to, and the same one the §4.18
    // ascending snapshot uses (`sortedSetSnapshotToSortedArray`'s
    // `bz$sscmp$string`), so the order of a `SortedSet<string>` and the
    // order of `Array<string>.Sort()` cannot drift apart (#4495's
    // cross-check row).
    //
    // The comparator is emitted under the SAME internal name the snapshot
    // path uses (`bz$sscmp$string`), so a module that both iterates a
    // `SortedSet<string>` and reads its `.First`/`.Last` carries ONE
    // comparator function.
    //
    // A NULLABLE `string?` is not matched: a type-bound constraint implies
    // a non-null type argument (spec §14.2), and a nullable element is
    // stored as the nullable CARRIER, whose bytes are not a string pointer.
    if (isStringTypeRefNonNull(resolveTypeParamRef(keyTy))) {
        const char* name = "bz$sscmp$string";
        if (llvm::Function* existing = module_->getFunction(name))
            return existing;
        auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
        auto* fn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                          name, module_.get());
        auto* bb = llvm::BasicBlock::Create(llvm_, "entry", fn);
        // A LOCAL IRBuilder, not `builder_`: this thunk is emitted in the
        // middle of another function's lowering, and touching `builder_` /
        // `currentFn_` here would drag `propagateBB_` / `unwindTarget_` with
        // it (the same hazard `buildObjectCompareToThunk`'s own comment
        // records).
        llvm::IRBuilder<> strB(bb);
        llvm::Value* aStr = strB.CreateLoad(ptrTy(), fn->getArg(0), "ka");
        llvm::Value* bStr = strB.CreateLoad(ptrTy(), fn->getArg(1), "kb");
        auto* cmpCp = runtime_.declare("bz_str_compare_cp", i32(),
                                       {ptrTy(), ptrTy(), i32()});
        strB.CreateRet(strB.CreateCall(cmpCp, {aStr, bStr, strB.getInt32(0)}));
        return fn;
    }

    // fix #9397 (stdlib §4.18 / §4.17 / §4.4 / §2.8, spec §10.5 / §14.2 rule 4,
    // v0.360): an ENUM key/element that declares `CompareTo` is ordered by
    // THAT member. Before this arm an enum (a Named VALUE type stored INLINE
    // as its underlying integer, §10.3, CG24/CG30) fell to the integer
    // `bz$sdcmp$i32` comparator below, which ranks by the ORDINAL, so
    // `SortedSet<E>` / `SortedDictionary<E, V>` ignored the enum's own order.
    // The thunk is the one the `Array<T>.Sort()` (#8652) and LINQ `OrderBy`
    // (#8384) arms share, and its slot ABI (the address of the inline enum
    // value) is the one this comparator's callers pass. An enum that declares
    // no matching `CompareTo` (the thunk declines it) keeps the ordinal
    // comparator below, as before.
    if (llvm::Function* enumCmp =
            buildEnumCompareToThunk(resolveTypeParamRef(keyTy)))
        return enumCmp;

    // Build a unique name per key LLVM type to cache it per module.
    std::string name = "bz$sdcmp$";
    // per stdlib §2.5 (#7716): a DateTime is an i64 carrying its Kind in bits
    // 62..63, and its ordering is "CompareTo = tick order (Kind not
    // normalized)". It must NOT share `bz$sdcmp$i64` with long/TimeSpan: a
    // signed compare of the raw word ranks every Local value (bit 63 set)
    // first and every Utc value after every Unspecified one. Its own
    // comparator masks both sides to the tick count.
    const bool dtKey = isDateTimeValueRef(keyTy) && kllvm->isIntegerTy(64);
    if (dtKey)                        name += "datetime";
    else if (kllvm->isIntegerTy(32))  name += "i32";
    else if (kllvm->isIntegerTy(64))  name += "i64";
    else if (kllvm->isIntegerTy(8))   name += "i8";
    else if (kllvm->isIntegerTy(16))  name += "i16";
    else if (kllvm->isIntegerTy(1))   name += "i1";
    else if (kllvm->isFloatTy())      name += "f32";
    else if (kllvm->isDoubleTy())     name += "f64";
    else if (hasObjectHeaderEquality(keyTy))
        // fix #3488 / stdlib §4.17: a class/interface key lowers to `ptr`, so it
        // used to take the `return nullptr` arm below — and EVERY consumer of
        // this comparator then silently degraded: `SortedDictionary` iteration
        // fell back to the unsorted insertion-order snapshot, and
        // `FirstKey`/`LastKey` failed to lower at all, which lowerLocalDecl
        // degraded (#2434) to a zero-initialised local whose first member read
        // SEGV'd. Ordering for such a key is the type's own `CompareTo`
        // (§4.17: "Ordering is defined by `K`'s `IComparable<K>.CompareTo`"),
        // which buildObjectCompareToThunk dispatches at the same ABI.
        return buildObjectCompareToThunk(keyTy);
    // fix #3740 (stdlib §4.18, v0.291): a non-auto-hashable RECORD key/element
    // with a dispatchable `CompareTo` — the value-type analogue of the
    // class/interface branch immediately above, admitting exactly the shape
    // `genericBackingType`'s own new SortedSet exception admits.
    //
    // fix #3987 (stdlib §4.17/§4.18, v0.295): this used to additionally gate
    // on `!recordTypeOfRef(keyTy)` — "an AUTO-HASHABLE record stays on
    // today's `nullptr`". That left `buildSortedObjectKeyIdentity`'s sibling
    // fix (above, same commit) half-applied: once dedup identity (`.Add`/
    // `.Contains`) uses `CompareTo`-equality for an auto-hashable record with
    // `CompareTo`, leaving ITS ORDERING comparator null reintroduces the
    // identical "accept by one member family, reject by another" defect
    // #3947 was filed to close — just in the opposite direction (`.Add`
    // correctly accepts and dedups; `.First`/`.Last`/`FirstKey`/`LastKey`/
    // sorted iteration falsely reject the SAME value with "does not
    // implement IComparable<T>", even though it does). MEASURED pre-fix: a
    // `SortedSet<AutoHashCmp>` (`AutoHashCmp` auto-hashable + `CompareTo`)
    // rejected `.First` with exactly that message. `recordHasDispatchableCompareTo`
    // already excludes a record with no `CompareTo` (returns false — falls to
    // the `else return nullptr` arm below unchanged), so dropping
    // `!recordTypeOfRef` here only changes the auto-hashable-WITH-`CompareTo`
    // shape, matching `buildSortedObjectKeyIdentity`'s identical widening so
    // hash/eq/ordering agree, per issue 3987's own suggested resolution (a).
    else if (recordHasDispatchableCompareTo(keyTy))
        return buildRecordCompareToThunk(keyTy);
    else return nullptr;  // unsupported (other records, decimal, etc.)

    if (auto* existing = module_->getFunction(name)) return existing;

    auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
    auto* fn   = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                        name, module_.get());
    auto savedIP = builder_.saveIP();
    llvm::Function* savedFn = currentFn_;
    currentFn_ = fn;
    auto* bb = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(bb);
    llvm::Value* aPtr = fn->getArg(0);
    llvm::Value* bPtr = fn->getArg(1);
    llvm::Value* av   = builder_.CreateLoad(kllvm, aPtr, "ka");
    llvm::Value* bv   = builder_.CreateLoad(kllvm, bPtr, "kb");
    if (dtKey) {
        av = dtTicksOf(av);
        bv = dtTicksOf(bv);
    }
    llvm::Value* isLess, *isGreater;
    if (kllvm->isFloatingPointTy()) {
        isLess    = builder_.CreateFCmpOLT(av, bv, "flt");
        isGreater = builder_.CreateFCmpOGT(av, bv, "fgt");
    } else {
        isLess    = builder_.CreateICmpSLT(av, bv, "ilt");
        isGreater = builder_.CreateICmpSGT(av, bv, "igt");
    }
    llvm::Value* res = builder_.CreateSelect(
        isLess,    builder_.getInt32(-1),
        builder_.CreateSelect(isGreater, builder_.getInt32(1), builder_.getInt32(0)));
    builder_.CreateRet(res);
    builder_.restoreIP(savedIP);
    currentFn_ = savedFn;
    return fn;
}

// fix #3976 (stdlib §4.17/§4.18, v0.295): the ONE authority for "is this
// SortedSet<T>/SortedDictionary<K,V> element/key, already found ELIGIBLE by
// genericBackingType, actually orderable?" — genericBackingType's own
// auto-hashable-RECORD (recordTypeOfRef) and class/interface
// (hasObjectHeaderEquality) branches admit an element/key regardless of
// ordering (they exist to serve Set<T>/Dictionary<K,V>, which need only
// hashing); a SortedSet/SortedDictionary merely inherits them, so `elemOrKeyTy`
// reaching a call site as non-null does not by itself mean it has a
// dispatchable `CompareTo`. Fix #3947 added exactly this
// `needsOrdering && !hasOrdering` check + diagnostic, but only at the CallExpr
// member-dispatch site (tryLowerCollectionInstanceCall, LlvmBackend_Calls.cpp)
// — TWICE, once for the SortedSet Set-family arm and once for the
// SortedDictionary isDict arm, with the diagnostic text written out inline
// both times. Issue #3976 is explicitly the set of OTHER call sites that
// consult genericBackingType and were left silently admitting the same
// no-CompareTo shape: the indexer (LlvmBackend_Assign.cpp) and for-in
// iteration (LlvmBackend_Stmts.cpp). Factored out here — rather than a third
// and fourth inline copy of the same predicate and message — per this
// project's own standing rule against duplicated classification predicates
// (CLAUDE.md rule "the dominant defect generator here"): those two new call
// sites feed this ONE authority instead of re-deriving the decision.
//
// Deliberately NOT retrofitted onto #3947's own two call sites in
// LlvmBackend_Calls.cpp — out of this fix's scope (LANE_RULES "no while we're
// at it expansions"); they keep their own inline copies, unchanged.
//
// `recvTy` is the SortedSet<T>/SortedDictionary<K,V> receiver type (read only
// for `headName()` — NOT re-validated; every caller already knows which
// family it is in from its own dispatch). `elemOrKeyTy` is the
// ALREADY-`genericBackingType`-resolved, non-null element/key TypeRef.
// `memberDesc` names the rejected surface for the diagnostic text (e.g. "the
// `[key]` indexer", "`for`-in iteration"). Returns true — and reports a
// located Error identical in wording to #3947's own — exactly when
// `elemOrKeyTy` is eligible ONLY via the hash-only branches and has no
// dispatchable `CompareTo`; the caller must then skip the operation (a
// well-formed no-op — a poison value for an expression, no codegen at all for
// a for-loop) instead of lowering it.
bool Emitter::reportSortedElementNeedsCompareTo(const sema::TypeRef* recvTy,
                                                const sema::TypeRef* elemOrKeyTy,
                                                SourceLocation loc,
                                                const char* memberDesc) {
    if (!recvTy || !elemOrKeyTy) return false;
    bool isSet = recvTy->headName() == "SortedSet";
    bool isDict = recvTy->headName() == "SortedDictionary";
    if (!isSet && !isDict) return false;
    bool isRecord = recordTypeOfRef(elemOrKeyTy) != nullptr;
    bool needsOrdering = isRecord || hasObjectHeaderEquality(elemOrKeyTy);
    bool hasOrdering = isRecord
        ? recordHasDispatchableCompareTo(elemOrKeyTy)
        : buildObjectCompareToThunk(elemOrKeyTy) != nullptr;
    if (!needsOrdering || hasOrdering) return false;

    const sema::TypeRef* raw = resolveTypeParamRef(elemOrKeyTy);
    std::string name = isSet ? "the element type" : "the key type";
    if (raw && raw->kind == sema::TypeRef::Kind::Named && raw->declaration)
        name = "`" + std::string(raw->declaration->name) + "`";
    std::string reason =
        isRecord
            ? "it declares no dispatchable single-parameter `CompareTo`, and "
              "being auto-hashable (stdlib \xC2\xA7""9.2) is not sufficient — "
              "hashable and orderable are different properties"
            : "it declares no dispatchable single-argument `CompareTo` — a "
              "class/interface's identity or structural equality does not "
              "establish an ordering";
    std::string collName = isSet ? "SortedSet<T>" : "SortedDictionary<K, V>";
    std::string sectionRef = isSet ? "\xC2\xA7""4.18" : "\xC2\xA7""4.17";
    std::string constraintName = isSet ? "IComparable<T>" : "IComparable<K>";
    ctx_.diagnostics().report(
        Severity::Error, loc,
        std::string(memberDesc) + " on `" + collName + "` (stdlib " +
            sectionRef + ") requires " + (isSet ? "the element" : "the key") +
            " type to implement `" + constraintName + "`; " + name +
            " does not (" + reason + ").");
    return true;
}

llvm::Function* Emitter::buildLinqTrampoline(int kind, llvm::Type* elemTy,
                                             llvm::Type* outTy,
                                             const sema::TypeSymbol* elemRec,
                                             const sema::TypeRef* elemRef) {
    // Build a fresh internal function (each LINQ-operator site gets its own;
    // they are tiny and the closure type is baked into the IR).
    llvm::FunctionType* fty = nullptr;
    if (kind == 0)        // predicate: i32(ptr closure, ptr elem)
        fty = llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
    else if (kind == 1)   // selector: void(ptr closure, ptr elem, ptr out)
        fty = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                      {ptrTy(), ptrTy(), ptrTy()}, false);
    else if (kind == 2)   // key: i64(ptr closure, ptr elem)
        fty = llvm::FunctionType::get(i64(), {ptrTy(), ptrTy()}, false);
    else                  // equality: i32(ptr a, ptr b) — no closure
        fty = llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);

    auto* fn = llvm::Function::Create(fty, llvm::Function::InternalLinkage,
                                      "bz$linq$tramp", module_.get());
    // Save/restore the builder's insert point AND currentFn_ — buildLinqTrampoline
    // is called mid-lowering of the enclosing function, and helpers like
    // emitStringEq create basic blocks in currentFn_, which must be the
    // trampoline while we emit its body.
    auto savedIP = builder_.saveIP();
    llvm::Function* savedFn = currentFn_;
    currentFn_ = fn;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entry);

    if (kind == 3) {
        // Element equality (Distinct): content-aware compare of two elements.
        llvm::Value* a = builder_.CreateLoad(elemTy, fn->getArg(0), "eq.a");
        llvm::Value* b = builder_.CreateLoad(elemTy, fn->getArg(1), "eq.b");
        llvm::Value* eq;
        if (elemRec) {
            // issue D6 / §9.1 / §9.2: a record element dedups by synthesized
            // structural equality (the same machinery Set<record> uses), NOT an
            // ICmp on the aggregate (which LLVM rejects). String fields compare
            // by content, nested records recurse — consistent with the hash.
            //
            // fix #6219 (§3.6, §9.2, §25.2, v0.338): a record that declares its
            // own `Equals(T)` / `GetHashCode` pair is deduped by THAT pair — the
            // hash half (buildLinqHashTrampoline -> buildRecordHashTrampoline)
            // already calls it, and the two must agree (§8.3).
            llvm::Function* userEq = nullptr;
            llvm::Function* userHash = nullptr;
            RecordSubstGuard elemSubst(this, elemRef);
            if (userValueEqualityPair(elemRec, userEq, userHash)) {
                llvm::Value* other = fn->getArg(1);
                if (!userEq->getFunctionType()->getParamType(1)->isPointerTy())
                    other = b;
                eq = builder_.CreateCall(userEq->getFunctionType(), userEq,
                                         {fn->getArg(0), other});
            } else {
                eq = emitStructEquality(a, b, llvm::cast<llvm::StructType>(elemTy),
                                        elemRec);
            }
        } else if (elemTy->isPointerTy()) {
            // fix #2773 / §8.3 / §8.4 / §4.6: `isPointerTy()` does NOT mean
            // "string" — a class, an interface, `Object` and a boxed value all
            // lower to `ptr` too. Decide by the sema TypeRef, following the
            // buildValueEqTrampoline / emitValueEquality precedent ("when
            // fieldTy is absent we do NOT assume ptr-means-string"). Only a
            // TypeRef that PROVES `string` may take the `%bz.string` layout
            // path; before this fix a class element ran loadStringLen/
            // loadStringData over the object's own bytes — a heap-buffer-
            // overflow (ASan: READ past the object) and a silently wrong
            // dedup verdict.
            //
            // Every other pointer element goes through lowerObjectEquals,
            // which is category-blind by construction: it decides at RUN time
            // (null → reference identity, a genuine string → content equality,
            // otherwise vtable[kEqualsSlot] → the class's `Equals` override or
            // §8.3's reference-identity default). That is exactly the contract
            // stdlib §5 states for these operators — "`Distinct`, `Union`,
            // `Intersect`, `Except`, `Contains`, and `ToSet` require
            // hashable `T` … exactly as for `Set<T>`" — and `Set<C>`'s
            // own membership scan (emitArrayBackedSetInsert) already honours a
            // user `Equals` override and otherwise falls back to reference
            // identity. It is also the safe default for a null/unresolved
            // elemRef: a string still compares by content there.
            const sema::TypeRef* er =
                elemRef ? resolveTypeParamRef(elemRef) : nullptr;
            const bool provenString =
                er && er->kind == sema::TypeRef::Kind::Primitive &&
                er->primitive == sema::PrimitiveType::String;
            if (provenString) {
                eq = emitStringEq(a, b);       // string content equality (§4.6)
            } else {
                eq = lowerObjectEquals(a, b);  // §8.3/§8.4 object equality
                // Defensive: lowerObjectEquals only declines on a non-pointer
                // operand, which cannot happen here. Reference identity is the
                // §8.3 default and is always memory-safe.
                if (!eq) eq = builder_.CreateICmpEQ(a, b);
            }
        } else if (elemTy->isFloatingPointTy()) {
            // fix #6657 (§4.3.1, v0.339): `=` on float/double is reflexive —
            // NaN = NaN, -0.0 = +0.0. emitValueEquality's floating arm is
            // `oeq OR both-NaN`; the ICmp below is ill-formed on a float
            // operand (Distinct/ToSet over double aborted bezelc).
            eq = emitValueEquality(a, b, elemRef);
        } else if (elemTy->isStructTy() || elemTy->isArrayTy()) {
            // fix #6271 (§3.6 / §15.1.2, v0.338): a STRUCT- or ARRAY-shaped
            // element — a value-builtin like `Guid` ({i64,i64}), or an
            // INLINE ARRAY `[N]T`, which lowers to `[N x T]` — cannot reach the
            // `CreateICmpEQ` below: `ICmpInst` accepts only integer, pointer
            // and vector operands, so an `[2 x i32]` reaching it tripped
            // `ICmpInst::AssertOK` and bezelc died at
            // "Invalid operand types for ICmp instruction /
            //  %2 = icmp eq [2 x i32] %eq.a, %eq.b" — a compile-time IR
            // VERIFICATION FAILURE, not a wrong answer.
            //
            // MEASURED on this fix's parent (4104a219), `Distinct()` over
            // `Array<[2]int>`: exactly that verifier abort.
            //
            // §3.6 (v0.338) makes an inline array of a hashable element
            // hashable, so this program is valid and must compile and run; the
            // gap was in the `elemRec` test above, which is a RECORD predicate
            // and so excludes an inline array entirely. The canonical helper
            // is `emitValueEquality`, whose own inline-array arm recurses
            // slot-by-slot under the array's element type (§15.1.2) — the same
            // authority `=` and record-field equality already use, and the same
            // one `buildValueEqTrampoline`'s `lt->isStructTy() || isArrayTy()`
            // arm uses for a generic-dict inline-array key. Passing `elemRef`
            // lets a nested element type (`[2]string`) reach §4.6 content
            // equality instead of a raw pointer compare.
            //
            // `elemRec` and `emitStructEquality` are deliberately NOT widened
            // to inline arrays: `emitValueEquality` dispatches on the DECLARED
            // type and already owns the inline-array row, so routing through it
            // keeps ONE authority rather than two.
            eq = emitValueEquality(a, b, elemRef);
        } else if (isDateTimeValueRef(elemRef)) {
            // per stdlib §2.5 (#7716): a DateTime dedups by tick count; the
            // hash half (buildLinqHashTrampoline) clears the Kind bits too.
            eq = emitValueEquality(a, b, elemRef);
        } else {
            eq = builder_.CreateICmpEQ(a, b);  // value equality (int/bool/char)
        }
        builder_.CreateRet(builder_.CreateZExt(eq, i32()));
        builder_.restoreIP(savedIP);
        currentFn_ = savedFn;
        return fn;
    }

    llvm::Value* closure = fn->getArg(0);
    llvm::Value* elemPtr = fn->getArg(1);
    // Load the element value from the type-erased pointer.
    llvm::Value* elem = builder_.CreateLoad(elemTy, elemPtr, "tramp.elem");
    // Closure ABI: { ptr fn, ptr env }; call as fn(env, elem).
    llvm::Value* fnPtr = builder_.CreateLoad(ptrTy(), closure, "cl.fn");
    llvm::Value* envSlot = builder_.CreateGEP(ptrTy(), closure, {builder_.getInt32(1)});
    llvm::Value* envPtr = builder_.CreateLoad(ptrTy(), envSlot, "cl.env");

    if (kind == 1) {
        // Selector: call returns outTy; store it through the out pointer.
        auto* clTy = llvm::FunctionType::get(outTy, {ptrTy(), elemTy}, false);
        llvm::Value* mapped = builder_.CreateCall(clTy, fnPtr, {envPtr, elem}, "cl.ret");
        builder_.CreateStore(mapped, fn->getArg(2));
        builder_.CreateRetVoid();
    } else if (kind == 0) {
        // Predicate: closure returns i1; widen to i32 for the C ABI.
        auto* clTy = llvm::FunctionType::get(i1(), {ptrTy(), elemTy}, false);
        llvm::Value* ok = builder_.CreateCall(clTy, fnPtr, {envPtr, elem}, "cl.ret");
        builder_.CreateRet(builder_.CreateZExt(ok, i32()));
    } else {
        // Key: closure returns keyRetTy — defaults to `int` when the caller
        // passes no outTy; widen/convert to i64 for the runtime's key-bytes
        // ABI (bz_lazy_to_dict reads an int64_t key). The OrderBy/ThenBy sort
        // keys do NOT come through here (#8384): they use the kind-1 selector
        // shape, which carries a key at its own type and width.
        //
        // #1692 / stdlib §5: ToDictionary's TKey is not restricted to `int` —
        // it can be any hashable type (e.g. `string`), so the caller
        // now passes the selector's REAL return type as outTy. Hardcoding `i32`
        // here unconditionally called the closure through the wrong function
        // signature for a non-i32 key (a `ptr`-returning string selector),
        // corrupting the stored key. A pointer-sized key (string/class) is
        // converted via ptrtoint; a 64-bit integer key passes through
        // unchanged; anything narrower is sign-extended, matching the previous
        // (int-only) behavior for that case.
        llvm::Type* keyRetTy = outTy ? outTy : i32();
        auto* clTy = llvm::FunctionType::get(keyRetTy, {ptrTy(), elemTy}, false);
        llvm::Value* k = builder_.CreateCall(clTy, fnPtr, {envPtr, elem}, "cl.ret");
        llvm::Value* k64;
        if (keyRetTy->isPointerTy())
            k64 = builder_.CreatePtrToInt(k, i64());
        else if (keyRetTy->isIntegerTy(64))
            k64 = k;
        else
            k64 = builder_.CreateSExt(k, i64());
        builder_.CreateRet(k64);
    }
    builder_.restoreIP(savedIP);
    currentFn_ = savedFn;
    return fn;
}

// stdlib §5 Projection: SelectMany flatten-selector trampoline. The runtime
// calls this `void*(closure, elem)` per upstream element; it invokes the user
// selector `(T) -> Array<U>` (returns a collection pointer) and wraps that
// collection as a lazy enumerator the runtime then drains. innerEsz is U's size.
llvm::Function* Emitter::buildSelectManyTrampoline(llvm::Type* elemTy,
                                                   int64_t innerEsz,
                                                   bool innerIsLazy,
                                                   bool rangeInner,
                                                   bool rangeInnerIsChar,
                                                   bool groupingInner,
                                                   bool stringInner) {
    auto* fty = llvm::FunctionType::get(ptrTy(), {ptrTy(), ptrTy()}, false);
    auto* fn = llvm::Function::Create(fty, llvm::Function::InternalLinkage,
                                      "bz$linq$flatsel", module_.get());
    auto savedIP = builder_.saveIP();
    llvm::Function* savedFn = currentFn_;
    currentFn_ = fn;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entry);
    llvm::Value* closure = fn->getArg(0);
    llvm::Value* elem = builder_.CreateLoad(elemTy, fn->getArg(1), "fs.elem");
    // Closure ABI { ptr fn, ptr env }; call fn(env, elem) -> ptr (the collection).
    llvm::Value* fnPtr = builder_.CreateLoad(ptrTy(), closure, "fs.fn");
    llvm::Value* envSlot = builder_.CreateGEP(ptrTy(), closure, {builder_.getInt32(1)});
    llvm::Value* envPtr = builder_.CreateLoad(ptrTy(), envSlot, "fs.env");
    llvm::Value* inner;
    if (rangeInner) {
        // issue #775 / §16.3: the selector returns a `Range<T>` VALUE — a 32-byte
        // { i64 start, i64 end, i64 step, i8 flags } struct, NOT a collection
        // pointer. Call it via the struct-return ABI (LLVM lowers the sret
        // automatically), extract the fields, and wrap them as a lazy range
        // enumerator the runtime drains. (Open-ended selector ranges yield empty
        // via bz_lazy_from_range — the per-element trampoline has no unwind
        // context to raise InvalidOperationException; the receiver path does.)
        auto* rty = runtimeTypes_.rangeStructType();
        auto* clTy = llvm::FunctionType::get(rty, {ptrTy(), elemTy}, false);
        llvm::Value* rv = builder_.CreateCall(clTy, fnPtr, {envPtr, elem}, "fs.rng");
        llvm::Value* start = builder_.CreateExtractValue(rv, {0u}, "fs.rs");
        llvm::Value* end   = builder_.CreateExtractValue(rv, {1u}, "fs.re");
        llvm::Value* step  = builder_.CreateExtractValue(rv, {2u}, "fs.rp");
        llvm::Value* flags = builder_.CreateExtractValue(rv, {3u}, "fs.rf");
        // §16.3 (v0.183, #1586): see the mirrored isRangeRecv branch in
        // lowerToLazyEnumerator for the bit3 char-flag convention.
        if (rangeInnerIsChar)
            flags = builder_.CreateOr(flags, builder_.getInt8(0x8), "fs.rf.char");
        auto* frFn = runtime_.declare("bz_lazy_from_range", ptrTy(),
            {i64(), i64(), i64(), llvm::Type::getInt8Ty(llvm_), i64()});
        inner = builder_.CreateCall(frFn,
            {start, end, step, flags, builder_.getInt64(innerEsz)}, "fs.inner.rng");
        builder_.CreateRet(inner);
        builder_.restoreIP(savedIP);
        currentFn_ = savedFn;
        return fn;
    }
    auto* clTy = llvm::FunctionType::get(ptrTy(), {ptrTy(), elemTy}, false);
    llvm::Value* coll = builder_.CreateCall(clTy, fnPtr, {envPtr, elem}, "fs.coll");
    if (innerIsLazy) {
        // stdlib §5 (#758): the selector returns a LAZY enumerable directly — a
        // LINQ chain such as `(n) => arr.Where(...)`, whose result is already a
        // `bz_lazy_t*` enumerator. Hand it back unchanged for the runtime to
        // drain. Wrapping it via `bz_lazy_from_array` (the concrete-collection
        // path below) would mis-read the enumerator struct as an array header
        // and yield only a garbage prefix (the WRONG_VALUE behind the IR_FAIL).
        inner = coll;
    } else if (stringInner) {
        // stdlib §9.6 / issue #10735: the selector returns a `string` — which
        // IS an `IEnumerable<char>` (stdlib §9.6: `public class String:
        // IEnumerable<char>`) — but NOT an array. A Bezel string's header is
        // { void* data; int64_t len; int8_t width; } (the code-point count and
        // the PER-STRING storage width — 1, 2 or 4 bytes per code point),
        // where an array's is { vtable, type_desc, data, count, capacity, … }.
        // Wrapping the string AS an array read the width byte as the element
        // pointer and the (absent) count field as the length, so the drain
        // copied from a garbage pointer — the SIGSEGV of issue #10735.
        //
        // So MATERIALIZE the string's CODE POINTS: `bz_str_to_char_array`
        // builds a fresh array of one i32 code point per slot (elem_size = 4
        // — §4.5: a `char` is a 32-bit Unicode scalar value; §4.6's
        // per-string storage width — 1, 2 or 4 bytes per code point — is the
        // STRING's own packing and is NOT the element width), and that fresh
        // array is wrapped as an OWNING lazy source (nothing else owns it, so
        // the lazy must free it at dispose).
        //
        // The string itself is the closure's RETURN: a lambda's string result
        // carries +1 (§28.9 / §27.5 — the expression-bodied lambda retains a
        // borrow and transfers a +1 producer; a captured string is re-retained
        // for the caller, the capture cell keeping its own reference), so the
        // trampoline owns that reference and gives it back here, once the code
        // points are copied. `bz_string_release` is a no-op on null and on a
        // literal (the sentinel rc).
        //
        // `stringReleaseFn()` rather than the function's name: a name in a
        // .cpp is a `raw_sites` site of the ownership ratchet (#9543), which
        // may only fall.
        auto* toArrFn = runtime_.declare("bz_str_to_char_array", ptrTy(), {ptrTy()});
        llvm::Value* chars = builder_.CreateCall(toArrFn, {coll}, "fs.chars");
        builder_.CreateCall(refs_->stringReleaseFn(), {coll});
        // The char array's element size is 4 (one i32 code point per slot) —
        // the same width the caller sized the SelectMany slot at, because the
        // flattened element of a `string` inner is a `char` (§4.5 / §9.6).
        auto* ownFn = runtime_.declare("bz_lazy_from_owned_array", ptrTy(),
                                       {ptrTy(), i64()});
        inner = builder_.CreateCall(ownFn,
            {chars, builder_.getInt64(4)}, "fs.inner.str");
    } else {
        // stdlib §5 (#755, finding [20]): an `IGrouping<TKey, U>` result is a
        // bz_grouping_t*, whose FIRST field is the element bz_array_t* — read it
        // out before wrapping. Wrapping the grouping itself made bz_lazy read
        // { void* elements; int64 key_esz; … } as an array header, so the yielded
        // count was the KEY's byte size (4 per group for an int key) rather than
        // the group's element count. The wrap stays borrowing: the grouping owns
        // this array and frees it in bz_grouping_free.
        if (groupingInner) {
            auto* elemsFn = runtime_.declare("bz_grouping_elements", ptrTy(), {ptrTy()});
            coll = builder_.CreateCall(elemsFn, {coll}, "fs.grp.elems");
        }
        // Wrap the returned Array<U> as a lazy enumerator (the runtime drains it).
        auto* wrapFn = runtime_.declare("bz_lazy_from_array", ptrTy(), {ptrTy(), i64()});
        inner = builder_.CreateCall(wrapFn,
            {coll, builder_.getInt64(innerEsz)}, "fs.inner");
    }
    builder_.CreateRet(inner);
    builder_.restoreIP(savedIP);
    currentFn_ = savedFn;
    return fn;
}

// stdlib §5 Set-like (Union/Intersect/Except): hash trampoline for the
// membership dict. Matches the runtime's `uint64_t(*)(const void*)` function
// pointer slot in bz_dict_t. Reuses buildValueHashTrampoline for non-null
// elemRef (record / scalar / string — all hashable types). Falls back
// to a simple identity hash on the raw element bytes for pointer-sized elements
// (class pointers) where content equality is reference equality.
llvm::Function* Emitter::buildLinqHashTrampoline(llvm::Type* elemTy,
                                                  const sema::TypeRef* elemRef,
                                                  const sema::TypeSymbol* elemRec) {
    // For a hashable value type (record, primitive, enum) reuse the
    // existing value-hash trampoline (tested path; string hashes by content).
    if (elemRef && (elemRec || (elemRef->kind == sema::TypeRef::Kind::Primitive &&
                                elemRef->primitive != sema::PrimitiveType::Object)))
        return buildValueHashTrampoline(elemRef);
    // fix #6271 (§3.6 / §15.1.2, v0.338): an INLINE-ARRAY element is a hashable
    // VALUE type under §3.6, but `elemRec` is a RECORD predicate and the
    // `Kind::Primitive` test excludes an inline array, so this function fell
    // through to the identity-hash fallback below. That fallback's tail is
    // `CreateZExtOrBitCast(v, i64())`, and `ZExt` accepts only integer and
    // pointer operands — an `[2 x i32]` reaching it tripped the verifier at
    // "ZExt only operates on integer / %1 = zext [2 x i32] %hash.v to i64",
    // aborting the compile.
    //
    // MEASURED on this fix's parent (4104a219), `ToSet()` over `Array<[2]int>`:
    // both that `ZExt` abort AND the equality trampoline's `icmp` abort.
    //
    // §3.6 (v0.338): an inline array of a hashable element IS hashable, so the
    // program is valid. The fix routes it to `buildValueHashTrampoline`, whose
    // `emitValueHashCode` folds the array's slot hashes in slot order — §8.3's
    // "Hash combining element hashes in slot order" for the inline-array row.
    // Routing BOTH halves of the pair (hash here, equality in
    // `buildLinqTrampoline` kind 3) to the same value helpers is what keeps
    // §8.3's `a.Equals(b) ⇒ a.GetHashCode() = b.GetHashCode()` inside the
    // membership dict; the two previously disagreed in the worst way, one
    // aborting on the value and the other not existing.
    if (elemRef && elemRef->kind == sema::TypeRef::Kind::InlineArray)
        return buildValueHashTrampoline(elemRef);
    // fix #10437 (stdlib §4.8 / §4.10 / §5, spec §3.6 / §8.3 / §9.1, v0.361):
    // the builtin `DictionaryEntry<K, V>` is a POSITIONAL RECORD (stdlib §4.8:
    // `public record DictionaryEntry<K, V>(Key: K, Value: V);`), so §3.6's
    // hashable row admits it and stdlib §5's `ToSet()` — declared in the
    // `where T: hashable` block — admits it as a set element: the set
    // (stdlib §4.10) dedupes by the element's own hash/equality. It is the
    // key type of the `Dictionary<DictionaryEntry<string, int>, V>` shape the
    // rule corpus already exercises (case `l4_20_9901`), so it is a legal
    // element.
    //
    // The entry carries NO TypeSymbol (isDictEntryRecordTy's comment: neither
    // spelling of the compiler-builtin TypeRef has a declaration), so the
    // `elemRec` test above — which asks for one — never sees it, and the
    // entry fell through to the identity-hash fallback below. That fallback's
    // tail is `CreateZExtOrBitCast(v, i64())`, and `ZExt` accepts only integer
    // and pointer operands — the entry's two-field struct `{ ptr, i32 }`
    // reaching it tripped the verifier at "ZExt only operates on integer /
    // %1 = zext { ptr, i32 } %hash.v to i64", aborting the compile.
    //
    // MEASURED on this fix's parent (012af5805), `d.ToArray().ToSet()` over a
    // `Dictionary<string, int>`: exactly that abort. `Union`/`Intersect`/
    // `Except` (whose membership dict is dict-backed, so their hash trampoline
    // is not dead code) abort the same way over the same element.
    //
    // The fix routes the entry to `buildValueHashTrampoline`, whose
    // `emitValueHashCode` owns the entry's fold (fix #10168): the record fold
    // (seed 17, `h = h*31 + memberHash`) over the two components' DECLARED
    // types — the `Key` by §4.6's CONTENT when it is a `string`, the `Value` by
    // its bits. That is the SAME fold the dictionary-key path uses, and the
    // same one the equality half uses (`emitValueEquality`'s entry arm), so
    // §8.3's "if `a.Equals(b)` then `a.GetHashCode() = b.GetHashCode()`" holds
    // inside the membership dict — the invariant the set's dedup depends on.
    if (elemRef && isDictEntryRecordTy(elemRef))
        return buildValueHashTrampoline(elemRef);
    // Fallback: hash the element bytes by loading the pointer-width value and
    // returning its bit pattern as a uint64. For a class pointer `T*` this is
    // identity hash (pointer value), consistent with reference equality.
    auto* fty = llvm::FunctionType::get(i64(), {ptrTy()}, false);
    auto* fn = llvm::Function::Create(fty, llvm::Function::InternalLinkage,
                                      "bz$linq$hash", module_.get());
    auto savedIP = builder_.saveIP();
    llvm::Function* savedFn = currentFn_;
    currentFn_ = fn;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entry);
    llvm::Value* v = builder_.CreateLoad(elemTy, fn->getArg(0), "hash.v");
    llvm::Value* h = nullptr;
    if (elemTy->isPointerTy()) {
        // fix #2773 / §8.3: a pointer-shaped element that is not an
        // hashable VALUE type is a class/interface/`Object` reference.
        // Its §8.3 hash is the user's `GetHashCode` override when declared,
        // else the ASSIGNED identity hash (bz_obj_identity_hash — "identity
        // hashes are assigned, not derived … never expose addresses"), NOT the
        // raw pointer bits. lowerObjectGetHashCode dispatches exactly that
        // (null → 0, a run-time string → its content hash, otherwise
        // vtable[kGetHashCodeSlot]), which is the hash side of the SAME
        // vtable pair the equality trampoline now dispatches through
        // (lowerObjectEquals → vtable[kEqualsSlot]). Keeping the pair together
        // is what makes §8.3's `a.Equals(b) ⇒ a.GetHashCode() = b.GetHashCode()`
        // hold inside the membership dict: before this fix the hash was
        // pointer identity while the equality trampoline content-compared the
        // object's bytes as a `%bz.string`, so the two disagreed *and* the
        // comparison was memory-unsafe.
        if (llvm::Value* oh = lowerObjectGetHashCode(v))
            h = builder_.CreateZExt(oh, i64());
        else
            h = builder_.CreatePtrToInt(v, i64());  // defensive (unreachable)
    } else if (elemTy->isIntegerTy(64)) {
        // per stdlib §2.5 (#7716): a DateTime hashes its tick count, matching
        // the kind-3 equality trampoline's tick equality.
        h = isDateTimeValueRef(elemRef) ? dtTicksOf(v) : v;
    } else if (elemTy->isIntegerTy(32)) {
        h = builder_.CreateZExt(v, i64());
    } else {
        h = builder_.CreateZExtOrBitCast(v, i64());
    }
    builder_.CreateRet(h);
    builder_.restoreIP(savedIP);
    currentFn_ = savedFn;
    return fn;
}

// stdlib §5 Combination: Zip combine trampoline `void(closure, a, b, out)`.
// Loads the left (aTy) and right (bTy) elements, calls the closure
// `(env, a, b) -> outTy`, and stores the projected result through `out`.
llvm::Function* Emitter::buildZipTrampoline(llvm::Type* aTy, llvm::Type* bTy,
                                            llvm::Type* outTy) {
    auto* fty = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                        {ptrTy(), ptrTy(), ptrTy(), ptrTy()}, false);
    auto* fn = llvm::Function::Create(fty, llvm::Function::InternalLinkage,
                                      "bz$linq$zip", module_.get());
    auto savedIP = builder_.saveIP();
    llvm::Function* savedFn = currentFn_;
    currentFn_ = fn;
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    builder_.SetInsertPoint(entry);
    llvm::Value* closure = fn->getArg(0);
    llvm::Value* a = builder_.CreateLoad(aTy, fn->getArg(1), "zip.a");
    llvm::Value* b = builder_.CreateLoad(bTy, fn->getArg(2), "zip.b");
    llvm::Value* fnPtr = builder_.CreateLoad(ptrTy(), closure, "zip.fn");
    llvm::Value* envSlot = builder_.CreateGEP(ptrTy(), closure, {builder_.getInt32(1)});
    llvm::Value* envPtr = builder_.CreateLoad(ptrTy(), envSlot, "zip.env");
    auto* clTy = llvm::FunctionType::get(outTy, {ptrTy(), aTy, bTy}, false);
    llvm::Value* r = builder_.CreateCall(clTy, fnPtr, {envPtr, a, b}, "zip.r");
    builder_.CreateStore(r, fn->getArg(3));
    builder_.CreateRetVoid();
    builder_.restoreIP(savedIP);
    currentFn_ = savedFn;
    return fn;
}

// stdlib §5 (#651/#752): is `e` a `GroupBy(keySelector)` call — a CallExpr whose
// callee is a MemberAccessExpr with member "GroupBy" and exactly one argument?
bool Emitter::isGroupByCall(const ast::Expr* e) const {
    auto* call = dynamic_cast<const ast::CallExpr*>(e);
    if (!call || !call->callee || call->args.size() != 1 || !call->args[0].value)
        return false;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get());
    if (!ma || ma->member != "GroupBy" || !ma->target) return false;
    // fix #6711 (§7.5, stdlib §5, v0.339): a USER-declared `GroupBy` (sema
    // resolved the callee to a symbol; the stdlib one has none) is an ordinary
    // call, not the intrinsic. Every syntactic GroupBy site shares this gate.
    return ctx_.exprSymbol(*call->callee) == nullptr;
}

const ast::LocalDecl* Emitter::storedGroupByDecl(const ast::Expr* e) const {
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
    if (!id) return nullptr;
    auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
    // LOCALDECL-ONLY: only a `var` / `using var` initializer is lowered to the
    // stored node (lowerLocalDecl); a `const` binds no lazy query.
    auto* ld = loc ? dynamic_cast<const ast::LocalDecl*>(loc->decl) : nullptr;
    if (!ld || ld->type || !ld->initializer ||
        !isGroupByCall(ld->initializer.get()))
        return nullptr;
    return ld;
}

namespace {
// F5 #4694 fix-forward: the consuming positions collectStoredGroupByScopeOwned
// recognises (with the iterable of a `for` and a plain argument, see
// below). A terminal here returns a value that does not hold the node
// (a scalar, a fresh array, or a grouping the node hands over); GetEnumerator
// and every deferred operator are deliberately absent.
bool isStoredGroupByTerminalName(std::string_view m) {
    static const char* const kNames[] = {
        "Count", "LongCount", "Any", "All", "Contains", "First", "FirstOrNull",
        "Last", "LastOrNull", "Single", "SingleOrNull", "ElementAt",
        "ElementAtOrNull", "Sum", "Min", "Max", "Average", "Aggregate",
        "ToArray", "ToList", "ToSet", "ToDictionary", "ForEach",
        "SequenceEqual", "MinBy", "MaxBy"};
    for (const char* n : kNames)
        if (m == n) return true;
    return false;
}
}  // namespace

void Emitter::collectStoredGroupByScopeOwned(
        const ast::LocalDecl* ld,
        const std::vector<std::unique_ptr<ast::Stmt>>& body) {
    if (!ld || storedGroupByScopeOwned_.count(ld)) return;
    auto refersToLd = [&](const ast::Expr* e) -> const ast::IdentifierExpr* {
        auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
        if (!id) return nullptr;
        auto* loc = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*id));
        return (loc && loc->decl == ld) ? id : nullptr;
    };
    // N: every reference sema resolved to this declaration, anywhere.
    std::size_t total = 0;
    for (const auto& [e, sym] : ctx_.allExprSymbols()) {
        auto* loc = dynamic_cast<sema::LocalSymbol*>(sym);
        if (loc && loc->decl == ld && dynamic_cast<const ast::IdentifierExpr*>(e))
            ++total;
    }
    if (total == 0) {  // never referenced: the owner is its only discharge
        storedGroupByScopeOwned_.insert(ld);
        return;
    }
    std::unordered_set<const ast::IdentifierExpr*> consumed;
    // Peel a chain of deferred operators (`g.Where(..).Select(..)`) down to
    // its root; record the root when it is this binding.
    auto rootOfChain = [&](const ast::Expr* e) {
        while (e) {
            if (const ast::IdentifierExpr* id = refersToLd(e)) {
                consumed.insert(id);
                return;
            }
            auto* c = dynamic_cast<const ast::CallExpr*>(e);
            if (!c || !c->callee) return;
            auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(c->callee.get());
            if (!ma || !ma->target) return;
            if (!isLazyEnumerableType(ctx_.exprType(*c))) return;
            e = ma->target.get();
        }
    };
    auto scanExpr = [&](const ast::Expr* root) {
        common::forEachSyncSubExpr(root, [&](const ast::Expr& n) {
            auto* c = dynamic_cast<const ast::CallExpr*>(&n);
            if (!c || !c->callee) return;
            // §29.11 item 3: a plain argument is an ordinary BORROW for the
            // call ("the frame's disposal obligation stays with the caller"),
            // so the callee consumes the node inside this scope. A `move g`
            // argument is a MoveExpr, not the identifier, so it stays
            // uncounted: a transfer.
            for (const auto& a : c->args)
                if (a.modifier.empty() && !a.isDiscard && a.value)
                    rootOfChain(a.value.get());
            auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(c->callee.get());
            if (!ma || !ma->target || !isStoredGroupByTerminalName(ma->member))
                return;
            if (isLazyEnumerableType(ctx_.exprType(*c))) return;
            rootOfChain(ma->target.get());
        });
    };
    // A statement kind not listed here contributes no consuming position, so
    // a reference inside it stays uncounted and the binding stays out (the
    // safe direction).
    std::function<void(const ast::Stmt*)> scanStmt = [&](const ast::Stmt* s) {
        if (!s) return;
        auto stmts = [&](const std::vector<std::unique_ptr<ast::Stmt>>& v) {
            for (const auto& x : v) scanStmt(x.get());
        };
        if (auto* d = dynamic_cast<const ast::LocalDecl*>(s)) {
            scanExpr(d->initializer.get());
        } else if (auto* cd = dynamic_cast<const ast::LocalConstDecl*>(s)) {
            scanExpr(cd->value.get());
        } else if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(s)) {
            scanExpr(es->expr.get());
        } else if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(s)) {
            scanExpr(rs->value.get());
        } else if (auto* as = dynamic_cast<const ast::AssignmentStmt*>(s)) {
            scanExpr(as->value.get());
        } else if (auto* is = dynamic_cast<const ast::IfStmt*>(s)) {
            scanExpr(is->ifBranch.condition.get());
            stmts(is->ifBranch.body);
            for (const auto& b : is->elifBranches) {
                scanExpr(b.condition.get());
                stmts(b.body);
            }
            stmts(is->elseBody);
        } else if (auto* ws = dynamic_cast<const ast::WhileStmt*>(s)) {
            scanExpr(ws->condition.get());
            stmts(ws->body);
        } else if (auto* fs = dynamic_cast<const ast::ForStmt*>(s)) {
            // An `await for` is not a lazy-query consumer.
            if (!fs->isAwait) rootOfChain(fs->iterable.get());
            scanExpr(fs->iterable.get());
            stmts(fs->body);
        } else if (auto* db = dynamic_cast<const ast::DoEndBlock*>(s)) {
            stmts(db->body);
        } else if (auto* ts = dynamic_cast<const ast::TryStmt*>(s)) {
            stmts(ts->body);
            stmts(ts->finallyBody);
        }
    };
    for (const auto& s : body) scanStmt(s.get());
    if (consumed.size() == total) storedGroupByScopeOwned_.insert(ld);
}

llvm::Value* Emitter::lowerGroupByMaterialize(const ast::CallExpr& srcCall,
                                              bool deferred, bool scopeOwned) {
    // The caller guarantees isGroupByCall(&srcCall).
    auto* srcMa = dynamic_cast<const ast::MemberAccessExpr*>(srcCall.callee.get());
    if (!srcMa || !srcMa->target) return nullptr;
    // srcMa->target is the source collection/lazy.
    auto* srcRecvTy = ctx_.exprType(*srcMa->target);
    // fix-forward #9491 (stdlib §5 / §4.12, v0.360): the SOURCE element type
    // of a USER class that implements `IEnumerable<T>` is the `T` of the
    // interface it implements — it is NOT at the receiver's `genericArgs[0]`
    // (a user class carries no generic argument of its own). So the
    // source-element read below fell back to `i32` / a 4-byte stride, which
    // is right for an `int` element only by luck. Read the element type from
    // the shared recognizer — the same answer the materializer and sema
    // read.
    sema::TypeRef* valElemRef =
        (sema::userEnumerableClassElemType(srcRecvTy))
        ? sema::userEnumerableClassElemType(srcRecvTy)
        : ((srcRecvTy && !srcRecvTy->genericArgs.empty())
               ? srcRecvTy->genericArgs[0] : nullptr);
    llvm::Type* valElemTy = valElemRef ? lowerTypeRef(valElemRef) : i32();
    int64_t val_esz = lazyElemSize(valElemTy, module_->getDataLayout());
    // Determine key element type from the key lambda's return.
    sema::TypeRef* keyElemRef = valElemRef; // default: identity
    auto* callTy = ctx_.exprType(srcCall);
    // callTy = IEnumerable<IGrouping<TKey,T>>; IGrouping genericArgs[0]=TKey.
    if (callTy && !callTy->genericArgs.empty() &&
        callTy->genericArgs[0] &&
        callTy->genericArgs[0]->astNode &&
        callTy->genericArgs[0]->astNode->name &&
        !callTy->genericArgs[0]->astNode->name->parts.empty() &&
        callTy->genericArgs[0]->headName() == "IGrouping" &&
        callTy->genericArgs[0]->genericArgs.size() >= 1) {
        keyElemRef = callTy->genericArgs[0]->genericArgs[0];
    }
    llvm::Type* keyElemTy = keyElemRef ? lowerTypeRef(keyElemRef) : i32();
    int64_t key_esz = lazyElemSize(keyElemTy, module_->getDataLayout());
    // Lower the source to a lazy enumerator.
    sema::TypeRef* dummyElem = nullptr;
    llvm::Value* srcLazy = lowerToLazyEnumerator(*srcMa->target, dummyElem);
    if (!srcLazy) return nullptr;
    // Lower the key lambda to a closure. Use selector trampoline (kind 1):
    // void(cl, elem, out) so the key is written as bytes into the output slot.
    llvm::Value* closure = nullptr;
    {
        auto* funcRef = ctx_.makeTypeRef();
        funcRef->kind = sema::TypeRef::Kind::Function;
        funcRef->funcReturn = keyElemRef;
        if (valElemRef) {
            sema::TypeRef::FuncParam fp;
            fp.type = valElemRef;
            funcRef->funcParams.push_back(std::move(fp));
        }
        const sema::TypeRef* saved = expectedFunctionType_;
        expectedFunctionType_ = funcRef;
        closure = lowerExpr(*srcCall.args[0].value);
        expectedFunctionType_ = saved;
    }
    if (!closure) return nullptr;
    llvm::Function* keyTramp = buildLinqTrampoline(1, valElemTy, keyElemTy);
    // #6532 / #6657: key equality is the key type's value equality (as
    // Distinct's); a float/double key takes the §4.3.1 reflexive compare.
    llvm::Value* keyEq = buildLinqTrampoline(3, keyElemTy, nullptr,
                                             hashKeyRecordOfRef(keyElemRef),
                                             keyElemRef);
    // fix #7215 / narrow #6626 (stdlib §5, spec §28.9, v0.361): a `string`
    // key is a runtime-managed value the key selector produces at +1; the
    // runtime's groupings own the kept key and give back each duplicate.
    const bool groupKeyIsStr =
        keyElemRef && isStringTypeRefNonNull(resolveTypeParamRef(keyElemRef));
    if (deferred) {
        // F5 #4694 (stdlib §5: "lazy until first enumeration"; §5 *Callback
        // retention*): the node keeps the source and the key closure until its
        // first MoveNext, so nothing runs here. It owns an inline closure
        // (`relCl`) and releases it with its parts.
        // fix-forward (§29.11: a transfer discharges the binding): only a
        // binding whose every use is a consumption in its own scope
        // (storedGroupByScopeOwned_) gets a scope-end owner. Any other node is
        // an ordinary lazy node: whichever consumer spends it frees it, in
        // whatever frame that consumer runs (a caller, a closure, an owner).
        const bool owned = scopeOwned && !disposeStack_.empty();
        // #9543 lane G (§28.9, v0.361; stdlib §5 *Callback retention*): the
        // DEFERRED node outlives the call and keeps the key closure until
        // its first `MoveNext`, so its callback slot holds +1 on every
        // shape: it steals a statement temp's reference or takes one of its
        // own, and gives it back at its dispose (`own_closure`). The EAGER
        // path below stores nothing, so it takes nothing.
        if (closure) (void)forward(followManaged(ManagedValue{}, closure));
        auto* lzFn = runtime_.declare("bz_lazy_groupby", ptrTy(),
            {ptrTy(), i64(), i64(), ptrTy(), ptrTy(), ptrTy(), i32(), i32()});
        llvm::Value* node = builder_.CreateCall(lzFn,
            {srcLazy, builder_.getInt64(val_esz), builder_.getInt64(key_esz),
             closure, keyTramp, keyEq,
             builder_.getInt32(1),
             builder_.getInt32(owned ? 1 : 0)},
            "linq.groupby.stored");
        if (groupKeyIsStr) {  // fix #7215 / narrow #6626
            auto* skFn = runtime_.declare("bz_lazy_groupby_str_keys", ptrTy(), {ptrTy()});
            node = builder_.CreateCall(skFn, {node});
        }
        // The node's STRUCT is freed by its scope-end owner, whatever consumer
        // spent it (bz_lazy_dispose); a never-enumerated binding's owner also
        // releases the source and the closure (§29.11: the frame's disposal
        // obligation stays with the binding's scope).
        if (owned) {
            auto* ownFn = runtime_.declare("bz_lazy_groupby_owner", ptrTy(), {ptrTy()});
            llvm::Value* owner =
                builder_.CreateCall(ownFn, {node}, "linq.groupby.owner");
            llvm::AllocaInst* oslot = entryAlloca(ptrTy());
            builder_.CreateStore(owner, oslot);
            if (smStateStruct_) keepSlotInFrame(oslot);
            Disposal d{oslot, nullptr};
            d.iterEnumDispose = true;
            disposeStack_.back().push_back(d);
        }
        return node;
    }
    auto* gbFn = runtime_.declare(groupKeyIsStr ? "bz_groupby_to_array_str_keys"
                                                : "bz_groupby_to_array", ptrTy(),
        {ptrTy(), i64(), i64(), ptrTy(), ptrTy(), ptrTy()});
    llvm::Value* groups = builder_.CreateCall(gbFn,
        {srcLazy, builder_.getInt64(val_esz), builder_.getInt64(key_esz),
         closure, keyTramp, keyEq}, "linq.groupby");
    return groups;
}

// fix #9840 (spec §28.3 announcement table, §28.9, v0.360): is the receiver of a
// §5 terminal a NAMED source, one owned by a scope or an object rather than by
// this expression? A local, a parameter, and a bare-identifier FIELD (implicit
// `this`, or a static field) are named; a field/property read through a member
// access (`this.seq`, `obj.seq`) is owned by the object. A bare-identifier
// property read is named when it is an auto-property or a proven lend (§28.9
// makes a property read a lend), mirroring the for-in consumers.
// fix #9845 (spec §28.3 announcement table, §28.9, v0.360): a postfix `!` only
// asserts non-null; it does not mint a value. `_s!.Count()` reads the same
// named field as `_s.Count()`, so the `!` wrapper is unwrapped first (as
// `isOrderedBorrowCallResult` does). A `call()!` still reaches the fresh-
// temporary arm, because its operand is a CallExpr.
//
// fix #10491 (spec §26.7, §28.3 K3, §28.9, v0.363): the RECEIVER — the
// `this` of the enclosing EXTENSION body — is a NAMED source too: it is owned
// by the CALLER's scope, not by this expression.
//
// §26.7: "The receiver is always a borrow; extensions cannot store `this`,
// return it as `owned`, or dispose it." A §5 terminal over the receiver
// therefore LENDS the source: the drain may read it and must not discharge
// it. MEASURED on r30-c1 (issue #10491): a user `extension IEnumerable<T>`
// body whose terminal is `this.Count()` disposed the extension's receiver —
// the vtable-backed drain's end-of-drain path called the receiver's vtable
// slot 1 (Dispose) on `this` — and the CALLER's own scope-end auto-drop
// (§28.3) then read the freed wrapper: a heap-use-after-free (ASan:
// "heap-use-after-free … READ of size 8 in main", freed by
// `bz$arrenum$i32$Dispose`). The `this` arm below answers the SAME
// ownership question the arms above answer ("is this value owned by a scope
// or an object rather than by this expression?"), and the receiver's answer
// is the caller's.
//
// The two shapes this arm must NOT swallow are unchanged: a fresh temporary
// (`P.Seq().Count()`) is still the terminal's to dispose, and a member access
// (`obj.seq`) is still the object's. The receiver is the ONE identifier the
// old test read as "nobody owns it" — it owns nothing, but the CALLER owns
// IT, which is the whole point.
//
// THE ARM'S REACH. `this` reaches THIS predicate only from an extension body
// over a compiler-known enumerable interface (the head whose type is a
// declaration-less builtin — `isVtableBackedIEnumerableType`): a class body's
// `this` has the class's own type, and the §5 terminal does not resolve on a
// user class (`no member `Count` on type `C``, §11.3 / §12.1), so the
// class-typed receiver takes the USER drain (`materializeUserEnumerableToArray`),
// which already asks the OWNERSHIP question (`isFreshOwnedClassProducer` —
// "a variable / field / `this` / property receiver is … never a fresh
// producer") and so already leaves the receiver alone. This arm is the
// vtable-backed drain's half of that same rule.
bool Emitter::materializeSourceIsNamed(const ast::Expr& recvExpr) {
    const ast::Expr* x = &recvExpr;
    while (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(x))
        x = pb->operand.get();
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(x)) {
        if (id->name == "this")
            return true;
        sema::Symbol* sym = ctx_.exprSymbol(*id);
        if (dynamic_cast<sema::LocalSymbol*>(sym) != nullptr ||
            dynamic_cast<sema::ParameterSymbol*>(sym) != nullptr ||
            dynamic_cast<sema::FieldSymbol*>(sym) != nullptr)
            return true;
        if (auto* ps = dynamic_cast<sema::PropertySymbol*>(sym))
            return sema::isAutoPropertyStorageSymbol(ps, ctx_) ||
                   (!isVirtualProperty(ps) && propertyReadIsLend(ps, x));
        return false;
    }
    return dynamic_cast<const ast::MemberAccessExpr*>(x) != nullptr;
}

// fix #9563 (stdlib §5, spec §28.3 *Exception-path discharge*, §28.9, v0.360):
// see the declaration. A materializing drain (`materializeVtableIEnumerableToArray`,
// `materializeUserEnumerableToArray`) holds three things no scope's unwind list
// knows about: the half-built snapshot array, the per-consumption enumerator
// (or the §29.11 wrapper that owns it) and, for a temporary receiver, the
// source. The ordinary post-call gate (`emitPendingCheck`) unwinds the ENCLOSING
// scopes only, so a throw from `MoveNext` / `Current` left all three — MEASURED
// on r30-c1: 38400 B in 800 allocations over 200 throwing `Count()`s.
//
// The test is `emitPendingCheck`'s own (in flight, and — inside a disposer
// body — new to that body), so a drain reached with an exception already
// propagating does not free a live snapshot. The disposals run through §29.11
// vtable slot 1, the SAME call the normal end of the drain makes, and the
// array's free releases each retained `string` element (the +1 the drain took
// with `emitStringRetain`) exactly once. Nothing else can see the array: it is
// not yet wrapped in a lazy source, so there is no second owner.
void Emitter::emitMaterializeDrainFaultCheck(
        llvm::Value* arr, bool strElems,
        const std::vector<llvm::Value*>& slot1Objs) {
    llvm::Value* exc = builder_.CreateLoad(ptrTy(), emitExcSlot(), "drain.exc");
    llvm::Value* pending = builder_.CreateICmpNE(
        exc, llvm::ConstantPointerNull::get(ptrTy()));
    if (llvm::Value* entryExc = disposerEntryExcHere())
        pending = builder_.CreateAnd(pending,
                                     builder_.CreateICmpNE(exc, entryExc));
    auto* cleanBB = llvm::BasicBlock::Create(llvm_, "drain.fault", currentFn_);
    auto* contBB = llvm::BasicBlock::Create(llvm_, "drain.cont", currentFn_);
    builder_.CreateCondBr(pending, cleanBB, contBB);

    builder_.SetInsertPoint(cleanBB);
    llvm::Value* nullp = llvm::ConstantPointerNull::get(ptrTy());
    builder_.CreateCall(
        runtime_.declare("bz_array_free", llvm::Type::getVoidTy(llvm_),
                         {ptrTy(), ptrTy()}),
        {arr, strElems ? static_cast<llvm::Value*>(stringElementReleaseThunk())
                       : nullp});
    auto* dispTy =
        llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_), {ptrTy()}, false);
    for (llvm::Value* obj : slot1Objs) {
        llvm::Value* vt = builder_.CreateLoad(ptrTy(), obj);
        llvm::Value* slot = builder_.CreateGEP(ptrTy(), vt, {builder_.getInt32(1)});
        llvm::Value* fn = builder_.CreateLoad(ptrTy(), slot);
        builder_.CreateCall(dispTy, fn, {obj});
    }
    builder_.CreateBr(contBB);

    builder_.SetInsertPoint(contBB);
    // Route the fault outward (the cleanup above left it in the slot).
    emitPendingCheck();
}

// issue #995 / stdlib §5 / §29.11: materialize a VTABLE-BACKED `IEnumerable<T>`
// receiver (interface-typed local/param, or a yield-method result) into a fresh
// owned `Array<T>` (a bz_array_t* of element bytes) by driving the iterator
// vtable protocol ONCE in IR. The vtable layout is
// [0]=td,[1]=Dispose,[2]=MoveNext,[3]=Current,[4]=GetEnumerator (§29.11).
//
// Protocol (mirrors lowerIEnumerableBuiltinFor's vtable branch):
//   1. GetEnumerator (slot 4) on the source → a FRESH, INDEPENDENT enumerator.
//   2. Loop: MoveNext (slot 2) → i1; while true, Current (slot 3) → element BY
//      VALUE in its natural LLVM type; append the element's bytes to the array.
//   3. Dispose (slot 1) the enumerator exactly once after the drain.
//
// Disposal is exactly-once and leak-free:
//   - The per-consumption ENUMERATOR (the GetEnumerator clone) is disposed here.
//   - The SOURCE IEnumERABLE is NOT disposed here when it is a named
//     local/param/field — that value is disposed at its own scope end
//     (registerIterableSourceDisposal / registerUsingDisposal, §29.11). It IS
//     disposed here when it is a freshly produced temporary (a CallExpr/NewExpr
//     result with no owning binding, e.g. `P.Seq().Count()`) — nobody else owns
//     it. This mirrors lowerIEnumerableBuiltinFor's `sourceIsNamedLocal` rule,
//     so there is no double-free and no leak.
//
// The resulting Array<T> is a borrowing snapshot of the enumerated bytes (it
// owns no elements). The caller wraps it via bz_lazy_from_owned_array, so the
// lazy pipeline's dispose (a terminal's bz_lazy_to_array drain, or a
// Where/Select/… for-in) frees the array exactly once with a null disposer
// (leak-free, no double-free). Returns the array pointer, or null if the
// receiver is not a vtable-backed IEnumerable.
llvm::Value* Emitter::materializeVtableIEnumerableToArray(
    const ast::Expr& recvExpr, sema::TypeRef*& elemRef) {
    auto* recvTy = ctx_.exprType(recvExpr);
    if (!isVtableBackedIEnumerableType(recvTy)) return nullptr;
    elemRef = recvTy->genericArgs[0];
    // fix #8240 (stdlib §5.1 / §2.8, spec §14.2 *Interface conformance* rule
    // 6 / §14.1, v0.355): the element may be a TYPE PARAMETER, and the
    // element byte size must be read at THIS INSTANTIATION. `lowerTypeRef`
    // alone cannot resolve it: the element TypeRef here is the RECEIVER's
    // DECLARED element (`IEnumerable<T>`'s `T`), which carries no AST node of
    // its own, so the placeholder `i32` was used and the materialized array
    // got a 4-BYTE stride while the element is a POINTER (8 bytes).
    //
    // MEASURED on the tip without this line: the materialized array was
    // allocated `bz_array_alloc(4, 8)` — a 4-byte stride — so each element
    // POINTER was truncated to 4 bytes on the way in, and the §5.1 terminal
    // that walks the array with an 8-byte stride read the high half of the
    // previous pointer: the comparator was handed a NULL `this` and the
    // program SEGFAULTED (rc=139). The base REFUSED that shape (the #2770
    // backstop), so the crash would have been a REGRESSION introduced by
    // admitting the shape.
    //
    // `resolveTypeParamRef` is the #567 mechanism — the ACTIVE
    // MONOMORPHIZATION's binding for the parameter — so at the instantiation
    // the element's real size is read. The ERASED template body (§14.1's dead
    // pass) has no binding and keeps the placeholder size; that body never
    // runs.
    llvm::Type* elemTy = lowerTypeRef(resolveTypeParamRef(elemRef));
    if (!elemTy) return nullptr;

    llvm::Value* srcObj = lowerExpr(recvExpr);
    if (!srcObj) return nullptr;

    // Element byte size for the array (mirrors lazyElemSize / collectionElemSize).
    const llvm::DataLayout& dl = module_->getDataLayout();
    int64_t esz = 8;
    if (elemTy->isIntegerTy(32) || elemTy->isFloatTy()) esz = 4;
    else if (elemTy->isIntegerTy(1) || elemTy->isIntegerTy(8)) esz = 1;
    else if (elemTy->isIntegerTy(16)) esz = 2;
    else if (elemTy->isStructTy() || elemTy->isArrayTy())  // #10776: `[N]T`
        esz = (int64_t)dl.getTypeAllocSize(elemTy);

    // 1. GetEnumerator (slot 4): a fresh, independent enumerator over the source.
    llvm::Value* srcVt = builder_.CreateLoad(ptrTy(), srcObj);
    llvm::Value* geSlotPtr =
        builder_.CreateGEP(ptrTy(), srcVt, {builder_.getInt32(4)});
    llvm::Value* geFnPtr = builder_.CreateLoad(ptrTy(), geSlotPtr);
    auto* geTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, false);
    llvm::Value* en = builder_.CreateCall(geTy, geFnPtr, {srcObj}, "mat.getenum");

    // fix #9828 (stdlib §5, spec §28.3 *Exception-path discharge*, §28.9,
    // v0.360): a user `GetEnumerator()` may THROW. No enumerator exists then,
    // so nothing but a TEMPORARY source is owned here (a named source is
    // disposed at its own scope end, as on the drain's later gates). Give it
    // back before the snapshot is allocated and the drain started, then route
    // the fault outward. Same new-exception test as the drain gates.
    {
        llvm::Value* gExc =
            builder_.CreateLoad(ptrTy(), emitExcSlot(), "mat.ge.exc");
        llvm::Value* gPending = builder_.CreateICmpNE(
            gExc, llvm::ConstantPointerNull::get(ptrTy()));
        if (llvm::Value* entryExc = disposerEntryExcHere())
            gPending = builder_.CreateAnd(
                gPending, builder_.CreateICmpNE(gExc, entryExc));
        auto* gFaultBB =
            llvm::BasicBlock::Create(llvm_, "mat.ge.fault", currentFn_);
        auto* gContBB =
            llvm::BasicBlock::Create(llvm_, "mat.ge.cont", currentFn_);
        builder_.CreateCondBr(gPending, gFaultBB, gContBB);
        builder_.SetInsertPoint(gFaultBB);
        if (!materializeSourceIsNamed(recvExpr)) {
            auto* dTy = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                                {ptrTy()}, false);
            llvm::Value* svt = builder_.CreateLoad(ptrTy(), srcObj);
            llvm::Value* sslot =
                builder_.CreateGEP(ptrTy(), svt, {builder_.getInt32(1)});
            builder_.CreateCall(dTy, builder_.CreateLoad(ptrTy(), sslot),
                                {srcObj});
        }
        builder_.CreateBr(gContBB);
        builder_.SetInsertPoint(gContBB);
        emitPendingCheck();
    }

    // Allocate the result array (esz-byte elements).
    auto* allocFn = runtime_.declare("bz_array_alloc", ptrTy(), {i64(), i64()});
    llvm::Value* arr = builder_.CreateCall(
        allocFn, {builder_.getInt64(esz), builder_.getInt64(8)}, "mat.arr");

    auto* addFn = runtime_.declare("bz_array_add", llvm::Type::getVoidTy(llvm_),
                                   {ptrTy(), ptrTy(), i64()});
    auto* moveNextTy = llvm::FunctionType::get(i1(), {ptrTy()}, false);
    auto* currentTy = llvm::FunctionType::get(elemTy, {ptrTy()}, false);

    // 2. Drain loop: while MoveNext(en) { append Current(en) to arr }.
    auto* condBB = llvm::BasicBlock::Create(llvm_, "mat.cond", currentFn_);
    auto* bodyBB = llvm::BasicBlock::Create(llvm_, "mat.body", currentFn_);
    auto* endBB  = llvm::BasicBlock::Create(llvm_, "mat.end",  currentFn_);
    builder_.CreateBr(condBB);

    builder_.SetInsertPoint(condBB);
    llvm::Value* vt = builder_.CreateLoad(ptrTy(), en);
    llvm::Value* mnSlot = builder_.CreateGEP(ptrTy(), vt, {builder_.getInt32(2)});
    llvm::Value* mnFn = builder_.CreateLoad(ptrTy(), mnSlot);
    llvm::Value* moved = builder_.CreateCall(moveNextTy, mnFn, {en}, "mat.moved");
    // §29.2/§31 (#630): MoveNext runs the iterator body; an exception thrown
    // there sets bz$exc and returns false. Surface it (the standard post-call
    // gate) instead of silently ending the drain.
    //
    // fix #9563 (spec §28.3 *Exception-path discharge*, §28.9, v0.360): the
    // snapshot buffer, the per-consumption enumerator and a temporary source
    // are owned by THIS drain and are on no scope's unwind list, so the
    // gate gives them back itself before it routes the fault outward. A
    // named source is disposed at its own scope end and is left alone.
    std::vector<llvm::Value*> drainOwned{en};
    const bool matSourceIsNamed = materializeSourceIsNamed(recvExpr);
    if (!matSourceIsNamed) drainOwned.push_back(srcObj);
    const sema::TypeRef* matStrElem = resolveTypeParamRef(elemRef);
    const bool matStrElems =
        matStrElem && matStrElem->kind == sema::TypeRef::Kind::Primitive &&
        matStrElem->primitive == sema::PrimitiveType::String &&
        elemTy->isPointerTy();
    emitMaterializeDrainFaultCheck(arr, matStrElems, drainOwned);
    builder_.CreateCondBr(moved, bodyBB, endBB);

    builder_.SetInsertPoint(bodyBB);
    llvm::Value* vt2 = builder_.CreateLoad(ptrTy(), en);
    llvm::Value* curSlot = builder_.CreateGEP(ptrTy(), vt2, {builder_.getInt32(3)});
    llvm::Value* curFn = builder_.CreateLoad(ptrTy(), curSlot);
    llvm::Value* curVal = builder_.CreateCall(currentTy, curFn, {en}, "mat.cur");
    // fix #9563: `Current` may raise too (a getter that throws) — gate it
    // BEFORE the element is retained / appended, as the user-class drain does.
    emitMaterializeDrainFaultCheck(arr, matStrElems, drainOwned);
    // fix #2738 / §28.3 / §29.2 (v0.282): for a non-nullable string element,
    // the iterator's `yield return <+1 producer>` mints a fresh +1 reference
    // that the §29.2 row 3 enumerator-doesn't-dispose assumption relied on the
    // consumer to release. The for-in case takes the iterator as the sole
    // borrower — the iterator's current_val slot retains the +1 across the
    // iteration and the yield-store prev-dispose (#2738's primary fix) + the
    // iterator's Dispose release the +1 at the right times. The
    // vtable-materialize drain copies curVal's pointer into arr via
    // bz_array_add (which is a byte-copy, no retain), so the iterator's +1 is
    // the ONLY holder until the iterator disposes — but the iterator's yield-
    // store prev-dispose FREES the previous +1 before the next yield's store
    // overwrites the slot, and the iterator's Dispose FREES the last +1.
    // Without a balancing retain HERE, the previous N-1 curVal pointers in arr
    // (and the last one, after Dispose) are dangling when arr is later wrapped
    // as a lazy source and drained into the outer ToArray's result array. The
    // bz_array_retain_strings at the outer ToArray intercept (Calls3.cpp line
    // ~1709) retains each string by 1 — but for THIS materialize path, the
    // outer retain is also the over-count (#2738's second orphan: mat_arr is
    // freed at bz_lazy_dispose before the result array's lifetime ends, so
    // mat_arr's retains here are orphaned unless the outer retain is skipped
    // for this path). The conditional outer-retain skip below (line ~1718)
    // matches this conditional retain so the two stay in lockstep. Gated on
    // the same string primitive predicate as the iterElemSemaTy
    // checks elsewhere so class elements / value primitives
    // are unaffected (they don't mint a +1 refcount on yield).
    // fix #9064 / §3.6 / §28.9 / §28.11 (v0.359): the `!nullable` gate is
    // GONE — a `string?` element is the same §28.11 *runtime-managed
    // reference* row as a `string` one, so this materialize drain takes the
    // +1 the outer ToArray's skip defers to it, and the result array's free
    // gives it back. The gate was issue #9064.
    // fix-forward #9100 / §3.6 rule 2 / §14.1 / §28.11 (v0.359): read the
    // SUBSTITUTED element type — this retain is the take half the outer
    // ToArray's `skipOuterRetain` defers to, the result is an `Array<T>` whose
    // free reads the substituted type, and the skip below reads it too.
    const sema::TypeRef* matStrRef = resolveTypeParamRef(elemRef);
    if (matStrRef &&
        matStrRef->kind == sema::TypeRef::Kind::Primitive &&
        matStrRef->primitive == sema::PrimitiveType::String &&
        elemTy->isPointerTy()) {
        refs_->emitStringRetain(curVal);
    }
    // Spill the by-value element to a stack slot and append its bytes.
    auto* elemSlot = entryAlloca(elemTy);
    builder_.CreateStore(curVal, elemSlot);
    builder_.CreateCall(addFn, {arr, elemSlot, builder_.getInt64(esz)});
    builder_.CreateBr(condBB);

    builder_.SetInsertPoint(endBB);
    // 3. Dispose the enumerator exactly once (slot 1 — iterator format, not the
    //    class vtable's slot 2). Runs the state machine's pending finally blocks
    //    (state → -1) and frees the frame.
    {
        llvm::Value* dvt = builder_.CreateLoad(ptrTy(), en);
        llvm::Value* dSlot =
            builder_.CreateGEP(ptrTy(), dvt, {builder_.getInt32(1)});
        llvm::Value* dFn = builder_.CreateLoad(ptrTy(), dSlot);
        auto* dispTy =
            llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_), {ptrTy()}, false);
        builder_.CreateCall(dispTy, dFn, {en});
    }
    // fix #9781 (stdlib §5 `IOrderedEnumerable<T>` / `ThenBy`, v0.360): a
    // source that is an ordered-query SNAPSHOT (the owning wrapper a named
    // `IOrderedEnumerable<T>` holds, marked by `orderedSnapshotVtable`) hands
    // its recorded order to this materialized copy, element for element, so a
    // `ThenBy` over it ranks by the query's keys first (bz_lazy_thenby_key).
    // Anything else implementing `IOrderedEnumerable<T>` is not marked and
    // passes null. Done BEFORE a temporary source is disposed below.
    if (isNamedOrderedEnumerableType(recvTy)) {
        if (llvm::GlobalVariable* ordVt = orderedSnapshotVtable(recvTy)) {
            llvm::Value* svt = builder_.CreateLoad(ptrTy(), srcObj, "ord.vt");
            llvm::Value* isSnap =
                builder_.CreateICmpEQ(svt, ordVt, "ord.is.snapshot");
            llvm::Value* wrap = builder_.CreateSelect(
                isSnap, srcObj, llvm::ConstantPointerNull::get(ptrTy()),
                "ord.wrap");
            builder_.CreateCall(
                runtime_.declare("bz_array_adopt_order_ranks",
                                 llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()}),
                {arr, wrap});
        }
    }
    // Dispose the SOURCE too when it is a freshly produced temporary (no owning
    // binding) — a named local/param/field source is disposed at its own scope
    // end, so disposing here would double-free.
    // fix #9801 (§28.3 *Calls mint for the mint-announcing families* clause 2
    // and announcement table row 4, v0.360): a call whose declared return is
    // the plain `IOrderedEnumerable<T>` is a receiver-sourced BORROW, so this
    // expression owes it no dispose.
    const bool sourceIsNamed = materializeSourceIsNamed(recvExpr) ||
                               isOrderedBorrowCallResult(recvExpr);
    if (!sourceIsNamed) {
        llvm::Value* svt = builder_.CreateLoad(ptrTy(), srcObj);
        llvm::Value* sSlot =
            builder_.CreateGEP(ptrTy(), svt, {builder_.getInt32(1)});
        llvm::Value* sFn = builder_.CreateLoad(ptrTy(), sSlot);
        auto* dispTy =
            llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_), {ptrTy()}, false);
        builder_.CreateCall(dispTy, sFn, {srcObj});
    }
    return arr;
}

// fix #9801 (§28.3 *Calls mint for the mint-announcing families* clause 2 and
// announcement table row 4, v0.360): is `e` a call of a user method whose
// declared, unmarked return type is the declaration-less `IOrderedEnumerable<T>`?
// That derived interface stays outside the head set at every declared-type-keyed
// boundary, so the call is row 4 (an instance or extension callee returns a
// receiver-sourced borrow) and the caller owes the result no dispose. An
// `owned IOrderedEnumerable<T>` return is row 1 and is the caller's to dispose.
bool Emitter::isOrderedBorrowCallResult(const ast::Expr& e) {
    const ast::Expr* x = &e;
    while (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(x))
        x = pb->operand.get();
    auto* call = dynamic_cast<const ast::CallExpr*>(x);
    if (!call || !call->callee) return false;
    auto* ms = dynamic_cast<sema::MethodSymbol*>(
        ctx_.exprSymbol(*call->callee));
    // A STATIC callee has no receiver to source a borrow from (row 4 rejects it
    // at the declaration), so its result keeps the caller-disposed treatment.
    if (!ms || symbol_queries::isStaticMethod(ms) || sema::methodReturnsOwned(*ms, ctx_))
        return false;
    return isNamedOrderedEnumerableType(sema::methodReturnResolvedType(*ms, ctx_));
}

// fix #9376 (stdlib §4.8 / §4.9, spec §28.9, v0.360): is `e` a storage place
// — a local, a parameter, `this`, a static or a field reached only through
// other places — so that the table it names outlives the full expression it is
// read in, and does not die as an unbound temporary at its end? A call, a
// `new`, a computed property or anything else that may yield a FRESH table is
// not: a view that table owned would be freed with it at the statement's end,
// under a query stored past it.
bool Emitter::isDictKeysViewPlace(const ast::Expr& e) {
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e)) {
        if (id->name == "this") return true;
        if (localSlot(e)) return true;
        llvm::Type* dummy = nullptr;
        if (refParamAddr(e, dummy)) return true;
        if (staticFieldGlobal(e)) return true;
        sema::Symbol* sym = ctx_.exprSymbol(e);
        return sym && (dynamic_cast<sema::FieldSymbol*>(sym) ||
                       sema::isAutoPropertyStorageSymbol(sym, ctx_));
    }
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&e)) {
        if (!ma->target) return false;
        if (staticFieldGlobal(e)) return true;
        sema::Symbol* sym = ctx_.exprSymbol(e);
        if (!sym || !(dynamic_cast<sema::FieldSymbol*>(sym) ||
                      sema::isAutoPropertyStorageSymbol(sym, ctx_)))
            return false;
        return isDictKeysViewPlace(*ma->target);
    }
    return false;
}

// fix #9376 (stdlib §4.8 / §4.9, spec §28.9, v0.360): the source of a lazy LINQ
// chain over `d.Keys`. Returns null (and lowers nothing) unless `recvExpr` is
// `<place>.Keys` on a `Dictionary<K,V>` (isDictKeysViewPlace); else the
// `Array<K>` snapshot to wrap, with `*outView` the reference-counted view
// (runtime bz_dict_keys_view_t) holding it, one reference taken for the
// enumerator the caller builds (bz_lazy_own_source kind 4 drops it at the
// enumerator's dispose).
//
// stdlib §4.9: the `Keys` view is "owned by the collection and handed out as a
// receiver-sourced borrow ... valid while the collection lives". Pre-fix the
// chain built a fresh snapshot and wrapped it BORROWING (bz_lazy_from_array),
// so nothing ever freed it: the leak. Making the LAZY its only owner (the two
// refuted attempts) released the snapshot's strings at the pipeline's dispose,
// before a ToArray retained them and under every consumer that passes a source
// string through (Select identity, SelectMany, Concat, Union, GroupBy's
// groupings) — use-after-frees. The TABLE holds the snapshot instead, for its
// whole life, and the enumerator holds it too, so a table that dies first (a
// binding reassigned under a stored query) cannot free it under the
// enumeration; the last holder frees it once. An unchanged table hands its
// newest view back rather than growing a new one.
llvm::Value* Emitter::lowerDictOwnedKeysView(const ast::Expr& recvExpr,
                                             llvm::Value*& outView) {
    outView = nullptr;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&recvExpr);
    if (!ma || !ma->target || ma->member != "Keys") return nullptr;
    const sema::TypeRef* dictTy = ctx_.exprType(*ma->target);
    if (!isDictTypeName(dictTy)) return nullptr;
    if (!isDictKeysViewPlace(*ma->target)) return nullptr;
    llvm::Value* dictObj = lowerExpr(*ma->target);
    if (!dictObj) return nullptr;
    const bool strKeys =
        genericBackingType(dictTy, 0, /*isSet=*/false, nullptr) == nullptr;
    auto* acquireFn =
        runtime_.declare("bz_dict_keys_view_acquire", ptrTy(), {ptrTy()});
    llvm::Value* cached =
        builder_.CreateCall(acquireFn, {dictObj}, "dkv.cached");
    llvm::BasicBlock* hitFrom = builder_.GetInsertBlock();
    auto* buildBB = llvm::BasicBlock::Create(llvm_, "dkv.build", currentFn_);
    auto* joinBB  = llvm::BasicBlock::Create(llvm_, "dkv.join", currentFn_);
    builder_.CreateCondBr(builder_.CreateIsNull(cached), buildBB, joinBB);
    builder_.SetInsertPoint(buildBB);
    llvm::Value* snap =
        emitDictKeysSnapshot(dictObj, dictTy, ctx_.exprType(recvExpr));
    if (!snap) return nullptr;
    auto* adoptFn = runtime_.declare("bz_dict_keys_view_adopt", ptrTy(),
                                     {ptrTy(), ptrTy(), i32()});
    llvm::Value* adopted = builder_.CreateCall(
        adoptFn, {dictObj, snap, builder_.getInt32(strKeys ? 1 : 0)},
        "dkv.adopt");
    llvm::BasicBlock* buildEnd = builder_.GetInsertBlock();
    builder_.CreateBr(joinBB);
    builder_.SetInsertPoint(joinBB);
    auto* phi = builder_.CreatePHI(ptrTy(), 2, "dkv.view");
    phi->addIncoming(cached, hitFrom);
    phi->addIncoming(adopted, buildEnd);
    outView = phi;
    auto* arrayFn = runtime_.declare("bz_dict_keys_view_array", ptrTy(), {ptrTy()});
    return builder_.CreateCall(arrayFn, {phi}, "dkv.arr");
}

// fix #9565 (spec §26.5 step 2; stdlib §5, §4.12, v0.360) — see the
// declaration in LlvmBackend_impl.hpp. The scan was written for the `for`-in
// path (#1776 / #1779) and is shared with the §5 operators over a user
// interface receiver.
sema::MethodSymbol* Emitter::uniqueEnumerableImplementer(
    const sema::TypeSymbol* iface, bool& ambiguous) {
    sema::MethodSymbol* uniqueGetEnum = nullptr;
    ambiguous = false;
    // fix #3197 / §29.2 / §2.8.2 (v0.254): also walk
    // `ctx_.importedSymbols()` — a class declared in a separate module
    // that is imported here was NEVER considered as a candidate
    // implementer, so the unique-implementer devirtualization would
    // conclude "no implementer compiled" instead of devirtualizing to the
    // imported class. The `ge != nullptr` gate answers correctly for an
    // imported method because `declareImportedFunctions` populates an
    // external-linkage stub under `methodFns_[ms]`.
    auto considerCandidate = [&](const sema::TypeSymbol* cand) {
        if (!cand || cand->kind != ast::TypeDeclKind::Class) return;
        std::vector<const sema::TypeSymbol*> supers;
        collectTypeAndBases(cand, supers);
        bool implementsIface = false;
        for (auto* s : supers) if (s == iface) { implementsIface = true; break; }
        if (!implementsIface) return;
        sema::MethodSymbol* ge = witnesses_->findMethodByName(cand, "GetEnumerator");
        if (!ge) return;  // abstract implementer with no compiled body
        if (!uniqueGetEnum) uniqueGetEnum = ge;
        else if (uniqueGetEnum != ge) { ambiguous = true; }
    };
    for (const auto& sym : ctx_.symbols()) {
        considerCandidate(dynamic_cast<const sema::TypeSymbol*>(sym.get()));
        if (ambiguous) break;
    }
    if (!ambiguous) {
        for (const sema::Symbol* sym : ctx_.importedSymbols()) {
            considerCandidate(dynamic_cast<const sema::TypeSymbol*>(sym));
            if (ambiguous) break;
        }
    }
    return ambiguous ? nullptr : uniqueGetEnum;
}

// fix-forward #9565 (spec §26.5 step 2; §13.1, §13.4, §13.7, §2.8.4 rule 4,
// §14.2; stdlib §5, v0.360) — see the declaration in LlvmBackend_impl.hpp.
// The first refutation of #9565 devirtualized through the bare scan above and
// MEASURED three miscompiles the base had refused: a record implementer
// beside a class one (the record box driven by the class's GetEnumerator,
// wrong count), a downstream-module implementer of a library's public
// interface (driven as the library's class), and a generic implementer used
// at several type arguments (ASan heap-buffer-overflow).
sema::MethodSymbol* Emitter::closedEnumerableImplementer(
    const sema::TypeSymbol* iface, bool& ambiguous, std::string& openWhy) {
    ambiguous = false;
    openWhy.clear();
    const std::string ifName = "`" + std::string(iface->name) + "`";
    auto exported = [](const sema::TypeSymbol* t) {
        return t->visibility == ast::Visibility::Public ||
               t->visibility == ast::Visibility::Protected;
    };
    // Declared in another compilation: its module may hold implementers this
    // one cannot see (an internal class among them, §13.1 / §13.4).
    if (!iface->decl) {
        openWhy = ifName + " is declared in another module" +
                  (iface->moduleName.empty()
                       ? std::string()
                       : " (`" + iface->moduleName + "`)") +
                  ", whose compilation may hold implementing types this "
                  "compilation cannot see (§13.1, §13.4)";
        return nullptr;
    }
    // §13.1 / §13.4: in a library build only an `internal` (or `private`)
    // interface is closed; an executable has no downstream (§2.8.4 rule 4).
    if (!isMainModule_ && exported(iface)) {
        openWhy = ifName + " is `public` in a library build, so a downstream "
                  "module may implement it (§13.1, §13.4, §2.8.4 rule 4)";
        return nullptr;
    }
    auto describe = [](const sema::TypeSymbol* t) {
        switch (t->kind) {
        case ast::TypeDeclKind::Record:    return std::string("record");
        case ast::TypeDeclKind::Enum:      return std::string("enum");
        case ast::TypeDeclKind::Choice:    return std::string("choice");
        case ast::TypeDeclKind::Interface: return std::string("interface");
        default:                           return std::string("class");
        }
    };
    auto check = [&](const sema::TypeSymbol* cand) {
        if (!cand || cand == iface || !openWhy.empty()) return;
        std::vector<const sema::TypeSymbol*> supers;
        collectTypeAndBases(cand, supers);
        bool implementsIface = false;
        for (auto* s : supers) if (s == iface) { implementsIface = true; break; }
        if (!implementsIface) return;
        const std::string cName =
            "the " + describe(cand) + " `" + std::string(cand->name) + "`";
        switch (cand->kind) {
        case ast::TypeDeclKind::Record:
        case ast::TypeDeclKind::Enum:
        case ast::TypeDeclKind::Choice:
            // §8.6 / §14.2: the value behind the interface is a box of this
            // type, not an instance of an implementing class.
            openWhy = cName + " implements " + ifName +
                      ", and its value is not an instance of an implementing "
                      "class (§8.6, §14.2)";
            return;
        case ast::TypeDeclKind::Interface:
            if (!isMainModule_ && exported(cand))
                openWhy = cName + " extends " + ifName +
                          " and is `public` in a library build, so a "
                          "downstream module may implement it (§13.1, §13.4)";
            return;
        default:
            break;
        }
        if (!cand->genericParams.empty()) {
            // §14.1 / §2.8.3 rule 4: one declaration, one layout per
            // instantiation — no single wrapper serves them all.
            openWhy = cName + " is generic and implements " + ifName +
                      " (§14.1, §2.8.3 rule 4)";
            return;
        }
        if (!isMainModule_ && exported(cand)) {
            // §13.7 forbids it for an internal interface; refused rather than
            // trusted, since a downstream subclass would escape the scan.
            openWhy = cName + " implements " + ifName +
                      " and is `public` in a library build (§13.7)";
            return;
        }
        if (sema::MethodSymbol* ge = witnesses_->findMethodByName(cand, "GetEnumerator"))
            if (ge->parent && !ge->parent->genericParams.empty())
                openWhy = cName + " implements " + ifName +
                          " through the `GetEnumerator` of the generic class `" +
                          std::string(ge->parent->name) +
                          "` (§14.1, §2.8.3 rule 4)";
    };
    for (const auto& sym : ctx_.symbols())
        check(dynamic_cast<const sema::TypeSymbol*>(sym.get()));
    for (const sema::Symbol* sym : ctx_.importedSymbols())
        check(dynamic_cast<const sema::TypeSymbol*>(sym));
    if (!openWhy.empty()) return nullptr;
    // The set is closed and every member is a non-generic class: the bare
    // scan's answer is now the runtime dispatch target.
    return uniqueEnumerableImplementer(iface, ambiguous);
}

// fix #9491 (stdlib §5 / §4.12 / §29.11, v0.360): materialize a USER class or
// interface that IMPLEMENTS `IEnumerable<T>` into a fresh owned `Array<T>`.
//
// stdlib §4.12 declares `public interface IEnumerable<out T>` and stdlib §5
// declares the `public extension IEnumerable<T>` block, so a class that
// implements `IEnumerable<int>` IS a sequence of `int` — as a §5 receiver and
// as the `other` argument of `Concat` / `Union` / `Intersect` / `Except` /
// `Zip` alike. MEASURED at the base (r30-c1 @ db83b5679): sema REFUSED that
// very class with the false claim "which is not a sequence" (issue #9491), and
// the compiler's own `for`-in path already enumerated it — so this is the ONE
// place the two layers disagreed.
//
// THE MECHANISM IS THE COMPILER'S OWN. `wrapUserClassAsIEnumerable` is the
// wrapper the compiler already builds for a user class that implements
// `IEnumerable<T>` (the `for`-in path's `lowerIEnumerableFor`, the
// `IEnumerable<T>`-typed local path's `lowerLocalDecl`, and the
// property-read path's `wrapPropertyArrayAsIEnumerable` all use it): a
// type-specific vtable-backed adapter
//     struct { ptr vtable, ptr enumerator, ptr source, i1 ownsSrc }
// whose vtable is §29.11's five slots
//     [0]=td, [1]=Dispose, [2]=MoveNext, [3]=Current, [4]=GetEnumerator
// and which calls the user's own `GetEnumerator` (or, for a `yield`-bearing
// one, drives the compiler-generated state machine through the `$ad` family —
// the wrapper picks the family PER INSTANCE at run time). So driving THAT
// vtable here is the same protocol the `for`-in path drives, and the
// enumerator class is found by the SAME structural scan.
//
// The drain below is the `materializeVtableIEnumerableToArray` drain with two
// differences: it starts at the wrapper's OWN enumerator (slot 2 / slot 3 —
// the wrapper has already fetched the enumerator, so slot 4 is not needed),
// and it disposes the WRAPPER (slot 1), which disposes the enumerator and —
// when the wrapper owns it — the source.
//
// THE SOURCE'S OWNERSHIP. `ownsSrc` is true only when the receiver expression
// is a FRESH OWNED PRODUCER — a `new Source()` temporary or a call declared to
// return `owned Source` — because only then has the caller solely the +1 and
// nobody else to dispose it. Every other shape is a BORROW: a local, a
// parameter, a field, `this`, a property read, or a call that returns a
// borrow are all disposed at their own lifetime end (§28.2), so the wrapper
// must not dispose them (that would be a use-after-free, and a double free
// on top). The rule is the shared §28.3 / §28.9 producer classification
// (`common::isFreshOwnedClassProducer`), NOT a syntactic shape test — see the
// fix-forward #9491 note at the site.
//
// THE STRING ELEMENT. A `string` element is a §28.11 *runtime-managed
// reference*: the materialize takes a +1 on it (`emitStringRetain`, the same
// take the vtable-backed drain takes) and the lazy source releases it at its
// own dispose (`bz_lazy_from_owned_str_dict_array` — the same helper the
// string-keyed dictionary snapshot uses; it releases the element at slot
// offset 0, which for an `Array<string>` IS the string). Without the take the
// source's own release would leave the snapshot's slot dangling.
llvm::Value* Emitter::materializeUserEnumerableToArray(
    const ast::Expr& recvExpr, llvm::Value* src, const sema::TypeRef* recvTy,
    sema::TypeRef*& elemRef) {
    if (!src || !recvTy || recvTy->kind != sema::TypeRef::Kind::Named ||
        !recvTy->declaration)
        return nullptr;
    sema::TypeRef* elem = sema::userEnumerableElemType(recvTy);
    if (!elem) return nullptr;
    elemRef = elem;
    // The element type at THIS instantiation (spec §14.1) — a type parameter
    // element resolves to its concrete substitution here, and the array's
    // stride must agree with the element's real width (the #8240 lesson the
    // vtable-backed drain records).
    llvm::Type* elemTy = lowerTypeRef(resolveTypeParamRef(elem));
    if (!elemTy) return nullptr;

    // The `IEnumerable<T>` view the wrapper needs: only its element argument
    // is read (the wrapper's `elemTy`).
    auto* iEnumTy = ctx_.makeTypeRef();
    iEnumTy->kind = sema::TypeRef::Kind::Named;
    iEnumTy->declaration = nullptr;
    iEnumTy->genericArgs.push_back(elem);

    // THE SOURCE'S OWNERSHIP — fix-forward #9491 (stdlib §5 / §28.3 / §28.9,
    // v0.360). The wrapper DISPOSES the source when it owns it, so the
    // question is the ONE ownership question: is the receiver expression a
    // FRESH OWNED PRODUCER (a `new T(...)` temporary, or a call declared to
    // return `owned T`), or a BORROW of a value somebody else owns?
    //
    // The predecessor read the question off the SYNTACTIC SHAPE ("a local or a
    // parameter, or a member access, is a borrow; anything else is a fresh
    // temporary"), and every shape it did not name was treated as an owned
    // temporary — so it DISPOSED a value it did not own. MEASURED (the
    // reviewer's probes): a bare FIELD receiver (`src.Concat(a)`, `src` an
    // `owned` field of the enclosing object) and a BORROWED CALL RESULT
    // (`h.Get().Concat(a)`, `Get()` returning the holder's own field) both
    // heap-use-after-free — the wrapper freed the holder's field, and the
    // holder's own dispose freed it again.
    //
    // The rule is `common::isFreshOwnedClassProducer` — the SHARED §28.3 / §28.9
    // producer classification (a `new T(...)`, or a call whose callee declares
    // an `owned` return, whose static result is a heap CLASS). It answers
    // FALSE for a local, a parameter, a field, `this`, a property read and a
    // non-`owned` call — every shape that is a borrow — and TRUE only for the
    // two shapes that transfer a fresh +1 the caller solely owns. That is the
    // question the wrapper's `ownsSrc` flag actually asks, and it is the same
    // question the §28.3 disposal machinery asks everywhere else, so the two
    // cannot drift.
    //
    // fix #9565 (spec §26.5 step 2; §28.3 / §28.9, v0.360): `isFreshOwnedClassProducer`
    // answers only for a heap CLASS result ("interfaces ... are not
    // `new`-of-class temporaries"), so an `owned IMine`-returning call — a
    // fresh +1 the caller solely owns, behind an interface-typed reference —
    // answered FALSE and the wrapper never disposed it: MEASURED, a 200x
    // `Make().Count()` leaked 400 objects. The same `owned`-return marker
    // (`common::calleeReturnsOwned`, the authority the shared predicate reads)
    // decides it for the interface-typed result.
    bool ownsSrc = isFreshOwnedClassProducer(&recvExpr);
    if (!ownsSrc && recvTy->declaration->kind == ast::TypeDeclKind::Interface)
        if (auto* srcCall = dynamic_cast<const ast::CallExpr*>(&recvExpr))
            ownsSrc = common::calleeReturnsOwned(*srcCall, ctx_);

    // fix #9565 (spec §26.5 step 2; stdlib §5, v0.360): a receiver whose
    // STATIC type is a user INTERFACE extending `IEnumerable<T>` declares no
    // `GetEnumerator` the wrapper can resolve, and the builtin
    // `IEnumerable<T>` carries no dispatch slot. Devirtualize to the one class
    // every implementer's `GetEnumerator` comes from (the `for`-in path's
    // #1776 rule) and wrap the reference as THAT class. When the implementers
    // are distinct (or none is compiled) no single call is sound: refuse
    // LOUDLY, never miscompile.
    //
    // fix-forward #9565 (§13.4, §2.8.4 rule 4, §14.2, v0.360): the
    // devirtualization is sound only over a CLOSED, COMPLETE implementer set
    // (`closedEnumerableImplementer`); an open one — an imported or
    // library-public interface, a record / enum / choice or generic
    // implementer — keeps the base's loud refusal, with the reason.
    const sema::TypeSymbol* wrapTs = recvTy->declaration;
    if (wrapTs->kind == ast::TypeDeclKind::Interface) {
        bool ambiguous = false;
        std::string openWhy;
        sema::MethodSymbol* ge =
            closedEnumerableImplementer(wrapTs, ambiguous, openWhy);
        if (!openWhy.empty()) {
            ctx_.diagnostics().report(
                Severity::Error, recvExpr.span.begin,
                std::string("the stdlib §5 operator over a value of the user "
                            "interface `") +
                    std::string(wrapTs->name) +
                    "` cannot be lowered: the builtin `IEnumerable<T>` "
                    "carries no itable dispatch slot, so the compiler "
                    "devirtualizes to the one implementing class only when "
                    "the implementer set is closed in this compilation, and " +
                    openWhy +
                    " (spec §26.5 step 2; stdlib §5 / §4.12, v0.360); call "
                    "the operator on a concrete class");
            return nullptr;
        }
        if (!ge || !ge->parent) {
            ctx_.diagnostics().report(
                Severity::Error, recvExpr.span.begin,
                std::string("the stdlib §5 operator over a value of the user "
                            "interface `") +
                    std::string(wrapTs->name) +
                    (ambiguous
                         ? "` is polymorphic: its implementing classes define "
                           "distinct `GetEnumerator` methods, and the builtin "
                           "`IEnumerable<T>` carries no itable dispatch slot "
                           "(spec §26.5 step 2, §14.2; stdlib §5 / §4.12, "
                           "v0.360); call the operator on a concrete class, "
                           "or refactor the implementers to share a "
                           "`GetEnumerator`"
                         : "` has no implementing class with a "
                           "`GetEnumerator` to dispatch to (spec §26.5 step 2; "
                           "stdlib §5 / §4.12, v0.360)"));
            return nullptr;
        }
        wrapTs = ge->parent;
    }
    // fix #9810 (stdlib §5, §14.1, v0.360): a CLASS receiver names its own
    // instantiation (`Gen<string>`), which the wrapper drives its
    // `GetEnumerator` / enumerator at; an interface receiver devirtualized to
    // a (non-generic, closed-set) implementing class has none to name.
    const sema::TypeRef* wrapSrcTy =
        (recvTy->declaration == wrapTs) ? recvTy : nullptr;
    // fix #9851 (spec §28.3.11 *Unbound owned temporaries*, §28.2; stdlib §5
    // element-result table, v0.360): a temporary source is disposed "at the
    // end of the full expression in which it is produced, after every use of
    // it within that expression has completed" — NOT at the end of this
    // drain. An element terminal's result is "a borrow of the element,
    // sourced from the receiver", so in `new SGen(s).First().Length` the
    // `.Length` read is a use of the source still to come when the drain
    // ends. The wrapper used to own the temporary and dispose it at the
    // drain's end (below), so the element read after it was a
    // heap-use-after-free (MEASURED on r30-c1 under ASan: a `string` element
    // whose only other reference was the snapshot's, released by the
    // terminal, and a class element the source's owned field held).
    //
    // So the discharge moves to the K8 boundary: the source is queued on the
    // full-expression temporary queue (`queueFreshReceiverTempK8` — the
    // normal edge is the boundary flush, the exception edge the unwind-only
    // entry it pushes, which also covers the wrapper's `GetEnumerator` call and
    // the drain-fault gate, both of which route through the scope's unwind
    // walk) and the wrapper is built NOT owning it. Where the queue cannot
    // take it (no scope, a disposer body) the wrapper keeps the ownership —
    // the pre-fix behaviour.
    llvm::AllocaInst* k8SrcSlot = nullptr;
    if (ownsSrc && !disposeStack_.empty() && !emittingDisposerBody_ &&
        currentFn_ && src->getType()->isPointerTy() &&
        !llvm::isa<llvm::ConstantPointerNull>(src)) {
        // fix #9864 (§28.3.11, K8, v0.360; no behaviour change): the entry
        // is this call's only when the queue GREW — an early return in
        // queueFreshReceiverTempK8 leaves `back()` naming an older entry of
        // this function, which the declined-wrap branch below would then pop.
        const std::size_t k8Before = k8RecvTemps_.size();
        queueFreshReceiverTempK8(src);
        if (k8RecvTemps_.size() == k8Before + 1 &&
            k8RecvTemps_.back().fn == currentFn_) {
            k8SrcSlot = k8RecvTemps_.back().slot;
            ownsSrc = false;
        }
    }
    llvm::Value* wrapped =
        wrapUserClassAsIEnumerable(src, wrapTs, iEnumTy, ownsSrc, wrapSrcTy);
    // The wrapper DECLINES by returning its input unchanged (no
    // `GetEnumerator`, no concrete enumerator class, no vtable) — the same
    // signal `wrapPropertyArrayAsIEnumerable`'s caller reads.
    if (!wrapped || wrapped == src) {
        // #9851: a declined wrap consumed nothing, so the K8 queueing above is
        // withdrawn (the receiver keeps exactly the disposal it had pre-fix);
        // the slot store left behind is dead.
        if (k8SrcSlot) {
            if (!k8RecvTemps_.empty() && k8RecvTemps_.back().slot == k8SrcSlot)
                k8RecvTemps_.pop_back();
            for (auto& scope : disposeStack_)
                scope.erase(std::remove_if(scope.begin(), scope.end(),
                                           [&](const Disposal& d) {
                                               return d.slot == k8SrcSlot;
                                           }),
                            scope.end());
        }
        return nullptr;
    }

    // The wrapper's §29.11 vtable slots.
    llvm::Value* vt = builder_.CreateLoad(ptrTy(), wrapped);
    auto slotFn = [&](unsigned slot) -> llvm::Value* {
        llvm::Value* addr =
            builder_.CreateGEP(ptrTy(), vt, {builder_.getInt32(slot)});
        return builder_.CreateLoad(ptrTy(), addr);
    };
    llvm::Value* moveNextFn = slotFn(2);
    llvm::Value* currentFn = slotFn(3);
    llvm::Value* disposeFn = slotFn(1);

    // The element byte size (mirrors lazyElemSize / collectionElemSize).
    const llvm::DataLayout& dl = module_->getDataLayout();
    int64_t esz = lazyElemSize(elemTy, dl);

    auto* allocFn = runtime_.declare("bz_array_alloc", ptrTy(), {i64(), i64()});
    llvm::Value* arr = builder_.CreateCall(
        allocFn, {builder_.getInt64(esz), builder_.getInt64(8)}, "ue.arr");
    auto* addFn = runtime_.declare("bz_array_add", llvm::Type::getVoidTy(llvm_),
                                   {ptrTy(), ptrTy(), i64()});
    auto* moveNextTy = llvm::FunctionType::get(i1(), {ptrTy()}, false);
    auto* currentTy = llvm::FunctionType::get(elemTy, {ptrTy()}, false);

    // The drain loop: while MoveNext(wrapper) { append Current(wrapper) }.
    auto* condBB = llvm::BasicBlock::Create(llvm_, "ue.cond", currentFn_);
    auto* bodyBB = llvm::BasicBlock::Create(llvm_, "ue.body", currentFn_);
    auto* endBB = llvm::BasicBlock::Create(llvm_, "ue.end", currentFn_);
    builder_.CreateBr(condBB);

    builder_.SetInsertPoint(condBB);
    llvm::Value* moved =
        builder_.CreateCall(moveNextTy, moveNextFn, {wrapped}, "ue.moved");
    // §29.2 / §31 (#630): MoveNext runs the enumerator's body; an exception
    // thrown there sets bz$exc and returns false — surface it (the standard
    // post-call gate) instead of silently ending the drain.
    //
    // fix #9563 (spec §28.3 *Exception-path discharge*, §28.9, v0.360): the
    // snapshot buffer and the wrapper (which owns the enumerator and, when
    // `ownsSrc`, the source) are owned by this drain and are on no scope's
    // unwind list, so the gate gives them back before it routes the fault.
    const sema::TypeRef* ueStrElem = resolveTypeParamRef(elem);
    const bool ueStrElems =
        ueStrElem && ueStrElem->kind == sema::TypeRef::Kind::Primitive &&
        ueStrElem->primitive == sema::PrimitiveType::String &&
        elemTy->isPointerTy();
    emitMaterializeDrainFaultCheck(arr, ueStrElems, {wrapped});
    builder_.CreateCondBr(moved, bodyBB, endBB);

    builder_.SetInsertPoint(bodyBB);
    llvm::Value* curVal =
        builder_.CreateCall(currentTy, currentFn, {wrapped}, "ue.cur");
    emitMaterializeDrainFaultCheck(arr, ueStrElems, {wrapped});
    // The §28.11 string-element take — the same one the vtable-backed drain
    // takes (see the header's "THE STRING ELEMENT" note).
    const sema::TypeRef* strRef = resolveTypeParamRef(elem);
    if (strRef && strRef->kind == sema::TypeRef::Kind::Primitive &&
        strRef->primitive == sema::PrimitiveType::String &&
        elemTy->isPointerTy())
        refs_->emitStringRetain(curVal);
    // Spill the by-value element to a stack slot and append its bytes.
    auto* elemSlot = entryAlloca(elemTy);
    builder_.CreateStore(curVal, elemSlot);
    builder_.CreateCall(addFn, {arr, elemSlot, builder_.getInt64(esz)});
    builder_.CreateBr(condBB);

    builder_.SetInsertPoint(endBB);
    // Dispose the wrapper: it disposes the per-consumption enumerator and —
    // when it owns it — the source, and it frees itself.
    {
        auto* dispTy = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                               {ptrTy()}, false);
        builder_.CreateCall(dispTy, disposeFn, {wrapped});
    }
    return arr;
}

llvm::Value* Emitter::lowerToLazyEnumerator(const ast::Expr& recvExpr,
                                            sema::TypeRef*& elemRef,
                                            bool ownFreshGroupings,
                                            llvm::Value** outRecvArr,
                                            bool ownSourceTemp,
                                            bool snapshotToK8) {
    if (outRecvArr) *outRecvArr = nullptr;
    lastSnapshotDeferredK8_ = false;
    auto* recvTy = ctx_.exprType(recvExpr);
    // #6380 (§28.3 *unbound owned temporaries*, §28.9, stdlib §4.4–§4.11 /
    // §4.17–§4.18, v0.338): does this receiver have an OWNER of its own? It does
    // not when it is a CALL used directly as the receiver that produced a fresh
    // value no name, field or parameter holds — an `owned`-returning producer, or
    // a fresh array/dict materializer. §28.3 K8 discharges such a temporary "at
    // the end of the full expression in which it is produced", and on every LINQ
    // source path that boundary is the CONSUMING enumeration, which is exactly
    // the lazy enumerator's lifetime. So the lazy source built below OWNS it
    // (bz_lazy_own_source) and bz_lazy_dispose reclaims it.
    //
    // WHY HERE AND NOT AT THE CONSUMER. This function lowers the receiver
    // EXPRESSION ITSELF, so by the time a terminal has rebound its `recv` to the
    // bz_lazy_to_array snapshot, the source value exists only inside this
    // callee and no consumer can name it — the residual #6380 inherits from
    // #6366. It is also the only site every consumer funnels through: a
    // `.ToArray()`/`.Sum()`/for-in over `X` and one over `X.Where(…)` both land
    // here exactly once, at the innermost source. Reclaiming here therefore
    // covers the whole family — every backing, and both reasons a receiver
    // materializes (a LINQ terminal directly, or a lazy operator ahead of one)
    // — from one site, instead of threading the value out through each.
    //
    // The gate is the SAME population `freeUnboundOwnedBorrowingArrayTemp`
    // discharges at end-of-statement (`isFreshOwnerlessArrayMaterializerExpr` /
    // `isUnboundOwnedBorrowingArrayCallExpr`), so the two reclaims can never
    // disagree about which value is unowned — one rule, two ends of the same
    // full expression.
    //
    // fix #10575 (§28.3.11 *Unbound owned temporaries*, §28.9, stdlib §4.8 /
    // §4.9, v0.361): the `Values` view's COMPILER-MATERIALIZED snapshot joins
    // that population.
    //
    // stdlib §4.8 declares the `Values` view BORROWING ("public readonly
    // property Values: IReadOnlyCollection<V>;"), so the read has no runtime
    // object of its own and the COMPILER materializes it as a fresh `Array<V>`
    // (the `bz_dict_values_gen` -> `bz_array_alloc` / `bz_array_add` pair).
    // Nothing else owns that array — no local, field or parameter holds it —
    // so §28.3.11 disposes it at the end of the full expression in which it
    // is produced, and on a LINQ SOURCE path that boundary is the CONSUMING
    // ENUMERATION (the rule the comment above states for the
    // fresh-materializer sources). So the lazy source built below OWNS it
    // (`bz_lazy_own_source`) and `bz_lazy_dispose` reclaims it.
    //
    // MEASURED (lane r45-m107, `bezelc --sanitize=address`, 200 evaluations
    // of the issue's own repro `using var a := d.Values.ToArray();` over a
    // `Dictionary<int, int>`): "SUMMARY: AddressSanitizer: 25600 byte(s)
    // leaked in 400 allocation(s)" — the snapshot (128 B per evaluation: the
    // array header plus its element buffer) on EVERY path, in BOTH spellings
    // (`d.Values.ToArray()` and `q?.Values.ToArray()` leak the same). The
    // `Keys` view does NOT leak there: it has the table's OWN view (#9376 —
    // `lowerDictOwnedKeysView`), so no snapshot is minted at all.
    //
    // WHY THE `Keys` VIEW IS EXCLUDED. `d.Keys` is the table's own view: the
    // TABLE owns the array (`bz_dict_keys_view_adopt`) and the enumerator
    // holds one reference on it (`bz_lazy_own_source` kind 4) — so the lazy
    // must NOT own it (two owners, one free: a double free). The predicate
    // below therefore admits the `Values` view only.
    //
    // WHY NOT THE K8 DISCHARGE. Discharging the snapshot at the K8 boundary
    // (the #9490 registration the EAGER terminal path uses) would free it at
    // the end of the full expression — while a DEFERRED pipeline over the same
    // source (`d.Values.Where(f)`) still reads it: a use-after-free. The
    // owning-source discharge gives the snapshot exactly ONE owner (the lazy)
    // and reclaims it at the lazy's dispose, which is that pipeline's own end.
    //
    // `ownSourceTemp` does not gate this population: the one site that opts
    // out (ToDictionary, `ownSourceTemp=false`) reclaims the source through
    // `outRecvArr`, and its reclaim (`freeUnboundOwnedBorrowingArrayTemp`) is
    // gated on the CALL population above — so with the opt-out the snapshot
    // would have NO owner at all. Here the lazy owns it instead, and
    // `outRecvArr` stays null (the two reclaims are mutually exclusive, as
    // the comment above requires).
    const bool srcIsDictValuesSnapshot = [&]() -> bool {
        const ast::Expr* viewTarget = nullptr;
        std::string_view viewMember;
        if (const auto* ma =
                dynamic_cast<const ast::MemberAccessExpr*>(&recvExpr)) {
            viewTarget = ma->target.get();
            viewMember = ma->member;
        } else if (const auto* nm =
                       dynamic_cast<const ast::NullCondMemberExpr*>(&recvExpr)) {
            viewTarget = nm->target.get();
            viewMember = nm->member;
        } else {
            return false;
        }
        if (!viewTarget || viewMember != "Values") return false;
        const sema::TypeRef* dictTy = ctx_.exprType(*viewTarget);
        if (!dictTy || dictTy->kind != sema::TypeRef::Kind::Named ||
            dictTy->declaration)
            return false;
        const std::string_view head = dictTy->headName();
        if (head != "Dictionary" && head != "OwningDictionary") return false;
        return dictTy->genericArgs.size() > 1 && dictTy->genericArgs[1];
    }();
    const bool srcIsUnboundOwnedTemp =
        srcIsDictValuesSnapshot ||
        (ownSourceTemp &&
         (isFreshOwnerlessArrayMaterializerExpr(&recvExpr) ||
          isUnboundOwnedBorrowingArrayCallExpr(&recvExpr)));
    // The runtime free this source's backing needs — the SAME three-way
    // classification `freeUnboundOwnedBorrowingArrayTemp` dispatches on
    // (Setup.cpp): `LinkedList` is bz_llist_t*-backed, a generic-keyed
    // `Set`/`SortedSet` and every `Dictionary` head are bz_dict_t*-backed
    // (`genericBackingType(..., isSet=true)`, the same predicate the Set member
    // arms read), and everything else in the borrowing family is
    // bz_array_t*-backed. Passed as the `kind` argument rather than a function
    // pointer so the runtime needs no indirect-call machinery.
    const bool srcFreeIsDict =
        isDictTypeName(recvTy) ||
        (recvTy && (recvTy->headName() == "Set" ||
                    recvTy->headName() == "OwningSet" ||
                    recvTy->headName() == "SortedSet") &&
         genericBackingType(recvTy, 0, /*isSet=*/true, nullptr) != nullptr);
    const int64_t srcFreeKind =
        isLinkedListTypeName(recvTy) ? 2 : (srcFreeIsDict ? 3 : 1);
    // Hand the wrap just built to the runtime as an owned source. No-op unless
    // the receiver is one of the unowned shapes above, so every borrowed
    // receiver keeps exactly the wrap it had.
    auto ownWrappedSource = [&](llvm::Value* lazy,
                                llvm::Value* src) -> llvm::Value* {
        if (!srcIsUnboundOwnedTemp || !lazy || !src) return lazy;
        auto* fn = runtime_.declare("bz_lazy_own_source", ptrTy(),
                                    {ptrTy(), ptrTy(), i32()});
        return builder_.CreateCall(fn,
            {lazy, src, builder_.getInt32((int32_t)srcFreeKind)}, "lazy.osrc");
    };
    // stdlib §5 (#752): a bare `GroupBy(...)` is IEnumerable<IGrouping<TKey,T>>
    // (so isLazyEnumerableType below is true), but lowerExpr cannot lower it to
    // a usable enumerator — only the `.ToArray()` interception handled GroupBy,
    // so Count()/Any()/Sum()/for-in over a bare GroupBy enumerated garbage.
    // Materialize the groups into an owned Array<IGrouping> and wrap it as a
    // lazy ARRAY source: each element is a bz_grouping_t* pointer, so the lazy
    // element size is one pointer. Now every lazy consumer composes uniformly.
    if (isGroupByCall(&recvExpr)) {
        llvm::Value* groups =
            lowerGroupByMaterialize(*static_cast<const ast::CallExpr*>(&recvExpr));
        if (!groups) return nullptr;
        elemRef = (recvTy && !recvTy->genericArgs.empty())
                  ? recvTy->genericArgs[0] : nullptr;
        int64_t esz = lazyElemSize(ptrTy(), module_->getDataLayout());
        // #1914: the groups array + groupings are a fresh temporary no name owns.
        // A DRAIN-then-DISPOSE consumer that reads each grouping only during
        // iteration (the for-in loop, ownFreshGroupings=true) owns and disposes
        // them via bz_lazy_from_owned_grouping_array — fixing the leak (selector
        // closure is already released in lowerGroupByMaterialize; this reclaims
        // the array + every grouping's element array/key/object). All other
        // consumers keep the borrowing bz_lazy_from_array: ToArray re-owns the
        // groupings through its produced Array<IGrouping> local (owning here would
        // double-free), and a scalar terminal (First/Aggregate) may read a
        // grouping pointer from the post-dispose snapshot (owning here would UAF).
        const char* wrapName = ownFreshGroupings
            ? "bz_lazy_from_owned_grouping_array" : "bz_lazy_from_array";
        auto* wrapFn = runtime_.declare(wrapName, ptrTy(), {ptrTy(), i64()});
        return builder_.CreateCall(wrapFn, {groups, builder_.getInt64(esz)},
                                   "lazy.groupby");
    }
    // issue #995 / stdlib §5 / §29.11: a VTABLE-BACKED `IEnumerable<T>` receiver
    // (interface-typed local/param/field, or a yield-method result) carries the
    // iterator-vtable object, not a bz_array_t*/bz_lazy_t*. Drive its vtable
    // protocol once to materialize the elements into a fresh Array<T> (disposing
    // the per-consumption enumerator, and the source iff it is a temporary), then
    // wrap that array as a lazy ARRAY source so every lazy consumer composes
    // uniformly. Without this the receiver fell through to bz_lazy_from_array over
    // the raw vtable object pointer → garbage (the #995 silent miscompile).
    if (isVtableBackedIEnumerableType(recvTy)) {
        llvm::Value* matArr =
            materializeVtableIEnumerableToArray(recvExpr, elemRef);
        if (!matArr) return nullptr;
        // fix #8240 (stdlib §5.1, spec §14.2 / §14.1, v0.355): the lazy
        // source's element byte size must be read at THIS INSTANTIATION — the
        // SAME resolution `materializeVtableIEnumerableToArray` above now
        // reads, so the wrapper's stride and the materialized array's stride
        // AGREE. A type-parameter element resolved to the placeholder `i32`
        // (4 bytes) here while the array held 8-byte pointers, and the §5.1
        // terminal that drained the lazy source walked it with a third size.
        llvm::Type* et = elemRef ? lowerTypeRef(resolveTypeParamRef(elemRef))
                                 : i32();
        int64_t esz = lazyElemSize(et, module_->getDataLayout());
        // fix #9829 (stdlib §5, spec §28.3.11, §28.9, §28.11, v0.360): a
        // DIRECT terminal over a `string`-element receiver. The drain took a
        // +1 per element (`emitStringRetain`) that no owning wrap below ever
        // gives back (`bz_lazy_from_owned_array` frees the array with a null
        // element disposer), so every element leaked; and the snapshot may hold
        // the ONLY reference to an element, which an element terminal's result
        // reads after the call. Queue the snapshot on the K8 boundary (the
        // array free releases each +1 there, after every use) and let the lazy
        // source BORROW it. Everything that is not a direct terminal keeps the
        // owning wrap (its lifetime is the lazy pipeline's, not the
        // expression's).
        if (snapshotToK8 && elemRef) {
            const sema::TypeRef* sRef = resolveTypeParamRef(elemRef);
            if (sRef && sRef->kind == sema::TypeRef::Kind::Primitive &&
                sRef->primitive == sema::PrimitiveType::String &&
                et->isPointerTy() && registerStringSnapshotTempK8(matArr)) {
                lastSnapshotDeferredK8_ = true;
                auto* borrowFn =
                    runtime_.declare("bz_lazy_from_array", ptrTy(), {ptrTy(), i64()});
                return builder_.CreateCall(
                    borrowFn, {matArr, builder_.getInt64(esz)}, "lazy.ienum");
            }
        }
        // The materialized array is a fresh temporary with no other owner — wrap
        // it as an OWNING lazy ARRAY source so bz_lazy_dispose frees it (leak-free
        // for both the terminal drain and the Where/Select/… for-in consumers).
        auto* wrapFn =
            runtime_.declare("bz_lazy_from_owned_array", ptrTy(), {ptrTy(), i64()});
        return builder_.CreateCall(wrapFn, {matArr, builder_.getInt64(esz)},
                                   "lazy.ienum");
    }
    // F5 #4694 (stdlib §5, §29.11, v0.360): a STORED GroupBy binding already
    // holds a lazy node. A for-in (ownFreshGroupings) reads each grouping only
    // during the loop, so the node keeps owning them; any other consumer may
    // hand a grouping out of the drain, so the node lends them instead.
    if (storedGroupByDecl(&recvExpr)) {
        llvm::Value* node = lowerExpr(recvExpr);
        if (!node) return nullptr;
        elemRef = (recvTy && !recvTy->genericArgs.empty())
                  ? recvTy->genericArgs[0] : nullptr;
        if (!ownFreshGroupings)
            builder_.CreateCall(runtime_.declare("bz_lazy_groupby_borrow",
                                                 llvm::Type::getVoidTy(llvm_),
                                                 {ptrTy()}),
                                {node});
        return node;
    }
    // fix #9376: a `<place>.Keys` source is the table's own view (see
    // lowerDictOwnedKeysView); it is borrowed like any named collection, so it
    // is never surfaced through `outRecvArr` for a caller to reclaim.
    llvm::Value* keysView = nullptr;
    llvm::Value* recv = lowerDictOwnedKeysView(recvExpr, keysView);
    const bool recvIsTableOwnedView = recv != nullptr;
    if (!recv) recv = lowerExpr(recvExpr);
    if (!recv) return nullptr;
    // stdlib §5 (#755): an `IGrouping<TKey, T>` source. `IGrouping : IEnumerable<T>`
    // (stdlib §5's `IGrouping<TKey, T>`), so a grouping is a legal LINQ
    // receiver and a legal `for` source (spec §29.2) — but its runtime value
    // is a `bz_grouping_t*`,
    // not a bz_array_t*/bz_lazy_t*, so every enumerable consumer previously read
    // the grouping struct as whatever shape it expected and saw an EMPTY (or
    // garbage) sequence. Its members are a concrete, fully-materialized
    // `bz_array_t*` reachable via bz_grouping_elements; wrap THAT as a lazy ARRAY
    // source. The wrap is BORROWING (bz_lazy_from_array): the grouping owns its
    // element array and frees it in bz_grouping_free, so an owning wrap would
    // double-free. Element type is genericArgs[1] (genericArgs[0] is TKey).
    if (const sema::TypeRef* grpElem = iGroupingElemTypeRef(recvTy)) {
        elemRef = const_cast<sema::TypeRef*>(grpElem);
        llvm::Type* et = lowerTypeRef(grpElem);
        if (!et) et = i32();
        int64_t esz = lazyElemSize(et, module_->getDataLayout());
        auto* elemsFn = runtime_.declare("bz_grouping_elements", ptrTy(), {ptrTy()});
        llvm::Value* arr =
            builder_.CreateCall(elemsFn, {recv}, "igrp.elems");
        // Deliberately NOT surfaced through outRecvArr: that out-param exists so
        // a consuming caller can reclaim an UNBOUND fresh-materializer array, and
        // the grouping's array has an owner (the grouping).
        auto* wrapFn = runtime_.declare("bz_lazy_from_array", ptrTy(), {ptrTy(), i64()});
        return builder_.CreateCall(wrapFn, {arr, builder_.getInt64(esz)},
                                   "lazy.igrp");
    }
    // fix #1220 (residual) / stdlib §4.8 / §5: Dictionary<K,V> LINQ source.
    // Materialize the dictionary's entries into a fresh owned bz_array_t of
    // {K,V} structs (same layout as lowerDictEntryFor), then wrap it as an
    // owning lazy array source. `recv` is the dict ptr (already lowered above).
    if (isDictTypeName(recvTy) && recvTy && recvTy->genericArgs.size() >= 2 &&
        recvTy->genericArgs[0] && recvTy->genericArgs[1]) {
        const sema::TypeRef* keyTy = recvTy->genericArgs[0];
        const sema::TypeRef* valTy = recvTy->genericArgs[1];

        // fix #3758 (§4.8 / §9.x, v0.286): `valRec` still selects a debug-name
        // prefix below. It and the OLD `valNullableVal && isStructTy()` arm
        // were merged into a single `isStructTy()` predicate a few lines down
        // — see that decode's comment: #3754 named this arm as one of the two
        // copies NOT routed through decodeDictValueAt, and this lane's brief
        // permits applying the SAME one-line predicate widening in place
        // without extracting a shared helper here (that unification is
        // #3754's job).
        const sema::TypeSymbol* valRec =
            (valTy->kind == sema::TypeRef::Kind::Named &&
             valTy->declaration &&
             valTy->declaration->kind == ast::TypeDeclKind::Record)
                ? valTy->declaration : nullptr;

        llvm::Type* keyLlvm = lowerTypeRef(keyTy);
        llvm::Type* valLlvm = lowerTypeRef(valTy);
        if (keyLlvm && valLlvm) {
            llvm::StructType* entryStTy =
                llvm::StructType::get(llvm_, {keyLlvm, valLlvm});
            const llvm::DataLayout& dl = module_->getDataLayout();
            int64_t esz = (int64_t)dl.getTypeAllocSize(entryStTy);

            bool useGen = genericBackingType(recvTy, 0, /*isSet=*/false, nullptr) != nullptr;
            using K = sema::TypeRef::Kind;
            // fix #9050 (stdlib §4.8 / §5, spec §3.6, v0.359): the KEY type
            // PARAMETER resolves to its concrete substitution at every
            // instantiation (§14.1), so this classification must read the
            // RESOLVED type: the table's backing is chosen from the resolved
            // key (`genericBackingType` above resolves it — fix #567), and the
            // snapshot and the decode must agree on that shape. MEASURED: at
            // `K = string` in a generic class the two disagreed — the keys
            // were snapshotted in the STRING shape but decoded in the generic
            // branch — so the materialised entry's Key was a NULL pointer and
            // `Select(kv => kv.Key)` projected a null key (printing it
            // faulted).
            const sema::TypeRef* keyClsTy = resolveTypeParamRef(keyTy);
            bool isStringKey = keyClsTy->kind == K::Primitive &&
                               keyClsTy->primitive == sema::PrimitiveType::String;

            // Build element TypeRef for the lazy pipeline's element tracking.
            {
                auto* entryTy = ctx_.makeTypeRef();
                entryTy->kind = sema::TypeRef::Kind::Named;
                entryTy->declaration = nullptr;
                entryTy->astNode = nullptr;
                static const char kDictEntryMat[] = "DictionaryEntry";
                entryTy->importedName = kDictEntryMat;
                entryTy->genericArgs.push_back(
                    const_cast<sema::TypeRef*>(keyTy));
                entryTy->genericArgs.push_back(
                    const_cast<sema::TypeRef*>(valTy));
                elemRef = entryTy;
            }

            // --- snapshot keys + values ---
            auto* keysOutSlot = entryAlloca(ptrTy());
            auto* lensOutSlot = entryAlloca(ptrTy());
            auto* widsOutSlot = entryAlloca(ptrTy());   // fix #4499: §4.6 widths
            auto* cntSlot     = entryAlloca(i64());
            auto* valsOutSlot = entryAlloca(ptrTy());

            if (useGen) {
                auto* kfn = runtime_.declare("bz_dict_keys_gen",
                    llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy(), ptrTy()});
                builder_.CreateCall(kfn, {recv, keysOutSlot, cntSlot});
                auto* vfn = runtime_.declare("bz_dict_values_gen",
                    llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy(), ptrTy()});
                builder_.CreateCall(vfn, {recv, valsOutSlot, entryAlloca(i64())});
            } else {
                auto* kfn = runtime_.declare("bz_dict_keys_str",
                    llvm::Type::getVoidTy(llvm_),
                    {ptrTy(), ptrTy(), ptrTy(), ptrTy(), ptrTy()});
                builder_.CreateCall(kfn,
                    {recv, keysOutSlot, lensOutSlot, widsOutSlot, cntSlot});
                auto* vfn = runtime_.declare("bz_dict_values_str",
                    llvm::Type::getVoidTy(llvm_),
                    {ptrTy(), ptrTy(), ptrTy()});
                builder_.CreateCall(vfn, {recv, valsOutSlot, entryAlloca(i64())});
            }

            llvm::Value* keysArr = builder_.CreateLoad(ptrTy(), keysOutSlot);
            llvm::Value* lensArr = isStringKey
                                       ? builder_.CreateLoad(ptrTy(), lensOutSlot)
                                       : nullptr;
            llvm::Value* widsArr = isStringKey            // fix #4499
                                       ? builder_.CreateLoad(ptrTy(), widsOutSlot)
                                       : nullptr;
            llvm::Value* valsArr = builder_.CreateLoad(ptrTy(), valsOutSlot);
            llvm::Value* cnt     = builder_.CreateLoad(i64(), cntSlot);

            // fix #3511 / stdlib §4.17 (v0.285): this materializer is reached for
            // EVERY bz_dict_t*-backed receiver, `SortedDictionary<K, V>` included
            // — `isDictTypeName` is the #1414 registry's three-name set. The
            // snapshot above is in STORAGE order, which is right for §4.8's
            // insertion-ordered `Dictionary` and WRONG for §4.17's "iteration
            // visits entries in ascending key order". Sort keys and values
            // together here, exactly as `wrapSortedDictionaryAsIEnumerable`
            // (LlvmBackend_Calls2.cpp) does for the for-in / GetEnumerator path,
            // so the §5 chain over a sorted map yields the same sequence the bare
            // `for var e in sd` does.
            //
            // Why it matters that this is a VALUE bug and not only a rejection:
            // sema alone (the #3511 clobber fix) makes `sd.Take(1)` COMPILE, and
            // without this arm it then silently yields whichever entry the hash
            // table happens to store first — measured key 3 for a map built
            // `Add(3,·); Add(1,·); Add(2,·)`, where §4.17 requires key 1. A loud
            // reject would have become a quiet wrong answer.
            if (builtinTypeName(recvTy) == "SortedDictionary") {
                // Branch on `useGen` — the SAME flag that chose the snapshot
                // above — AND require `lensArr`, which is non-null exactly when
                // `isStringKey`. The sort must consume the arrays in the shape
                // they were actually filled: `bz_dict_keys_str` is what populates
                // `lensOutSlot`, and `bz_sort_kv_str` dereferences it. The two
                // flags agree in every case reachable today, so the conjunction
                // is belt-and-braces rather than a live distinction — it is
                // deliberately STRICTER than the `wrapSortedDictionaryAsIEnumerable`
                // spelling it mirrors (LlvmBackend_Calls2.cpp), which derives
                // `useGen = !isStringKey` and passes `lensArr` unguarded.
                if (!useGen && lensArr) {
                    auto* sortFn = runtime_.declare(
                        "bz_sort_kv_str", llvm::Type::getVoidTy(llvm_),
                        {ptrTy(), ptrTy(), ptrTy(), ptrTy(), i64()});
                    // fix #4499: the width spine permutes with the others.
                    builder_.CreateCall(sortFn,
                        {keysArr, lensArr, widsArr, valsArr, cnt});
                } else if (useGen) {
                    // A key type `buildSortedKeyComparator` cannot rank returns
                    // null; leaving the snapshot unsorted then matches what the
                    // for-in path already does for that same key type (#1426),
                    // rather than inventing a second answer here.
                    if (llvm::Function* cmpFn = buildSortedKeyComparator(keyTy)) {
                        auto* sortFn = runtime_.declare(
                            "bz_sort_kv_gen", llvm::Type::getVoidTy(llvm_),
                            {ptrTy(), ptrTy(), i64(), ptrTy()});
                        builder_.CreateCall(sortFn,
                                            {keysArr, valsArr, cnt, cmpFn});
                    }
                }
            }

            // Allocate the result bz_array_t.
            auto* allocFn = runtime_.declare("bz_array_alloc", ptrTy(), {i64(), i64()});
            llvm::Value* arr = builder_.CreateCall(
                allocFn,
                {builder_.getInt64(esz), builder_.getInt64(8)},
                "dmat.arr");

            auto* addFn = runtime_.declare("bz_array_add", llvm::Type::getVoidTy(llvm_),
                                           {ptrTy(), ptrTy(), i64()});
            auto* freeFn = runtime_.declare("free", llvm::Type::getVoidTy(llvm_),
                                            {ptrTy()});

            // Decode loop — build entry structs and append to arr.
            auto* idxSlot = entryAlloca(i64());
            builder_.CreateStore(builder_.getInt64(0), idxSlot);
            auto* entrySlot = entryAlloca(entryStTy);

            auto* condBB = llvm::BasicBlock::Create(llvm_, "dmat.cond", currentFn_);
            auto* bodyBB = llvm::BasicBlock::Create(llvm_, "dmat.body", currentFn_);
            auto* endBB  = llvm::BasicBlock::Create(llvm_, "dmat.end",  currentFn_);
            builder_.CreateBr(condBB);

            builder_.SetInsertPoint(condBB);
            {
                llvm::Value* idx = builder_.CreateLoad(i64(), idxSlot);
                builder_.CreateCondBr(
                    builder_.CreateICmpSLT(idx, cnt), bodyBB, endBB);
            }

            builder_.SetInsertPoint(bodyBB);
            {
                llvm::Value* idxB = builder_.CreateLoad(i64(), idxSlot);

                // --- decode key (fix #3754 / narrow #3717 / §4.8 / §28.9:
                // routed through the shared decodeDictStringKeyAt /
                // decodeDictGenericKeyAt helpers, declared in
                // LlvmBackend_impl.hpp and defined beside lowerDictEntryFor
                // in LlvmBackend_Stmts.cpp. This materializer frees the raw
                // key pointer IMMEDIATELY below — unlike the for-in loop's
                // deferred incBB release, this loop has no increment block —
                // unchanged from before this fix. The third branch (neither
                // string nor generic-backed) mirrors lowerDictEntryFor's own
                // "should not happen" null fallback verbatim.) ---
                llvm::Value* keyDecoded;
                if (isStringKey) {
                    auto strPr =
                        decodeDictStringKeyAt(keysArr, lensArr, widsArr, idxB);
                    keyDecoded = strPr.first;
                    builder_.CreateCall(freeFn, {strPr.second});
                } else if (useGen) {
                    auto genPr = decodeDictGenericKeyAt(
                        keyLlvm, keysArr, idxB, "dmat.kgen");
                    keyDecoded = genPr.first;
                    builder_.CreateCall(freeFn, {genPr.second});
                } else {
                    keyDecoded = llvm::Constant::getNullValue(keyLlvm);
                }

                // --- decode value (fix #3754: routed through
                // decodeDictValueAt; fix #3758 already derives the
                // struct-vs-scalar decision from valLlvm itself inside that
                // helper, so this call is behaviour-identical to the inline
                // isStructTy() check it replaces) ---
                llvm::Value* valDecoded = decodeDictValueAt(
                    valLlvm, valsArr, idxB, valRec ? "dmat.vrec" : "dmat.vnv");

                // Store key at field 0, value at field 1 and append.
                builder_.CreateStore(
                    keyDecoded,
                    builder_.CreateStructGEP(entryStTy, entrySlot, 0));
                builder_.CreateStore(
                    valDecoded,
                    builder_.CreateStructGEP(entryStTy, entrySlot, 1));
                builder_.CreateCall(addFn,
                    {arr, entrySlot, builder_.getInt64(esz)});
                builder_.CreateStore(
                    builder_.CreateAdd(idxB, builder_.getInt64(1)), idxSlot);
                builder_.CreateBr(condBB);
            }

            builder_.SetInsertPoint(endBB);
            builder_.CreateCall(freeFn, {keysArr});
            if (isStringKey) {
                builder_.CreateCall(freeFn, {lensArr});
                builder_.CreateCall(freeFn, {widsArr});   // fix #4499
            }
            builder_.CreateCall(freeFn, {valsArr});

            // #2544 (stdlib §4.8/§4.12; spec §29.1, v0.236): for string-keyed
            // dictionaries the rebuilt bz_string keys at struct offset 0 are
            // +1 ref-counted producers (initStringRc → rc=1) and need
            // bz_string_release when the lazy source is disposed. The plain
            // bz_lazy_from_owned_array calls bz_array_free(arr, null) — a null
            // element disposer that never reaches the string at struct offset 0
            // (it is for pointer-element arrays only). bz_lazy_from_owned_str_dict_array
            // is the sibling of bz_lazy_from_owned_grouping_array (#1914) and
            // sets arr_str_keys := 1 so bz_lazy_dispose walks the array and
            // releases each Key before freeing the array. Non-string-keyed
            // dictionaries (int/record/enum keys) keep the plain wrapper — their
            // keys are inline bytes with no heap ownership, so the null-disposer
            // free is correct.
            const char* ownName = isStringKey
                ? "bz_lazy_from_owned_str_dict_array"
                : "bz_lazy_from_owned_array";
            auto* ownFn = runtime_.declare(ownName, ptrTy(), {ptrTy(), i64()});
            return ownWrappedSource(
                builder_.CreateCall(ownFn, {arr, builder_.getInt64(esz)},
                                    "lazy.dict"),
                recv);
        }
    }
    // issue #775 / §16.3: a `Range<T>` is IEnumerable<T>. Wrap its value struct
    // { i64 start, i64 end, i64 step, i8 flags } as a lazy range source so the
    // receiver-position operators (Count/Where/Select/Sum/…) enumerate it. An
    // open-ended range (flags bit1/bit2) raises InvalidOperationException per
    // §16.3 (GetEnumerator on an open-ended range).
    // A Range-typed receiver is recognized by name: in receiver position its
    // TypeSymbol carries the builtin Range class decl (so isRangeType's
    // `!declaration->decl` guard is false), but the lowered value is still the
    // `%bz.range` { i64 start, i64 end, i64 step, i8 flags } struct.
    bool isRangeRecv = recvTy && recvTy->kind == sema::TypeRef::Kind::Named &&
                       recvTy->declaration &&
                       recvTy->declaration->isBuiltinRangeSym();
    if (isRangeRecv) {
        elemRef = (recvTy && !recvTy->genericArgs.empty())
                      ? recvTy->genericArgs[0] : nullptr;
        llvm::Type* et = elemRef ? lowerTypeRef(elemRef) : i32();
        int64_t esz = lazyElemSize(et, module_->getDataLayout());
        llvm::Value* start = builder_.CreateExtractValue(recv, {0u}, "rng.start");
        llvm::Value* end   = builder_.CreateExtractValue(recv, {1u}, "rng.end");
        llvm::Value* step  = builder_.CreateExtractValue(recv, {2u}, "rng.step");
        llvm::Value* flags = builder_.CreateExtractValue(recv, {3u}, "rng.flags");
        // §16.3 (v0.183, #1586): flag the enumerator as char-stepping via a
        // spare bit (bit3 — bits 0-2 are IsEndInclusive/startOpen/endOpen,
        // §16.3) so bz_lazy_movenext's BZ_LAZY_RANGE case skips the UTF-16
        // surrogate gap instead of stepping by plain arithmetic. This is the
        // GetEnumerator()/LINQ-receiver path; lowerRangeFor's counted-loop
        // `for` optimization mirrors it via emitCharRangeStep.
        bool isCharRange = elemRef &&
            elemRef->kind == sema::TypeRef::Kind::Primitive &&
            elemRef->primitive == sema::PrimitiveType::Char;
        if (isCharRange)
            flags = builder_.CreateOr(flags, builder_.getInt8(0x8), "rng.flg.char");
        llvm::Value* isOpen = builder_.CreateICmpNE(
            builder_.CreateAnd(flags, builder_.getInt8(6)),
            builder_.getInt8(0), "rng.open");
        emitGuardThrow(isOpen, "InvalidOperationException");
        auto* fn = runtime_.declare("bz_lazy_from_range", ptrTy(),
            {i64(), i64(), i64(), llvm::Type::getInt8Ty(llvm_), i64()});
        return builder_.CreateCall(fn,
            {start, end, step, flags, builder_.getInt64(esz)}, "lazy.range");
    }
    if (isLazyEnumerableType(recvTy)) {
        // Already a lazy enumerator (chained LINQ): use it directly.
        elemRef = recvTy->genericArgs[0];
        return recv;
    }
    // fix #4207 (stdlib §5 / §12.9): an EXPLICITLY-NAMED
    // `IOrderedEnumerable<T>` receiver — a named local/param/field with explicit
    // type annotation, or a cross-module value. `IOrderedEnumerable<T> : IEnumerable<T>`
    // (stdlib §5's `IOrderedEnumerable<T>`) and the OrderBy/OrderByDescending
    // result interface.
    // Its runtime representation is the SAME `bz_lazy_t*` as the lazy sentinel
    // above — it IS a lazy enumerator, just named. Use it directly; element type
    // is at genericArgs[0].  Not isLazyEnumerableType: that predicate requires
    // declaration-less (no user TypeDecl, no astNode, no importedName — the exact
    // shape of the anonymous lazy sentinel), while a named IOrderedEnumerable has
    // an astNode (from the local annotation) or importedName (cross-module).
    if (recvTy && recvTy->kind == sema::TypeRef::Kind::Named &&
        !recvTy->declaration &&
        builtinTypeName(recvTy) == "IOrderedEnumerable" &&
        !recvTy->genericArgs.empty() && recvTy->genericArgs[0]) {
        elemRef = recvTy->genericArgs[0];
        return recv;
    }
    // fix #9491 (stdlib §5 / §4.12, v0.360): a USER class or interface that
    // IMPLEMENTS the builtin `IEnumerable<T>` is a §5 SOURCE. stdlib §4.12
    // declares `IEnumerable<out T>` and §5 declares the
    // `extension IEnumerable<T>` block, so such a type is a SEQUENCE — as this
    // receiver and as the `other` argument of `Concat` / `Union` /
    // `Intersect` / `Except` / `Zip` alike. The compiler's own `for`-in path
    // already enumerates it (`lowerIEnumerableFor`), so this arm makes the §5
    // path agree with it.
    //
    // MEASURED at the base (r30-c1 @ db83b5679): sema REFUSED the very class
    // with the false claim "which is not a sequence" (issue #9491), and no
    // §5 lowering reached this receiver at all.
    //
    // The recognizer is the shared one (`sema/EnumerableElem.hpp`), so this
    // site, sema's `linqSourceElementType` (the §5 argument-admission
    // predicate) and sema's LINQ lambda-parameter seeding cannot drift.
    if (sema::userEnumerableClassElemType(recvTy)) {
        sema::TypeRef* userElem = nullptr;
        llvm::Value* userArr =
            materializeUserEnumerableToArray(recvExpr, recv, recvTy, userElem);
        if (!userArr) return nullptr;
        elemRef = userElem;
        llvm::Type* et = lowerTypeRef(resolveTypeParamRef(userElem));
        if (!et) et = i32();
        int64_t esz = lazyElemSize(et, module_->getDataLayout());
        // A `string` element is a §28.11 runtime-managed reference: the
        // materialize took a +1 on it, so the lazy source OWNS it and
        // releases it at its dispose (`bz_lazy_from_owned_str_dict_array`
        // releases the element at slot offset 0 — for an `Array<string>` that
        // IS the string). Every other element type is an inline value or a
        // borrow, and the plain owning-array wrap is right for it.
        const sema::TypeRef* strRef = resolveTypeParamRef(userElem);
        const bool strElem =
            strRef && strRef->kind == sema::TypeRef::Kind::Primitive &&
            strRef->primitive == sema::PrimitiveType::String;
        // fix #9829: a DIRECT terminal queues the snapshot on the K8 boundary
        // instead (see the vtable-backed arm above): the lazy source's own
        // release at its dispose would free an element the terminal's result
        // still names.
        if (snapshotToK8 && strElem && et->isPointerTy() &&
            registerStringSnapshotTempK8(userArr)) {
            lastSnapshotDeferredK8_ = true;
            auto* borrowFn =
                runtime_.declare("bz_lazy_from_array", ptrTy(), {ptrTy(), i64()});
            return builder_.CreateCall(
                borrowFn, {userArr, builder_.getInt64(esz)}, "lazy.userenum");
        }
        auto* ownFn = runtime_.declare(strElem ? "bz_lazy_from_owned_str_dict_array"
                                                : "bz_lazy_from_owned_array",
                                       ptrTy(), {ptrTy(), i64()});
        return builder_.CreateCall(ownFn, {userArr, builder_.getInt64(esz)},
                                   "lazy.userenum");
    }
    // issue #389 / stdlib §5 / §4.10: a dict-backed Set<T> is IEnumerable<T>
    // (Set: ICollection<T>: IEnumerable<T>) but its backing pointer is a
    // bz_dict_t*, not a bz_array_t* — wrap it via the Set lazy source, which
    // snapshots the element keys. Only the generic dict-backed Sets (record /
    // primitive / enum / string elements) need this; a plain class-element
    // OwningSet is array-backed and takes the ARRAY path below.
    //
    // fix #2726 / stdlib §4.18 (v0.278): admit SortedSet alongside Set/OwningSet
    // here — its runtime IS the bz_dict_t* (the same `bz_dict_alloc_generic`
    // lowerNew mints for Set/OwningSet, with sorted-ordering presentation
    // layered on, #1426). Without SortedSet in this predicate, a
    // `sortedSet.ToArray()` — or `new LinkedList<T>(sortedSet)`
    // (Exprs2.cpp:3965) — fell through to `bz_lazy_from_array` over a
    // `bz_dict_t*`: a silent misread where `bz_array_t`/`bz_dict_t`
    // struct-prefix coincidence aliased the count slot but `bz_array_ptr_at`
    // read `bz_entry_t` header bytes as element slots. Narrow residue of the
    // broader Set-family thesis (the prior registry move regressed 30+ tests,
    // per-fix-review verdict); that fix widened ONLY this one predicate,
    // mirroring the SortedSet membership already in Calls.cpp:2238,
    // Calls2.cpp:6231, Exprs.cpp:4364, and Setup.cpp:15101 / 16034 / 23682.
    elemRef = (recvTy && !recvTy->genericArgs.empty()) ? recvTy->genericArgs[0]
                                                       : nullptr;
    // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
    // (astNode-less, head in `importedName`) must match the same arm.
    if (recvTy && (recvTy->headName() == "Set" ||
                   recvTy->headName() == "OwningSet" ||
                   recvTy->headName() == "SortedSet")) {
        uint64_t ksz = 0;
        if (genericBackingType(recvTy, 0, /*isSet=*/true, &ksz)) {
            // fix #3711 (stdlib §4.18 / §5, v0.286): a SortedSet<T> receiver
            // must NOT take `bz_lazy_from_set`. That helper snapshots the
            // element keys with `bz_dict_keys_gen` and enumerates them in the
            // hash table's bucket order — correct for `Set`/`OwningSet`, whose
            // §4.10 surface promises no order at all, but a direct violation of
            // stdlib §4.18's "iterates its elements in ASCENDING order" for
            // `SortedSet<T>`. #2726 admitted SortedSet to this arm to stop the
            // bz_dict_t*-as-bz_array_t* misread and gave it the Set helper,
            // which fixed the COUNT and the element bytes but left the ORDER
            // wrong: measured on `new LinkedList<int>(s)` and
            // `a.Concat(s).ToArray()` for a SortedSet inserted 30,10,20,40, the
            // §5 path yielded 30,10,20,40 while `for var x in s` over the very
            // same set yielded 10,20,30,40 — the two surfaces disagreeing, the
            // exact property #2471 / #2472 established they must not.
            //
            // Feed the ONE existing sorted-snapshot authority instead
            // (`sortedSetSnapshotToSortedArray`, the snapshot half of
            // `wrapSortedSetAsIEnumerable` — the helper the §29.2 for-in and
            // explicit-`GetEnumerator()` surfaces already use), and wrap its
            // result with `bz_lazy_from_owned_array`. That wrap is the exact
            // ownership shape the snapshot needs and the same one
            // `bz_lazy_from_set` provided: the lazy owns the fresh array and
            // frees it once at `bz_lazy_dispose` with a NULL element disposer,
            // borrowing every element (a string slot holds the SortedSet's own
            // +1, which the set releases at its own scope end). Only the
            // element ORDER changes; `Set`/`OwningSet` keep `bz_lazy_from_set`
            // verbatim, and the two guards admitting this arm are unchanged, so
            // no receiver that reached one lowering now reaches a different one.
            if (recvTy->headName() == "SortedSet") {
                int64_t ssz = 0;
                if (llvm::Value* sortedArr =
                        sortedSetSnapshotToSortedArray(recv, recvTy, &ssz)) {
                    auto* ownFn = runtime_.declare("bz_lazy_from_owned_array", ptrTy(),
                                                   {ptrTy(), i64()});
                    return ownWrappedSource(
                        builder_.CreateCall(ownFn,
                            {sortedArr, builder_.getInt64(ssz)},
                            "lazy.sortedset"),
                        recv);
                }
                // The snapshot helper only declines when the element type has
                // no LLVM lowering — the same shape that would make every arm
                // below malformed. Fall through to the Set helper rather than
                // returning null: an unordered sequence is strictly better than
                // the #2434 zero-value degrade, and this arm is not reachable
                // for any element `genericBackingType` has just admitted.
            }
            auto* setFn = runtime_.declare("bz_lazy_from_set", ptrTy(), {ptrTy(), i64()});
            return ownWrappedSource(
                builder_.CreateCall(setFn,
                    {recv, builder_.getInt64((int64_t)ksz)}, "lazy.set"),
                recv);
        }
    }
    // per §4.6/§4.7 + §5 fix #450: LinkedList<T>/OwningLinkedList<T> is
    // IEnumerable<T> but backed by bz_llist_t*, not bz_array_t*.  Wrap via
    // bz_lazy_from_llist so LINQ operators can enumerate it correctly.
    if (isLinkedListTypeName(recvTy)) {
        int64_t esz = collectionElemSize(recvTy);
        auto* fn = runtime_.declare("bz_lazy_from_llist", ptrTy(), {ptrTy(), i64()});
        return ownWrappedSource(
            builder_.CreateCall(fn, {recv, builder_.getInt64(esz)}, "lazy.llist"),
            recv);
    }
    // fix #1220 / §5 / §9.6: string is IEnumerable<char>. Materialize it into
    // a fresh owned Array<char> (elem_size=4, one i32 code-point per slot) via
    // bz_str_to_char_array (already lowered to `recv` above), then wrap as an
    // OWNING lazy ARRAY source so the lazy pipeline (Where/Select/Count/…) owns
    // and frees it on drain. `recv` is the string pointer (already evaluated).
    if (recvTy && recvTy->kind == sema::TypeRef::Kind::Primitive &&
        recvTy->primitive == sema::PrimitiveType::String) {
        auto* toArrFn = runtime_.declare("bz_str_to_char_array", ptrTy(), {ptrTy()});
        llvm::Value* charArr =
            builder_.CreateCall(toArrFn, {recv}, "str.chararray");
        // Element type for char is i32 (code point); size = 4.
        elemRef = ctx_.primitiveTypeRef(sema::PrimitiveType::Char);
        auto* ownFn =
            runtime_.declare("bz_lazy_from_owned_array", ptrTy(), {ptrTy(), i64()});
        return builder_.CreateCall(ownFn,
            {charArr, builder_.getInt64(4)}, "lazy.str");
    }
    // fix #449: only Array<T>-family (isCollectionTypeName) collections are
    // bz_array_t*-backed.  Do NOT fall through for an unrecognised receiver type
    // (e.g. the i32(0) produced by in-place Array.Reverse()) — that would pass
    // garbage as a pointer to bz_lazy_from_array, causing SIGABRT.
    // fix #7544 (stdlib §5 / §4.1, v0.350): a BORROWING list interface
    // (`IList<T>` / `IReadOnlyList<T>`) is array-backed — its runtime value is
    // the same bz_array_t* as `Array<T>` (isListInterfaceName) — so it wraps as
    // the same borrowing lazy ARRAY source. The owning `IOwningList` is
    // excluded (its disposal semantics are not this wrap's).
    {
        bool listIfaceOwning = false;
        const bool borrowingListIface =
            isListInterfaceName(recvTy, &listIfaceOwning) && !listIfaceOwning;
        if (!isCollectionTypeName(recvTy) && !borrowingListIface)
            return nullptr;
    }
    // Concrete collection (Array<T> family): wrap it as a lazy ARRAY source.
    int64_t esz = collectionElemSize(recvTy);
    auto* wrapFn = runtime_.declare("bz_lazy_from_array", ptrTy(), {ptrTy(), i64()});
    // #2151 / §28.3: surface the borrowed array through the out-param so callers
    // that CONSUME the lazy (ToDictionary, which routes through
    // bz_lazy_dispose) can still reclaim an unbound fresh-materializer
    // receiver at the call site — the lazy wrap itself is a borrow, so
    // bz_lazy_dispose leaves the array alive for the caller.
    //
    // #6380: that reclaim and the owning wrap are MUTUALLY EXCLUSIVE. When the
    // receiver is an unbound fresh owned temporary the runtime now owns it
    // (ownWrappedSource, whose dispose free IS the reclaim), so the array must
    // not ALSO be handed back for the caller to free — two frees of one
    // temporary. `ownSourceTemp=false` is how a caller that reclaims explicitly
    // (ToDictionary, the one site that passes this out-param) opts out; with it,
    // the out-param below is null and the runtime reclaims instead.
    if (outRecvArr && !srcIsUnboundOwnedTemp && !recvIsTableOwnedView)
        *outRecvArr = recv;
    llvm::Value* lazy =
        builder_.CreateCall(wrapFn, {recv, builder_.getInt64(esz)}, "lazy.src");
    // fix #8370 (stdlib §4.11 / §5, v0.355): the STACK family's lazy source
    // must be built in TAKE order.
    //
    // stdlib §4.11 "Iteration order" (v0.355):
    //   "All four types iterate (via `IReadOnlyCollection<T>`) in take order —
    //    a stack top-to-bottom (pop order), a queue front-to-back (dequeue
    //    order); the owning forms iterate identically, yielding borrows."
    //
    // THE DEFECT.  `bz_lazy_from_array` walks the backing `bz_array_t*` FORWARD
    // (index 0 → n-1) and a stack's backing array runs BOTTOM-to-TOP (index 0
    // is the bottom — the index `Pop()` itself reads), so the lazy source
    // enumerated a stack in PUSH order while the `for ... in` over the very
    // same value enumerated it in TAKE order.  Every §5 lazy operator
    // (`Where` / `Select` / `Take` / `Skip` / …) consumes whatever this source
    // produced, so the WHOLE lazy surface — and every terminal over it — was
    // silently wrong.  MEASURED on the base (r30-c1 @ 1926ccf7), a `Stack<int>`
    // with 10, 20, 30 pushed printed `30 20 10` for the for-in and `20 30` for
    // `s.Where(x => x > 15).ToArray()` (stdlib §4.11 requires `30 20`).
    //
    // THE FIX.  The source is the stack's array read BACKWARDS, i.e. the same
    // order the house's own take-order reads use (the for-in desugaring's
    // `CreateSub(len, 1)` reversal and `wrapStackAsIEnumerator`'s
    // before-the-top enumerator).  The runtime has no "reverse array" lazy
    // kind and the runtime file is another lane's, so the reversal reuses the
    // ONE existing entry point that reads a sequence backwards:
    // `bz_lazy_reverse`, whose documented contract is exactly this (§5
    // Ordering: "materialize the upstream sequence, then yield elements
    // backwards").  It snapshots the upstream into its own array and yields it
    // from the end, so the stack's take order (top first) is what the
    // pipeline sees.  The snapshot is a BYTE copy of the element slots
    // (borrowed elements, freed with a null disposer at dispose), so it
    // neither owns nor releases an element.
    //
    // ONLY THE STACK FAMILY IS AFFECTED.  A `Queue<T>`'s take order IS its
    // storage order (front first) and an `Array<T>` states no take-order
    // contract distinct from its element order, so both keep the forward
    // source.  The `Reverse()` OPERATOR over a stack now reverses the stack's
    // take order (stdlib §5's `Reverse()` reverses the receiver's ITERATION
    // order) — it is applied to the same take-order source, so it stays
    // consistent with the queue's `Reverse()` (which reverses its own
    // front-to-back order).
    if (recvTy && (recvTy->headName() == "Stack" ||
                   recvTy->headName() == "OwningStack")) {
        auto* revFn = runtime_.declare("bz_lazy_reverse", ptrTy(), {ptrTy()});
        lazy = builder_.CreateCall(revFn, {lazy}, "lazy.src.take");
    }
    // fix #9376: the enumerator holds its reference on the table's Keys view
    // until its dispose (see lowerDictOwnedKeysView).
    if (recvIsTableOwnedView && keysView) {
        auto* fn = runtime_.declare("bz_lazy_own_source", ptrTy(),
                                    {ptrTy(), ptrTy(), i32()});
        return builder_.CreateCall(fn, {lazy, keysView, builder_.getInt32(4)},
                                   "lazy.kview");
    }
    return ownWrappedSource(lazy, recv);
}

// fix-forward #9491 (spec §26.5 rule 1; stdlib §5, §4.12, v0.360): see the
// declaration in LlvmBackend_impl.hpp. A user class implementing
// `IEnumerable<T>` gains the §5 operators only for names it does not itself
// declare (§26.5 rule 1: ANY instance member of the name, of any kind).
//
// fix-forward #9491 (third review): the first spelling declined only when
// sema's chosen callee was a user MethodSymbol, so a FUNCTION-TYPED field or
// property named like a §5 operator (§27.7: callable) was answered by §5.
// MEASURED on 251870ba7: `readonly Count: () -> int` (42) and
// `property First: () -> int` (77) printed §5's 1 and 5; `readonly Where:
// (int) -> int` aborted the compiler at `@bz_lazy_where`. The decline now asks
// sema's symbol table whether the class or a base DECLARES an instance member
// of the name (`sema::typeDeclaresInstanceMemberNamed`), and still honours a
// non-extension member sema itself bound the callee to.
bool Emitter::isUserEnumerableSourceOperatorCall(const ast::CallExpr& call,
                                                 const sema::TypeRef* recvTy,
                                                 std::string_view m) {
    if (!sema::userEnumerableClassElemType(recvTy)) return false;
    if (sema::typeDeclaresInstanceMemberNamed(recvTy->declaration, m))
        return false;
    if (call.callee)
        if (auto* sym = dynamic_cast<sema::MemberSymbol*>(
                ctx_.exprSymbol(*call.callee))) {
            auto* ms = dynamic_cast<sema::MethodSymbol*>(sym);
            if (!ms || !isExtensionMethod(ms)) return false;
        }
    return common::isUserEnumerableSourceOperatorName(m);
}

llvm::Value* Emitter::tryLowerLazyLinqCall(const ast::CallExpr& call) {
    if (!call.callee) return nullptr;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return nullptr;
    const auto& m = ma->member;

    // Only intercept on a collection, lazy-enumerable, or LinkedList receiver.
    auto* recvTy = ctx_.exprType(*ma->target);

    // fix #1476 / stdlib §4.10: OwningSet<T>.Take(query: T): owned T (and its
    // TryTake analogue) share a method name with — but are NOT — the LINQ
    // Take(count: int) operator every array-backed collection exposes below.
    // Both take exactly one positional arg, so without this guard
    // isCollectionTypeName(OwningSet) + the unconditional `m == "Take"` match
    // in `isOp` further down intercepted the call, materialized `s` into a
    // lazy enumerator, and treated the class-typed query pointer as an int
    // count — `builder_.CreateSExt(nV, i64(), "tk.n")` on a pointer produced
    // malformed IR ("SExt only operates on integer", #1476). Bail out here so
    // both methods fall through to tryLowerCollectionInstanceCall's dedicated
    // OwningSet Take/TryTake handler (LlvmBackend_Calls.cpp).
    if ((m == "Take" || m == "TryTake") &&
        builtinTypeName(recvTy) == "OwningSet")
        return nullptr;

    bool collRecv = isCollectionTypeName(recvTy);
    // fix #7544 (stdlib §5 `ToArray(): owned Array<T>`, §4.1, v0.350): the
    // borrowing list interfaces are array-backed IEnumerable<T> sources —
    // `ToArray` on `IList<T>` / `IReadOnlyList<T>` produced no value (#2457).
    // fix #7625 (stdlib §5 / §4.1, v0.355): so are the DEFERRED operators
    // (Where/Select/Take/Skip/Distinct/OrderBy/Concat/Reverse/…) and the
    // ToSet / ToDictionary materializers, which reach only the arms below;
    // every TERMINAL (Count/Sum/First/…) still returns nullptr from this
    // function and keeps lowering through tryLowerCollectionInstanceCall's
    // list-interface bridge. The receiver is a BORROW: lowerToLazyEnumerator
    // wraps it with the borrowing `bz_lazy_from_array`, never owning it.
    if (!collRecv) {
        bool listIfaceOwning = false;
        collRecv = isListInterfaceName(recvTy, &listIfaceOwning) &&
                   !listIfaceOwning;
    }
    bool lazyRecv = isLazyEnumerableType(recvTy);
    // fix #454 / §5 / §4.6: LinkedList<T> implements IEnumerable<T> but is
    // bz_llist_t*-backed, not bz_array_t*-backed.  lowerToLazyEnumerator already
    // routes it via bz_lazy_from_llist, but the guard here used to exclude it
    // (neither isCollectionTypeName nor isLazyEnumerableType is true for a
    // LinkedList), so Where/Select/ToArray/etc. silently fell through and returned
    // 0 or crashed.  Include it so the lazy operators wrap it correctly.
    bool llRecv = isLinkedListTypeName(recvTy);
    // issue #775 / §16.3: a `Range<T>` is IEnumerable<T> but is neither a
    // bz_array_t*-backed collection nor a lazy enumerator — without this it fell
    // through and Count()/Where()/Sum()/… over a range returned 0. lowerToLazy-
    // Enumerator wraps it via bz_lazy_from_range, so admit it here too.
    bool rangeRecv = recvTy && recvTy->kind == sema::TypeRef::Kind::Named &&
                     recvTy->declaration &&
                     recvTy->declaration->isBuiltinRangeSym();
    // issue #995 / stdlib §5 / §29.11: a vtable-backed IEnumerable<T> receiver
    // (interface-typed local/param, or a yield-method result) — lowerToLazy-
    // Enumerator materializes it into an Array<T> via the iterator vtable, so the
    // LINQ operators (Where/Select/Take/…) can enumerate it. Without this they
    // silently fell through (the #995 Where/Select garbage/NYI).
    bool vtRecv = isVtableBackedIEnumerableType(recvTy);
    // fix #1220 / §5 / §9.6: string is IEnumerable<char> — lowerToLazyEnumerator
    // materializes it via bz_str_to_char_array so LINQ operators can enumerate it.
    bool strRecv = recvTy && recvTy->kind == sema::TypeRef::Kind::Primitive &&
                   recvTy->primitive == sema::PrimitiveType::String;
    // fix #1220 (residual) / stdlib §4.8 / §5: Dictionary<K,V> is
    // ICollection<DictionaryEntry<K,V>> — LINQ operators on a Dictionary
    // materialize its entries into a lazy array of {K,V} structs via
    // lowerToLazyEnumerator's Dictionary branch (see below).
    bool dictRecv = isDictTypeName(recvTy) &&
                    recvTy && recvTy->genericArgs.size() >= 2 &&
                    recvTy->genericArgs[0] && recvTy->genericArgs[1];
    // stdlib §5 (#755): `IGrouping<TKey, T> : IEnumerable<T>` — a grouping is a
    // legal receiver for the whole §5 operator surface. lowerToLazyEnumerator
    // wraps its (grouping-owned) element array as a borrowing lazy ARRAY source,
    // so every operator below composes uniformly. In particular `g.ToArray()`
    // now takes the ordinary materialize path and returns a FRESH copy, as
    // stdlib §5 declares (`ToArray(): owned Array<T>`) — the #1296
    // hand-rolled lowering returned the grouping's OWN array, which the caller's
    // `using var` then freed alongside bz_grouping_free (a double free, #2265).
    // Note recvTy is used ONLY in this gate; everything below reads the element
    // type from lowerToLazyEnumerator's `elemRef` out-param, which is the
    // grouping's genericArgs[1].
    bool igrpRecv = iGroupingElemTypeRef(recvTy) != nullptr;
    // fix #4207 (stdlib §5): an explicitly-named `IOrderedEnumerable<T>`
    // receiver (a named local/param/field with explicit type annotation, or a
    // cross-module value). `IOrderedEnumerable<T> : IEnumerable<T>` (stdlib
    // §5's `IOrderedEnumerable<T>`) — it is a LINQ source with the SAME
    // `bz_lazy_t*` runtime
    // representation as the lazy sentinel, and the element type is at
    // genericArgs[0].  lowerToLazyEnumerator handles it in its own arm (it is
    // NOT isLazyEnumerableType — that predicate requires declaration-less, which
    // a named IOrderedEnumerable is not), and every LINQ operator/terminal
    // composes uniformly over it. Without this, a named IOrderedEnumerable
    // receiver silently fell through to the #2491 zero/null backstop at
    // runtime, producing wrong values instead of a compile-time diagnostic.
    bool orderedEnumRecv =
        recvTy && recvTy->kind == sema::TypeRef::Kind::Named &&
        !recvTy->declaration &&
        builtinTypeName(recvTy) == "IOrderedEnumerable";
    // fix #3763 (stdlib §5 / §5's `Reverse` naming note v0.195 / §4.6 / §4.7 /
    // §4.10 / §4.18, v0.287): the receiver heads on which stdlib §5's LAZY
    // `Reverse()` is the only declared meaning — the Set family and the
    // linked-list family, neither of which declares an instance `Reverse()`.
    // Without this term `isOp` below refused `Reverse` on them, the call fell
    // through to `tryLowerCollectionInstanceCall`'s IN-PLACE `bz_array_*`
    // reverse (LlvmBackend_Calls.cpp), and a class-element `Set<T>` was
    // silently MUTATED where §5 promises a fresh lazy sequence — measured
    // `{1,2,3}` → `{3,2,1}` on the receiver itself, exit 0, no diagnostic.
    // `collRecv`/`llRecv` are re-tested alongside the head so this term can
    // only ever NARROW the two families already admitted at the gate below,
    // never widen the receiver set. The membership rule itself lives in ONE
    // place — `common::isLazyReverseDirectReceiverHead`, which sema's typing
    // arm (ExprTypecheck_Calls.cpp's `typeLinqOperator`) reads too; see its
    // header for which heads are excluded and why. Both halves are required:
    // this admission alone was measured INERT by #3735 (with no `exprType` on
    // the call, nothing reaches here).
    bool revRecv = (collRecv || llRecv) &&
                   common::isLazyReverseDirectReceiverHead(
                       builtinTypeName(recvTy));
    // fix #9491 (stdlib §5 / §4.12, v0.360): a USER class that IMPLEMENTS
    // `IEnumerable<T>` is a §5 receiver — stdlib §4.12 declares
    // `IEnumerable<out T>` and §5's `extension IEnumerable<T>` block reaches
    // it, so `s.Concat(a)` / `s.Where(..)` over such a class are the §5
    // operators. The receiver is materialized by `lowerToLazyEnumerator`'s
    // user-class arm (the same wrapper the `for`-in path drives), so the whole
    // lazy pipeline composes uniformly over it.
    //
    // The recognizer is the shared one (`sema/EnumerableElem.hpp`), so this
    // site, sema's `linqSourceElementType` and sema's LINQ
    // lambda-parameter seeding cannot drift.
    //
    // fix #9565 (spec §26.5 step 2, v0.360): a user INTERFACE that extends
    // `IEnumerable<T>` is a §5 receiver too; the materializer devirtualizes it
    // to the implementing class (`uniqueEnumerableImplementer`).
    bool userEnumRecv = sema::userEnumerableClassElemType(recvTy) != nullptr;
    // fix-forward #9491 (stdlib §5 / §26.5 rule 1, v0.360): §26.5 rule 1 —
    // "If `x`'s declared type declares any instance member named `Foo`, of any
    // arity, applicability, or accessibility — instance resolution is
    // committed and extension blocks are **never consulted** for that name on
    // that receiver" — so a USER's OWN member named `Concat` / `Where` /
    // `Count` / … on a user `IEnumerable<T>` class is the answer, and §5's
    // block is not. Sema binds that call to the user's member (it carries a
    // MethodSymbol; the §5 operators carry none), so the discriminator here is
    // SEMA'S CHOSEN CALLEE, exactly as the #7969 extension-member guard
    // below reads it — not the NAME.
    //
    // fix-forward #9491 (stdlib §5 / §4.12, v0.360): a USER source is
    // lowered only for the §5 names the SHARED table lists
    // (`common::isUserEnumerableSourceOperatorName`) — the SAME list sema's
    // admission gate reads, so an admitted name is a lowered name and the two
    // cannot drift. Any other §5 name never reaches here: sema refuses it on
    // a user source with the §11.3 / §12.1 "no member" wording (a real
    // diagnostic, never an internal warning).
    //
    // Both questions are ONE predicate (`isUserEnumerableSourceOperatorCall`),
    // which the eager-terminal path in `tryLowerCollectionInstanceCall` reads
    // too: its first version had no user-member guard, so a user class
    // declaring its own `Count()` / `First()` / `Contains(v)` was silently
    // answered by §5's operator instead (#9491's second review).
    if (userEnumRecv && !isUserEnumerableSourceOperatorCall(call, recvTy, m))
        return nullptr;
    if (!collRecv && !lazyRecv && !llRecv && !rangeRecv && !vtRecv && !strRecv &&
        !dictRecv && !igrpRecv && !orderedEnumRecv && !userEnumRecv)
        return nullptr;

    // fix #7969 (§26.5 rules 1-2 / §26.5.1, v0.355): every arm of this
    // function is reached by NAME, and each of them MATERIALISES the receiver
    // into a lazy enumerator (`bz_lazy_from_array` / `bz_lazy_from_llist` /
    // …) — a heap allocation the §5 pipeline owns. A USER EXTENSION named
    // like a §5 operator (a §26.5 rule 2 candidate that rule 3 / §26.5.1
    // selected over the §5 block) reached this function, the receiver was
    // materialised into a lazy source, and the arm then found no §5 shape to
    // lower (the extension's arity is 0; §5's `Select` takes 1) and returned
    // nullptr — so the extension's own lowering ran and the materialised lazy
    // source was LEAKED. MEASURED on the issue's own probes: 27 876 bytes in
    // 202 allocations for a 100-iteration `a.Select()` loop
    // (`extension Array<T>`) and 276 bytes in 2 allocations for a single call
    // (`extension Object`).
    //
    // THE DISCRIMINATOR IS SEMA'S CHOSEN CALLEE, NOT THE NAME. §26.5 rule 2
    // admits the extension blocks and rule 3 / §26.5.1 select among the
    // APPLICABLE candidates; when sema bound the call to an extension member,
    // that member IS the answer, and this function must decline so the
    // extension's own lowering runs. The decline happens BEFORE any receiver
    // IR is emitted (§22.5: an operand is evaluated once; §26.7: the receiver
    // is evaluated once), so the leak goes away rather than merely shrinking.
    //
    // §26.5 rule 1's commitment is respected: a name the receiver's own
    // DECLARED SURFACE declares is the instance member's (stdlib §4.4's
    // `Array<T>.Reverse()` / `ToArray()`), and the extension blocks are never
    // consulted for it — so the §5 arm keeps answering there.
    {
        auto* msL =
            dynamic_cast<sema::MethodSymbol*>(ctx_.exprSymbol(*call.callee));
        if (isExtensionMethod(msL)) {
            const std::string_view headX = builtinTypeName(recvTy);
            if (!common::concreteCollectionHeadDeclares(headX, m))
                return nullptr;
        }
    }

    // fix #8276 (stdlib §4.11 / §5, v0.355): the §5 ELEMENT-ACCESS terminals
    // over a CONCRETE `Stack<T>` / `OwningStack<T>` must answer in the
    // receiver's TAKE order — the order the `for ... in` over the very same
    // value visits it.
    //
    // stdlib §4.11 "Iteration order" (v0.355):
    //   "All four types iterate (via `IReadOnlyCollection<T>`) in take order —
    //    a stack top-to-bottom (pop order), a queue front-to-back (dequeue
    //    order); the owning forms iterate identically, yielding borrows."
    // stdlib §5 defines `First`/`Last`/`ElementAt` — and their `*OrNull`
    // siblings — over `IEnumerable<T>`, i.e. over the receiver's ITERATION
    // order. ⇒ the terminals must agree with the iteration of the same value.
    //
    // THE DEFECT (MEASURED on origin/main a30bb11d).  A `Stack<T>` is stored
    // BOTTOM-to-TOP (index 0 = the bottom, index Count-1 = the top — the
    // index `Pop()` itself reads), and the §5 terminals read that backing
    // array BY ELEMENT INDEX: `First()` → 0 (the BOTTOM), `Last()` → Count-1
    // (the TOP), `ElementAt(i)` → i.  So they answered in PUSH order while
    // the `for ... in` over the same value answered in TAKE order:
    // `First()` returned the bottom element and `Last()` the top — the
    // opposite of the documented order (issue #8276).  MEASURED, a concrete
    // `Stack<int>` with 10, 20, 30 pushed printed `30 20 10` for the
    // for-in and `10 / 30 / 10 / 30` for First / Last / ElementAt(0) /
    // ElementAt(2).
    //
    // WHERE THIS FIX LIVES.  The concrete terminal is lowered by
    // `tryLowerCollectionInstanceCall`'s array-receiver block
    // (LlvmBackend_Calls.cpp), which reads the element index directly; that
    // file belongs to another lane, so the fix lands HERE — in the §5
    // dispatch that runs FIRST (LlvmBackend_Calls2.cpp's `lowerCallDispatch`
    // tries `tryLowerLazyLinqCall` before `tryLowerCollectionInstanceCall`),
    // intercepting the element-access tier for the stack family only.
    //
    // ONLY THE ORDER CHANGES.  The element type, the `InvalidOperationException`
    // on an empty source, the `IndexOutOfRangeException` on an out-of-range
    // `ElementAt`, the nullable form of the `*OrNull` siblings, the
    // string-element escape rule (§28.11) and the unbound-owned-temporary
    // reclaim (§28.3) are the SAME rules the array receiver applies, so the
    // two orderings cannot drift.  A `Queue<T>` and an `Array<T>` are NOT
    // stack-family heads and keep their own order: stdlib §4.11 gives the
    // queue its front-to-back (dequeue) order, and an array states no
    // take-order contract distinct from storage order (its `First()` IS its
    // element 0).
    if (recvTy && (recvTy->headName() == "Stack" ||
                   recvTy->headName() == "OwningStack")) {
        // stdlib §5's element-access tier over `IEnumerable<T>`: the
        // no-predicate forms and the index forms.  The PREDICATE forms
        // (`First(pred)` / `Last(pred)` / `FirstOrNull(pred)` /
        // `LastOrNull(pred)`) and the §5 LAZY operators over a stack are a
        // DIFFERENT family — they scan / materialize the receiver FORWARD —
        // and are OUT of this fix's scope (reported in the commit body and
        // filed as a follow-up issue).
        const bool elemAccessNoArg =
            call.args.empty() &&
            (m == "First" || m == "Last" || m == "FirstOrNull" ||
             m == "LastOrNull");
        const bool elemAccessIndex =
            call.args.size() == 1 && call.args[0].value &&
            (m == "ElementAt" || m == "ElementAtOrNull");
        // The element type of the receiver (stdlib §4.11's `Stack<T>`).
        const sema::TypeRef* elemRef =
            recvTy->genericArgs.empty() ? nullptr : recvTy->genericArgs[0];
        llvm::Type* elemTy = elemRef ? lowerTypeRef(elemRef) : nullptr;
        // The index argument must be an integer (stdlib §5
        // `ElementAt(index: int)`).  A non-integer index is DECLINED here,
        // BEFORE any IR is emitted (§22.5: an operand is evaluated once), so
        // the ordinary array path reports it — the `ElementAtOrNull` refusal
        // of #8229 among them.
        const sema::TypeRef* idxTyRef =
            elemAccessIndex ? ctx_.exprType(*call.args[0].value) : nullptr;
        llvm::Type* idxTy = idxTyRef ? lowerTypeRef(idxTyRef) : nullptr;
        const bool idxIsInt = !elemAccessIndex || (idxTy && idxTy->isIntegerTy());
        if ((elemAccessNoArg || elemAccessIndex) && elemRef && elemTy &&
            idxIsInt) {
            // The receiver's value — the stack's `bz_array_t*` backing.
            llvm::Value* stackArr = lowerExpr(*ma->target);
            if (!stackArr || !stackArr->getType()->isPointerTy())
                return nullptr;
            const int64_t esz = collectionElemSize(recvTy);
            // §28.2's checked-disposal backstop — the SAME guard the
            // array-receiver path emits before it reads a collection
            // (LlvmBackend_Calls.cpp's `isArr` block): a disposed
            // collection's data buffer is already freed, so the element read
            // below would be a use-after-free.  The guard reads the STACK's
            // own header, not a copy of it.
            if (checkedDisposal_) {
                llvm::Type* i8Ty = llvm::Type::getInt8Ty(llvm_);
                auto* isFn =
                    runtime_.declare("bz_array_is_disposed", i8Ty, {ptrTy()});
                llvm::Value* flag =
                    builder_.CreateCall(isFn, {stackArr}, "cd.arrdis");
                llvm::Value* disposed = builder_.CreateICmpNE(
                    flag, llvm::ConstantInt::get(i8Ty, 0), "cd.disposed");
                emitGuardThrow(disposed, "DisposedAccessException");
            }
            auto* lenFn = runtime_.declare("bz_array_len", i64(), {ptrTy()});
            llvm::Value* len =
                builder_.CreateCall(lenFn, {stackArr}, "stk.len");
            // THE TAKE ORDER.  The backing array runs bottom-to-top, so the
            // take-order position `t` is the storage index `Count - 1 - t`:
            //   First()      -> t = 0       -> the TOP     (storage Count-1)
            //   Last()       -> t = Count-1 -> the BOTTOM (storage 0)
            //   ElementAt(i) -> t = i       -> storage Count-1-i
            // `absent` is 1 when the request has no element at all (an empty
            // source, or an index outside the source).
            llvm::Value* takeIdx = nullptr;  // the STORAGE index (i64)
            llvm::Value* absent = nullptr;   // 1 when there is no element
            if (elemAccessNoArg) {
                absent = builder_.CreateICmpEQ(len, builder_.getInt64(0));
                takeIdx = (m == "First" || m == "FirstOrNull")
                    ? builder_.CreateSub(len, builder_.getInt64(1))
                    : builder_.getInt64(0);
            } else {
                llvm::Value* i = lowerExpr(*call.args[0].value);
                if (!i) return nullptr;
                i = builder_.CreateSExt(i, i64());
                llvm::Value* neg =
                    builder_.CreateICmpSLT(i, builder_.getInt64(0));
                llvm::Value* oor = builder_.CreateICmpSGE(i, len);
                absent = builder_.CreateOr(neg, oor);
                takeIdx = builder_.CreateSub(
                    builder_.CreateSub(len, builder_.getInt64(1)), i);
            }
            // The element slot, and the read of the take-order element.
            llvm::AllocaInst* elemSlot = entryAlloca(elemTy);
            auto* getFn = runtime_.declare("bz_array_get",
                                           llvm::Type::getVoidTy(llvm_),
                                           {ptrTy(), i64(), ptrTy(), i64()});
            auto readElem = [&]() -> llvm::Value* {
                builder_.CreateCall(getFn, {stackArr, takeIdx, elemSlot,
                                           builder_.getInt64(esz)});
                return builder_.CreateLoad(elemTy, elemSlot, "stk.elem");
            };
            llvm::Value* result = nullptr;
            if (m == "FirstOrNull" || m == "LastOrNull" ||
                m == "ElementAtOrNull") {
                // stdlib §5: "the `*OrNull` variants return
                // `null` instead" of the fault.  The result SHAPE is the
                // array receiver's: a VALUE element type yields the tagged
                // `{i8 hasValue; T value}` struct; a class or `string`
                // element yields a nullable POINTER (null = absent).
                sema::TypeRef nullRT;
                if (elemRef) { nullRT = *elemRef; nullRT.nullable = true; }
                const bool isValTy = isNullableValueTy(&nullRT);
                auto* loadBB = llvm::BasicBlock::Create(
                    llvm_, "stk.on.load", currentFn_);
                auto* nullBB = llvm::BasicBlock::Create(
                    llvm_, "stk.on.null", currentFn_);
                auto* mergeBB = llvm::BasicBlock::Create(
                    llvm_, "stk.on.end", currentFn_);
                llvm::Value* has = builder_.CreateNot(absent);
                builder_.CreateCondBr(has, loadBB, nullBB);
                builder_.SetInsertPoint(loadBB);
                llvm::Value* loaded = readElem();
                builder_.CreateBr(mergeBB);
                builder_.SetInsertPoint(nullBB);
                builder_.CreateBr(mergeBB);
                builder_.SetInsertPoint(mergeBB);
                // The PHI nodes must be the FIRST instructions of the merge
                // block (LLVM's invariant).
                if (isValTy) {
                    auto* nst = nullableValueStructTy(&nullRT);
                    auto* valPhi =
                        builder_.CreatePHI(elemTy, 2, "stk.on.val");
                    valPhi->addIncoming(loaded, loadBB);
                    valPhi->addIncoming(
                        llvm::Constant::getNullValue(elemTy), nullBB);
                    auto* hvPhi = builder_.CreatePHI(
                        nullablePrimHasValTy(), 2, "stk.on.hv");
                    hvPhi->addIncoming(
                        llvm::ConstantInt::get(nullablePrimHasValTy(), 1),
                        loadBB);
                    hvPhi->addIncoming(
                        llvm::ConstantInt::get(nullablePrimHasValTy(), 0),
                        nullBB);
                    llvm::Value* res = builder_.CreateInsertValue(
                        llvm::UndefValue::get(nst), hvPhi, {0u});
                    result = builder_.CreateInsertValue(res, valPhi, {1u});
                } else {
                    auto* ptrPhi =
                        builder_.CreatePHI(elemTy, 2, "stk.on.ptr");
                    ptrPhi->addIncoming(loaded, loadBB);
                    ptrPhi->addIncoming(
                        llvm::Constant::getNullValue(elemTy), nullBB);
                    result = ptrPhi;
                }
            } else {
                // stdlib §5: "`First`/`Last`/`Single`/`ElementAt`
                // throw `InvalidOperationException` (or
                // `IndexOutOfRangeException` for `ElementAt`) on
                // missing-element".  The fault is emitted BEFORE the read, so
                // the out-of-range read never happens.
                emitGuardThrow(absent, m == "ElementAt"
                    ? "IndexOutOfRangeException" : "InvalidOperationException");
                result = readElem();
            }
            // §28.3's unbound-owned-temporary reclaim — the eager-terminal
            // twin of the array path's `freeFreshInputTemp`: a receiver that
            // is a FRESH owned value no name holds is reclaimed at the end of
            // the full expression, and this terminal is that boundary.  The
            // §28.11 string-element escape rule DECLINES the reclaim when the
            // element is a `string` (a shared-reference slot; the result
            // borrows it, so releasing the collection would dangle it).
            const bool elemIsString =
                elemRef && !elemRef->nullable &&
                elemRef->kind == sema::TypeRef::Kind::Primitive &&
                elemRef->primitive == sema::PrimitiveType::String;
            if (!elemIsString)
                freeUnboundOwnedBorrowingArrayTemp(ma->target.get(),
                                                   stackArr, recvTy);
            return result;
        }
    }

    // fix #8369 (stdlib §4.11 / §5, v0.355): the §5 PREDICATE element
    // terminals over a CONCRETE `Stack<T>` / `OwningStack<T>` must answer in
    // the receiver's TAKE order — the order the `for ... in` over the very
    // same value visits it.
    //
    // stdlib §4.11 "Iteration order" (v0.355):
    //   "All four types iterate (via `IReadOnlyCollection<T>`) in take order —
    //    a stack top-to-bottom (pop order), a queue front-to-back (dequeue
    //    order); the owning forms iterate identically, yielding borrows."
    // stdlib §5 (v0.355) defines the predicate overloads as
    //   "equivalent to the corresponding no-argument method applied after
    //    `Where(pred)` — `xs.First(pred)` is `xs.Where(pred).First()`",
    // and `First` / `Last` are defined over the receiver's ITERATION order.
    // ⇒ over a stack, `First(pred)` is the first match in TAKE order (the
    // TOP first) and `Last(pred)` the last one (the BOTTOM-most match).
    //
    // THE DEFECT.  The predicate arms are lowered by the ordinary
    // array-receiver path (`tryLowerCollectionInstanceCall`,
    // LlvmBackend_Calls.cpp), which scans `bz_array_ptr_at(recv, idx, esz)`
    // FORWARD from index 0 — the BOTTOM of a stack — and keeps the first
    // (resp. last) match.  So `First(pred)` answered with the BOTTOM-most
    // match and `Last(pred)` with the TOP-most one: exactly the OPPOSITE of
    // the no-argument siblings, which #8276 already moved to take order, and
    // of the iteration of the same value.  MEASURED on the base (r30-c1 @
    // 1926ccf7), a `Stack<int>` with 10, 20, 30 pushed answered `20` for
    // `s.First(x => x > 15)` and `30` for `s.Last(x => x > 15)`; stdlib §4.11
    // requires `30` and `20`.
    //
    // WHERE THIS FIX LIVES.  The predicate arms themselves live in
    // `LlvmBackend_Calls.cpp` — another lane's file — so the fix lands HERE,
    // in the §5 dispatch that runs FIRST (`lowerCallDispatch` tries
    // `tryLowerLazyLinqCall` before `tryLowerCollectionInstanceCall`),
    // intercepting the PREDICATE tier for the stack family only, next to
    // #8276's element-access tier.
    //
    // ONLY THE ORDER CHANGES.  The element type, the
    // `InvalidOperationException` on no match, the nullable shape of the
    // `*OrNull` siblings, the §28.11 string-element escape rule and the
    // §28.3 unbound-owned-temporary reclaim are the SAME rules the array
    // receiver applies, so the two orderings cannot drift.
    if (recvTy && (recvTy->headName() == "Stack" ||
                   recvTy->headName() == "OwningStack")) {
        // stdlib §5's predicate overloads of the element terminals:
        // `First(pred)` / `Last(pred)` / `FirstOrNull(pred)` /
        // `LastOrNull(pred)`.  The no-argument and index forms are #8276's
        // tier above; `Single(pred)` / `SingleOrNull(pred)` are NOT here —
        // they are order-INDEPENDENT (they answer the SOLE match, or count
        // the matches), so their order was never wrong.
        const bool predTerminal =
            call.args.size() == 1 && call.args[0].value &&
            (m == "First" || m == "Last" || m == "FirstOrNull" ||
             m == "LastOrNull");
        // The element type of the receiver (stdlib §4.11's `Stack<T>`).
        sema::TypeRef* elemRef =
            recvTy->genericArgs.empty() ? nullptr : recvTy->genericArgs[0];
        llvm::Type* elemTy = elemRef ? lowerTypeRef(elemRef) : nullptr;
        if (predTerminal && elemRef && elemTy) {
            // The receiver's value — the stack's `bz_array_t*` backing.
            llvm::Value* stackArr = lowerExpr(*ma->target);
            if (!stackArr || !stackArr->getType()->isPointerTy())
                return nullptr;
            // §28.2's checked-disposal backstop — the SAME guard the
            // array-receiver path emits before it reads a collection
            // (LlvmBackend_Calls.cpp's `isArr` block): a disposed
            // collection's data buffer is already freed, so the element read
            // below would be a use-after-free.  The guard reads the STACK's
            // own header, not a copy of it.
            if (checkedDisposal_) {
                llvm::Type* i8Ty = llvm::Type::getInt8Ty(llvm_);
                auto* isFn =
                    runtime_.declare("bz_array_is_disposed", i8Ty, {ptrTy()});
                llvm::Value* flag =
                    builder_.CreateCall(isFn, {stackArr}, "cd.arrdis");
                llvm::Value* disposed = builder_.CreateICmpNE(
                    flag, llvm::ConstantInt::get(i8Ty, 0), "cd.disposed");
                emitGuardThrow(disposed, "DisposedAccessException");
            }
            const int64_t esz = collectionElemSize(recvTy);
            auto* lenFn = runtime_.declare("bz_array_len", i64(), {ptrTy()});
            llvm::Value* len =
                builder_.CreateCall(lenFn, {stackArr}, "stk.len");
            // THE PREDICATE CLOSURE.  stdlib §5's predicate overloads take a
            // `(T) -> bool` callback; the closure is lowered with the
            // RECEIVER'S element type, so an unannotated lambda parameter
            // gets the right LLVM type (the same shape the array receiver's
            // eager predicate arms lower — `expectedFunctionType_`).
            auto* predFuncRef = ctx_.makeTypeRef();
            predFuncRef->kind = sema::TypeRef::Kind::Function;
            predFuncRef->funcReturn =
                ctx_.primitiveTypeRef(sema::PrimitiveType::Bool);
            {
                sema::TypeRef::FuncParam fp;
                fp.type = elemRef;
                predFuncRef->funcParams.push_back(std::move(fp));
            }
            const sema::TypeRef* savedExpected = expectedFunctionType_;
            expectedFunctionType_ = predFuncRef;
            llvm::Value* closure = lowerExpr(*call.args[0].value);
            expectedFunctionType_ = savedExpected;
            if (!closure) return nullptr;
            // The closure call: the closure cell is `{ fnPtr, envPtr }` and
            // the callback is invoked as `fn(env, element)` — the same shape
            // the array receiver's eager predicate arms use.
            auto callPredicate = [&](llvm::Value* el) -> llvm::Value* {
                llvm::Value* fnPtr =
                    builder_.CreateLoad(ptrTy(), closure, "cl.fn");
                llvm::Value* envSlot = builder_.CreateGEP(
                    ptrTy(), closure, {builder_.getInt32(1)});
                llvm::Value* envPtr =
                    builder_.CreateLoad(ptrTy(), envSlot, "cl.env");
                auto* fnTy = llvm::FunctionType::get(
                    i1(), {ptrTy(), el->getType()}, false);
                return builder_.CreateCall(fnTy, fnPtr, {envPtr, el}, "cl.ret");
            };
            // THE SCAN — in TAKE order.  The backing array runs bottom-to-top,
            // so the take-order position `t` is the storage index
            // `Count - 1 - t`: the scan starts at the TOP (index Count-1) and
            // steps DOWN to the BOTTOM (index 0).  `First(pred)` is the FIRST
            // match in that order (the scan stops at it); `Last(pred)` is the
            // LAST match in that order (the scan continues, so the
            // bottom-most match survives).
            const bool isFirstForm = (m == "First" || m == "FirstOrNull");
            auto* resultSlot = entryAlloca(elemTy);
            auto* foundSlot = entryAlloca(i1());
            builder_.CreateStore(builder_.getFalse(), foundSlot);
            auto* idxSlot = entryAlloca(i64());
            builder_.CreateStore(
                builder_.CreateSub(len, builder_.getInt64(1)), idxSlot);
            auto* condBB = llvm::BasicBlock::Create(llvm_, "stkpd.c", currentFn_);
            auto* bodyBB = llvm::BasicBlock::Create(llvm_, "stkpd.b", currentFn_);
            auto* foundBB = llvm::BasicBlock::Create(llvm_, "stkpd.f", currentFn_);
            auto* nextBB = llvm::BasicBlock::Create(llvm_, "stkpd.n", currentFn_);
            auto* endBB = llvm::BasicBlock::Create(llvm_, "stkpd.e", currentFn_);
            builder_.CreateBr(condBB);
            builder_.SetInsertPoint(condBB);
            llvm::Value* idx = builder_.CreateLoad(i64(), idxSlot);
            builder_.CreateCondBr(
                builder_.CreateICmpSGE(idx, builder_.getInt64(0)),
                bodyBB, endBB);
            builder_.SetInsertPoint(bodyBB);
            auto* ptrFn =
                runtime_.declare("bz_array_ptr_at", ptrTy(), {ptrTy(), i64(), i64()});
            llvm::Value* ep = builder_.CreateCall(
                ptrFn, {stackArr, idx, builder_.getInt64(esz)});
            llvm::Value* el = builder_.CreateLoad(elemTy, ep);
            llvm::Value* ok = callPredicate(el);
            builder_.CreateCondBr(ok, foundBB, nextBB);
            builder_.SetInsertPoint(foundBB);
            builder_.CreateStore(el, resultSlot);
            builder_.CreateStore(builder_.getTrue(), foundSlot);
            if (isFirstForm)
                builder_.CreateBr(endBB);      // the first match in take order
            else
                builder_.CreateBr(nextBB);     // keep scanning — the last match
            builder_.SetInsertPoint(nextBB);
            builder_.CreateStore(
                builder_.CreateSub(idx, builder_.getInt64(1)), idxSlot);
            builder_.CreateBr(condBB);
            builder_.SetInsertPoint(endBB);
            // §28.9 / §28.3: an INLINE predicate closure (a lambda literal, or
            // a bare primitive-intrinsic method reference) is a +1 transient
            // this eager terminal consumes and must release; a closure
            // arriving through a variable/field is a BORROW and is left
            // alone.  The SAME rule the array receiver's eager predicate arms
            // apply.
            const bool predIsInline =
                !protoUniformFn() &&  // #9543
                dynamic_cast<const ast::LambdaExpr*>(
                    call.args[0].value.get()) != nullptr ||
                isPrimIntrinsicMethodRef(call.args[0].value.get()) ||
                ctx_.typeQualifiedPropertyRef(call.args[0].value.get());  // #9811
            if (predIsInline) refs_->emitClosureRelease(closure);
            llvm::Value* found = builder_.CreateLoad(i1(), foundSlot);
            llvm::Value* result = nullptr;
            if (m == "FirstOrNull" || m == "LastOrNull") {
                // stdlib §5: "the `*OrNull` variants return
                // `null` instead" of the fault.  The result SHAPE is the
                // array receiver's: a VALUE element type yields the tagged
                // `{i8 hasValue; T value}` struct; a class or `string`
                // element yields a nullable POINTER (null = absent).
                sema::TypeRef nullRT;
                if (elemRef) { nullRT = *elemRef; nullRT.nullable = true; }
                const bool isValTy = isNullableValueTy(&nullRT);
                auto* loadBB = llvm::BasicBlock::Create(
                    llvm_, "stkpd.on.load", currentFn_);
                auto* nullBB = llvm::BasicBlock::Create(
                    llvm_, "stkpd.on.null", currentFn_);
                auto* mergeBB = llvm::BasicBlock::Create(
                    llvm_, "stkpd.on.end", currentFn_);
                builder_.CreateCondBr(found, loadBB, nullBB);
                builder_.SetInsertPoint(loadBB);
                llvm::Value* loaded =
                    builder_.CreateLoad(elemTy, resultSlot, "stkpd.r");
                builder_.CreateBr(mergeBB);
                builder_.SetInsertPoint(nullBB);
                builder_.CreateBr(mergeBB);
                builder_.SetInsertPoint(mergeBB);
                // The PHI nodes must be the FIRST instructions of the merge
                // block (LLVM's invariant).
                if (isValTy) {
                    auto* nst = nullableValueStructTy(&nullRT);
                    auto* valPhi =
                        builder_.CreatePHI(elemTy, 2, "stkpd.on.val");
                    valPhi->addIncoming(loaded, loadBB);
                    valPhi->addIncoming(
                        llvm::Constant::getNullValue(elemTy), nullBB);
                    auto* hvPhi = builder_.CreatePHI(
                        nullablePrimHasValTy(), 2, "stkpd.on.hv");
                    hvPhi->addIncoming(
                        llvm::ConstantInt::get(nullablePrimHasValTy(), 1),
                        loadBB);
                    hvPhi->addIncoming(
                        llvm::ConstantInt::get(nullablePrimHasValTy(), 0),
                        nullBB);
                    llvm::Value* res = builder_.CreateInsertValue(
                        llvm::UndefValue::get(nst), hvPhi, {0u});
                    result = builder_.CreateInsertValue(res, valPhi, {1u});
                } else {
                    auto* ptrPhi =
                        builder_.CreatePHI(elemTy, 2, "stkpd.on.ptr");
                    ptrPhi->addIncoming(loaded, loadBB);
                    ptrPhi->addIncoming(
                        llvm::Constant::getNullValue(elemTy), nullBB);
                    result = ptrPhi;
                }
            } else {
                // stdlib §5: "`First(pred)`/`Last(pred)` …
                // throw `InvalidOperationException` when no element matches".
                // The fault is emitted AFTER the scan, so the match (or the
                // absence of one) is known.
                llvm::Value* notFound = builder_.CreateNot(found);
                emitGuardThrow(notFound, "InvalidOperationException");
                result = builder_.CreateLoad(elemTy, resultSlot, "stkpd.r");
            }
            // §28.3's unbound-owned-temporary reclaim — the eager-terminal
            // twin of the array path's `freeFreshInputTemp`: a receiver that
            // is a FRESH owned value no name holds is reclaimed at the end of
            // the full expression, and this terminal is that boundary.  The
            // §28.11 string-element escape rule DECLINES the reclaim when the
            // element is a `string` (a shared-reference slot; the result
            // borrows it, so releasing the collection would dangle it).
            const bool elemIsString =
                elemRef && !elemRef->nullable &&
                elemRef->kind == sema::TypeRef::Kind::Primitive &&
                elemRef->primitive == sema::PrimitiveType::String;
            if (!elemIsString)
                freeUnboundOwnedBorrowingArrayTemp(ma->target.get(),
                                                   stackArr, recvTy);
            return result;
        }
    }

    // Element LLVM type for the receiver's element TypeRef.
    auto elemLlvmOf = [&](sema::TypeRef* er) -> llvm::Type* {
        if (er) if (auto* t = lowerTypeRef(er)) return t;
        return i32();
    };

    // ----- ToArray: materialize the (lazy) pipeline into an owned Array<T> ---
    if (m == "ToArray" && call.args.empty()) {
        // stdlib §5 (#651): GroupBy(...).ToArray() — intercept before the
        // generic lazy-materialization path and return the materialized groups
        // array directly (avoids a redundant array→lazy→array round-trip). The
        // GroupBy source is itself a call expression.
        if (auto* srcCall = dynamic_cast<const ast::CallExpr*>(ma->target.get())) {
            if (isGroupByCall(srcCall)) {
                if (llvm::Value* groups = lowerGroupByMaterialize(*srcCall))
                    return groups;
            }
        }

        sema::TypeRef* elemRef = nullptr;
        // fix #9829 (§28.3.11, §28.9, v0.360): a direct `ToArray` over a
        // user / vtable-backed `IEnumerable<string>` lets the drain's snapshot
        // ride the K8 boundary (the result takes its own +1 below).
        llvm::Value* lazy = lowerToLazyEnumerator(
            *ma->target, elemRef, /*ownFreshGroupings=*/false,
            /*outRecvArr=*/nullptr, /*ownSourceTemp=*/true,
            /*snapshotToK8=*/true);
        if (!lazy) return nullptr;
        const bool snapshotDeferredK8 = lastSnapshotDeferredK8_;
        int64_t esz = lazyElemSize(elemLlvmOf(elemRef), module_->getDataLayout());
        // fix #6550 / §28.11 / §28.9 / §9.7 (v0.338): when the produced element
        // is a `DictionaryEntry<K, V>` whose Key is a runtime-managed `string`,
        // drain through the co-owning specialization instead. The specialization
        // has to be chosen HERE, before the drain, because the co-ownership is
        // taken inside the drain — `bz_lazy_to_array` disposes the pipeline (and
        // with it every rebuilt Key) before it returns, so a retain emitted at
        // the call site would retain already-freed memory.
        //
        // THE DEFECT. `bz_lazy_to_array` drains by copying each element's BYTES
        // into the fresh result array — for a `DictionaryEntry<string, V>` that
        // copy carries the Key POINTER at struct field 0 — then calls
        // `bz_lazy_dispose`, which walks down to the dictionary-entry source
        // and `bz_string_release`s every rebuilt Key (#2544's `arr_str_keys`).
        // The result array is handed to the caller holding freed strings, so
        // `arr[0].Key` was a heap-use-after-free (MEASURED, freed by
        // `bz_lazy_release_str_dict_keys`). The two halves were each defensible
        // alone — the pipeline owns the rebuilt Keys, and §28.11's VALUE row
        // gives the snapshot array no element disposal — and wrong together.
        //
        // THE RULE. §28.11's value-copy row is about USER-VISIBLE disposal (no
        // `Dispose()` runs, the Values are untouched); it says nothing about the
        // refcounts §28.9 permits, and §9.7 explains why a co-owned reference is
        // the right shape rather than a borrow — a record whose reference-typed
        // fields are runtime-managed does not make the record borrow-bearing
        // "because runtime-managed values have unbounded lifetime by
        // construction". This runtime realizes that unbounded lifetime by
        // refcount, so a snapshot that OUTLIVES the pipeline which produced it
        // must hold the reference itself.
        //
        // WHY THE GATE IS THE PRODUCED ELEMENT TYPE, keyed on exactly what
        // `lowerToLazyEnumerator`'s Dictionary arm used to decide `isStringKey`
        // (a string primitive Key — `arr_str_keys` is set under precisely this
        // predicate, so the two can never disagree):
        //
        //   * a `Dictionary<int, V>` entry snapshot — Keys are inline bytes with
        //     no heap ownership, so the source never releases them and there is
        //     nothing to co-own;
        //   * `d.Select(lambda(e) => e.Key)` — the produced element is a bare
        //     `string`, not an entry, and is already handled by the
        //     `bz_array_retain_strings` intercept below (which must not also run,
        //     or every element would be retained twice and released once);
        //   * any chain that REPLACES the element (a selector producing some other
        //     record) — the snapshot's field 0 is then whatever the selector
        //     wrote, not a dictionary Key, and §28.11's value row gives it no Key
        //     obligation, so stamping it would over-release.
        bool entryWithStringKey = false;
        if (elemRef && elemRef->kind == sema::TypeRef::Kind::Named &&
            builtinTypeName(elemRef) == "DictionaryEntry" &&
            elemRef->genericArgs.size() >= 2 && elemRef->genericArgs[0]) {
            // fix #9050 (F2): the RESOLVED key (§14.1), the one
            // `lowerToLazyEnumerator`'s Dictionary arm now classifies; the
            // two must agree or the lazy source releases Keys this copy
            // never retained (a use-after-free at `K = string`).
            const sema::TypeRef* keyTy =
                resolveTypeParamRef(elemRef->genericArgs[0]);
            entryWithStringKey =
                keyTy->kind == sema::TypeRef::Kind::Primitive &&
                keyTy->primitive == sema::PrimitiveType::String;
        }
        auto* toArr = runtime_.declare(entryWithStringKey
                                           ? "bz_lazy_to_array_str_dict_keys"
                                           : "bz_lazy_to_array",
                                       ptrTy(), {ptrTy(), i64()});
        llvm::Value* arr =
            builder_.CreateCall(toArr, {lazy, builder_.getInt64(esz)},
                                "linq.toarr");
        // fix #8592 (§28.9 / §28.11, v0.357): the snapshot is a co-owner of
        // its Keys, so this module asks for string deaths to be tracked.
        if (entryWithStringKey) emitStringDeathTrackingCtor();
        // #602 / #429 / §4.6 / §28.9 / §28.11 v0.134: a materialized Array<string>
        // co-owns a +1 per element so it can be released symmetrically. Keyed on
        // the produced element type being in the RuntimeManaged row AND specifically
        // a non-nullable string primitive (same logic as emitArrayRetainStringsIfStringArray;
        // #602 batch 4: isStringElementArray was deleted, RuntimeManaged check is direct).
        //
        // fix #2738 / §28.3 / §29.2 (v0.282) — NARROW VTABLE-BACKED EXCLUSION:
        // when the receiver is a vtable-backed IEnumerable<string> (the
        // materializeVtableIEnumerableToArray path drains the enumerator's
        // curVal pointers into a fresh bz_array_t, then the lowerToLazyEnumerator
        // call above wraps that array as a lazy ARRAY source for this bz_lazy_to_array
        // drain), the drain loop's per-element emitStringRetain (Calls3.cpp ~line
        // 1107 — the materialize's balancing retain for the iterator's
        // yield-store prev-dispose + Dispose release) is ALREADY the sole
        // ownership transfer. Adding the outer bz_array_retain_strings here
        // would over-count by 1 per element: mat_arr is freed at bz_lazy_dispose
        // before the result array's lifetime ends (the materialize's own
        // retains are then orphaned, leaving rc=1 at result.Dispose → leak of
        // every yielded string). For the non-vtable-backed source paths (Array<T>,
        // chain ending in Array<T> / Lazy<T>) the source array HOLDS the +1
        // refs for its strings across this drain — its `using var`/local
        // binding releases them symmetrically with the result's retain — so
        // the outer retain is correct and necessary there. Skip iff the recv is
        // vtable-backed AND elemRef is a non-nullable string primitive. The two
        // gates match the materialize drain's retain above exactly.
        {
            bool skipOuterRetain = false;
            // fix #9064 / §3.6 / §28.9 / §28.11 (v0.359): the `!nullable`
            // gate is GONE — a `string?` element is the same §28.11
            // *runtime-managed reference* row as a `string` one (§3.6's
            // *Nullable forms* rule reads the element category of `V?` as
            // `V`, nullability stripped), so the result array co-owns a +1
            // per element exactly as `Array<string>`'s does — and its free
            // gives one back per slot. The gate was issue #9064.
            //
            // fix-forward #9100 / §3.6 rule 2 / §14.1 / §28.11 (v0.359): both
            // string tests read the SUBSTITUTED element type. This retain is
            // the TAKE half of the result `Array<T>`'s slot pair, and #9100
            // made every RELEASE half of an `Array<T>` (the `using var` free,
            // the scope-end free, the owned-field free, …) read the
            // substituted type; reading the placeholder `T` here took nothing
            // inside a monomorphized generic body while the free gave one
            // back per slot — MEASURED: `using var r := src.ToArray();` (and
            // `src.Where(…).ToArray()`) in a generic body at T = `string` /
            // `string?` was a heap-use-after-free of the caller's elements.
            const sema::TypeRef* elemStrRef = resolveTypeParamRef(elemRef);
            if (elemStrRef &&
                elemStrRef->kind == sema::TypeRef::Kind::Primitive &&
                elemStrRef->primitive == sema::PrimitiveType::String) {
                if (auto* recvTy = ctx_.exprType(*ma->target)) {
                    // fix #9829: a deferred snapshot releases its OWN +1 at the
                    // K8 boundary, so the result's +1 is the outer retain's.
                    if (isVtableBackedIEnumerableType(recvTy) &&
                        !snapshotDeferredK8)
                        skipOuterRetain = true;
                }
            }
            const ElementPolicy toArrPol =
                elementPolicyFor(elemRef, /*owningFamily=*/false);
            if (!skipOuterRetain &&
                toArrPol.cat == ElementPolicy::Category::RuntimeManaged &&
                elemStrRef &&
                elemStrRef->kind == sema::TypeRef::Kind::Primitive &&
                elemStrRef->primitive == sema::PrimitiveType::String) {
                auto* rf = runtime_.declare("bz_array_retain_strings",
                                            llvm::Type::getVoidTy(llvm_), {ptrTy()});
                builder_.CreateCall(rf, {arr});
            }
            // fix #9104 / #9112 / §28.11 / §28.9 (v0.359): the FUNCTION-typed
            // twin of that row — a function type is the same §28.11
            // *runtime-managed reference* row as `string` (a shared-reference
            // slot), so the materialized `Array<() -> R>` co-owns a +1 per
            // element exactly as `Array<string>`'s does — and its free gives
            // one back per slot (the `functionElementReleaseThunk`). The kind
            // gate is the PAIRED one (`Array`).
            if (toArrPol.cat == ElementPolicy::Category::RuntimeManaged &&
                isFunctionElementSlotPaired("Array", elemRef)) {
                auto* rf = runtime_.declare("bz_array_retain_closures",
                                            llvm::Type::getVoidTy(llvm_), {ptrTy()});
                builder_.CreateCall(rf, {arr});
            }
        }
        return arr;
    }

    // ----- ToSet: materialize the (lazy) pipeline into an owned Set<T> -------
    // stdlib §5: ToSet() → owned Set<T>. The Set is dict-backed (generic-key
    // path); element hash and equality trampolines are the same as Distinct uses.
    if (m == "ToSet" && call.args.empty()) {
        sema::TypeRef* elemRef = nullptr;
        llvm::Value* lazy = lowerToLazyEnumerator(*ma->target, elemRef);
        if (!lazy) return nullptr;
        llvm::Type* elemTy2 = elemLlvmOf(elemRef);
        int64_t esz = lazyElemSize(elemTy2, module_->getDataLayout());
        const sema::TypeSymbol* elemRec = hashKeyRecordOfRef(elemRef);
        // fix #6219: hashKeyRecordOfRef, not recordTypeOfRef — a body record
        // with its own equality is a dict-backed Set element now (see
        // genericBackingType), so it needs its record hash/equality pair.
        llvm::Function* hashTramp = buildLinqHashTrampoline(elemTy2, elemRef, elemRec);
        llvm::Function* eqTramp   = buildLinqTrampoline(3, elemTy2, nullptr, elemRec,
                                                        elemRef);  // #2773
        // fix #2803 / §4.10 / §28.9: a CLASS or INTERFACE element takes the
        // ARRAY-backed Set<T> path — the same shape `new Set<C>()` / `new
        // OwningSet<C>()` builds (a `bz_array_t` scanned with §8.3 equality
        // via `emitArrayBackedSetInsert`). The disposal site at
        // LlvmBackend_Disposal.cpp:3375 frees an `OwningSet<T>` as
        // `bz_array_free`; the dict-backed `bz_lazy_to_set` result disagreed
        // with that contract and was freed by `bz_array_free` (or UAF'd on a
        // subsequent `Equals`/`GetHashCode` read of the freed region —
        // #2773's trampolines are the load-bearing reader). The dict path is
        // preserved for every element type the §4.10/§4.8 generic-key dict
        // backing admits (record, primitive, enum, choice, string).
        // genericBackingType returns null for class/interface set elements
        // (the `isSet` exclusion at `genericBackingType`'s line 405).
        const sema::TypeRef* recvTy = ctx_.exprType(*ma->target);
        // fix-forward #9491 (stdlib §5 / §4.12 / §4.10, v0.360): the
        // SET-BACKING decision reads the ELEMENT type, and a USER class source
        // carries NO generic argument of its own — its element type is the `T`
        // of the `IEnumerable<T>` it implements. So `genericBackingType` (which
        // reads `genericArgs[0]`) saw an EMPTY argument list, answered null,
        // and every user source took the ARRAY-BACKED set path — the path §4.10
        // reserves for a CLASS element (identity equality, an array scan) —
        // with an `int` element. MEASURED: `s.ToSet().Count` over a user
        // `IEnumerable<int>` source printed -1180827488 (garbage), where the
        // `IEnumerable<int>`-typed receiver printed 1.
        //
        // Restate the receiver as `Array<T>` over the element the materializer
        // reports — the same restatement the §5 terminal path makes — so the
        // backing decision reads the ELEMENT type, exactly as it does for every
        // other §5 source.
        const sema::TypeRef* backingTy = recvTy;
        if (sema::userEnumerableClassElemType(recvTy) && elemRef)
            backingTy = elementArrayTypeRef(elemRef);
        if (!genericBackingType(backingTy, 0, /*isSet=*/true, nullptr)) {
            auto* toSetArr = runtime_.declare("bz_lazy_to_set_arraybacked", ptrTy(),
                                              {ptrTy(), i64(), ptrTy()});
            return builder_.CreateCall(toSetArr,
                {lazy, builder_.getInt64(esz), eqTramp}, "linq.toset.arr");
        }
        auto* toSet = runtime_.declare("bz_lazy_to_set", ptrTy(),
                                       {ptrTy(), i64(), ptrTy(), ptrTy()});
        return builder_.CreateCall(toSet,
            {lazy, builder_.getInt64(esz), hashTramp, eqTramp}, "linq.toset");
    }

    // ----- ToDictionary: materialize into an owned Dictionary<TKey, TValue> --
    // stdlib §5: ToDictionary<TKey>(key: (T)->TKey): owned Dictionary<TKey, T>,
    // and the two-selector ToDictionary<TKey,TValue>(key, value: (T)->TValue):
    // owned Dictionary<TKey, TValue> (#747 R43 — was silently ignoring the value
    // selector and storing the element). The value selector is applied per
    // element when supplied.
    if (m == "ToDictionary" && call.args.size() >= 1 && call.args[0].value) {
        // #2151 / §28.3 / stdlib §5: a chained `X.Split(",").ToDictionary(...)` (or
        // any fresh-array-materializer receiver) leaves the intermediate `Split`
        // `Array<string>` temporary unbound — the `bz_lazy_from_array` wrap in
        // lowerToLazyEnumerator is a BORROW (the lazy is consumed by
        // `bz_lazy_to_dict` via `bz_lazy_dispose`, but the array it pointed at is
        // not freed — `bz_lazy_dispose` only frees arrays it OWNS via
        // `bz_lazy_from_owned_array`). The using-Array-eligibility walk keys on
        // `currentFn_ == borrowingArrayFreeEligibleFn_` for NAMED-LOCAL
        // `var xs := Split(...)` receivers (working there via a scope-end
        // `bz_array_free`), but does NOT fire for an unbound temporary receiver
        // of this shape — the array is dropped, not bound to a local. Reclaim
        // the intermediate here, immediately after `bz_lazy_to_dict` consumes
        // the lazy. `freeUnboundOwnedBorrowingArrayTemp` is gated on
        // `isFreshOwnerlessArrayMaterializerExpr` / `isUnboundOwnedBorrowingArrayCallExpr`
        // so a named-local / `using var` / `move`-receiver is NOT freed again
        // (its owner disposes it — no double-free, no UAF).
        //
        // #6380 / §28.3 K8 / §28.9: `ownSourceTemp=false` opts THIS site out of
        // the owning wrap lowerToLazyEnumerator now applies to an unbound fresh
        // owned temporary. This is the one site that can reclaim the source
        // itself — it is the only caller passing `outRecvArr` — so it keeps the
        // explicit reclaim and the borrow, and `bz_lazy_dispose` leaves the
        // source array alive for the call below to free exactly once. Letting
        // the runtime own it as well would free the same array twice.
        sema::TypeRef* elemRef = nullptr;
        llvm::Value* recvArr = nullptr;
        llvm::Value* lazy = lowerToLazyEnumerator(*ma->target, elemRef,
                                                  /*ownFreshGroupings=*/false,
                                                  &recvArr,
                                                  /*ownSourceTemp=*/false);
        if (!lazy) return nullptr;
        llvm::Type* elemTy2 = elemLlvmOf(elemRef);

        // Key type: the lambda (T)->TKey; TKey is its return type.
        sema::TypeRef* keyRefSema = nullptr;
        llvm::Type* keyTy = i32();
        if (auto* lamTy = ctx_.exprType(*call.args[0].value))
            if (lamTy->kind == sema::TypeRef::Kind::Function && lamTy->funcReturn) {
                keyRefSema = lamTy->funcReturn;
                if (auto* t = lowerTypeRef(keyRefSema)) keyTy = t;
            }
        int64_t keyEsz = lazyElemSize(keyTy, module_->getDataLayout());
        // #1692 / stdlib §5: the key trampoline (kind 2, below) carries the key
        // selector's result through a SINGLE int64-return closure call — correct
        // for an integer-lowered scalar (int/enum/char/bool) or a pointer-sized
        // (string/class) TKey (converted via ptrtoint), but not for an aggregate
        // TKey (record/decimal, an LLVM struct) or a floating-point TKey
        // (float/double have no integer bit-pattern conversion in the trampoline).
        // Reject those with a clean diagnostic rather than silently corrupting
        // the stored key (struct/decimal) or crashing codegen's IRBuilder on an
        // invalid sext of a non-integer type (float/double) — mirroring the
        // existing two-selector value-type restriction just below.
        //
        // fix #6501 (§3.6, §8.3, v0.338): an INLINE ARRAY TKey (`[N]T`, an
        // `llvm::ArrayType`) is the same shape and reached the trampoline's
        // `CreateSExt(k, i64())` with an aggregate operand ("SExt only operates
        // on integer", IR verification abort). It cannot take #6271's route
        // (value hash/equality helpers): the runtime reads the key through the
        // trampoline's single `int64_t` return and copies at most 8 bytes of it
        // (`key_buf`, bz_lazy_to_dict), so any aggregate key is unrepresentable
        // here by ABI, not by the hash. It gets the same clean diagnostic as
        // the record / `decimal` aggregates above (all of which the
        // enumeration over key type measured as rejected, not aborting).
        if (keyTy->isStructTy() || keyTy->isArrayTy() ||
            keyTy->isFloatingPointTy()) {
            ctx_.diagnostics().report(
                Severity::Error, call.span.begin,
                "`ToDictionary`'s key selector currently supports only a "
                "scalar or reference-typed TKey (int/enum/char/bool/string/"
                "class) in codegen; a key selector returning a record, "
                "inline array, `decimal`, `float`, or `double` is not "
                "yet implemented (stdlib \xC2\xA7""5)");
            return llvm::PoisonValue::get(ptrTy());
        }

        // Value type/encoding: with a value selector (two-arg form) the value is
        // the selector's TValue return; otherwise it is the element T.
        bool hasValueSel = call.args.size() >= 2 && call.args[1].value;
        llvm::Type* valTy = elemTy2;
        if (hasValueSel) {
            if (auto* lamTy = ctx_.exprType(*call.args[1].value))
                if (lamTy->kind == sema::TypeRef::Kind::Function &&
                    lamTy->funcReturn)
                    if (auto* t = lowerTypeRef(lamTy->funcReturn)) valTy = t;
            // The value trampoline (kind 2) carries the selector result through
            // an i32→i64 closure call, so only an i32-lowered scalar TValue
            // (int/enum/char) round-trips correctly. Reject wider/struct value
            // types with a clean diagnostic rather than silently miscompiling.
            if (valTy != i32()) {
                ctx_.diagnostics().report(
                    Severity::Error, call.span.begin,
                    "two-selector `ToDictionary(key, value)` currently supports "
                    "only an `int`-typed value selector in codegen; a value "
                    "selector returning another type is not yet implemented "
                    "(stdlib \xC2\xA7""5, #747)");
                return llvm::PoisonValue::get(ptrTy());
            }
        }
        int64_t valEsz = lazyElemSize(valTy, module_->getDataLayout());

        // Key closure + trampoline (kind 2 = key: i64(closure, elem_ptr)).
        // Note: lowerLinqLambda is not in scope here (defined later in the isOp
        // section). For ToDictionary the user always annotates the lambda key
        // type explicitly, so lowerExpr suffices.
        //
        // #1692 / stdlib §5: pass the selector's REAL return type (`keyTy`) as
        // the trampoline's outTy so the internal closure call uses the correct
        // function signature. buildLinqTrampoline's kind-2 branch previously
        // hardcoded an `i32` return for every key selector regardless of TKey —
        // for a `(T) -> string` key selector (a `ptr` return) this called the
        // closure through the WRONG signature, reading only the low 32 bits of
        // the pointer off the ABI return register and storing that garbage as
        // the dict key, so every subsequent lookup raised KeyNotFoundException
        // even for a key that was just inserted.
        // fix #10127 (§27.5 / §28.9, v0.361): the SELECTOR closures are
        // STATEMENT-BOUNDED TEMPORARIES, so the captured content's release
        // belongs to the captured local's OWNER SCOPE, not to the closure's
        // destructor.
        //
        // The selector closure is consumed by this very call: the runtime
        // drains the source and releases the closures before it returns
        // (`bz_closure_release(closure)`, fix #5421), and the codegen
        // releases its own reference at the end of the statement. The
        // closure's envdtor therefore runs INSIDE the captured local's
        // scope — and a `string` capture's envdtor releases the captured
        // content, which for a capture of a local declared in the SAME scope
        // is that local's DEFERRED SCOPE-END RELEASE (the capture takes it
        // over). The local would then be reading freed memory after the
        // statement that took its reference.
        //
        // This is the SAME signal fix #3778 introduced for a call-ARGUMENT
        // lambda literal and fix #8834 widened to the IIFE position: with
        // `inArgumentLambda_` armed, `lowerLambda`'s capture loop defers the
        // content release to the owner's scope (#3752's one-shot registration,
        // #9727's frame-reference arm) and the frame keeps its own reference
        // to the captured local. Without it the envdtor's ordinary content
        // release spends the local's reference at the end of the statement.
        //
        // MEASURED (r30-c1 + this fix, ASan): a two-selector
        // `ws.ToDictionary(lambda(s) => cap, lambda(s) => s.Length)` followed
        // by a read of `cap` — the key selector's +1 is released by the
        // runtime after the store (fix #10127's key half), and WITHOUT this
        // signal that release left the captured string with no holder: the
        // envdtor freed it and the later read was a heap-use-after-free
        // ("freed by bz$lam$0$envdtor"). With the signal the ledger is
        // balanced: the frame's reference, the selector's +1 and the
        // runtime's give-back each discharge exactly once.
        const bool savedInArgumentLambda = inArgumentLambda_;
        inArgumentLambda_ = true;
        llvm::Value* keyClosure = lowerExpr(*call.args[0].value);
        inArgumentLambda_ = savedInArgumentLambda;
        if (!keyClosure) return nullptr;
        llvm::Function* keyTramp = buildLinqTrampoline(2, elemTy2, keyTy);

        // Value closure + trampoline (kind 2 over the element type: applies the
        // value selector to each element). Null when there is no value selector.
        // valTy is already gated to `i32` above, so passing it here is a no-op
        // relative to the trampoline's int32 default — kept for symmetry with
        // the key trampoline above.
        llvm::Value* valClosure =
            llvm::ConstantPointerNull::get(ptrTy());
        llvm::Value* valTramp = llvm::ConstantPointerNull::get(ptrTy());
        if (hasValueSel) {
            // The value selector is a statement-bounded temporary too (the
            // fix #10127 note above): its captured content's release belongs
            // to the captured local's owner scope, for the same reason.
            inArgumentLambda_ = true;
            valClosure = lowerExpr(*call.args[1].value);
            inArgumentLambda_ = savedInArgumentLambda;
            if (!valClosure) return nullptr;
            valTramp = buildLinqTrampoline(2, elemTy2, valTy);
        }

        // #1692 / stdlib §4.8: a Dictionary<string,V>'s OWN ContainsKey/indexer/
        // Remove codegen unconditionally dispatches to the dedicated string
        // fast path (bz_dict_contains_str / bz_dict_try_get_str / ...), which
        // requires the underlying bz_dict_t to be in STRING-KEY mode — never
        // the generic-key mode bz_dict_alloc_generic always produces. Tell the
        // runtime to build a string-mode dict (bz_dict_alloc + bz_dict_set_str)
        // when TKey is `string`, so the result is consumable by the rest of
        // Dictionary<string,V>'s codegen, not just by construction.
        bool keyIsString = keyRefSema &&
            keyRefSema->kind == sema::TypeRef::Kind::Primitive &&
            keyRefSema->primitive == sema::PrimitiveType::String;

        // Key hash + equality trampolines for the dict backing — only needed
        // for the generic-key path (a string-mode dict hashes/compares by
        // content itself, like any other Dictionary<string,V>).
        const sema::TypeSymbol* keyRec = hashKeyRecordOfRef(keyRefSema);
        llvm::Function* hashTramp = keyIsString
            ? nullptr : buildLinqHashTrampoline(keyTy, keyRefSema, keyRec);
        llvm::Function* eqTramp = keyIsString
            ? nullptr : buildLinqTrampoline(3, keyTy, nullptr, keyRec,
                                            keyRefSema);  // #2773
        llvm::Value* hashTrampV = hashTramp
            ? static_cast<llvm::Value*>(hashTramp)
            : llvm::ConstantPointerNull::get(ptrTy());
        llvm::Value* eqTrampV = eqTramp
            ? static_cast<llvm::Value*>(eqTramp)
            : llvm::ConstantPointerNull::get(ptrTy());

        // #738: the value encoding must match the codegen Dictionary<K,V> read
        // (encodeValue) — a SCALAR value (non-struct LLVM type) is stored inline
        // in the void* slot; a STRUCT value (record/decimal) is heap-boxed. A
        // value selector always yields a scalar TValue (gated to i32 above).
        bool valInline = hasValueSel || (valTy && !valTy->isStructTy());
        // fix #10127 (spec §28.11 / §28.9, v0.361; stdlib §4.8 / §5): the
        // ONE-SELECTOR form's value column holds the receiver's elements
        // (stdlib §5's *What materialization copies*, #2557 — "Materialization
        // gives the result a new **container**, never a new **owner** for the
        // elements"), and §28.11's *element slot policy* puts a `string` value
        // in the *runtime-managed reference* row, whose borrowing-family column
        // reads "shared references": the store "stores the reference" — the
        // collection holds a reference of its OWN on the element — and the
        // slot's own release gives that reference back when the slot goes
        // away. So the result table takes that +1 of each value it stores (the
        // insert-side take every other `Dictionary<string, string>` insert
        // already takes — the codegen's `isStrVal` arm,
        // `emitStringRetain(val)`, LlvmBackend_Assign.cpp; the
        // `dictIsStringValue` predicate that picks the case, #8207) and gives
        // it back when the slot goes away (the runtime's paired value column).
        //
        // The TWO-SELECTOR form's value is the value selector's result, and a
        // value selector is `int`-only in codegen (the diagnostic above), so
        // that column is never a string column — the flag stays off.
        //
        // The element type is read SUBSTITUTED (fix-forward #9100's rule,
        // §3.6 rule 2): inside a monomorphized generic body the placeholder
        // `T` is not the element type, and the slot kind is decided at the
        // INSTANTIATION. `isStringTypeRef` includes the NULLABLE `string?`
        // form — the same runtime-managed reference with a null state
        // (§28.9), whose retain/release are null-safe.
        const sema::TypeRef* valStrRef = resolveTypeParamRef(elemRef);
        const bool valStrPaired = !hasValueSel && isStringTypeRef(valStrRef);
        auto* toDict = runtime_.declare("bz_lazy_to_dict", ptrTy(),
            {ptrTy(), i64(), i64(), ptrTy(), ptrTy(), ptrTy(), ptrTy(), i64(),
             ptrTy(), ptrTy(), i64(), i64(), ptrTy()});
        auto argExcVit = builtinVtable_.find("ArgumentException");
        llvm::Value* argExcVtable = argExcVit != builtinVtable_.end()
            ? (llvm::Value*)argExcVit->second
            : (llvm::Value*)llvm::ConstantPointerNull::get(ptrTy());
        // #9543: the runtime drops both selectors on its throw path
        // (fix #5421); under +0 params the call lends them, so lend it a +1
        // the runtime may drop and give it back on the normal path.
        if (protoUniformFn()) {
            refs_->emitClosureRetain(keyClosure);
            if (valClosure) refs_->emitClosureRetain(valClosure);
        }
        llvm::Value* result = builder_.CreateCall(toDict,
            {lazy, builder_.getInt64(valEsz), builder_.getInt64(keyEsz),
             keyTramp, keyClosure, hashTrampV, eqTrampV,
             builder_.getInt64(valInline ? 1 : 0), valTramp, valClosure,
             builder_.getInt64(keyIsString ? 1 : 0),
             builder_.getInt64(valStrPaired ? 1 : 0), argExcVtable},
            "linq.todict");
        emitPendingCheck();
        if (protoUniformFn()) {
            auto* relFn = runtime_.declare("bz_closure_release",
                                           llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(relFn, {keyClosure});
            if (valClosure) builder_.CreateCall(relFn, {valClosure});
        }
        // #2263 / stdlib §5 / §4.12 / #2151: when the value type is `string`
        // (single-selector `ToDictionary(key)` over an `Array<string>` /
        // `string.Split(...)` source — `hasValueSel` false, `valInline` true),
        // `bz_lazy_to_dict` stores the element pointer into the dict slot
        // WITHOUT retaining the string struct (the dict's per-value slot is a
        // raw void* that aliases the bz_string_struct* the source array
        // element holds). The freeUnboundOwnedBorrowingArrayTemp call below
        // would then bz_array_free the source with the string-release thunk,
        // dropping each substring's refcount to 0 — every dict value is now a
        // dangling pointer (use-after-free on the next deref). SKIP the source
        // reclaim entirely when the value type is string; the source array
        // struct itself leaks (a small bounded leak vs. a guaranteed UAF). The
        // int / float / struct-Value / record-Value cases are unaffected
        // (struct values are malloc-copied in the runtime; scalars are
        // refcount-free; only a `string` value aliases the source array).
        // fix-forward #9100 / §3.6 rule 2 / §28.11 (v0.359): the decline reads
        // the element type the source's reclaim
        // (`freeUnboundOwnedBorrowingArrayTemp`) reads — the substituted one
        // for an `Array<T>` source inside a monomorphized generic body.
        // `isUnboundTempStringElement` — a `string?` element of a paired kind
        // counts, as the reclaim releases it.
        bool valIsString = !hasValueSel &&
            isUnboundTempStringElement(ctx_.exprType(*ma->target), elemRef);
        // fix #9590 / §28.11 / §28.9 (v0.360): the FUNCTION-typed twin of the
        // `valIsString` decline. §28.11's *runtime-managed reference* row puts
        // a function type in the SAME row as `string`, so a source array whose
        // element is a function type co-owns a reference per slot, and
        // `bz_lazy_to_dict` stores the element pointer into the dict's value
        // slot the same way it stores a string's — WITHOUT retaining it (the
        // dict's per-value slot is a raw void* that ALIASES the source
        // array's element). Releasing that slot in the source reclaim below
        // would drop the cell's refcount to 0 and leave every dict value a
        // dangling pointer — the same use-after-free the string decline above
        // avoids.
        //
        // So the source reclaim keeps the FREE (the source's own backing is
        // reclaimed) and withholds only the per-element DISCHARGE
        // (`fnElementSlotEscapes`) — the same discipline the
        // `dictValueColumnEscapes` parameter carries in
        // `freeUnboundOwnedBorrowingArrayTemp`. The cell's reference is
        // stranded and the cell leaks, which is §28.3's safe direction; the
        // sound remedy (minting the caller's +1 before the free) is #6393.
        //
        // The predicate is the SAME `isFunctionElementSlotPaired` the reclaim's
        // release half reads (`freeUnboundOwnedBorrowingArrayTemp`,
        // LlvmBackend_Setup.cpp), so the decline and the release it declines
        // cannot drift.
        // #9543 lane A (§28.9 / §28.11, v0.361; stdlib §4.8, §5): a
        // `Dictionary<K, F>` with a function value type is a PAIRED value
        // slot, so each value `bz_lazy_to_dict` stored (a borrow of the
        // source's element) takes a reference of the slot's own here, and
        // every release of the dictionary's values gives it back. The source
        // temporary then keeps its own references and gives them back at its
        // free, so its element column no longer escapes into the dictionary.
        const bool dictTakesFnValues =
            !hasValueSel && isDictFnValueSlotPaired(ctx_.exprType(call));
        if (dictTakesFnValues) emitDictRetainFnValues(result, keyIsString);
        bool valIsFunction = !hasValueSel && !dictTakesFnValues &&
            isFunctionElementSlotPaired(ctx_.exprType(*ma->target), elemRef);
        // #2151 / §28.3: reclaim an unbound fresh-materializer receiver array
        // here (the lazy is already consumed/disposed by bz_lazy_to_dict). See
        // the matching comment at the ToDictionary entry above for rationale
        // and the no-double-free gate.
        if (recvArr && !valIsString)
            freeUnboundOwnedBorrowingArrayTemp(
                ma->target.get(), recvArr, ctx_.exprType(*ma->target),
                /*dictValueColumnEscapes=*/false,
                /*fnElementSlotEscapes=*/valIsFunction);
        // Release the inline-lambda / primitive-intrinsic-method-ref key/value
        // closures if we own them (eager materialization — the closures are
        // fully consumed during bz_lazy_to_dict, same as eager LINQ terminals
        // like Count/Sum). §27.6 (#1758): a `Type.Member` intrinsic reference is
        // also a fresh +1 cell (isPrimIntrinsicMethodRef) we must release.
        if (!protoUniformFn() && call.args[0].value &&  // #9543
            (dynamic_cast<const ast::LambdaExpr*>(call.args[0].value.get()) ||
             isPrimIntrinsicMethodRef(call.args[0].value.get()) ||
             ctx_.typeQualifiedPropertyRef(call.args[0].value.get())))  // #9811
            refs_->emitClosureRelease(keyClosure);
        if (!protoUniformFn() && hasValueSel && call.args[1].value &&
            (dynamic_cast<const ast::LambdaExpr*>(call.args[1].value.get()) ||
             isPrimIntrinsicMethodRef(call.args[1].value.get()) ||
             ctx_.typeQualifiedPropertyRef(call.args[1].value.get())))  // #9811
            refs_->emitClosureRelease(valClosure);
        return result;
    }

    // The deferred operators. Lower the source to a lazy enumerator first.
    // NOTE: Reverse is intercepted only where §5's LAZY operator is the
    // receiver's declared meaning — on a concrete `Array`/`OwningArray` (whose
    // §4.4/§4.5 in-place `Reverse()` wins by spec §26.5 rule 1) it falls
    // through to the in-place handler in tryLowerCollectionInstanceCall (§3),
    // and so, today, do Stack/Queue and the other array-backed heads
    // `revRecv` excludes (fix #3763; see that flag's definition).
    bool isOp = (m == "Where" || m == "Select" || m == "Take" || m == "Skip" ||
                 m == "Distinct" || m == "OrderBy" || m == "OrderByDescending" ||
                 m == "Concat" || m == "TakeWhile" || m == "SkipWhile" ||
                 m == "SelectMany" || m == "Zip" ||
                 // stdlib §5 Set-like lazy ops (this milestone):
                 m == "Union" || m == "Intersect" || m == "Except" ||
                 // stdlib §5 Ordering secondary key:
                 m == "ThenBy" || m == "ThenByDescending" ||
                 // stdlib §5 lazy Reverse — on a lazy receiver (not Array, which
                 // has an in-place Array.Reverse()). issue #775: a Range<T> also
                 // has no in-place Reverse, so `(1..n).Reverse()` is the lazy
                 // materialize-then-yield-backwards form — without rangeRecv it
                 // fell through to the Array in-place handler (Count/Sum = 0;
                 // ToArray SIGABRT on the bz.range struct read as an array).
                 // fix #1220: string is IEnumerable<char> — admit Reverse on it.
                 // fix #3559: `OfType<U>()` was removed from stdlib §5 at
                 // v0.284 and its always-true-predicate lowering deleted here.
                 // fix #3763: `revRecv` — the Set and linked-list families,
                 // which declare no instance `Reverse()`, so §5's lazy operator
                 // is the only meaning. See `revRecv`'s definition above.
                 //
                 // fix-forward #9491 (stdlib §5 / §4.12, v0.360): a USER class
                 // that implements `IEnumerable<T>` declares no instance
                 // `Reverse()` either (a user's OWN `Reverse` is bound by
                 // §26.5 rule 1 and never reaches here — see the MethodSymbol
                 // guard above), so §5's lazy `Reverse` is the only meaning on
                 // it too.
                 (m == "Reverse" &&
                  (lazyRecv || rangeRecv || strRecv || revRecv ||
                   userEnumRecv)));
    if (!isOp) return nullptr;

    // stdlib §5 (#755) / #1914: `X.GroupBy(k).SelectMany(lambda(g) => g)` — the
    // one composed shape that provably FLATTENS the groups away: the pipeline's
    // elements are T values copied out of each grouping's element array, so no
    // grouping POINTER can survive into the result and the fresh groups
    // temporary (which nothing else owns — it leaked) can be owned by the source
    // lazy and reclaimed at pipeline dispose. Every other operator may surface a
    // grouping downstream (`.Where(…).First()` returns one), where owning here
    // would use-after-free — those keep the borrowing default.
    bool ownSrcGroupings = false;
    if (m == "SelectMany" && call.args.size() == 1 && call.args[0].value)
        if (auto* smLamTy = ctx_.exprType(*call.args[0].value))
            if (smLamTy->kind == sema::TypeRef::Kind::Function &&
                smLamTy->funcReturn)
                ownSrcGroupings =
                    iGroupingElemTypeRef(smLamTy->funcReturn) != nullptr;

    sema::TypeRef* elemRef = nullptr;
    llvm::Value* src = lowerToLazyEnumerator(*ma->target, elemRef,
                                             ownSrcGroupings);
    if (!src) return nullptr;
    llvm::Type* elemTy = elemLlvmOf(elemRef);

    // fix #7160 (reviewer follow-up): the element type the CONSUMER reads back
    // out of a lazy operator's slot.  Sema types the operator's OWN result as
    // the lazy-enumerable sentinel whose genericArgs[0] is U (stdlib §5's
    // `Select<U>` / `SelectMany<U>`); the terminal drain copies U-sized
    // elements out of that slot, so a slot narrower than U is an
    // out-of-bounds read (the reported #7160 heap-buffer-overflow).
    auto resultElemRef = [&](const ast::Expr& c) -> sema::TypeRef* {
        const sema::TypeRef* rt = ctx_.exprType(c);
        if (!isLazyEnumerableType(rt)) return nullptr;
        if (rt->genericArgs.empty()) return nullptr;
        return rt->genericArgs[0];
    };

    // fix #7214 (§27.6 / stdlib §5, v0.344): the RESULT type of a §5 callback
    // that is HELD IN A LOCAL — `var f := Cat; xs.Zip(ys, f)`.
    //
    // §27.6: "A reference's **formed type** ... is the callee's own signature
    // read as a function type" — a method reference is a function value. The
    // BARE spelling (`Cat`) is the one §27.6 forms as "a reference to a
    // method", and it carries NO Function TypeRef on the EXPRESSION
    // (issue #7182): sema's
    // call-resolution slice leaves it untyped, and fix #4897 (v0.307)
    // synthesized the missing type only inside `checkAssignable`, so it never
    // reached the expression — nor the INFERRED local that binds it, whose
    // `declType` is null for the same reason.
    //
    // So for the local-held spelling `linqSelectorResultType` finds no type at
    // all and the §5 lowering falls back to its `i32` default. The
    // consequence is the #7160 defect in its local-held form: the element
    // slot is sized from the `i32` fallback and the trampoline calls the
    // callback with an `i32` RESULT type, TRUNCATING the returned pointer; the
    // consumer then dereferences the mangled element pointer (measured: ASan
    // SEGV in the generated program, `xs.Zip(ys, f)` with a `string` combiner).
    //
    // The recovery reads the local's INITIALIZER — the reference the local
    // binds — and asks the SAME method-reference recovery the bare spelling
    // uses (`linqSelectorResultType` on the initializer), so the two
    // spellings of one reference resolve to one result type. The local's own
    // declared type is consulted first: an ANNOTATED local
    // (`var f: (string, string) -> string := Cat;`) carries the Function
    // TypeRef already, and the identifier's own `exprType` carries it too.
    //
    // fix #7246 (§27.6 / stdlib §5, v0.344): the local may be an ALIAS of
    // another local — `var f := Cat; var g := f; xs.Zip(ys, g);` — and then
    // the initializer is an IDENTIFIER, which carries no type of its own, so
    // the one-level recovery found nothing and the lowering still fell back
    // to `i32` (measured: the same truncation #7214 removed for the
    // one-level case — an ASan SEGV on the low 32 bits of the element
    // pointer). The recovery therefore FOLLOWS THE CHAIN of local
    // initializers: while the initializer is itself a reference to a local,
    // the walk continues at that local.
    //
    // §27.6: "A reference's **formed type** ... is the callee's own signature
    // read as a function type" — the reference IS a function value, so
    // binding it to a local and then ALIASING that local is an ordinary use
    // of the same value (§12.7's *Function-typed targets* reads the alias
    // `var g := f;` as an ordinary binding), and stdlib §5's
    // `Zip<U,R>(other, combine: (T,U) -> R)` takes a function VALUE, so the
    // aliased spelling is an admitted combiner that owes the same lowering.
    //
    // The walk stops at the first local that carries a Function TypeRef of
    // its own (an ANNOTATED local, `var f: (string, string) -> string := …;`)
    // or whose initializer names a method reference; a local whose
    // initializer is neither contributes no type and the walk stops there.
    //
    // The chain's NULLABILITY does not change the recovered type: the
    // callback's RESULT type is a property of the method the chain names,
    // and a nullable function-typed local along the chain
    // (`var g: ((string, string) -> string)? := f;`) still names that same
    // result type — only the reference's own nullability differs, and the
    // §5 lowering reads the RESULT slot, not the reference's.
    //
    // The walk is CYCLE-GUARDED: a local initialised from itself, or a cycle
    // of locals (`var a := b; var b := a;`), would otherwise loop forever, so
    // a declaration already visited ends the walk. The hop bound is a second,
    // belt-and-braces limit on a pathological chain.
    auto localHeldCallbackResultType = [&](size_t i) -> sema::TypeRef* {
        if (i >= call.args.size() || !call.args[i].value) return nullptr;
        const ast::Expr* a = call.args[i].value.get();
        // The local declarations walked so far — the cycle guard's memory.
        std::vector<const ast::Node*> seen;
        const ast::Expr* cur = a;
        for (unsigned hop = 0; hop < 64; ++hop) {
            auto* ls = dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*cur));
            // Not a local: the expression itself names the reference (the
            // bare spelling) and the direct recovery applies. At the first
            // hop this repeats the attempt the call site already made and
            // found empty; at a later hop it cannot happen, because the walk
            // only advances to an expression that names a local.
            if (!ls) return linqSelectorResultType(ctx_, cur);
            // The local's OWN declared type wins: an ANNOTATED local
            // (`var f: (string, string) -> string := Cat;`) carries the
            // Function TypeRef already, and so does the identifier's own
            // `exprType` (read by `linqSelectorResultType` at the call
            // sites, before this recovery is consulted at all).
            if (ls->declType && ls->declType->kind == sema::TypeRef::Kind::Function &&
                ls->declType->funcReturn)
                return ls->declType->funcReturn;
            if (!ls->decl) return nullptr;
            if (std::find(seen.begin(), seen.end(), ls->decl) != seen.end())
                return nullptr;  // cycle — stop rather than loop
            seen.push_back(ls->decl);
            LocalDeclInitView view = localDeclInitView(ls->decl);
            if (!view.init || view.init == cur) return nullptr;
            // The initializer is the reference the local binds. If it is
            // ITSELF a local reference, follow it to that local; otherwise
            // it is the method reference itself and the one-level recovery
            // applies to it.
            if (!dynamic_cast<sema::LocalSymbol*>(ctx_.exprSymbol(*view.init)))
                return linqSelectorResultType(ctx_, view.init);
            cur = view.init;
        }
        return nullptr;
    };

    // Thread the enumerator pointer through bz_lazy_own_closure(e) iff the
    // operator's closure arg was a fresh +1 closure cell (an inline lambda or
    // a method reference); otherwise return it unchanged.
    //
    // fix #10158 (§28.9 / §28.14 / stdlib §5, v0.361): the BORROWED callback
    // takes a reference of its OWN. stdlib §5 (*Callback retention*): the
    // callback passed to a lazy operator "is retained by the returned query
    // value until enumeration" — the normative instance of §28.14's
    // *Call-bounded × deferred activation* frame-residence rule. So the node
    // holds a reference of its own on the callback, and the callback's
    // SOURCE keeps its own reference and gives it back at its scope end.
    //
    // The two shapes differ in where the node's reference comes from:
    //   * an INLINE producer (a lambda literal, a method reference) MINTS a
    //     fresh +1 cell at the reference site; that reference is TRANSFERRED
    //     into the node, which gives it back at its dispose (#422's
    //     `bz_lazy_own_closure`) — unchanged;
    //   * a BORROWED callback (a bound local / field / parameter) is RETAINED
    //     by the node: the node takes a +1 of its own (`bz_closure_retain`)
    //     and gives that reference back at its dispose (`bz_lazy_own_closure`,
    //     the same flag — the node owns a reference to release), while the
    //     source keeps its own reference and releases it at its scope end
    //     (the escape walk's #10158 relief arms that release).
    //
    // Before this the node took NO reference on a borrowed callback and the
    // source's scope-end release was never armed either, so the 64 B cell
    // leaked once per call (issue #10158's own repro: `ws.Select(f)` over
    // 200 calls → "12800 byte(s) leaked in 200 allocation(s)").
    //
    // THE PREDICATE IS SHARED with the escape walk
    // (`isLazyLinqCallbackArg`): the node's retain and the walker's relief
    // are driven by ONE question, so they cannot drift apart. A call the
    // predicate declines keeps the old behaviour (the node borrows, the
    // source's release stays disarmed): a leak, never an early release.
    auto ownClosureFor = [&](llvm::Value* e, llvm::Value* closure,
                              std::size_t cbIndex) -> llvm::Value* {
        (void)cbIndex;
        if (!e) return e;
        // #9543 lane G (§28.9, v0.361): the node's callback slot holds +1 on
        // EVERY shape. It steals a statement temp's reference or takes one of
        // its own, and gives it back at its dispose (`own_closure`).
        if (closure) (void)forward(followManaged(ManagedValue{}, closure));
        auto* fn = runtime_.declare("bz_lazy_own_closure", ptrTy(), {ptrTy()});
        return builder_.CreateCall(fn, {e}, "linq.owncl");
    };

    // fix #7170 / #7215 (§28.3 *Calls mint* clause 7, *Bare-type-parameter
    // returns* callee-side clause 1, K1.6, stdlib §5, §28.9, v0.361): a
    // `Select` / `Zip` whose callback RESULT is a `string`. The callback's
    // string result is a +1 reference (the closure-call convention: a lambda
    // body normalizes its string return to +1), and at a runtime-managed
    // substitution stdlib §5 attaches no ownership to the produced element —
    // so the lazy node owns it and releases it once at its dispose
    // (bz_lazy_own_results), however much of the sequence is consumed.
    //
    // fix #10138 (§28.3 *Calls mint* clause 7, *Bare-type-parameter returns*
    // callee-side clause 1, K1.6, stdlib §5, §28.9, v0.361): the NULLABLE
    // `string?` spelling of that result is the SAME runtime-managed reference
    // with a null state (§28.9), and the closure-call convention normalizes it
    // exactly as the non-nullable one: a `string?` result's arms are each +1
    // (a borrow arm is retained — #2200 / #5290 make lowerConditional /
    // lowerCaseExpr normalize EVERY arm of a `string?` result to +1, and
    // bz_string_retain is null-safe), so the produced value carries exactly
    // one reference. stdlib §5 attaches no ownership to it at a runtime-managed
    // substitution, so the node owns it and releases it once at its dispose —
    // the SAME pooling the non-nullable result gets. Before this, a `string?`
    // result was left un-owned and every string it minted leaked (§28.9 makes
    // the reclamation the runtime's job).
    //
    // The NULL element needs no special case: bz_lazy_record_result records
    // the value the callback wrote into `cur` only when it is non-null ("a
    // null `string?` result holds no reference"), and the runtime's release
    // walk is over the recorded values.
    auto ownResultsIfString = [&](llvm::Value* e,
                                  const sema::TypeRef* retTy) -> llvm::Value* {
        if (!e || !retTy) return e;
        const sema::TypeRef* r = resolveTypeParamRef(retTy);
        if (!r || r->kind != sema::TypeRef::Kind::Primitive ||
            r->primitive != sema::PrimitiveType::String)
            return e;
        auto* fn = runtime_.declare("bz_lazy_own_results", ptrTy(), {ptrTy()});
        return builder_.CreateCall(fn, {e}, "linq.ownres");
    };

    // Lower a LINQ lambda argument with the expected (T)->ret function type so
    // unannotated lambda params get the right LLVM type.
    auto lowerLinqLambda = [&](const ast::Expr* argExpr,
                               sema::TypeRef* retTypeRef) -> llvm::Value* {
        auto* funcRef = ctx_.makeTypeRef();
        funcRef->kind = sema::TypeRef::Kind::Function;
        funcRef->funcReturn = retTypeRef;
        if (elemRef) {
            sema::TypeRef::FuncParam fp;
            fp.type = elemRef;
            funcRef->funcParams.push_back(std::move(fp));
        }
        const sema::TypeRef* saved = expectedFunctionType_;
        expectedFunctionType_ = funcRef;
        llvm::Value* v = lowerExpr(*argExpr);
        expectedFunctionType_ = saved;
        return v;
    };

    if (m == "Where" && call.args.size() == 1 && call.args[0].value) {
        llvm::Value* closure = lowerLinqLambda(
            call.args[0].value.get(),
            ctx_.primitiveTypeRef(sema::PrimitiveType::Bool));
        if (!closure) return nullptr;
        llvm::Function* tramp = buildLinqTrampoline(0, elemTy, nullptr);
        auto* whereFn = runtime_.declare("bz_lazy_where", ptrTy(), {ptrTy(), ptrTy(), ptrTy()});
        llvm::Value* e = builder_.CreateCall(whereFn, {src, closure, tramp}, "linq.where");
        return ownClosureFor(e, closure, 0);  // #422 / #10158: release on dispose
    }
    if (m == "Select" && call.args.size() == 1 && call.args[0].value) {
        // fix #7160 (§27.6 / stdlib §5, v0.343): the projection's RESULT type
        // — the bare method-reference spelling carries no Function TypeRef, and
        // the `i32` fallback sized the element slot for an `i32` projection
        // (an out-of-bounds read for every wider one).
        sema::TypeRef* retSemaType =
            linqSelectorResultType(ctx_, call.args[0].value.get());
        // fix #7214 (§27.6 / stdlib §5, v0.344): the callback is HELD IN A
        // LOCAL — `var f := Make; xs.Select(f)` — and the local-held spelling
        // carries no Function TypeRef on the argument expression either.
        if (!retSemaType) retSemaType = localHeldCallbackResultType(0);
        llvm::Type* outTy = i32();
        if (retSemaType) {
            if (auto* t = lowerTypeRef(retSemaType)) outTy = t;
        }
        llvm::Value* closure = lowerLinqLambda(call.args[0].value.get(), retSemaType);
        if (!closure) return nullptr;
        llvm::Function* tramp = buildLinqTrampoline(1, elemTy, outTy);
        // The slot must hold BOTH the value the selector WRITES (the width of
        // its result type R) and the value the consumer READS (the width of
        // sema's element type U).  For a lambda or a qualified method
        // reference the two are the same (U is the callback's Function
        // TypeRef's result).  For the BARE method-reference spelling they
        // differ: sema still types the result as the SOURCE element type,
        // because a bare method group carries no Function TypeRef (#4897) —
        // so the slot is sized to the wider of the two, which is both
        // read-safe for the consumer and write-safe for the selector.
        int64_t outEsz = lazyElemSize(outTy, module_->getDataLayout());
        if (sema::TypeRef* uRef = resultElemRef(call)) {
            if (auto* uTy = lowerTypeRef(uRef)) {
                int64_t uEsz = lazyElemSize(uTy, module_->getDataLayout());
                if (uEsz > outEsz) outEsz = uEsz;
            }
        }
        auto* selFn = runtime_.declare("bz_lazy_select", ptrTy(),
                                       {ptrTy(), i64(), ptrTy(), ptrTy()});
        llvm::Value* e = builder_.CreateCall(selFn,
            {src, builder_.getInt64(outEsz), closure, tramp}, "linq.select");
        e = ownResultsIfString(e, retSemaType);  // fix #7170
        return ownClosureFor(e, closure, 0);  // #422 / #10158: release on dispose
    }
    if (m == "Take" && call.args.size() == 1 && call.args[0].value) {
        llvm::Value* nV = lowerExpr(*call.args[0].value);
        if (!nV) return nullptr;
        llvm::Value* n64 = nV->getType()->isIntegerTy(64) ? nV
            : builder_.CreateSExt(nV, i64(), "tk.n");
        auto* takeFn = runtime_.declare("bz_lazy_take", ptrTy(), {ptrTy(), i64()});
        return builder_.CreateCall(takeFn, {src, n64}, "linq.take");
    }
    if (m == "Skip" && call.args.size() == 1 && call.args[0].value) {
        llvm::Value* nV = lowerExpr(*call.args[0].value);
        if (!nV) return nullptr;
        llvm::Value* n64 = nV->getType()->isIntegerTy(64) ? nV
            : builder_.CreateSExt(nV, i64(), "sk.n");
        auto* skipFn = runtime_.declare("bz_lazy_skip", ptrTy(), {ptrTy(), i64()});
        return builder_.CreateCall(skipFn, {src, n64}, "linq.skip");
    }
    if (m == "Distinct" && call.args.empty()) {
        // issue D6 / §9.1 / §9.2: a record element sequence dedups by its
        // synthesized structural equality (mirroring Set<record>), not an ICmp
        // on the aggregate. recordTypeOfRef is non-null only for an
        // hashable record element type.
        const sema::TypeSymbol* elemRec = hashKeyRecordOfRef(elemRef);
        llvm::Function* eqTramp = buildLinqTrampoline(3, elemTy, nullptr, elemRec,
                                                      elemRef);  // #2773
        auto* distFn = runtime_.declare("bz_lazy_distinct", ptrTy(), {ptrTy(), ptrTy()});
        return builder_.CreateCall(distFn, {src, eqTramp}, "linq.distinct");
    }
    // fix #8384 (stdlib §5 Ordering / §2.8, spec §14.2, v0.357): the comparator
    // an ordered sequence ranks ONE sort key by — `i32 cmp(ptr a, ptr b)`, `a` and
    // `b` pointing at two KEY SLOTS (each holds one key value at its own lowered
    // type), negative / zero / positive: the result convention stdlib §2.8
    // gives the `IComparable<T>` comparison.
    //
    // WHAT THE DOCUMENTS REQUIRE. stdlib §5 (v0.357) declares
    //     public method OrderBy<TKey>(key: (T) -> TKey): IOrderedEnumerable<T>
    //         where TKey: IComparable<TKey>;
    // and the same bound on `OrderByDescending`, `ThenBy` and `ThenByDescending`,
    // so the ordering is the KEY TYPE's own `IComparable<TKey>.CompareTo`, for
    // every key type that has one. Before this builder existed the four operators
    // lowered the key function as if it returned `int` whatever it returned, and
    // called it through an `i32` signature: only an `int` key was ranked. A
    // `string` key was ranked by the low half of its pointer and a `double` key by
    // whatever the integer return register held (both: the input order, silently),
    // a `long` / `DateTime` key by its low 32 bits, and a `decimal` key — a struct
    // return read as an `i32` — crashed.
    //
    // The dispatch is on the key's SEMA type, resolved through the active
    // monomorphization (`resolveTypeParamRef`) so a key of type `T` ranks by the
    // type `T` is bound to at this instantiation (spec §14.2 *Interface
    // conformance* rule 6):
    //   * a numeric primitive or `char` — its numeric order, SIGNED or UNSIGNED as
    //     the type is (an unsigned key compared signed ranks its upper half first),
    //     floating-point by the ordered `<` / `>` pair (a NaN ranks equal to
    //     everything, exactly as the primitive box's `CompareTo` does);
    //   * `decimal` — `bz_decimal_cmp`, the runtime relation `decimal`'s `=` and
    //     `<` lower to (`Decimal.CompareTo`, stdlib §9.3);
    //   * `string` — `bz_str_compare_cp`, the ordinal relation `string.CompareTo`
    //     is (stdlib §9.6), the same one `Array<string>.Sort()` calls;
    //   * `Guid` / `DateTime` / `TimeSpan` / `DateOnly` / `TimeOnly` — the shared
    //     value comparator the sorted collections use (`buildSortedKeyComparator`:
    //     `Guid` by its 16 canonical bytes, `DateTime` by ticks with the Kind bits
    //     masked off);
    //   * a class or interface — its `CompareTo`, through the vtable / itable
    //     (`buildObjectCompareToThunk`);
    //   * a record — its `CompareTo` (`buildRecordCompareToThunk`, or the
    //     monomorphized one for a generic record);
    //   * an enum that declares `CompareTo` — that member (spec §10.5: "An enum has
    //     no intrinsic ordering", so one that declares none is not orderable).
    //
    // Null for a key type with no `IComparable<TKey>` ordering this lowering can
    // reach: `bool` (the one primitive that declares none), a NULLABLE key (spec
    // §14.2: a type bound implies a non-null type argument), a function, a choice,
    // and a class / record / enum with no single-parameter `CompareTo`. The caller
    // rejects the call with a spec-cited diagnostic rather than rank by something
    // that is not the key's order.
    auto buildOrderKeyComparator =
        [&](const sema::TypeRef* keyTy) -> llvm::Function* {
        const sema::TypeRef* kt = keyTy ? resolveTypeParamRef(keyTy) : nullptr;
        if (!kt || kt->nullable) return nullptr;

        // A key type that is STILL a bare type parameter after resolution: a
        // DEAD generic body. Every generic body is also emitted with its type
        // parameters erased to a placeholder (#490) — the unspecialized
        // template (no substitution active), and an instantiation made FROM
        // such a template (`ByKey<T, T>(…)` inside `Outer<T>`'s template binds
        // `K` to the still-bare `T`). Only a monomorphization whose parameters
        // are all bound to concrete types is ever called, and that body is
        // lowered again with the key type concrete, taking a real arm below.
        // A dead body has no type to rank by and needs none — it only has to
        // be well-formed IR — so the comparator is a stub.
        if (isBareTypeParamRef(kt)) {
            const char* name = "bz$orderkey$unbound";
            if (llvm::Function* existing = module_->getFunction(name))
                return existing;
            auto* fnTy =
                llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
            auto* fn = llvm::Function::Create(
                fnTy, llvm::Function::InternalLinkage, name, module_.get());
            llvm::IRBuilder<> b(
                llvm::BasicBlock::Create(llvm_, "entry", fn));
            b.CreateRet(b.getInt32(0));
            return fn;
        }

        if (kt->kind == sema::TypeRef::Kind::Primitive) {
            using P = sema::PrimitiveType;
            enum class Rank { Signed, Unsigned, Floating, String, Decimal };
            Rank rank = Rank::Signed;
            const char* tag = nullptr;
            switch (kt->primitive) {
                case P::SByte:   rank = Rank::Signed;   tag = "sbyte";   break;
                case P::Short:   rank = Rank::Signed;   tag = "short";   break;
                case P::Int:     rank = Rank::Signed;   tag = "int";     break;
                case P::Long:    rank = Rank::Signed;   tag = "long";    break;
                case P::Byte:    rank = Rank::Unsigned; tag = "byte";    break;
                case P::UShort:  rank = Rank::Unsigned; tag = "ushort";  break;
                case P::UInt:    rank = Rank::Unsigned; tag = "uint";    break;
                case P::ULong:   rank = Rank::Unsigned; tag = "ulong";   break;
                case P::Char:    rank = Rank::Unsigned; tag = "char";    break;
                case P::Float:   rank = Rank::Floating; tag = "float";   break;
                case P::Double:  rank = Rank::Floating; tag = "double";  break;
                case P::Decimal: rank = Rank::Decimal;  tag = "decimal"; break;
                case P::String:  rank = Rank::String;   tag = "string";  break;
                default: return nullptr;  // bool, Object: no IComparable<Self>
            }
            llvm::Type* kllvm = lowerTypeRef(kt);
            if (!kllvm) return nullptr;
            if (rank == Rank::String && !kllvm->isPointerTy()) return nullptr;
            if ((rank == Rank::Signed || rank == Rank::Unsigned) &&
                !kllvm->isIntegerTy())
                return nullptr;
            if (rank == Rank::Floating && !kllvm->isFloatingPointTy()) return nullptr;

            std::string name = std::string("bz$orderkey$") + tag;
            if (llvm::Function* existing = module_->getFunction(name)) return existing;
            auto* fnTy = llvm::FunctionType::get(i32(), {ptrTy(), ptrTy()}, false);
            auto* fn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                              name, module_.get());
            auto* bb = llvm::BasicBlock::Create(llvm_, "entry", fn);
            // A LOCAL IRBuilder, not `builder_`: this thunk is emitted in the
            // middle of another function's lowering (the hazard
            // `buildObjectCompareToThunk` records).
            llvm::IRBuilder<> kb(bb);
            llvm::Value* aSlot = fn->getArg(0);
            llvm::Value* bSlot = fn->getArg(1);
            if (rank == Rank::String) {
                auto* cmpCp = runtime_.declare("bz_str_compare_cp", i32(),
                                               {ptrTy(), ptrTy(), i32()});
                kb.CreateRet(kb.CreateCall(
                    cmpCp, {kb.CreateLoad(ptrTy(), aSlot, "ka"),
                            kb.CreateLoad(ptrTy(), bSlot, "kb"), kb.getInt32(0)}));
                return fn;
            }
            if (rank == Rank::Decimal) {
                // The slot bytes ARE the decimal (the key function wrote it
                // there), which is `bz_decimal_cmp`'s by-pointer ABI.
                auto* decCmp = runtime_.declare("bz_decimal_cmp", i32(), {ptrTy(), ptrTy()});
                kb.CreateRet(kb.CreateCall(decCmp, {aSlot, bSlot}));
                return fn;
            }
            llvm::Value* av = kb.CreateLoad(kllvm, aSlot, "ka");
            llvm::Value* bv = kb.CreateLoad(kllvm, bSlot, "kb");
            llvm::Value* gt = nullptr;
            llvm::Value* lt = nullptr;
            if (rank == Rank::Floating) {
                gt = kb.CreateFCmpOGT(av, bv, "gt");
                lt = kb.CreateFCmpOLT(av, bv, "lt");
            } else if (rank == Rank::Unsigned) {
                gt = kb.CreateICmpUGT(av, bv, "gt");
                lt = kb.CreateICmpULT(av, bv, "lt");
            } else {
                gt = kb.CreateICmpSGT(av, bv, "gt");
                lt = kb.CreateICmpSLT(av, bv, "lt");
            }
            kb.CreateRet(kb.CreateSub(kb.CreateZExt(gt, i32()),
                                      kb.CreateZExt(lt, i32())));
            return fn;
        }

        if (kt->kind != sema::TypeRef::Kind::Named) return nullptr;

        // The built-in value records (stdlib §2.5 / §2.6): one authority with the
        // sorted collections and `Array<T>.Sort()`.
        if (sema::isStdlibGuidType(kt)) return buildSortedKeyComparator(kt);
        {
            std::string_view head = builtinTypeName(kt);
            if (head == "DateTime" || head == "TimeSpan" || head == "DateOnly" ||
                head == "TimeOnly")
                return buildSortedKeyComparator(kt);
        }

        if (!kt->declaration) return nullptr;
        switch (kt->declaration->kind) {
            case ast::TypeDeclKind::Class:
            case ast::TypeDeclKind::Interface:
                return buildObjectCompareToThunk(kt);
            case ast::TypeDeclKind::Record:
                if (llvm::Function* f = buildRecordCompareToThunk(kt)) return f;
                return buildGenericRecordCompareToThunk(kt);
            case ast::TypeDeclKind::Enum:
                // spec §10.5 (v0.357): an enum is ordered only by a `CompareTo` it
                // declares. Its members are dispatched statically and take the
                // enum VALUE as `this` (its underlying integer), so the thunk
                // loads both operands from their slots and calls the compiled
                // body directly.
                //
                // fix #8652 (v0.360): the thunk is now built by the SHARED
                // `buildEnumCompareToThunk` — the same builder the
                // `Array<T>.Sort()` / `Array<T>.Sorted()` element path uses —
                // so the LINQ key path and the array path cannot drift (one
                // spelling of one decision). The body it builds is the body
                // this inline copy built.
                return buildEnumCompareToThunk(kt);
            default:
                return nullptr;  // a choice: no CompareTo dispatch yet (#8462)
        }
    };

    // fix #8384 (stdlib §5 Ordering, spec §28.9, v0.357): the release of ONE sort
    // key — `void drop(ptr slot)` — or null when the key carries no reference the
    // sort owns. A function value whose DECLARED result type is `string` hands
    // its result over at +1 (§28.9: a string is runtime-managed; a lambda body
    // and a method both mint it, and the caller of the function value releases
    // it), and the caller here is the sort: it evaluates each key once into a
    // key slot, ranks by the slots, and then releases every slot through this
    // function. No other orderable key type is reference-counted (a class key
    // is a borrow of the element's own reference; the value types own nothing).
    //
    // The test is on the callback's result type AS DECLARED — deliberately NOT
    // resolved through the active monomorphization. A result typed by a type
    // parameter that is bound to `string` here is not minted consistently: a
    // lambda whose body is typed `T` (`lambda(x) => x` inside a generic body)
    // returns a +0 borrow, while a `(T) -> K` parameter may hold a concretely
    // typed lambda that minted. A generic body does not release such a result
    // on an ordinary call either, so the sort does not: releasing a borrow
    // frees the element's own string (the over-release this guards against),
    // while not releasing a minted one keeps what an ordinary call keeps.
    auto buildOrderKeyDrop = [&](const sema::TypeRef* kt) -> llvm::Function* {
        if (!kt || kt->nullable || kt->kind != sema::TypeRef::Kind::Primitive ||
            kt->primitive != sema::PrimitiveType::String)
            return nullptr;
        const char* name = "bz$orderkey$drop$string";
        if (llvm::Function* existing = module_->getFunction(name)) return existing;
        auto* fnTy = llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_),
                                             {ptrTy()}, false);
        auto* fn = llvm::Function::Create(fnTy, llvm::Function::InternalLinkage,
                                          name, module_.get());
        auto* bb = llvm::BasicBlock::Create(llvm_, "entry", fn);
        llvm::IRBuilder<> db(bb);
        auto* rel = runtime_.declare("bz_string_release", llvm::Type::getVoidTy(llvm_),
                                     {ptrTy()});
        db.CreateCall(rel, {db.CreateLoad(ptrTy(), fn->getArg(0), "key")});
        db.CreateRetVoid();
        return fn;
    };

    // narrow #7213 (stdlib §5 Ordering, spec §27.5 / §28.9, v0.357; the
    // underlying defect is #8553): does the key LAMBDA LITERAL `arg` capture a
    // local of the enclosing function whose capture cell the lambda's env
    // destructor releases — a non-null `string` local or a function-typed
    // local? For such a key the sort declines the key drop above.
    //
    // WHY. The key itself is not the problem: a lambda mints its `string`
    // result (+1) whatever its body reads, a captured local included, so one
    // release per key is balanced. The problem is the CAPTURE. The first lambda
    // that captures a `string` (or closure) local takes over the local's own
    // reference: the local's scope-end release is suppressed and the env
    // destructor releases the cell's content instead. A lambda literal passed
    // to a lazy stdlib §5 operator is owned by the lazy node, so that destructor
    // runs when the query is disposed — INSIDE the local's scope — and every later
    // read of the local reads a freed string. That is #8553, and it is not
    // specific to ordering: `a.Where(lambda(x) => cap.Length > 0)` followed by
    // a read of `cap` crashes the same way, before and after #8384.
    //
    // Before #8384 one shape did NOT crash: a key that IS the captured string
    // (`OrderBy(lambda(x) => cap)`, or a key reached through a captured
    // closure). The sort leaked every key (#7213), and the leaked reference
    // per key kept the string alive past the env destructor's release.
    // Releasing the keys removes that accident and turns a leak into a
    // use-after-free in the declaring scope, which is the wrong direction to
    // move in. So until #8553 gives the capture cell a shared owner, a key
    // lambda that captures such a local keeps the pre-#8384 accounting exactly:
    // its keys are not released. Every other key function — one that captures
    // nothing, a parameter (retained at capture), a value-typed local, an
    // object, or a held function value the lazy node does not own — is
    // released once per key as §28.9 requires.
    //
    // The predicate mirrors `lowerLambda`'s own classification of a captured
    // local (a `LocalSymbol` whose declaration is a local of this function,
    // with the declared type the env destructor keys its content release on),
    // so the guard and the release it guards against cannot disagree. REMOVE
    // this when #8553 is fixed.
    auto orderKeyLambdaCapturesEnvReleasedLocal = [&](const ast::Expr* arg) -> bool {
        auto* lam = dynamic_cast<const ast::LambdaExpr*>(arg);
        if (!lam) return false;
        std::unordered_set<const sema::Symbol*> captured;
        collectCapturedSyms(*lam, captured);
        for (const sema::Symbol* s : captured) {
            auto* loc = dynamic_cast<const sema::LocalSymbol*>(s);
            if (!loc || !loc->decl || !locals_.count(loc->decl)) continue;
            const sema::TypeRef* t = loc->declType;
            if (isStringTypeRefNonNull(t) ||
                (t && t->kind == sema::TypeRef::Kind::Function))
                return true;
        }
        return false;
    };

    // fix #8384 (stdlib §5 Ordering / §4.4 *Sorting contract*, v0.357): ONE
    // sort key of `OrderBy` / `OrderByDescending` / `ThenBy` /
    // `ThenByDescending`, lowered at the key's OWN type.
    //
    // stdlib §5 declares all four as `<TKey>(key: (T) -> TKey) … where TKey:
    // IComparable<TKey>`. The key function was lowered as `(T) -> int` whatever
    // it returned, and called through an `i32` signature, so only an `int` key
    // was ranked (see `buildOrderKeyComparator` for what each other key type
    // did instead — input order for `string` / `double`, a crash for
    // `decimal`). The key now travels as the SELECTOR shape `Select` uses: the
    // trampoline writes the key's own bytes into a key slot of the key's own
    // size, and the runtime ranks two slots by the key type's `CompareTo`
    // (`buildOrderKeyComparator`) and releases what a slot holds
    // (`buildOrderKeyDrop`, a `string` key).
    //
    // The key TYPE is recovered exactly as `Select` recovers its result type:
    // the callback's Function TypeRef, then the method reference / local-held
    // spelling (#7160 / #7214).
    //
    // A key type with no ordering is REJECTED here, citing the bound. Sema
    // does not check a built-in generic's `where` clause, so this is the one
    // place the violation is visible, and ranking such a key by something
    // other than its `CompareTo` is the defect this fix removes.
    struct OrderKey {
        llvm::Value* closure = nullptr;
        llvm::Function* keysel = nullptr;
        int64_t ksz = 0;
        llvm::Function* cmp = nullptr;
        llvm::Value* drop = nullptr;
    };
    // Result: Ok (the key is lowered), Rejected (the diagnostic above was
    // reported: the arm yields poison, as the `ToDictionary` arm does, so the
    // one message is the only one), NotLowered (the callback itself could not
    // be lowered: decline the call as before).
    enum class OrderKeyResult { Ok, Rejected, NotLowered };
    auto lowerOrderKey = [&](OrderKey& out) -> OrderKeyResult {
        const ast::Expr* arg = call.args[0].value.get();
        sema::TypeRef* keyRef = linqSelectorResultType(ctx_, arg);
        if (!keyRef) keyRef = localHeldCallbackResultType(0);
        llvm::Function* cmp = keyRef ? buildOrderKeyComparator(keyRef) : nullptr;
        llvm::Type* keyTy = cmp ? lowerTypeRef(keyRef) : nullptr;
        if (!cmp || !keyTy) {
            // Three different facts, three different messages: a diagnostic
            // that says "this key is not comparable" about a key that IS —
            // only not lowered yet — would send its reader to fix the wrong
            // thing.
            const sema::TypeRef* kt = keyRef ? resolveTypeParamRef(keyRef) : nullptr;
            const sema::TypeSymbol* keyDecl =
                (kt && !kt->nullable && kt->kind == sema::TypeRef::Kind::Named)
                    ? kt->declaration : nullptr;
            sema::MethodSymbol* ownCmp =
                keyDecl ? witnesses_->findMethodByName(keyDecl, "CompareTo") : nullptr;
            const std::string op = "`." + std::string(m) + "` (stdlib \xC2\xA7""5)";
            if (!keyRef) {
                // No key type recovered from the key function at all.
                ctx_.diagnostics().report(
                    Severity::Error, call.span.begin,
                    op + " ranks its sequence by the key type's "
                    "`IComparable<TKey>` order, and the key type of this key "
                    "function could not be determined here. Write the key as "
                    "a lambda with an annotated result type, `lambda(x: T): "
                    "TKey => \xE2\x80\xA6`.");
            } else if (ownCmp && ownCmp->params.size() == 1) {
                // The key type declares a `CompareTo` no comparator above can
                // dispatch: a choice (spec \xC2\xA7""14.2 *Interface conformance*
                // rule 7 admits it; tracked as #8462). Declined, not denied.
                ctx_.diagnostics().report(
                    Severity::Error, call.span.begin,
                    op + " over a key of type `" + std::string(keyDecl->name) +
                    "` is not supported yet (issue #8462): `" +
                    std::string(keyDecl->name) + "` declares `CompareTo`, but "
                    "this compiler cannot yet call it to order a sequence by a "
                    "key of this kind. Order by a key of a supported type "
                    "derived from the value instead: a numeric primitive, "
                    "`char`, `decimal`, `string`, `DateTime`, `TimeSpan`, "
                    "`DateOnly`, `TimeOnly`, `Guid`, or a class, record, "
                    "interface or enum that implements `IComparable<Self>`.");
            } else {
                ctx_.diagnostics().report(
                    Severity::Error, call.span.begin,
                    op + " requires its key "
                    "type to implement `IComparable<TKey>` (`where TKey: "
                    "IComparable<TKey>`); the key this function returns does not, "
                    "so the sequence has no order to be put in. A numeric "
                    "primitive, `char`, `decimal`, `string`, `DateTime`, "
                    "`TimeSpan`, `DateOnly`, `TimeOnly`, `Guid`, and a class, "
                    "record, interface or enum that implements "
                    "`IComparable<Self>` are orderable; `bool`, a nullable type "
                    "(spec \xC2\xA7""14.2: a type bound implies a non-null type "
                    "argument) and a type that declares no `CompareTo` are not. "
                    "Return an orderable key (for example `int(flag)` for a "
                    "`bool`, or `value ?? fallback` for a nullable).");
            }
            return OrderKeyResult::Rejected;
        }
        // Classified BEFORE the lambda is lowered: lowering it boxes the
        // captured locals, and the question is about the locals as declared.
        const bool keepKeys = orderKeyLambdaCapturesEnvReleasedLocal(arg);
        out.closure = lowerLinqLambda(arg, keyRef);
        if (!out.closure) return OrderKeyResult::NotLowered;
        out.keysel = buildLinqTrampoline(1, elemTy, keyTy);
        out.ksz = lazyElemSize(keyTy, module_->getDataLayout());
        out.cmp = cmp;
        // narrow #7213 / #8553: see orderKeyLambdaCapturesEnvReleasedLocal.
        if (llvm::Function* dropFn = keepKeys ? nullptr : buildOrderKeyDrop(keyRef))
            out.drop = dropFn;
        else
            out.drop = llvm::ConstantPointerNull::get(ptrTy());
        return OrderKeyResult::Ok;
    };
    if ((m == "OrderBy" || m == "OrderByDescending") &&
        call.args.size() == 1 && call.args[0].value) {
        int32_t desc = (m == "OrderByDescending") ? 1 : 0;
        OrderKey k;
        switch (lowerOrderKey(k)) {
        case OrderKeyResult::Ok: break;
        case OrderKeyResult::Rejected: return llvm::PoisonValue::get(ptrTy());
        case OrderKeyResult::NotLowered: return nullptr;
        }
        auto* obFn = runtime_.declare("bz_lazy_orderby_key", ptrTy(),
                                      {ptrTy(), ptrTy(), ptrTy(), i64(), ptrTy(),
                                       ptrTy(), i32()});
        llvm::Value* e = builder_.CreateCall(obFn,
            {src, k.closure, k.keysel, builder_.getInt64(k.ksz), k.cmp, k.drop,
             builder_.getInt32(desc)}, "linq.orderby");
        return ownClosureFor(e, k.closure, 0);  // #422 / #10158: release on dispose
    }
    // stdlib §5 Combination: Concat(other) — yield all of self, then all of
    // `other`. Lower `other` (an Array<T> or lazy IEnumerable<T>) to its own lazy
    // enumerator and hand both to the runtime.
    if (m == "Concat" && call.args.size() == 1 && call.args[0].value) {
        sema::TypeRef* otherElem = nullptr;
        llvm::Value* down = lowerToLazyEnumerator(*call.args[0].value, otherElem);
        if (!down) return nullptr;
        auto* concatFn = runtime_.declare("bz_lazy_concat", ptrTy(), {ptrTy(), ptrTy()});
        return builder_.CreateCall(concatFn, {src, down}, "linq.concat");
    }
    // stdlib §5 Slicing: TakeWhile/SkipWhile(predicate) — gate by a `(T)->bool`
    // predicate (reusing the kind-0 predicate trampoline).
    if ((m == "TakeWhile" || m == "SkipWhile") &&
        call.args.size() == 1 && call.args[0].value) {
        llvm::Value* closure = lowerLinqLambda(
            call.args[0].value.get(),
            ctx_.primitiveTypeRef(sema::PrimitiveType::Bool));
        if (!closure) return nullptr;
        llvm::Function* tramp = buildLinqTrampoline(0, elemTy, nullptr);
        const char* rt = (m == "TakeWhile") ? "bz_lazy_takewhile"
                                            : "bz_lazy_skipwhile";
        auto* fn = runtime_.declare(rt, ptrTy(), {ptrTy(), ptrTy(), ptrTy()});
        llvm::Value* e = builder_.CreateCall(fn, {src, closure, tramp},
                                   m == "TakeWhile" ? "linq.takewhile"
                                                    : "linq.skipwhile");
        return ownClosureFor(e, closure, 0);  // #422 / #10158: release on dispose
    }
    // stdlib §5 Projection: SelectMany(selector: (T)->IEnumerable<U>) — flatten.
    // The selector returns an inner collection; the trampoline wraps it as a lazy
    // enumerator. The inner element size U comes from the selector's return type
    // (a collection/lazy carrying U at genericArgs[0]).
    if (m == "SelectMany" && call.args.size() == 1 && call.args[0].value) {
        // fix #7160 (§27.6 / stdlib §5, v0.343): the selector's result type
        // (IEnumerable<U> / Array<U>) — the inner element size is sized from
        // it, so the bare method-reference spelling needs the same recovery
        // `Select` does.
        //
        // NOTE: this slot is NOT sized by the `Select` rule (the wider of the
        // consumer's element width and the producer's write width).  The
        // runtime's SELECTMANY arm copies the inner element into the slot
        // with the slot's own width (`memcpy(e->cur, p, e->esz)`), so the
        // slot width is simultaneously the COPY width — widening it to the
        // consumer's width would over-read the inner array instead of the
        // slot.  The two constraints agree once sema types the result as the
        // INNER element type (the bare method-reference spelling still types
        // it as the source element type), so the residual is a sema gap, not
        // a slot-sizing gap.
        sema::TypeRef* retSemaType =
            linqSelectorResultType(ctx_, call.args[0].value.get());
        // fix #7214 (§27.6 / stdlib §5, v0.344): the callback is HELD IN A
        // LOCAL — `var f := Make; xs.Select(f)` — and the local-held spelling
        // carries no Function TypeRef on the argument expression either.
        if (!retSemaType) retSemaType = localHeldCallbackResultType(0);
        llvm::Type* innerElemTy = i32();
        if (retSemaType) {
            if (!retSemaType->genericArgs.empty() && retSemaType->genericArgs[0])
                if (auto* t = lowerTypeRef(retSemaType->genericArgs[0]))
                    innerElemTy = t;
        }
        llvm::Value* closure = lowerLinqLambda(call.args[0].value.get(), retSemaType);
        if (!closure) return nullptr;
        int64_t innerEsz = lazyElemSize(innerElemTy, module_->getDataLayout());
        // #758: when the selector returns a lazy LINQ chain (not a concrete
        // collection), its result is already a `bz_lazy_t*` enumerator — the
        // trampoline returns it directly instead of wrapping it as an array.
        bool innerIsLazy = isLazyEnumerableType(retSemaType);
        // issue #775 / §16.3: the selector returns a `Range<T>` value (a 32-byte
        // struct, not a collection pointer) — the trampoline must call it via the
        // struct-return ABI and wrap it via bz_lazy_from_range. Recognized by
        // name (its TypeSymbol carries the builtin Range class decl).
        bool rangeInner = retSemaType &&
                          retSemaType->kind == sema::TypeRef::Kind::Named &&
                          retSemaType->declaration &&
                          retSemaType->declaration->isBuiltinRangeSym();
        // §16.3 (v0.183, #1586): T = char for the selector's Range<T> result.
        bool rangeInnerIsChar = rangeInner && !retSemaType->genericArgs.empty() &&
            retSemaType->genericArgs[0] &&
            retSemaType->genericArgs[0]->kind == sema::TypeRef::Kind::Primitive &&
            retSemaType->genericArgs[0]->primitive == sema::PrimitiveType::Char;
        // stdlib §5 (#755, finding [20]): the selector returns an
        // `IGrouping<TKey, U>` (`GroupBy(k).SelectMany(lambda(g) => g)`). Two
        // corrections: the inner ELEMENT type is genericArgs[1], not [0] (the
        // block above read TKey), and the returned pointer is a bz_grouping_t*,
        // not a bz_array_t* — read the grouping's element array in the
        // trampoline. Without the second the grouping struct was wrapped AS an
        // array header whose count field lands on `key_esz`, so every group
        // yielded key_esz elements regardless of its size (4 per group for an
        // int key — the reported symptom).
        const sema::TypeRef* grpInnerElem = iGroupingElemTypeRef(retSemaType);
        bool groupingInner = grpInnerElem != nullptr;
        if (groupingInner) {
            if (auto* t = lowerTypeRef(grpInnerElem)) innerElemTy = t;
            innerEsz = lazyElemSize(innerElemTy, module_->getDataLayout());
        }
        // stdlib §9.6 / issue #10735: the selector returns a `string` — which
        // IS an `IEnumerable<char>` (stdlib §9.6: `public class String:
        // IEnumerable<char>`) but whose header is { data, len, width }, NOT an
        // array header. The trampoline must materialize the string's CODE
        // POINTS (one i32 each — §4.5: a `char` is a 32-bit Unicode scalar
        // value; §4.6's per-string width — 1, 2 or 4 bytes per code point — is
        // the STRING's own packing and is NOT the element width) instead of
        // wrapping the string as an array.
        //
        // The inner element type is therefore `char` (i32, 4 bytes) — NOT the
        // `i32` PLACEHOLDER the genericArgs[0] read above leaves behind for a
        // `string` (which carries no generic argument).
        bool stringInner = retSemaType &&
                           retSemaType->kind == sema::TypeRef::Kind::Primitive &&
                           retSemaType->primitive == sema::PrimitiveType::String;
        if (stringInner) {
            innerElemTy = i32();  // `char` lowers to i32 (lowerPrimitive).
            innerEsz = lazyElemSize(innerElemTy, module_->getDataLayout());
        }
        llvm::Function* tramp = buildSelectManyTrampoline(
            elemTy, innerEsz, innerIsLazy, rangeInner, rangeInnerIsChar,
            groupingInner, stringInner);
        auto* smFn = runtime_.declare("bz_lazy_selectmany", ptrTy(),
                                      {ptrTy(), i64(), ptrTy(), ptrTy()});
        llvm::Value* e = builder_.CreateCall(smFn,
            {src, builder_.getInt64(innerEsz), closure, tramp}, "linq.selectmany");
        return ownClosureFor(e, closure, 0);  // #422 / #10158: release on dispose
    }
    // stdlib §5 Combination: Zip<U,R>(other, combine: (T,U)->R) — pair positionally.
    if (m == "Zip" && call.args.size() == 2 &&
        call.args[0].value && call.args[1].value) {
        // Lower `other` (the second source) to its own lazy enumerator; capture
        // its element type for the combine's 2nd parameter.
        sema::TypeRef* otherElem = nullptr;
        llvm::Value* down = lowerToLazyEnumerator(*call.args[0].value, otherElem);
        if (!down) return nullptr;
        llvm::Type* bTy = elemLlvmOf(otherElem);
        // The combine lambda `(T, U) -> R`. Lower it with the expected function
        // type so unannotated params get the right element LLVM types.
        // fix #7160 (§27.6 / stdlib §5, v0.343): the combiner's RESULT type —
        // the same recovery `Select` does (the Zip output slot is sized from
        // it).
        sema::TypeRef* retSemaType =
            linqSelectorResultType(ctx_, call.args[1].value.get());
        // fix #7214 (§27.6 / stdlib §5, v0.344): the combiner is HELD IN A
        // LOCAL — `var f := Cat; xs.Zip(ys, f)` — and the local-held spelling
        // carries no Function TypeRef on the argument expression either.
        if (!retSemaType) retSemaType = localHeldCallbackResultType(1);
        llvm::Type* outTy = i32();
        if (retSemaType) {
            if (auto* t = lowerTypeRef(retSemaType)) outTy = t;
        }
        auto* combRef = ctx_.makeTypeRef();
        combRef->kind = sema::TypeRef::Kind::Function;
        combRef->funcReturn = retSemaType;
        if (elemRef) { sema::TypeRef::FuncParam fp; fp.type = elemRef;
                       combRef->funcParams.push_back(std::move(fp)); }
        if (otherElem) { sema::TypeRef::FuncParam fp; fp.type = otherElem;
                         combRef->funcParams.push_back(std::move(fp)); }
        const sema::TypeRef* savedExp = expectedFunctionType_;
        expectedFunctionType_ = combRef;
        llvm::Value* closure = lowerExpr(*call.args[1].value);
        expectedFunctionType_ = savedExp;
        if (!closure) return nullptr;
        llvm::Function* tramp = buildZipTrampoline(elemTy, bTy, outTy);
        // The same slot-width rule as `Select`: the slot must hold both the
        // value the combiner WRITES (its result type R) and the value the
        // consumer READS (sema's element type U).  For a bare method-reference
        // combiner the two differ (sema still types the result as the source
        // element type), so the slot is sized to the wider of the two.
        int64_t outEsz = lazyElemSize(outTy, module_->getDataLayout());
        if (sema::TypeRef* uRef = resultElemRef(call)) {
            if (auto* uTy = lowerTypeRef(uRef)) {
                int64_t uEsz = lazyElemSize(uTy, module_->getDataLayout());
                if (uEsz > outEsz) outEsz = uEsz;
            }
        }
        auto* zipFn = runtime_.declare("bz_lazy_zip", ptrTy(),
                                       {ptrTy(), ptrTy(), i64(), ptrTy(), ptrTy()});
        llvm::Value* e = builder_.CreateCall(zipFn,
            {src, down, builder_.getInt64(outEsz), closure, tramp}, "linq.zip");
        e = ownResultsIfString(e, retSemaType);  // fix #7215
        return ownClosureFor(e, closure, 1);  // #422 / #10158: combine is args[1]
    }
    // stdlib §5 Set-like lazy: Union/Intersect/Except(other: IEnumerable<T>).
    // Each builds a membership dict from `other` at construction, then yields
    // unique elements (Union: self∪other; Intersect: self∩other; Except: self∖other).
    // Element dedup uses the generic-dict hash/equality trampolines (same as
    // Distinct, but also needs a hash function for the O(1) dict path).
    if ((m == "Union" || m == "Intersect" || m == "Except") &&
        call.args.size() == 1 && call.args[0].value) {
        sema::TypeRef* otherElem = nullptr;
        llvm::Value* down = lowerToLazyEnumerator(*call.args[0].value, otherElem);
        if (!down) return nullptr;
        // Build element hash + equality trampolines for the membership dict.
        const sema::TypeSymbol* elemRec = hashKeyRecordOfRef(elemRef);
        llvm::Function* hashTramp = buildLinqHashTrampoline(elemTy, elemRef, elemRec);
        llvm::Function* eqTramp   = buildLinqTrampoline(3, elemTy, nullptr, elemRec,
                                                        elemRef);  // #2773
        const char* rtFn = (m == "Union")     ? "bz_lazy_union"
                         : (m == "Intersect") ? "bz_lazy_intersect"
                                              : "bz_lazy_except";
        auto* fn = runtime_.declare(rtFn, ptrTy(), {ptrTy(), ptrTy(), ptrTy(), ptrTy()});
        return builder_.CreateCall(fn, {src, down, hashTramp, eqTramp},
                                   "linq." + std::string(m == "Union" ? "union"
                                                        : m == "Intersect" ? "intersect"
                                                                           : "except"));
    }
    // stdlib §5 Ordering: ThenBy / ThenByDescending(key: (T)->TKey) — one more
    // sort key. The receiver is an IOrderedEnumerable<T> (lazy sentinel
    // carrying T at [0]). The earlier keys are already in the upstream ordered
    // node; the runtime appends this one to them (bz_lazy_thenby_key copies
    // the upstream's key levels), so a chain of any length ranks by every key
    // (#8384).
    if ((m == "ThenBy" || m == "ThenByDescending") &&
        call.args.size() == 1 && call.args[0].value) {
        int32_t desc2 = (m == "ThenByDescending") ? 1 : 0;
        OrderKey k2;
        switch (lowerOrderKey(k2)) {
        case OrderKeyResult::Ok: break;
        case OrderKeyResult::Rejected: return llvm::PoisonValue::get(ptrTy());
        case OrderKeyResult::NotLowered: return nullptr;
        }
        auto* tbFn = runtime_.declare("bz_lazy_thenby_key", ptrTy(),
                                      {ptrTy(), ptrTy(), ptrTy(), i64(), ptrTy(),
                                       ptrTy(), i32()});
        llvm::Value* e = builder_.CreateCall(tbFn,
            {src, k2.closure, k2.keysel, builder_.getInt64(k2.ksz), k2.cmp,
             k2.drop, builder_.getInt32(desc2)}, "linq.thenby");
        // Mark closure2 as owned by the THENBY enumerator if it was a fresh
        // +1 closure cell (an inline lambda or a method reference) — disposed
        // via own_closure2 at bz_lazy_dispose.
        //
        // #9543 lane G (§28.9, v0.361): the node's second callback slot holds
        // +1 on every shape (stdlib §5 *Callback retention*): it steals a
        // statement temp's reference or takes one of its own.
        if (e) {
            if (k2.closure) (void)forward(followManaged(ManagedValue{}, k2.closure));
            auto* fn = runtime_.declare("bz_lazy_own_closure2", ptrTy(), {ptrTy()});
            e = builder_.CreateCall(fn, {e}, "linq.owncl2");
        }
        return e;
    }
    // stdlib §5 Ordering: Reverse() on an IEnumerable<T> receiver — lazy
    // materialize + yield backwards. (The in-place Array Reverse is lowered
    // separately before tryLowerLazyLinqCall is reached.)
    if (m == "Reverse" && call.args.empty()) {
        auto* revFn = runtime_.declare("bz_lazy_reverse", ptrTy(), {ptrTy()});
        return builder_.CreateCall(revFn, {src}, "linq.reverse");
    }
    return nullptr;
}


// ---------------------------------------------------------------------------
// per §4.6/§4.7: LinkedList<T> / OwningLinkedList<T> node-based API codegen.
// The runtime is bz_llist_t (doubly-linked list of inline-value nodes).
// A LinkedListNode<T> Bezel value is a raw ptr to bz_llist_node_t; `.Value`
// loads the inline bytes; `.Next`/`.Previous` follow the pointer chain.
// ---------------------------------------------------------------------------
llvm::Value* Emitter::tryLowerLinkedListInstanceCall(const ast::CallExpr& call) {
    LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (!call.callee) return nullptr;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return nullptr;
    const auto& m = ma->member;

    auto* recvTy = ctx_.exprType(*ma->target);

    // -----------------------------------------------------------------------
    // LinkedListNode<T> property accessor lowerings (syntactically a call-expr
    // when the parser sees node.Next or node.Value — or a member-access expr;
    // handled here for safety).  In practice these are MemberAccessExprs, not
    // CallExprs, so this block likely won't fire — but guard anyway.
    // -----------------------------------------------------------------------
    // (The real work for node properties is in lowerExpr's MemberAccessExpr
    // handling below.  tryLowerLinkedListInstanceCall handles CALL forms.)

    // -----------------------------------------------------------------------
    // LinkedList<T> / OwningLinkedList<T> method lowerings.
    // -----------------------------------------------------------------------
    if (!isLinkedListTypeName(recvTy)) return nullptr;

    // Element size for this instantiation.
    int64_t esz = collectionElemSize(recvTy);
    // fix-forward #6776 (§2.5, v0.340): no astNode gate; an imported builtin
    // (astNode-less, head in `importedName`) must match the same arm.
    bool isOwning = recvTy && recvTy->headName() == "OwningLinkedList";

    llvm::Value* recv = lowerExpr(*ma->target);
    if (!recv) return nullptr;

    // Element LLVM type (for loading values from nodes).
    llvm::Type* elemLLTy = i32();
    if (recvTy && !recvTy->genericArgs.empty() && recvTy->genericArgs[0])
        elemLLTy = lowerTypeRef(recvTy->genericArgs[0]);

    // #602 / §28.11 v0.134: hoist one element-slot policy lookup for LinkedList
    // operations that need per-element equality (Find/Remove/Contains) or disposal
    // (OwningLinkedList RemoveFirst/RemoveLast/Clear/Remove).
    // LinkedList is always in the borrowing family (no Owned* string elements);
    // OwningLinkedList is in the owning family (isOwning flag above).
    const sema::TypeRef* llElemRef =
        (recvTy && !recvTy->genericArgs.empty()) ? recvTy->genericArgs[0] : nullptr;
    const ElementPolicy llElemPol = elementPolicyFor(llElemRef, isOwning);
    // llElemIsClass: class-or-interface element — per §28.11 v0.135 fix #619:
    // elementPolicyFor now returns ClassOwned/ClassBorrow for interface elements.
    bool llElemIsClass =
        llElemPol.cat == ElementPolicy::Category::ClassOwned ||
        llElemPol.cat == ElementPolicy::Category::ClassBorrow;

    // fix #2686 / #602 / §28.11 / §28.9: a BORROWING `LinkedList<string>` co-owns
    // a +1 per stored element — §28.11's element-slot table puts a `string` in a
    // borrowing collection in the runtime-managed row, and the disposal side
    // already acts on that (`buildCollectionTempDisposal` and
    // `patternAResultCollectionDisposer` both install stringElementReleaseThunk
    // for it). No insert path took that +1, so a temp `LinkedList<string>`
    // released a reference it never retained: ASan SEGV in bz_string_release
    // under bz$strElemRelease under bz_llist_free. The predicate is a verbatim
    // mirror of the Array/Stack/Queue element arm of
    // materializeHeapCollectionLiteral (`litIsStrArr`): OwningLinkedList is
    // excluded (its element parameter is `owned` — a transfer, and
    // elementPolicyFor puts an owning-family string in the Value row), and a
    // fresh +1 producer TRANSFERS via isPlusOneStringProducer instead of
    // double-retaining.
    //
    // fix #9107 / §3.6 / §28.9 / §28.11 (v0.359): the `!nullable` gate is
    // GONE. §3.6's *Nullable forms* rule reads the element CATEGORY of a `V?`
    // as `V` (nullability stripped), and §28.11's element-slot table puts that
    // category (runtime-managed reference) in a BORROWING family's slot as a
    // SHARED reference — so a `string?` element is the same co-owned slot a
    // `string` element is, and the list takes a +1 of its own (the release
    // half — `llElemDisposer` below and the collection's free — gives it
    // back). `null` is the null-safe no-op: bz_string_retain / bz_string_release
    // are no-ops on null. MEASURED, issue #9107: with the gate in place a
    // BORROWED `string?` element was stored WITHOUT a reference, died with its
    // source, and every later read of the slot was an ASan heap-use-after-free
    // (and a +1 producer's +1 was orphaned — a leak).
    //
    // fix-forward #9100 / §3.6 rule 2 / §14.1 / §28.11 (v0.359): the test
    // reads the SUBSTITUTED element type (`slotStringTestElementType` — the
    // linked list is a paired kind). Inside a monomorphized generic body
    // `llElemRef` is still the placeholder `T`, so a generic
    // `Fill<T>(l: LinkedList<T>, x: T)` stored the element WITHOUT the list's
    // +1 while the caller's concrete `LinkedList<string>` free — and every
    // linked-list release half, which now reads the substituted type too —
    // gave one back per element: "refcount over-release (string)".
    const sema::TypeRef* llStrRef =
        slotStringTestElementType(recvTy, llElemRef);
    bool llIsStrElem =
        !isOwning && llStrRef &&
        llStrRef->kind == sema::TypeRef::Kind::Primitive &&
        llStrRef->primitive == sema::PrimitiveType::String &&
        llElemPol.cat == ElementPolicy::Category::RuntimeManaged;
    // Take the list's +1 on the element about to be stored into a new node.
    // `argExpr` is the element argument (arg 0 for AddFirst/AddLast, arg 1 for
    // AddBefore/AddAfter, whose arg 0 is the anchor node).
    auto llRetainElem = [&](llvm::Value* v, const ast::Expr* argExpr) {
        if (llIsStrElem && !isPlusOneStringProducer(argExpr)) refs_->emitStringRetain(v);
    };
    // #9543 lane B (§28.9 / §28.11, v0.361): a stamped `LinkedList<F>` node
    // took a reference of its own in the runtime (`llist_node_alloc`); a fresh
    // producer's value hands its reference over to the node.
    //
    // #10583 (§28.9 / §28.11, v0.361): the same for a `LinkedList<Object>`'s
    // `Object`-typed element slot: the node took a reference of its own on a
    // function-value occupant, and the store's hand-off re-counts it for a
    // source local that releases its own at its scope end.
    auto llAdoptFn = [&](llvm::Value* v, const ast::Expr* argExpr) {
        if (isOwning) return;
        emitSeqFnValueStoreHandoff(recv, followManaged(ManagedValue{}, v), recvTy, argExpr);
        emitLlistObjFnStoreHandoff(recv, followManaged(ManagedValue{}, v), recvTy, argExpr);
    };
    // fix #2692 / §28.11 / §28.9: the RELEASE half of the same co-ownership, for
    // the removal operations. Every removal below hands the runtime a per-element
    // disposer that `bz_llist_remove_first/_last/_node` invokes EXACTLY ONCE on
    // the element of the node it unlinks, so releasing there consumes exactly the
    // +1 `llRetainElem` (or a transferred +1 producer) put in at insert. Before
    // #2686 no insert path retained and this had to stay null; now all SIX do
    // (`.AddFirst`/`.AddLast`/`.AddBefore`/`.AddAfter` above, the
    // `bz_llist_add_last` arm of materializeHeapCollectionLiteral, and — since
    // #2693 — the `new LinkedList<T>(source)` arm of lowerNew, which appends the
    // drained source with the same unconditional per-element retain), which are
    // the ONLY ways an element enters a bz_llist_t — the runtime exposes no other
    // insert and codegen has exactly two `bz_llist_alloc` sites (that literal arm
    // and `new LinkedList<T>(…)`, whose no-arg form allocates EMPTY and whose
    // source form populates through the retaining append above). So the release
    // is provably paired. This is a verbatim mirror of the Array/Stack/Queue arm
    // (`if (!elemDisp && arrIsStringElem) elemDisp = stringElementReleaseThunk();`
    // at .RemoveAt/.Remove/.Clear in LlvmBackend_Calls.cpp), which has released a
    // borrowing `Array<string>`'s elements on removal since #602.
    // `.TryPopFirst`/`.TryPopLast` deliberately do NOT use this: `bz_llist_pop_*`
    // MOVES the element out by value into the caller's out-param, transferring
    // the reference rather than dropping it.
    auto llElemDisposer = [&](llvm::Function* owningDisp) -> llvm::Value* {
        if (!owningDisp && llIsStrElem) owningDisp = stringElementReleaseThunk();
        return owningDisp ? llvm::cast<llvm::Value>(owningDisp)
                          : llvm::cast<llvm::Value>(
                                llvm::ConstantPointerNull::get(ptrTy()));
    };
    // fix #4579 (§4.6 / §4.7 / §7.2, v0.306): every `bz_llist_add_*` below hands
    // the runtime a POINTER to this slot plus `esz`, and `llist_node_alloc`
    // memcpy's exactly `esz` bytes out of it. `esz` is `collectionElemSize`, the
    // ALLOCATION size of the element's LLVM type — for a nullable VALUE element
    // (`LinkedList<int?>`) that is the tagged `{i8 hasValue, T value}` struct, 8
    // bytes for `int?`. But the arms lowered the argument with a bare
    // `lowerExpr`, which for `ll.AddLast(1)` yields the inner `i32` (the
    // IntLiteral arm lowers from `rt->primitive` and ignores `rt->nullable`), so
    // the slot was a 4-byte `alloca i32` and the memcpy read 4 bytes PAST it.
    //
    // MEASURED on 75ae6094 (gate `--full`, shard codegen/5): "AddressSanitizer:
    // stack-buffer-overflow … READ of size 8 … in memcpy / llist_node_alloc /
    // bz_llist_add_last", with the frame report naming the two slots the repro
    // creates — `[64, 68)` (the 4-byte `AddLast(1)` slot, overflowed) beside
    // `[32, 40)` (the correctly-sized 8-byte `AddLast(null)` slot, because the
    // NullLiteral arm DOES consult `isNullableValueTy`).
    //
    // It is a wrong ANSWER before it is a memory error: `{i8, T}` puts the tag at
    // offset 0, so the stored node's hasValue byte became the payload's LOW BYTE
    // and the payload came from the uninitialized 4 bytes past the slot. Any
    // value whose low byte is zero read back as `null` — `ll.AddLast(256)` then
    // `256 in ll` answered FALSE on the plain build (§17.5's membership test over
    // §8.4 equality), which is why the plain oracle passed the ASan-failing row.
    //
    // The array-backed family has had the rule since fix #455 (§4.5); this is the
    // same helper, now shared (`ensureNullableElementValue`). Spill through one
    // place so the "slot type == element type" invariant cannot be restated
    // wrongly in a fifth arm.
    auto llElemSlot = [&](llvm::Value* v, const ast::Expr* srcExpr)
                          -> llvm::AllocaInst* {
        v = ensureNullableElementValue(llElemRef, v);
        // fix #5201 (§5.1, v0.313): the slot's allocated type must equal the
        // element's LLVM type so the runtime memcpy of `esz` bytes reads
        // exactly the slot's bytes, no more (overflow) and no less (truncation).
        // §5.1's numeric widening is the call-site coercion: an `int`-typed
        // literal passed where `long` is expected must arrive at the slot as
        // an i64. `lowerExpr` returns the source expression's declared width
        // (`int` literal → i32), so when the element is a wider non-nullable
        // primitive integer we coerce to `elemLLTy` here. A nullable element is
        // already wrapped by `ensureNullableElementValue` into the correct
        // `{i8 hasValue; <payload>}` struct shape, so this guard is restricted
        // to the bare non-nullable case. Signedness of the source is consulted
        // so an unsigned source (`uint` local, an `L`-suffixed literal of
        // unsigned type) zero-extends rather than sign-extends (§5.1, issue
        // #410 — every widen direction picks ZExt vs SExt from source
        // signedness). `coerceNumericToType` itself returns `v` unchanged when
        // the pair of types is not a §5.1 widening (no-op when the types
        // already match), so this is safe on every already-correct shape
        // (`LinkedList<int>.AddLast(7)`, an `Object` element, an `i64` source).
        if (v && llElemRef && !llElemRef->nullable &&
            llElemRef->kind == sema::TypeRef::Kind::Primitive &&
            v->getType()->isIntegerTy() &&
            elemLLTy->isIntegerTy() &&
            v->getType()->getIntegerBitWidth() <
                elemLLTy->getIntegerBitWidth()) {
            v = coerceNumericToType(
                v, elemLLTy, srcExpr && isUnsignedTargetExpr(*srcExpr));
        }
        llvm::AllocaInst* s = entryAlloca(v->getType());
        builder_.CreateStore(v, s);
        return s;
    };

    // --- AddFirst(item): LinkedListNode<T> ---
    if (m == "AddFirst" && call.args.size() == 1 && call.args[0].value) {
        llvm::Value* v = lowerExpr(*call.args[0].value);
        if (!v) return nullptr;
        // fix #4639 (§8.6, v0.307): the #819 mirror — an element stored into
        // an INTERFACE/Object element slot must be heap-boxed when it is a
        // value type (record/enum/primitive), so a vtable sits at word 0 of
        // the pointer the node stores. Without this, `ll.AddLast(10)` on a
        // `LinkedList<Object>` spills the bare `i32` into a 4-byte alloca
        // while `esz` (the Object slot's pointer-wide stride) is 8: MEASURED
        // as `AddressSanitizer: stack-buffer-overflow … READ of size 8 …
        // memcpy / llist_node_alloc / bz_llist_add_first` (or `_add_last`)
        // from this probe. On the plain build the same 4-byte-into-8-byte
        // spill leaves the node holding a pointer-shaped word built from
        // stack garbage, and any later membership op that treats a
        // `LinkedList<Object>` element as a box (`.Contains`, `.Find`,
        // `.Remove`, `x in coll` — all boxed by #4619's `boxMembershipQuery`)
        // dereferences it as a vtable pointer: SIGSEGV. `boxForTarget` is a
        // no-op for a class/already-pointer element or a non-Object/
        // interface slot, so every already-correct shape (a class element,
        // a pre-boxed `Object` local, `LinkedList<int>`) is unchanged.
        v = boxForTarget(v, llElemRef, call.args[0].value.get());
        llRetainElem(v, call.args[0].value.get());   // fix #2686
        llvm::AllocaInst* slot = llElemSlot(v, call.args[0].value.get());  // fix #4579 / #5201
        auto* fn = runtime_.declare("bz_llist_add_first", ptrTy(),
                                    {ptrTy(), ptrTy(), i64()});
        llvm::Value* r = builder_.CreateCall(fn,
            {recv, slot, builder_.getInt64(esz)}, "ll.addFirst");
        llAdoptFn(v, call.args[0].value.get());
        // fix #1970 / §28.4 / §28.6: for OwningLinkedList<T>.AddFirst the
        // element parameter is `owned`, so a bare owned local/param argument's
        // ownership just transferred into the list (the runtime mem-copies
        // from `slot` into the new node, then the node now owns `v`). Null the
        // caller's slot so the caller's null-guarded unwindOnly disposal —
        // which UnwindIneligibleWalker now leaves eligible for this callee shape
        // (calleeIsOwningCollectionTransfer) — is exactly-once: it skips the
        // just-moved value (no double-free with the list's element disposal on
        // Clear/Remove*) yet disposes a value still live at a throw that
        // PRECEDES the AddFirst. A BORROWING LinkedList<T>.AddFirst keeps the
        // caller as owner — no transfer, no nulling.
        if (isOwning) nullTransferredOwnedLocalSlot(call.args[0].value.get());
        return r;
    }
    // --- AddLast(item): LinkedListNode<T> ---
    //
    // fix #4745 (stdlib §4.6/§4.7, v0.307): `Add` is the SAME operation.
    // §4.6's `LinkedList<T>` declaration ends "Plus the standard ICollection<T>
    // operations: Add (appends at the tail, = AddLast), Clear, Contains,
    // Remove, IsReadOnly", and §4.7's `OwningLinkedList<T>` ends "Plus the
    // remaining IOwningCollection<T> operations … Add(owned item) — appends at
    // the tail, = AddLast — and IsReadOnly". Both spellings therefore lower to
    // `bz_llist_add_last`. Every other layer already agreed: sema's argument
    // check names `Add` on both families (nullability/conformance at position
    // 0) and the ownership pass's owned-argument table maps
    // `OwningLinkedList.Add` to argument 0 exactly as it maps `AddLast`, so
    // the transfer accounting below is the one those passes already assume.
    // Only this dispatch was missing, which made `l.Add(30)` a hard "no
    // dispatch arm emitted any code for this call" (#2457) on a member the
    // document declares.
    //
    // The one difference is the RESULT: `AddLast` returns the new
    // `LinkedListNode<T>`, while `ICollection<T>.Add` / `IOwningCollection<T>
    // .Add` return unit — and sema types only the `AddLast` spelling as a
    // node. `Add` therefore yields the unit placeholder the sibling
    // unit-returning arms use (`RemoveFirst`/`RemoveLast` below) rather than
    // handing out a node value for a call whose static type is not one.
    if ((m == "AddLast" || m == "Add") && call.args.size() == 1 &&
        call.args[0].value) {
        const bool isUnitAddSpelling = (m == "Add");
        llvm::Value* v = lowerExpr(*call.args[0].value);
        if (!v) return nullptr;
        // fix #4639 (§8.6, v0.307): see the AddFirst note above — the #819
        // mirror, §8.6-box a value element into an Object/interface slot
        // before it is spilled to the node.
        v = boxForTarget(v, llElemRef, call.args[0].value.get());
        llRetainElem(v, call.args[0].value.get());   // fix #2686
        llvm::AllocaInst* slot = llElemSlot(v, call.args[0].value.get());  // fix #4579 / #5201
        auto* fn = runtime_.declare("bz_llist_add_last", ptrTy(),
                                    {ptrTy(), ptrTy(), i64()});
        llvm::Value* r = builder_.CreateCall(fn,
            {recv, slot, builder_.getInt64(esz)}, "ll.addLast");
        llAdoptFn(v, call.args[0].value.get());
        // fix #1970 / §28.4 / §28.6: see the AddFirst note above — the
        // OwningLinkedList AddLast path transfers ownership of the element;
        // null the caller's slot so the UnwindIneligibleWalker-eligible local
        // gets exactly-once disposal. Borrowing LinkedList<T>.AddLast stays
        // caller-owned and is NOT nulled.
        if (isOwning) nullTransferredOwnedLocalSlot(call.args[0].value.get());
        if (isUnitAddSpelling) return llvm::ConstantInt::get(i32(), 0);
        return r;
    }
    // --- AddBefore(node, item): LinkedListNode<T> ---
    if (m == "AddBefore" && call.args.size() == 2 &&
        call.args[0].value && call.args[1].value) {
        llvm::Value* node = lowerExpr(*call.args[0].value);
        llvm::Value* v    = lowerExpr(*call.args[1].value);
        if (!node || !v) return nullptr;
        // narrow #4639 (§8.6, v0.307): the sibling of the AddFirst/AddLast
        // box, taken here because AddBefore shares the exact same
        // `llElemSlot`-spill-into-`bz_llist_add_*` shape — MEASURED with the
        // same ASan stack-buffer-overflow (`bz_llist_add_before` ->
        // `bz_llist_add_first` -> memcpy) on `LinkedList<Object>.AddBefore`
        // fed a bare value, so leaving it unboxed while its siblings were
        // fixed would still SIGSEGV.
        v = boxForTarget(v, llElemRef, call.args[1].value.get());
        llRetainElem(v, call.args[1].value.get());   // fix #2686
        llvm::AllocaInst* slot = llElemSlot(v, call.args[1].value.get());  // fix #4579 / #5201
        auto* fn = runtime_.declare("bz_llist_add_before", ptrTy(),
                                    {ptrTy(), ptrTy(), ptrTy(), i64()});
        llvm::Value* r = builder_.CreateCall(fn,
            {recv, node, slot, builder_.getInt64(esz)}, "ll.addBefore");
        llAdoptFn(v, call.args[1].value.get());
        // fix #1970 / §28.4 / §28.6: see the AddFirst note — for
        // OwningLinkedList.AddBefore the element (arg 1) is `owned` and has
        // just been transferred into the new list node; null the caller's
        // slot for a bare owned local/param. Borrowing LinkedList.AddBefore
        // takes the item by borrow — no null.
        if (isOwning) nullTransferredOwnedLocalSlot(call.args[1].value.get());
        return r;
    }
    // --- AddAfter(node, item): LinkedListNode<T> ---
    if (m == "AddAfter" && call.args.size() == 2 &&
        call.args[0].value && call.args[1].value) {
        llvm::Value* node = lowerExpr(*call.args[0].value);
        llvm::Value* v    = lowerExpr(*call.args[1].value);
        if (!node || !v) return nullptr;
        // narrow #4639 (§8.6, v0.307): see the AddBefore note above — the
        // same box, same reason, same measured overflow shape.
        v = boxForTarget(v, llElemRef, call.args[1].value.get());
        llRetainElem(v, call.args[1].value.get());   // fix #2686
        llvm::AllocaInst* slot = llElemSlot(v, call.args[1].value.get());  // fix #4579 / #5201
        auto* fn = runtime_.declare("bz_llist_add_after", ptrTy(),
                                    {ptrTy(), ptrTy(), ptrTy(), i64()});
        llvm::Value* r = builder_.CreateCall(fn,
            {recv, node, slot, builder_.getInt64(esz)}, "ll.addAfter");
        llAdoptFn(v, call.args[1].value.get());
        // fix #1970 / §28.4 / §28.6: see the AddFirst note — for
        // OwningLinkedList.AddAfter the element (arg 1) is `owned` and has
        // just been transferred into the new list node; null the caller's
        // slot for a bare owned local/param. Borrowing LinkedList.AddAfter
        // takes the item by borrow — no null.
        if (isOwning) nullTransferredOwnedLocalSlot(call.args[1].value.get());
        return r;
    }
    // --- PopFirst(): owned T / PopLast(): owned T (OwningLinkedList only) ---
    // fix #642 / stdlib §4.7: transfer ownership of the first/last element to the
    // caller; remove WITHOUT disposal.  Only valid on OwningLinkedList<T> (the
    // borrowing LinkedList<T> has no owned-return variants).
    if ((m == "PopFirst" || m == "PopLast") && call.args.empty()) {
        // Guard: raise InvalidOperationException when empty.
        auto* cntFn = runtime_.declare("bz_llist_count", i64(), {ptrTy()});
        llvm::Value* cnt = builder_.CreateCall(cntFn, {recv}, "llpop.cnt");
        llvm::Value* isEmpty = builder_.CreateICmpEQ(
            cnt, builder_.getInt64(0), "llpop.empty");
        emitGuardThrow(isEmpty, "InvalidOperationException");
        // Output slot for the copied element.
        llvm::AllocaInst* out = entryAlloca(elemLLTy);
        if (m == "PopFirst") {
            auto* fn = runtime_.declare("bz_llist_pop_first",
                llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy(), i64()});
            builder_.CreateCall(fn, {recv, out, builder_.getInt64(esz)});
        } else {
            auto* fn = runtime_.declare("bz_llist_pop_last",
                llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy(), i64()});
            builder_.CreateCall(fn, {recv, out, builder_.getInt64(esz)});
        }
        return builder_.CreateLoad(elemLLTy, out, "llpop.val");
    }
    // --- TryPopFirst(out owned item): bool / TryPopLast(out owned item): bool ---
    // fix #831 / stdlib §4.7: the TRY analogue of PopFirst / PopLast on
    // OwningLinkedList<T>. On a non-empty list write the first/last element to the
    // out param and remove it WITHOUT disposal (ownership transfers to the out
    // param), returning true; on empty return false and leave the out param
    // unchanged. Before this fix it fell through → malformed IR (bug16).
    if ((m == "TryPopFirst" || m == "TryPopLast") &&
        call.args.size() == 1 &&
        (call.args[0].value || call.args[0].isDiscard)) {
        // fix #2938 / §22.3: see TryPop in Calls.cpp.
        llvm::Type* outTy = nullptr;
        std::vector<AccessorRefArg> outArgs;
        llvm::Value* outAddr = resolveBuiltinOutArg(
            call.args[0],
            tryOutNullableSlotTy(recvTy && !recvTy->genericArgs.empty()
                                     ? recvTy->genericArgs[0] : nullptr),
            outTy, outArgs);
        if (!outAddr) {
            emitAccessorRefArgWriteBacks(outArgs, /*emit=*/false);
            return nullptr;
        }
        auto* cntFn = runtime_.declare("bz_llist_count", i64(), {ptrTy()});
        llvm::Value* cnt = builder_.CreateCall(cntFn, {recv}, "lltrypop.cnt");
        llvm::Value* nonEmpty = builder_.CreateICmpNE(
            cnt, builder_.getInt64(0), "lltrypop.ne");
        auto* foundBB =
            llvm::BasicBlock::Create(llvm_, "lltrypop.found", currentFn_);
        auto* endBB =
            llvm::BasicBlock::Create(llvm_, "lltrypop.end", currentFn_);
        llvm::BasicBlock* preBB = builder_.GetInsertBlock();
        builder_.CreateCondBr(nonEmpty, foundBB, endBB);
        builder_.SetInsertPoint(foundBB);
        if (m == "TryPopFirst") {
            auto* fn = runtime_.declare("bz_llist_pop_first",
                llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy(), i64()});
            builder_.CreateCall(fn, {recv, outAddr, builder_.getInt64(esz)});
        } else {
            auto* fn = runtime_.declare("bz_llist_pop_last",
                llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy(), i64()});
            builder_.CreateCall(fn, {recv, outAddr, builder_.getInt64(esz)});
        }
        builder_.CreateBr(endBB);
        builder_.SetInsertPoint(endBB);
        // fix #8300 (§22.3): the result phi MUST be the FIRST instruction of
        // this merge block — LLVM: "PHI nodes not grouped at top of basic
        // block". The §22.3 copy-out flush below can SPLIT the block (the
        // collection setter's own bounds check branches), so the phi is
        // created HERE, at the top of the merge block whose predecessors are
        // exactly the phi's two incoming edges, and the flush runs after it.
        auto* phi = builder_.CreatePHI(i1(), 2, "lltrypop.r");
        phi->addIncoming(builder_.getTrue(), foundBB);
        phi->addIncoming(builder_.getFalse(), preBB);
        // fix #2938 / §22.3: flush any bracket on the normal-return edge.
        emitAccessorRefArgWriteBacks(outArgs, /*emit=*/true);
        // fix #5289 (§22.6 "out _", §28.3): the discarded `out owned` value is an
        // unbound owned temporary — dispose it (null-guarded) after the call.
        if (call.args[0].isDiscard)
            disposeDiscardedOwnedOut(
                    outAddr, recvTy && !recvTy->genericArgs.empty()
                                 ? recvTy->genericArgs[0] : nullptr);
        return phi;
    }
    // --- RemoveFirst() ---
    if (m == "RemoveFirst" && call.args.empty()) {
        // #602 / §28.11 v0.135 fix #619: use llElemPol.disposerThunk (hoisted above).
        // Interface elements now produce a non-null disposerThunk via ClassOwned.
        llvm::Value* disp =
            llElemDisposer(isOwning ? llElemPol.disposerThunk : nullptr);
        auto* fn = runtime_.declare("bz_llist_remove_first", llvm::Type::getVoidTy(llvm_),
                                    {ptrTy(), ptrTy()});
        builder_.CreateCall(fn, {recv, disp});
        return llvm::ConstantInt::get(i32(), 0);
    }
    // --- RemoveLast() ---
    if (m == "RemoveLast" && call.args.empty()) {
        // #602 / §28.11 v0.134: use llElemPol.disposerThunk (hoisted above).
        llvm::Value* disp =
            llElemDisposer(isOwning ? llElemPol.disposerThunk : nullptr);
        auto* fn = runtime_.declare("bz_llist_remove_last", llvm::Type::getVoidTy(llvm_),
                                    {ptrTy(), ptrTy()});
        builder_.CreateCall(fn, {recv, disp});
        return llvm::ConstantInt::get(i32(), 0);
    }
    // --- RemoveNode(node) ---
    if (m == "RemoveNode" && call.args.size() == 1 && call.args[0].value) {
        llvm::Value* node = lowerExpr(*call.args[0].value);
        if (!node) return nullptr;
        // #602 / §28.11 v0.134: use llElemPol.disposerThunk (hoisted above).
        llvm::Value* disp =
            llElemDisposer(isOwning ? llElemPol.disposerThunk : nullptr);
        auto* fn = runtime_.declare("bz_llist_remove_node", llvm::Type::getVoidTy(llvm_),
                                    {ptrTy(), ptrTy(), ptrTy()});
        builder_.CreateCall(fn, {recv, node, disp});
        return llvm::ConstantInt::get(i32(), 0);
    }
    // --- Find(item): LinkedListNode<T>? ---
    // fix #566 / §4.6/§8.3/§9.1: the previous bz_llist_find path used memcmp on
    // raw element bytes, comparing bz_string* pointer values (not content) for
    // string elements and raw pointer bytes for records with string fields.
    // Mirror the #562 fix for LinkedList<T>.Contains: walk node-by-node applying
    // emitRemoveElementEquality for per-element comparison, then return the
    // matching node pointer (LinkedListNode<T>?) — null if no match found.
    // No disposal: Find only borrows elements (§4.6, LinkedList<T> is non-owning).
    if (m == "Find" && call.args.size() == 1 && call.args[0].value) {
        llvm::Value* v = lowerExpr(*call.args[0].value);
        if (!v) return nullptr;
        // #602 / §28.11 v0.134: use llElemRef and llElemIsClass from policy hoist.
        const sema::TypeRef* elemRef = llElemRef;
        // fix #4619 (§8.6/§25.2/§8.4, v0.307): §8.6-box a bare-value-typed
        // query into the Object/interface element slot ONCE, before the walk —
        // see `boxMembershipQuery` (LlvmBackend_Layout.cpp).
        // fix #8648 (§17.5, §28.9, v0.357): a +1 string query is borrowed by
        // the scan and released after it (`releaseBorrowedStringQuery`).
        llvm::Value* const ownedStrQuery = v;
        v = boxMembershipQuery(v, elemRef, call.args[0].value.get());
        // Spill the search target to a stable alloca slot.
        llvm::AllocaInst* tgtSlot = entryAlloca(v->getType());
        builder_.CreateStore(v, tgtSlot);
        // nodeSlot: current node pointer during the walk.
        llvm::AllocaInst* nodeSlot = entryAlloca(ptrTy());
        // foundNodeSlot: the matching node pointer, null if not found.
        llvm::AllocaInst* foundNodeSlot = entryAlloca(ptrTy());
        auto* nullP = llvm::ConstantPointerNull::get(ptrTy());
        builder_.CreateStore(nullP, foundNodeSlot);
        auto* firstFn = runtime_.declare("bz_llist_first_node", ptrTy(), {ptrTy()});
        auto* nextFn  = runtime_.declare("bz_llist_node_next",  ptrTy(), {ptrTy()});
        // fix #10259 (§28.9 / §28.11, v0.361): the walk reads the element
        // through the runtime's NO-LEND twin for a FUNCTION-typed element.
        //
        // `bz_llist_node_value_ptr` records a LEND on the list — "a plain copy
        // of the value may be out" — and the lend is STICKY on the list header
        // (`l->fn_lent`). §28.11's element-slot policy puts a function type in
        // the RUNTIME-MANAGED REFERENCE row: the slot holds a reference and
        // gives it back when the slot goes away, and §28.9 makes the function
        // value runtime-managed "regardless of whether they capture". The
        // give-back is `llist_unlink`'s, and it is WITHHELD while the list is
        // lent (`dict_fnval_giveback(lent=true, v)` keeps the cell's reference
        // the value always had — a leak, never a release). So the walk's read
        // withheld the element's give-back FOREVER: the list's later `Clear()`
        // found nothing to release and the closure leaked.
        //
        // The walk does not keep the element past the comparison (§8.3's
        // default for a function value is reference identity, so the compare
        // is a pointer comparison and runs no user code), so it reads through
        // the twin that records NO lend and takes the element's reference for
        // the duration of the comparison — the "reference out" discipline of
        // §28.11, the same one `s.First!()`'s chain call already takes.
        // MEASURED on this fix's parent (r30-c1 @ a936237db): the issue's
        // repro (`p22_find_linkedlist.bzl`, 200 iterations) leaks 15,200 B in
        // 600 allocations; the walk alone (`p40`, no `.Value` read) leaks the
        // same 15,200 B / 600, while `AddLast` + `Clear` with no read at all
        // (`p25`) is clean.
        const bool llFnElemSlot = isSeqFnValueSlotPaired(recvTy);
        auto* valFn = runtime_.declare(llFnElemSlot ? "bz_llist_node_value_ptr_tracked"
                                                     : "bz_llist_node_value_ptr",
                                       ptrTy(), {ptrTy()});
        llvm::Value* firstNode = builder_.CreateCall(firstFn, {recv}, "llf.first");
        builder_.CreateStore(firstNode, nodeSlot);
        auto* condBB  = llvm::BasicBlock::Create(llvm_, "llf.c",  currentFn_);
        auto* bodyBB  = llvm::BasicBlock::Create(llvm_, "llf.b",  currentFn_);
        auto* matchBB = llvm::BasicBlock::Create(llvm_, "llf.m",  currentFn_);
        auto* nextBB  = llvm::BasicBlock::Create(llvm_, "llf.n",  currentFn_);
        auto* endBB   = llvm::BasicBlock::Create(llvm_, "llf.e",  currentFn_);
        builder_.CreateBr(condBB);
        // Loop header: exit when node == null.
        builder_.SetInsertPoint(condBB);
        llvm::Value* curNode = builder_.CreateLoad(ptrTy(), nodeSlot, "llf.cur");
        builder_.CreateCondBr(
            builder_.CreateICmpNE(curNode, nullP, "llf.nnull"),
            bodyBB, endBB);
        // Loop body: load element, test structural equality.
        builder_.SetInsertPoint(bodyBB);
        llvm::Value* vp = builder_.CreateCall(valFn, {curNode}, "llf.vp");
        llvm::Value* el = builder_.CreateLoad(elemLLTy, vp, "llf.el");
        llvm::Value* tgt = builder_.CreateLoad(v->getType(), tgtSlot, "llf.tgt");
        // fix #10259 (§28.9 / §28.11, v0.361): the walk's own reference of the
        // element, for the duration of the comparison — the twin that records
        // no lend is the one a reader that takes a reference of its own reads
        // through (the same discipline `s.First!()`'s chain call takes).
        if (llFnElemSlot) refs_->emitClosureRetain(el);
        llvm::Value* eq = emitRemoveElementEquality(el, tgt, elemRef, llElemIsClass);
        if (llFnElemSlot) refs_->emitClosureRelease(el);
        if (!eq) return nullptr;
        builder_.CreateCondBr(eq, matchBB, nextBB);
        // Match: save the node pointer and exit the loop.
        builder_.SetInsertPoint(matchBB);
        builder_.CreateStore(curNode, foundNodeSlot);
        builder_.CreateBr(endBB);
        // No match: advance to next node.
        builder_.SetInsertPoint(nextBB);
        llvm::Value* nxt = builder_.CreateCall(nextFn, {curNode}, "llf.next");
        builder_.CreateStore(nxt, nodeSlot);
        builder_.CreateBr(condBB);
        // Return the matching node pointer (null if not found) — LinkedListNode<T>?.
        builder_.SetInsertPoint(endBB);
        releaseBorrowedStringQuery(call.args[0].value.get(), ownedStrQuery);
        return builder_.CreateLoad(ptrTy(), foundNodeSlot, "llf.result");
    }
    // --- Count (no-arg call form, e.g. l.Count()) → int ---
    if (m == "Count" && call.args.empty()) {
        auto* fn = runtime_.declare("bz_llist_count", i64(), {ptrTy()});
        llvm::Value* cnt = builder_.CreateCall(fn, {recv}, "ll.cnt");
        llvm::Value* cnt32 = builder_.CreateTrunc(cnt, i32(), "ll.cnt.i32");
        // fix #6341 (§28.3, §28.9, stdlib §4.6/§4.7, v0.338): the NO-ARG CALL
        // twin of the `.Count` PROPERTY arm's new reclaim in
        // LlvmBackend_Exprs.cpp. The `Array` `.Length`/`.Count` arm
        // (LlvmBackend_Calls.cpp) reaches the same helper through its
        // `freeFreshInputTemp()` lambda, and #6352 gave the Set/Dictionary
        // `.Count` arms the explicit call — but this arm had neither, so
        // `MakeLlist().Count()` returned straight out of the runtime call and
        // leaked the whole list. MEASURED on this fix's parent: 5,600 B in 100
        // allocations over a 100-iteration loop (`bz_llist_alloc`,
        // bezel_runtime_collections.cpp:1897), against clean `Array<T>` and
        // clean `Dictionary<K,V>` twins.
        // No-op for a bound / aliased / `move`d receiver (not this call shape)
        // and for the OWNING family (`isPlainBuiltinCollectionHead` excludes
        // `OwningLinkedList`), so no UAF / double-free; the count is fully read
        // into `cnt32` before the backing is released.
        freeUnboundOwnedBorrowingArrayTemp(ma->target.get(), recv, recvTy);
        return cnt32;
    }
    // --- Clear() --- disposes all elements (OwningLinkedList) and frees all
    // nodes, then re-allocates an empty list. Simplest: remove all from front.
    // We implement by calling bz_llist_free then re-alloc would break existing
    // pointer. Instead: walk and free each node via remove_first repeatedly.
    // Cleanest: add bz_llist_clear to runtime. For now, implement as a loop.
    if (m == "Clear" && call.args.empty()) {
        // #602 / §28.11 v0.135 fix #619: use llElemPol.disposerThunk (hoisted above).
        // Interface elements now produce a non-null disposerThunk via ClassOwned.
        llvm::Value* disp =
            llElemDisposer(isOwning ? llElemPol.disposerThunk : nullptr);
        // Loop: while (first_node != null) remove_first.
        auto* condBB = llvm::BasicBlock::Create(llvm_, "ll.clr.c", currentFn_);
        auto* bodyBB = llvm::BasicBlock::Create(llvm_, "ll.clr.b", currentFn_);
        auto* endBB  = llvm::BasicBlock::Create(llvm_, "ll.clr.e", currentFn_);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(condBB);
        auto* firstFn = runtime_.declare("bz_llist_first_node", ptrTy(), {ptrTy()});
        llvm::Value* firstNode = builder_.CreateCall(firstFn, {recv}, "ll.first");
        llvm::Value* notNull = builder_.CreateICmpNE(
            firstNode, llvm::ConstantPointerNull::get(ptrTy()), "ll.notNull");
        builder_.CreateCondBr(notNull, bodyBB, endBB);
        builder_.SetInsertPoint(bodyBB);
        auto* remFn = runtime_.declare("bz_llist_remove_first",
                                       llvm::Type::getVoidTy(llvm_), {ptrTy(), ptrTy()});
        builder_.CreateCall(remFn, {recv, disp});
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(endBB);
        return llvm::ConstantInt::get(i32(), 0);
    }
    // --- Remove(item): bool — per §4.6/§4.3 IOwningCollection ---
    // fix #565 / §4.6/§8.3/§9.1: the previous bz_llist_find path used memcmp on
    // raw element bytes, comparing bz_string* pointer values (not content) for
    // string elements and raw pointer bytes for records with string fields.
    // Mirror the #562 fix for LinkedList<T>.Contains: walk node-by-node applying
    // emitRemoveElementEquality for per-element comparison, then call
    // bz_llist_remove_node on the matching node (unlinks + optionally disposes).
    // Ownership semantics are preserved: OwningLinkedList passes its disposer;
    // non-owning LinkedList passes null (§4.6, borrows — no element disposal).
    if (m == "Remove" && call.args.size() == 1 && call.args[0].value) {
        llvm::Value* v = lowerExpr(*call.args[0].value);
        if (!v) return nullptr;
        // #602 / §28.11 v0.134: use llElemRef and llElemIsClass from policy hoist.
        const sema::TypeRef* elemRef = llElemRef;
        // fix #4619 (§8.6/§25.2/§8.4, v0.307): §8.6-box a bare-value-typed
        // query into the Object/interface element slot ONCE, before the walk —
        // see `boxMembershipQuery` (LlvmBackend_Layout.cpp).
        // fix #8648 (§17.5, §28.9, v0.357): a +1 string query is borrowed by
        // the scan and released after it (`releaseBorrowedStringQuery`).
        llvm::Value* const ownedStrQuery = v;
        v = boxMembershipQuery(v, elemRef, call.args[0].value.get());
        // Spill the search target to a stable alloca slot.
        llvm::AllocaInst* tgtSlot = entryAlloca(v->getType());
        builder_.CreateStore(v, tgtSlot);
        // nodeSlot: current node pointer during the walk.
        llvm::AllocaInst* nodeSlot = entryAlloca(ptrTy());
        // foundNodeSlot: the node pointer saved when a match is found.
        llvm::AllocaInst* foundNodeSlot = entryAlloca(ptrTy());
        auto* nullP = llvm::ConstantPointerNull::get(ptrTy());
        builder_.CreateStore(nullP, foundNodeSlot);
        auto* firstFn = runtime_.declare("bz_llist_first_node", ptrTy(), {ptrTy()});
        auto* nextFn  = runtime_.declare("bz_llist_node_next",  ptrTy(), {ptrTy()});
        // fix #10674 (§28.9 / §28.11, v0.361): the walk reads the element
        // through the runtime's NO-LEND twin for a FUNCTION-typed element —
        // the sibling `Find` arm's #10259 fix, applied to this arm.
        //
        // `bz_llist_node_value_ptr` records a LEND on the list — "a plain copy
        // of the value may be out" — and the lend is STICKY on the list header
        // (`l->fn_lent`). §28.11's element-slot policy puts a function type in
        // the RUNTIME-MANAGED REFERENCE row: the slot holds a reference and
        // gives it back when the slot goes away, and §28.9 makes the function
        // value runtime-managed "regardless of whether they capture". The
        // give-back is `llist_unlink`'s, and it is WITHHELD while the list is
        // lent (`dict_fnval_giveback(lent=true, v)` keeps the cell's reference
        // the value always had — a leak, never a release). So the walk's read
        // withheld the element's give-back FOREVER: the list's later `Clear()`
        // found nothing to release and the closure leaked.
        //
        // The walk does not keep the element past the comparison (§8.3's
        // default for a function value is reference identity, so the compare
        // is a pointer comparison and runs no user code), so it reads through
        // the twin that records NO lend and takes the element's reference for
        // the duration of the comparison — the "reference out" discipline of
        // §28.11, the same one `s.First!()`'s chain call already takes.
        //
        // THIS ARM ALSO REMOVES the matched node (`bz_llist_remove_node` →
        // `llist_unlink`), so the give-back the walk was withholding is
        // exactly the one this arm's own unlink performs: with the twin, the
        // removed element's slot reference goes back by the rule.
        //
        // MEASURED on this fix's parent (r30-c1 @ caba543b5): the issue's
        // repro (`p44_remove.bzl`, 200 iterations) leaks 15,200 B in 600
        // allocations; the walk alone is the whole of it (`AddLast` + `Clear`
        // with no read, `p25_addlast_only.bzl`, is clean).
        const bool llFnElemSlot = isSeqFnValueSlotPaired(recvTy);
        auto* valFn = runtime_.declare(llFnElemSlot ? "bz_llist_node_value_ptr_tracked"
                                                     : "bz_llist_node_value_ptr",
                                       ptrTy(), {ptrTy()});
        llvm::Value* firstNode = builder_.CreateCall(firstFn, {recv}, "llr.first");
        builder_.CreateStore(firstNode, nodeSlot);
        auto* condBB  = llvm::BasicBlock::Create(llvm_, "llr.c",  currentFn_);
        auto* bodyBB  = llvm::BasicBlock::Create(llvm_, "llr.b",  currentFn_);
        auto* matchBB = llvm::BasicBlock::Create(llvm_, "llr.m",  currentFn_);
        auto* nextBB  = llvm::BasicBlock::Create(llvm_, "llr.n",  currentFn_);
        auto* endBB   = llvm::BasicBlock::Create(llvm_, "llr.e",  currentFn_);
        builder_.CreateBr(condBB);
        // Loop header: exit when node == null OR a match was stored.
        builder_.SetInsertPoint(condBB);
        llvm::Value* curNode = builder_.CreateLoad(ptrTy(), nodeSlot, "llr.cur");
        builder_.CreateCondBr(
            builder_.CreateICmpNE(curNode, nullP, "llr.nnull"),
            bodyBB, endBB);
        // Loop body: load element, test equality.
        builder_.SetInsertPoint(bodyBB);
        llvm::Value* vp = builder_.CreateCall(valFn, {curNode}, "llr.vp");
        llvm::Value* el = builder_.CreateLoad(elemLLTy, vp, "llr.el");
        llvm::Value* tgt = builder_.CreateLoad(v->getType(), tgtSlot, "llr.tgt");
        // fix #10674 (§28.9 / §28.11, v0.361): the walk's own reference of the
        // element, for the duration of the comparison — the twin that records
        // no lend is the one a reader that takes a reference of its own reads
        // through (the same discipline `s.First!()`'s chain call takes).
        if (llFnElemSlot) refs_->emitClosureRetain(el);
        llvm::Value* eq = emitRemoveElementEquality(el, tgt, elemRef, llElemIsClass);
        if (llFnElemSlot) refs_->emitClosureRelease(el);
        if (!eq) return nullptr;
        builder_.CreateCondBr(eq, matchBB, nextBB);
        // Match: save the node pointer and exit the loop.
        builder_.SetInsertPoint(matchBB);
        builder_.CreateStore(curNode, foundNodeSlot);
        builder_.CreateBr(endBB);
        // No match: advance to next node.
        builder_.SetInsertPoint(nextBB);
        llvm::Value* nxt = builder_.CreateCall(nextFn, {curNode}, "llr.next");
        builder_.CreateStore(nxt, nodeSlot);
        builder_.CreateBr(condBB);
        // After loop: check if a match was found (foundNodeSlot != null).
        builder_.SetInsertPoint(endBB);
        releaseBorrowedStringQuery(call.args[0].value.get(), ownedStrQuery);
        llvm::Value* foundNode = builder_.CreateLoad(ptrTy(), foundNodeSlot,
                                                     "llr.fnd");
        llvm::Value* found = builder_.CreateICmpNE(foundNode, nullP, "llr.found");
        // If found, call RemoveNode (which unlinks + optionally disposes).
        // OwningLinkedList disposes the element; LinkedList borrows, no disposal.
        // #602 / §28.11 v0.135 fix #619: use llElemPol.disposerThunk from policy
        // hoist.  Interface elements now produce a non-null disposerThunk.
        llvm::Value* disp =
            llElemDisposer(isOwning ? llElemPol.disposerThunk : nullptr);
        auto* remBB  = llvm::BasicBlock::Create(llvm_, "llr.rem", currentFn_);
        auto* contBB = llvm::BasicBlock::Create(llvm_, "llr.cont", currentFn_);
        builder_.CreateCondBr(found, remBB, contBB);
        builder_.SetInsertPoint(remBB);
        auto* remFn = runtime_.declare("bz_llist_remove_node",
                                       llvm::Type::getVoidTy(llvm_),
                                       {ptrTy(), ptrTy(), ptrTy()});
        builder_.CreateCall(remFn, {recv, foundNode, disp});
        builder_.CreateBr(contBB);
        builder_.SetInsertPoint(contBB);
        // Return i1 bool — the branch condition MUST be i1 (M3 fix).
        //
        // fix #6388 (§28.3 *Unbound owned temporaries*, §28.9, stdlib §4.6/§4.3,
        // v0.338): the `Remove` twin of the `Contains` reclaim above, on the
        // same reasoning and the same helper. `Remove` is a BORROWING use of an
        // unbound `owned` receiver: it unlinks at most one node and hands back a
        // bool. The removed node was already disposed by
        // `bz_llist_remove_node` (with this list's own `disp`, which is null for
        // a borrowing `LinkedList<T>` — stdlib §4.6), so that node is NOT
        // reachable from `recv` any more and the reclaim does not double-free
        // it; the remaining nodes and the header are exactly what
        // `bz_llist_free` still owns. MEASURED on this fix's parent, 101
        // iterations, `f.Make().Remove(2)` over a 3-element producer leaks
        // 11,312 B in 303 allocations — the 101 headers plus the nodes of the
        // iterations where element 2 was already unlinked by the previous
        // iteration's `Remove` and so are not reclaimed either.
        //
        // The gate is unchanged from `Contains` and from the `Count` arm: an
        // unbound `owned`-returning CALL receiver of the plain (borrowing)
        // `LinkedList<T>` family only. `OwningLinkedList` is excluded by
        // construction and its elements cascade through
        // `bz_llist_remove_node`'s non-null disposer above, so nothing this
        // reclaim frees is something that arm already disposed.
        freeUnboundOwnedBorrowingArrayTemp(ma->target.get(), recv, recvTy);
        return found;
    }
    // --- Contains(item): bool — node-walk with structural equality ---
    // fix #562 / §4.6/§8.3/§9.1: the previous bz_llist_find path used memcmp on
    // raw element bytes, comparing bz_string* pointer values (not content) for
    // string elements and raw pointer bytes for records with string fields.
    // Mirror the #560 fix for `x in LinkedList<T>`: walk node-by-node applying
    // emitRemoveElementEquality so that string content equality (§4.6) and
    // record structural equality (§8.3/§9.1) are correctly observed.
    if (m == "Contains" && call.args.size() == 1 && call.args[0].value) {
        llvm::Value* v = lowerExpr(*call.args[0].value);
        if (!v) return nullptr;
        // #602 / §28.11 v0.134: use llElemRef and llElemIsClass from policy hoist.
        const sema::TypeRef* elemRef = llElemRef;
        // fix #4619 (§8.6/§25.2/§8.4, v0.307): §8.6-box a bare-value-typed
        // query into the Object/interface element slot ONCE, before the walk —
        // see `boxMembershipQuery` (LlvmBackend_Layout.cpp).
        // fix #8648 (§17.5, §28.9, v0.357): a +1 string query is borrowed by
        // the scan and released after it (`releaseBorrowedStringQuery`).
        llvm::Value* const ownedStrQuery = v;
        v = boxMembershipQuery(v, elemRef, call.args[0].value.get());
        // Spill the search target to a stable alloca slot (same pattern as the
        // `in` operator LinkedList path in LlvmBackend_Exprs.cpp #2764).
        llvm::AllocaInst* tgtSlot = entryAlloca(v->getType());
        builder_.CreateStore(v, tgtSlot);
        llvm::AllocaInst* nodeSlot = entryAlloca(ptrTy());
        auto* firstFn = runtime_.declare("bz_llist_first_node", ptrTy(), {ptrTy()});
        auto* nextFn  = runtime_.declare("bz_llist_node_next",  ptrTy(), {ptrTy()});
        // fix #10674 (§28.9 / §28.11, v0.361): the walk reads the element
        // through the runtime's NO-LEND twin for a FUNCTION-typed element —
        // the sibling `Find` arm's #10259 fix, applied to this arm.
        //
        // `bz_llist_node_value_ptr` records a LEND on the list — "a plain copy
        // of the value may be out" — and the lend is STICKY on the list header
        // (`l->fn_lent`). §28.11's element-slot policy puts a function type in
        // the RUNTIME-MANAGED REFERENCE row: the slot holds a reference and
        // gives it back when the slot goes away, and §28.9 makes the function
        // value runtime-managed "regardless of whether they capture". The
        // give-back is `llist_unlink`'s, and it is WITHHELD while the list is
        // lent (`dict_fnval_giveback(lent=true, v)` keeps the cell's reference
        // the value always had — a leak, never a release). So the walk's read
        // withheld the element's give-back FOREVER: the list's later `Clear()`
        // found nothing to release and the closure leaked.
        //
        // The walk does not keep the element past the comparison (§8.3's
        // default for a function value is reference identity, so the compare
        // is a pointer comparison and runs no user code), so it reads through
        // the twin that records NO lend and takes the element's reference for
        // the duration of the comparison — the "reference out" discipline of
        // §28.11, the same one `s.First!()`'s chain call already takes.
        //
        // MEASURED on this fix's parent (r30-c1 @ caba543b5): the issue's
        // repro (`p43_contains.bzl`, 200 iterations) leaks 15,200 B in 600
        // allocations; the walk alone is the whole of it (`AddLast` + `Clear`
        // with no read, `p25_addlast_only.bzl`, is clean).
        const bool llFnElemSlot = isSeqFnValueSlotPaired(recvTy);
        auto* valFn = runtime_.declare(llFnElemSlot ? "bz_llist_node_value_ptr_tracked"
                                                     : "bz_llist_node_value_ptr",
                                       ptrTy(), {ptrTy()});
        auto* nullP = llvm::ConstantPointerNull::get(ptrTy());
        llvm::Value* firstNode = builder_.CreateCall(firstFn, {recv}, "llc.first");
        builder_.CreateStore(firstNode, nodeSlot);
        auto* condBB  = llvm::BasicBlock::Create(llvm_, "llc.c",  currentFn_);
        auto* bodyBB  = llvm::BasicBlock::Create(llvm_, "llc.b",  currentFn_);
        auto* foundBB = llvm::BasicBlock::Create(llvm_, "llc.f",  currentFn_);
        auto* nextBB  = llvm::BasicBlock::Create(llvm_, "llc.n",  currentFn_);
        auto* endBB   = llvm::BasicBlock::Create(llvm_, "llc.e",  currentFn_);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(condBB);
        llvm::Value* curNode = builder_.CreateLoad(ptrTy(), nodeSlot, "llc.cur");
        builder_.CreateCondBr(
            builder_.CreateICmpNE(curNode, nullP, "llc.nnull"),
            bodyBB, endBB);
        builder_.SetInsertPoint(bodyBB);
        llvm::Value* vp = builder_.CreateCall(valFn, {curNode}, "llc.vp");
        llvm::Value* el = builder_.CreateLoad(elemLLTy, vp, "llc.el");
        llvm::Value* tgt = builder_.CreateLoad(v->getType(), tgtSlot, "llc.tgt");
        // fix #10674 (§28.9 / §28.11, v0.361): the walk's own reference of the
        // element, for the duration of the comparison — the twin that records
        // no lend is the one a reader that takes a reference of its own reads
        // through (the same discipline `s.First!()`'s chain call takes).
        if (llFnElemSlot) refs_->emitClosureRetain(el);
        llvm::Value* eq = emitRemoveElementEquality(el, tgt, elemRef, llElemIsClass);
        if (llFnElemSlot) refs_->emitClosureRelease(el);
        if (!eq) return nullptr;
        builder_.CreateCondBr(eq, foundBB, nextBB);
        builder_.SetInsertPoint(foundBB);
        builder_.CreateBr(endBB);
        builder_.SetInsertPoint(nextBB);
        llvm::Value* nxt = builder_.CreateCall(nextFn, {curNode}, "llc.next");
        builder_.CreateStore(nxt, nodeSlot);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(endBB);
        auto* phi = builder_.CreatePHI(i1(), 2, "llc.result");
        phi->addIncoming(builder_.getTrue(),  foundBB);
        phi->addIncoming(builder_.getFalse(), condBB);
        releaseBorrowedStringQuery(call.args[0].value.get(), ownedStrQuery);
        // fix #6388 (§28.3 *Unbound owned temporaries*, §28.9, stdlib §4.6/§4.7,
        // v0.338): the walk above is a BORROWING use of the receiver — it reads
        // elements and compares them, handing back a bool that retains no
        // reference into the list. §28.3 lists "the receiver of a further call"
        // as a borrowing use and disposes such a temporary "at the end of the
        // full expression in which it is produced, after every use of it within
        // that expression has completed"; the walk is complete and the phi
        // holds only constants, so the backing is dead from here on.
        //
        // The SAME helper, on the SAME gate, that the sibling `Count` arm above
        // (line 3975) already calls for exactly this receiver — `LinkedList` is
        // in `isPlainBuiltinCollectionHead`, so `isUnboundOwnedBorrowingArrayCallExpr`
        // admits the `owned`-returning `f.Make()` receiver and
        // `freeUnboundOwnedBorrowingArrayTemp`'s `freeIsLlist` arm frees the
        // `bz_llist_t*` with `bz_llist_free`. This arm was simply missing the
        // call: `Count`, `Sum`, `Any`, `First`, `Last`, `Max`, `ToArray` and
        // `FirstOrNull` are all clean at 0 B on this tree, `Contains` alone is
        // not. MEASURED on this fix's parent, 101 iterations,
        // `f.Make().Contains(2)` over a 3-element producer leaks 14,140 B in 404
        // allocations (`bz_llist_alloc`, bezel_runtime_collections.cpp:1887 plus
        // `bz_llist_add_last` nodes); `bz_llist_free` is emitted 0 times there
        // and once here.
        //
        // NO-OP for every receiver that has an owner of its own (a named local,
        // a field, a parameter, a `move`) — those are not unbound temporaries,
        // so the helper never matches and no use-after-free is possible. The
        // `OwningLinkedList` receiver is excluded by construction
        // (`isPlainBuiltinCollectionHead` excludes the `Owning*` family, which
        // owes an element CASCADE rather than a backing free, and is freed by
        // `freeUnboundOwnedOwningCollectionTemp`). The element disposer is null
        // for a borrowing `LinkedList<T>`: `bz_llist_free`'s second argument
        // walks the node values, and a borrowing list's slots are borrows the
        // caller does not own (stdlib §4.6/§5).
        freeUnboundOwnedBorrowingArrayTemp(ma->target.get(), recv, recvTy);
        return phi;
    }
    // #6380 (§28.3 *unbound owned temporaries*, §28.9, stdlib §4.6/§4.7,
    // v0.338): this function lowers the RECEIVER before it knows whether the
    // member is one of its arms, so a member it does NOT implement (`Sum`,
    // `Any`, `First`, `Max`, …) falls to here having already emitted the
    // receiver's IR. Returning nullptr hands the call to the next handler
    // (`tryLowerCollectionInstanceCall` → `typeCall`, Calls2.cpp), which lowers
    // the SAME receiver expression AGAIN. For an unbound `owned` temporary that
    // double evaluation produces two objects and reclaims neither — MEASURED on
    // this fix's parent, `f.Make().Sum()` over a `LinkedList<int>` allocated
    // 202 lists (`bz_llist_alloc`, gdb breakpoint count) across 101 iterations
    // and leaked 101 of them, 28,280 B; the lazyTerminal ownership transfer this
    // commit adds reclaims one of the two, leaving the other 14,140 B, and the
    // reclaim below closes it.
    //
    // The SAME helper the §5 eager array terminal arms and the `_ :=` discard
    // use, gated on the same unbound-temporary population, so it is a no-op for
    // every receiver that has an owner of its own (a named local, a field, a
    // parameter, a `move`) — those are discharged by that owner, and freeing
    // one here would be a use-after-free. It runs only when this handler has
    // produced nothing, so no value it still needs is released.
    //
    // NARROW: this is the fall-through path — the member is not one of this
    // handler's arms at all. The `return nullptr` sites INSIDE an arm (a
    // lowering that failed part-way) abandon `recv` the same way and are NOT
    // covered here.
    freeUnboundOwnedBorrowingArrayTemp(ma->target.get(), recv, recvTy);
    return nullptr;
}


// §4.15 (#549): lower Array<T>.AsSpan()/AsReadOnlySpan() constructor overloads
// and ArraySpan<T>/ReadOnlyArraySpan<T> instance method calls.
//
// LLVM representation: { ptr source, i32 start, i32 length }
//   source — the underlying bz_array_t* pointer (borrowed; never freed by the span)
//   start  — the offset into the array (first element of the view)
//   length — the number of elements in the view
//
// The span is a by-value record (no heap allocation).  Disposing the span does
// NOT free the source array.  Per §4.15: "The `Source` field carries a borrow
// of the array; per the borrow-bearing-record rule, the span's lifetime is
// bounded by the source's lifetime."
//
// Overloads:
//   AsSpan()                  → ArraySpan<T>(arr, 0, arr.Count)
//   AsSpan(start)             → ArraySpan<T>(arr, start, arr.Count - start)
//   AsSpan(start, length)     → ArraySpan<T>(arr, start, length)
//   AsReadOnlySpan()          → ReadOnlyArraySpan<T>(arr, 0, arr.Count)
//   … (same pattern for AsReadOnlySpan overloads)
//
// Instance methods implemented here:
//   Length        → load field 2 (i32), sext to i32 (already i32)
//   IsEmpty       → Length == 0
//   Slice(s,l)    → build new span(Source, Start+s, l)
//   AsReadOnly()  → build ReadOnlyArraySpan with same (Source, Start, Length)
//   IndexOf(v)    → linear scan from Start to Start+Length; return first match
//   Contains(v)   → IndexOf(v) >= 0
//   Fill(v)       → write v into every slot (ArraySpan only)
//   CopyFrom(src) → copy src slots into this span's slots (ArraySpan only)
//   CopyTo(dst)   → copy this span's slots into dst (both span types)
//   Reverse()     → reverse elements in place (ArraySpan only)
//   SequenceEqual → compare pairwise
//
// Deferred (not implemented in this slice; guarded by a clean diagnostic):
//   <none – all declared members are implemented or emit a clear error>
//
// The span indexer get (`span[i]`) and set (`span[i] := v`) are handled in
// lowerCollectionIndexerGet / lowerCollectionIndexerSet in LlvmBackend_Assign.cpp.
// The for-in loop (`for var x in span`) is handled in LlvmBackend_Stmts.cpp.
llvm::Value* Emitter::tryLowerArraySpanCall(const ast::CallExpr& call) {
    LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (!call.callee) return nullptr;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return nullptr;
    const auto& m = ma->member;

    auto* recvTy = ctx_.exprType(*ma->target);
    if (!recvTy || recvTy->kind != sema::TypeRef::Kind::Named ||
        recvTy->declaration)
        return nullptr;
    if (!recvTy->astNode || !recvTy->astNode->name ||
        recvTy->astNode->name->parts.empty())
        return nullptr;
    std::string_view rcn = recvTy->headName();

    // §3.3 (#883, #971 item 1): ReadOnlyStringSpan instance methods (call form).
    // The struct is {string-ptr, i32 start, i32 length}; Length/IsEmpty are field
    // reads and Slice reconstructs a sub-view. The indexer is handled in
    // lowerCollectionIndexerGet (loadCodePoint).
    //
    // The search/compare family lowers to the bz_strspan_* runtime helpers, which
    // take each operand as an explicit (source string, start, len) CODE-POINT
    // triple and compare code point by code point — so the operands' storage
    // widths (§4.6 adaptive 1/2/4 bytes) are irrelevant and may differ. That is
    // the whole reason a span over a string cannot reuse the buffer-backed span
    // machinery (§3.3 "Why a separate type from ReadOnlySpan<char>").
    //
    // §3.3 defines the `string` overloads as "equivalent to calling the
    // ReadOnlyStringSpan overload after value.AsSpan()", so a string operand is
    // passed as the triple (ptr, 0, its code-point length) — the same call, no
    // allocation, no separate runtime entry point.
    if (rcn == "ReadOnlyStringSpan") {
        llvm::Value* spanVal = lowerExpr(*ma->target);
        if (!spanVal) return nullptr;
        auto* spanSt = runtimeTypes_.arraySpanStructType();
        auto* spanSlot = entryAlloca(spanSt);
        builder_.CreateStore(spanVal, spanSlot);
        auto fSrc = [&] { return builder_.CreateLoad(ptrTy(),
            builder_.CreateStructGEP(spanSt, spanSlot, 0), "ss.src"); };
        auto fBase = [&] { return builder_.CreateLoad(i32(),
            builder_.CreateStructGEP(spanSt, spanSlot, 1), "ss.st"); };
        auto fLen = [&] { return builder_.CreateLoad(i32(),
            builder_.CreateStructGEP(spanSt, spanSlot, 2), "ss.len"); };
        if (m == "Length" && call.args.empty()) return fLen();
        if (m == "IsEmpty" && call.args.empty())
            return builder_.CreateICmpEQ(fLen(), builder_.getInt32(0), "ss.empty");
        // §3.3: Slice(start, length), and — since v0.195 — Slice(start), which is
        // `Slice(start, Length - start)`. The one-arg form previously fell out of
        // this branch to `return nullptr`, leaving the result local undefined
        // (an accept-trap: it compiled and produced garbage at run time).
        if (m == "Slice" && (call.args.size() == 1 || call.args.size() == 2) &&
            call.args[0].value &&
            (call.args.size() == 1 || call.args[1].value)) {
            // #2614 / §7.4: a flow-narrowed `int?` start/length is admitted by
            // sema as the non-nullable `int` parameter but still lowers to its
            // {i8,i32} box; unwrap before the trunc below, which would otherwise
            // emit `trunc {i8,i32} to i32` and fail verifyModule.
            llvm::Value* st = unwrapNarrowedNullableOperand(
                lowerExpr(*call.args[0].value), call.args[0].value.get());
            if (!st) return nullptr;
            if (!st->getType()->isIntegerTy(32))
                st = builder_.CreateTrunc(st, i32());
            llvm::Value* b = fBase();
            llvm::Value* L = fLen();
            emitGuardThrow(builder_.CreateOr(
                builder_.CreateICmpSLT(st, builder_.getInt32(0)),
                builder_.CreateICmpSGT(st, L)), "IndexOutOfRangeException");
            llvm::Value* avail = builder_.CreateSub(L, st);
            llvm::Value* sl = avail;   // v0.195 one-arg form: to the end
            if (call.args.size() == 2) {
                sl = unwrapNarrowedNullableOperand(
                    lowerExpr(*call.args[1].value), call.args[1].value.get());
                if (!sl) return nullptr;
                if (!sl->getType()->isIntegerTy(32))
                    sl = builder_.CreateTrunc(sl, i32());
                emitGuardThrow(builder_.CreateOr(
                    builder_.CreateICmpSLT(sl, builder_.getInt32(0)),
                    builder_.CreateICmpSGT(sl, avail)), "IndexOutOfRangeException");
            }
            return buildArraySpan(fSrc(), builder_.CreateAdd(b, st), sl);
        }
        // §3.3 Materialization: ToString() → a fresh string holding the span's
        // code points. bz_str_substring already slices a source string by
        // code-point index at the narrowest storage width that fits the result,
        // which is exactly this operation; it mints at rc := 1, and
        // isPlusOneStringProducer records that so the consumer transfers rather
        // than retains. (§3.3 permits returning the source itself when the span
        // covers all of it; always materializing is the simpler correct choice.)
        if (m == "ToString" && call.args.empty()) {
            auto* fn = runtime_.declare("bz_str_substring", ptrTy(), {ptrTy(), i64(), i64()});
            return builder_.CreateCall(
                fn, {fSrc(), builder_.CreateSExt(fBase(), i64(), "ss.ts.st"),
                     builder_.CreateSExt(fLen(), i64(), "ss.ts.len")},
                "ss.tostr");
        }
        // The search/compare family. Sema has already rejected every operand
        // shape §3.3 does not declare, so exactly one of the three cases below
        // applies to a well-typed call.
        if ((m == "IndexOf" || m == "Contains" || m == "StartsWith" ||
             m == "EndsWith" || m == "SequenceEqual") &&
            call.args.size() == 1 && call.args[0].value) {
            const auto* at = ctx_.exprType(*call.args[0].value);
            bool argIsChar = at && at->kind == sema::TypeRef::Kind::Primitive &&
                             at->primitive == sema::PrimitiveType::Char;
            bool argIsString = at && at->kind == sema::TypeRef::Kind::Primitive &&
                               at->primitive == sema::PrimitiveType::String;
            llvm::Value* selfSrc = fSrc();
            llvm::Value* selfSt  = builder_.CreateSExt(fBase(), i64(), "ss.q.st");
            llvm::Value* selfLen = builder_.CreateSExt(fLen(), i64(), "ss.q.len");
            // §3.3: IndexOf(char) / Contains(char) — the code-point scan. These
            // are the ONLY two methods with a char overload.
            if (argIsChar) {
                llvm::Value* cp = lowerExpr(*call.args[0].value);
                if (!cp) return nullptr;
                if (!cp->getType()->isIntegerTy(32))
                    cp = builder_.CreateZExtOrTrunc(cp, i32());
                auto* fn = runtime_.declare("bz_strspan_indexof_cp", i32(),
                                            {ptrTy(), i64(), i64(), i32()});
                llvm::Value* idx = builder_.CreateCall(
                    fn, {selfSrc, selfSt, selfLen, cp}, "ss.iofc");
                if (m == "Contains")
                    return builder_.CreateICmpSGE(idx, builder_.getInt32(0),
                                                  "ss.hasc");
                return idx;
            }
            // The needle's (source, start, len) triple: a string operand is the
            // whole string (start 0), a span operand is its own sub-range.
            llvm::Value* nSrc = nullptr;
            llvm::Value* nSt  = nullptr;
            llvm::Value* nLen = nullptr;
            if (argIsString) {
                nSrc = lowerExpr(*call.args[0].value);
                if (!nSrc) return nullptr;
                nSt  = builder_.getInt64(0);
                // -1 = the BZ_STRSPAN_WHOLE sentinel: "the whole string",
                // resolved inside the runtime helper AFTER its null guard.
                // Reading the length here instead (loadStringLen) would
                // dereference the operand, and the builtin string-method surface
                // still admits an un-narrowed `string?` argument — the sibling
                // `"h".IndexOf(nullString)` compiles today and returns -1 rather
                // than faulting, so this family must not fault either.
                nLen = builder_.getInt64(-1);
            } else {
                llvm::Value* nv = lowerExpr(*call.args[0].value);
                if (!nv || !nv->getType()->isStructTy()) return nullptr;
                auto* nSlot = entryAlloca(spanSt);
                builder_.CreateStore(nv, nSlot);
                nSrc = builder_.CreateLoad(ptrTy(),
                    builder_.CreateStructGEP(spanSt, nSlot, 0), "ss.n.src");
                nSt = builder_.CreateSExt(builder_.CreateLoad(i32(),
                    builder_.CreateStructGEP(spanSt, nSlot, 1)), i64(), "ss.n.st");
                nLen = builder_.CreateSExt(builder_.CreateLoad(i32(),
                    builder_.CreateStructGEP(spanSt, nSlot, 2)), i64(), "ss.n.len");
            }
            auto callSpanFn = [&](const char* name) {
                auto* fn = runtime_.declare(name, i32(),
                                            {ptrTy(), i64(), i64(), ptrTy(), i64(), i64()});
                return builder_.CreateCall(
                    fn, {selfSrc, selfSt, selfLen, nSrc, nSt, nLen}, "ss.q");
            };
            // §3.3: Contains(value) is defined as IndexOf(value) >= 0.
            if (m == "IndexOf") return callSpanFn("bz_strspan_indexof");
            if (m == "Contains")
                return builder_.CreateICmpSGE(callSpanFn("bz_strspan_indexof"),
                                              builder_.getInt32(0), "ss.has");
            const char* fnName = m == "StartsWith" ? "bz_strspan_startswith"
                               : m == "EndsWith"   ? "bz_strspan_endswith"
                                                   : "bz_strspan_seqequal";
            return builder_.CreateTrunc(callSpanFn(fnName), i1(), "ss.qb");
        }
        return nullptr;
    }

    // Helper: get the element size for a span over Array<T>.
    // Uses recvTy->genericArgs[0] (the element type T of the span).
    auto spanElemSize = [&]() -> int64_t {
        if (recvTy->genericArgs.empty() || !recvTy->genericArgs[0]) return 8;
        return collectionElemSize(recvTy);
    };
    auto spanElemTy = [&]() -> llvm::Type* {
        if (recvTy->genericArgs.empty() || !recvTy->genericArgs[0]) return i32();
        llvm::Type* t = lowerTypeRef(recvTy->genericArgs[0]);
        return t ? t : i32();
    };

    // -----------------------------------------------------------------------
    // Array<T>.AsSpan() / AsReadOnlySpan() — construct a span from an array.
    // §4.14 / #636: OwningBuffer<T> uses the same bz_array_t* backing as
    // Array<T>, so OwningBuffer<T>.AsSpan() / AsReadOnlySpan() lower identically.
    // The resulting span struct is { ptr source, i32 start, i32 length } —
    // the same bz.arrayspan used for ArraySpan<T> / ReadOnlyArraySpan<T>.
    // Previously a duplicate path in tryLowerSerializationCall handled only
    // the byte-element case and lacked bounds checks; delegating here closes
    // that gap and gives a single, element-width–correct lowering for all T.
    // -----------------------------------------------------------------------
    if ((rcn == "Array" || rcn == "OwningBuffer") &&
        (m == "AsSpan" || m == "AsReadOnlySpan")) {
        // The span element type and size are those of the array (genericArgs[0]).
        llvm::Value* arr = lowerExpr(*ma->target);
        if (!arr) return nullptr;
        auto* lenFn = runtime_.declare("bz_array_len", i64(), {ptrTy()});
        llvm::Value* count64 = builder_.CreateCall(lenFn, {arr}, "arr.count");
        llvm::Value* count = builder_.CreateTrunc(count64, i32(), "arr.count32");
        // No-arg form: full array [0, Count)
        if (call.args.empty()) {
            return buildArraySpan(arr, builder_.getInt32(0), count);
        }
        // §4.14 (#746 R41-J): AsSpan(r: Range<int>) — Start = r.Start, Length =
        // the range's element count (End - Start + 1 inclusive, End - Start
        // half-open). Previously the Range fell into the (start) form below,
        // which read only its low bound and set Length = Count - Start, ignoring
        // the End entirely (and never bounds-checking it).
        if (call.args.size() == 1 && call.args[0].value &&
            isRangeType(ctx_.exprType(*call.args[0].value))) {
            llvm::Value* rv = lowerExpr(*call.args[0].value);
            if (!rv || !rv->getType()->isStructTy()) return nullptr;
            llvm::Value* lo = builder_.CreateTrunc(
                builder_.CreateExtractValue(rv, {0u}), i32(), "sp.r.lo");
            llvm::Value* hi = builder_.CreateTrunc(
                builder_.CreateExtractValue(rv, {1u}), i32(), "sp.r.hi");
            llvm::Value* incl = builder_.CreateTrunc(
                builder_.CreateExtractValue(rv, {3u}), i1(), "sp.r.incl");
            llvm::Value* span0 = builder_.CreateSub(hi, lo, "sp.r.span");
            llvm::Value* len = builder_.CreateSelect(
                incl, builder_.CreateAdd(span0, builder_.getInt32(1)), span0,
                "sp.r.len");
            // bounds: Start ∈ [0, Count], len ≥ 0, Start+len ∈ [0, Count].
            llvm::Value* startNeg =
                builder_.CreateICmpSLT(lo, builder_.getInt32(0));
            llvm::Value* lenNeg =
                builder_.CreateICmpSLT(len, builder_.getInt32(0));
            llvm::Value* endOOB =
                builder_.CreateICmpSGT(builder_.CreateAdd(lo, len), count);
            emitGuardThrow(
                builder_.CreateOr(builder_.CreateOr(startNeg, lenNeg), endOOB),
                "IndexOutOfRangeException");
            return buildArraySpan(arr, lo, len);
        }
        // (start) form: [start, Count)
        if (call.args.size() == 1 && call.args[0].value) {
            llvm::Value* start = lowerExpr(*call.args[0].value);
            if (!start) return nullptr;
            if (!start->getType()->isIntegerTy(32))
                start = builder_.CreateTrunc(start, i32());
            // bounds check: start must be in [0, Count]
            llvm::Value* startNeg = builder_.CreateICmpSLT(
                start, builder_.getInt32(0), "span.stneg");
            llvm::Value* startOOB = builder_.CreateICmpSGT(
                start, count, "span.stoob");
            emitGuardThrow(builder_.CreateOr(startNeg, startOOB),
                           "IndexOutOfRangeException");
            llvm::Value* len = builder_.CreateSub(count, start, "span.len");
            return buildArraySpan(arr, start, len);
        }
        // (start, length) form — also handles Range<int> (deferred; treat as 2-arg)
        if (call.args.size() == 2 && call.args[0].value && call.args[1].value) {
            llvm::Value* start = lowerExpr(*call.args[0].value);
            llvm::Value* len   = lowerExpr(*call.args[1].value);
            if (!start || !len) return nullptr;
            if (!start->getType()->isIntegerTy(32))
                start = builder_.CreateTrunc(start, i32());
            if (!len->getType()->isIntegerTy(32))
                len = builder_.CreateTrunc(len, i32());
            // bounds check: start ∈ [0, Count], len ∈ [0, Count-start]
            llvm::Value* startNeg = builder_.CreateICmpSLT(
                start, builder_.getInt32(0));
            llvm::Value* startOOB = builder_.CreateICmpSGT(start, count);
            emitGuardThrow(builder_.CreateOr(startNeg, startOOB),
                           "IndexOutOfRangeException");
            llvm::Value* avail = builder_.CreateSub(count, start);
            llvm::Value* lenNeg  = builder_.CreateICmpSLT(
                len, builder_.getInt32(0));
            llvm::Value* lenOOB  = builder_.CreateICmpSGT(len, avail);
            emitGuardThrow(builder_.CreateOr(lenNeg, lenOOB),
                           "IndexOutOfRangeException");
            return buildArraySpan(arr, start, len);
        }
        return nullptr;
    }

    // -----------------------------------------------------------------------
    // ArraySpan<T> / ReadOnlyArraySpan<T> (§4.15, borrowing) and
    // Span<T> / ReadOnlySpan<T> (§4.14, owning over OwningBuffer) instance method
    // calls. All four share the bz.arrayspan layout, so the read-only / value
    // surface (Length, IsEmpty, Slice, IndexOf, Contains, SequenceEqual,
    // AsReadOnly, CopyTo, CopyFrom, Fill, Reverse) lowers identically. The owning
    // Span<classT> additionally exposes Clear / MoveFrom / MoveTo (§4.14).
    // -----------------------------------------------------------------------
    if (rcn != "ArraySpan" && rcn != "ReadOnlyArraySpan" &&
        rcn != "Span" && rcn != "ReadOnlySpan") return nullptr;
    bool isWritable   = (rcn == "ArraySpan" || rcn == "Span");
    bool isOwningSpan = (rcn == "Span");

    llvm::Value* spanVal = lowerExpr(*ma->target);
    if (!spanVal) return nullptr;

    // Spill the span value to an alloca once so repeated GEPs are stable.
    auto* spanSt = runtimeTypes_.arraySpanStructType();
    auto* spanSlot = entryAlloca(spanSt);
    builder_.CreateStore(spanVal, spanSlot);
    auto loadSource = [&]() {
        return builder_.CreateLoad(ptrTy(),
            builder_.CreateStructGEP(spanSt, spanSlot, 0), "sp.src");
    };
    auto loadStart = [&]() {
        return builder_.CreateLoad(i32(),
            builder_.CreateStructGEP(spanSt, spanSlot, 1), "sp.st");
    };
    auto loadLen = [&]() {
        return builder_.CreateLoad(i32(),
            builder_.CreateStructGEP(spanSt, spanSlot, 2), "sp.len");
    };

    // #602 / §28.11 v0.134: hoist one element-slot policy lookup for ArraySpan
    // operations that need per-element equality (IndexOf / Contains /
    // SequenceEqual). Spans are always in the borrowing family (they never own
    // elements — §4.15: "the span's lifetime is bounded by the source").
    const sema::TypeRef* spanElemRef =
        (recvTy && !recvTy->genericArgs.empty()) ? recvTy->genericArgs[0] : nullptr;
    const ElementPolicy spanElemPol =
        elementPolicyFor(spanElemRef, /*owningFamily=*/false);
    // spanElemIsClass: class-or-interface element — per §28.11 v0.135 fix #619.
    // elementPolicyFor returns ClassBorrow for interface elements (spans are always
    // borrowing — §4.15). collectionElemIsClass is also widened.
    bool spanElemIsClass =
        spanElemPol.cat == ElementPolicy::Category::ClassOwned ||
        spanElemPol.cat == ElementPolicy::Category::ClassBorrow;
    // fix #6557 (§28.9 / §28.11, v0.357): a span is a view over an `Array<T>`,
    // and since #6557 an `Array<DictionaryEntry<string, V>>` may be STAMPED — it
    // co-owns one reference on the Key of every slot (`str_key_esz`). A span
    // write that replaces a whole slot (`Fill`, `CopyTo`, `CopyFrom`) is then an
    // indexer store in all but name, and it has to keep that count exact: a raw
    // store through `bz_array_ptr_at` would leave the array releasing, at free,
    // a Key it never took (MEASURED before this arm existed: `refcount
    // over-release (string)` on `es.AsSpan().Fill(e)`). For such an element the
    // write goes through `bz_array_set`, whose stamped path is
    // take(incoming) -> copy -> release(displaced) and whose unstamped path is
    // the same byte copy the raw store was. The span's own indexer setter
    // already stores through `bz_array_set`; `Reverse` is a permutation and
    // moves no reference.
    // fix #8386 (§28.9, v0.357): likewise an array of records with string
    // components, which `lowerNew` stamps with the embedded-string thunks.
    const bool spanSlotMayBeCoOwned =
        isDictEntryStringKeyTypeRef(resolveTypeParamRef(spanElemRef)) ||
        isRecordWithStringFieldsTypeRef(resolveTypeParamRef(spanElemRef));
    auto storeSpanSlot = [&](llvm::Value* arr, llvm::Value* absIdx,
                             llvm::Value* slotPtr, llvm::Value* valPtr,
                             llvm::Type* valTy, int64_t esz) {
        // `valPtr` addresses the incoming element (never the destination slot
        // itself: callers pass a private temporary).
        if (spanSlotMayBeCoOwned) {
            auto* setFn = runtime_.declare("bz_array_set", llvm::Type::getVoidTy(llvm_),
                                           {ptrTy(), i64(), ptrTy(), i64()});
            builder_.CreateCall(setFn,
                {arr, absIdx, valPtr, builder_.getInt64(esz)});
            return;
        }
        builder_.CreateStore(builder_.CreateLoad(valTy, valPtr), slotPtr);
    };

    // -- ToString ---------------------------------------------------------------
    // fix #2661 (spec §8.5, v0.252): the §8.5 positional-record default, which
    // §8.5 states is generated for "**every** type of the applicable kind,
    // wherever declared — user modules and the standard library alike". Was an
    // ACCEPT-TRAP: sema typed the call `string` (the universal-ToString rule)
    // and nothing lowered it, so the enclosing statement was silently dropped
    // (#2311 measured `Console.WriteLine(sp.ToString())` printing nothing, exit
    // 0, no diagnostic). #2311's holding position was a deferral diagnostic;
    // this is the lowering that replaces it. Delegates to the ONE renderer the
    // §18.5 interpolation hole and the boxed §4.16 receiver also use, so the
    // three spellings of this default cannot drift.
    if (m == "ToString" && call.args.empty())
        return emitSpanToString(spanVal, rcn);

    // -- Length / IsEmpty -------------------------------------------------------
    if (m == "Length" && call.args.empty()) {
        return loadLen();  // i32
    }
    if (m == "IsEmpty" && call.args.empty()) {
        return builder_.CreateICmpEQ(loadLen(), builder_.getInt32(0), "sp.empty");
    }

    // -- Slice(start: int, length: int) / Slice(start: int) --------------------
    // stdlib §4.14/§4.15: both overloads, on all four buffer/array-backed spans.
    // The v0.195 one-arg form is defined as `Slice(start, Length - start)`.
    //
    // #2312: this branch required `args.size() == 2`, so the one-arg form fell
    // through to the function's `return nullptr` and its value was never
    // produced — the enclosing statement was silently DROPPED (verified on
    // e87d868: `Console.WriteLine(ros.Slice(2).Length…)` printed nothing, and
    // `return ros.Slice(2).Length` returned 0 instead of 3, with `bezelc`
    // exiting 0 either way). Modelled on the ReadOnlyStringSpan.Slice site
    // above, which #971/9036830 already fixed the same way.
    //
    // THE OPERAND PRECONDITION, and where it does and does NOT come from.
    // `checkBuiltinSpanCallArgs` (#2614) rejects a PRIMITIVE operand that is not
    // assignable to `int` (including an un-narrowed `int?`), and sema's span
    // `Slice` typing branch now rejects every arity other than 1 or 2. Neither
    // rejects a NON-primitive operand: `span.Slice(r: Range<int>)` is undeclared
    // in §4.14/§4.15 but is accepted today and relied on by the ownership suite
    // (consume_site_freeze_span_1726 / _reassign_1741), so rejecting it would be
    // a false reject outside this issue's scope — filed, not swept in.
    //
    // Therefore the trunc below may NOT assume an integer, and the explicit
    // `isIntegerTy()` tests are load-bearing rather than defensive: they return
    // null instead of emitting `trunc {i32,i32} to i32` and truncating a struct
    // into a plausible-looking start index — which is the same
    // silent-wrong-value class this issue is about, one level down. Do not drop
    // them on the assumption that sema has already filtered the operand.
    //
    // ⚠ RETURNING NULL IS NOT RELIABLY LOUD, and an earlier version of this
    // comment claimed it was. The #2434/#2491 `internal:` notes are emitted
    // ONLY from local-decl-shaped and return-shaped positions —
    // LlvmBackend_Setup.cpp:9408, LlvmBackend_Stmts.cpp:1909 and :6319,
    // LlvmBackend_Calls2.cpp:8891, LlvmBackend_Assign.cpp:3472 — and NONE of
    // them covers an expression-statement or a call-argument position. In those
    // positions a null simply drops the enclosing statement with no diagnostic
    // at all and `bezelc` still exits 0, which is exactly the #2312 symptom this
    // branch was written to fix (`Console.WriteLine(ros.Slice(2).Length…)`
    // printed nothing). So a null here is the LEAST-BAD available outcome, not a
    // loud one: it forecloses the miscompile but does not guarantee a
    // diagnostic. #2662 tracks giving the Range operand a real answer.
    if (m == "Slice" && (call.args.size() == 1 || call.args.size() == 2) &&
        call.args[0].value &&
        (call.args.size() == 1 || call.args[1].value)) {
        llvm::Value* src  = loadSource();
        llvm::Value* base = loadStart();
        llvm::Value* slen = loadLen();
        // #2614 / §7.4: unwrap a flow-narrowed `int?` start/length to its bare
        // payload before the truncs below — see the ReadOnlyStringSpan.Slice
        // site above; identical shape, identical defect.
        // Lower BOTH operands before any guard, preserving the pre-#2312
        // left-to-right argument-evaluation order of the two-arg form: a side
        // effect in `length` must still happen before an out-of-range `start`
        // throws, exactly as it did before this branch grew the one-arg case.
        llvm::Value* start = unwrapNarrowedNullableOperand(
            lowerExpr(*call.args[0].value), call.args[0].value.get());
        if (!start || !start->getType()->isIntegerTy()) return nullptr;
        llvm::Value* explicitLen = nullptr;
        if (call.args.size() == 2) {
            explicitLen = unwrapNarrowedNullableOperand(
                lowerExpr(*call.args[1].value), call.args[1].value.get());
            if (!explicitLen || !explicitLen->getType()->isIntegerTy())
                return nullptr;
            if (!explicitLen->getType()->isIntegerTy(32))
                explicitLen = builder_.CreateTrunc(explicitLen, i32());
        }
        if (!start->getType()->isIntegerTy(32))
            start = builder_.CreateTrunc(start, i32());
        // bounds check against this span's length
        llvm::Value* startNeg = builder_.CreateICmpSLT(start, builder_.getInt32(0));
        llvm::Value* startOOB = builder_.CreateICmpSGT(start, slen);
        emitGuardThrow(builder_.CreateOr(startNeg, startOOB),
                       "IndexOutOfRangeException");
        llvm::Value* avail = builder_.CreateSub(slen, start);
        // v0.195 one-arg form: to the end of the span. `avail` is exactly
        // `Length - start`, and the guard above has established
        // `0 <= start <= Length`, so it is in range by construction and needs
        // no second bounds check.
        llvm::Value* slen2 = avail;
        if (explicitLen) {
            slen2 = explicitLen;
            llvm::Value* slen2Neg = builder_.CreateICmpSLT(slen2, builder_.getInt32(0));
            llvm::Value* slen2OOB = builder_.CreateICmpSGT(slen2, avail);
            emitGuardThrow(builder_.CreateOr(slen2Neg, slen2OOB),
                           "IndexOutOfRangeException");
        }
        llvm::Value* newStart = builder_.CreateAdd(base, start, "sl.newst");
        return buildArraySpan(src, newStart, slen2);
    }

    // -- AsReadOnly(): ArraySpan<T> → ReadOnlyArraySpan<T> -------------------
    if (m == "AsReadOnly" && isWritable && call.args.empty()) {
        // Same bit pattern; the type distinction is static only (§4.15).
        return spanVal;  // struct value is identical for both span types
    }

    // -- IndexOf(value: T) → int -----------------------------------------------
    if (m == "IndexOf" && call.args.size() == 1 && call.args[0].value) {
        llvm::Value* v = lowerExpr(*call.args[0].value);
        if (!v) return nullptr;
        // fix #4619 (§8.6/§25.2/§8.4, v0.307): §8.6-box a bare-value-typed
        // query into the Object/interface element slot ONCE, before the scan —
        // see `boxMembershipQuery` (LlvmBackend_Layout.cpp).
        // fix #8648 (§17.5, §28.9, v0.357): a +1 string query is borrowed by
        // the scan and released after it (`releaseBorrowedStringQuery`).
        llvm::Value* const ownedStrQuery = v;
        v = boxMembershipQuery(v, spanElemRef, call.args[0].value.get());
        int64_t esz = spanElemSize();
        llvm::Type* ety = spanElemTy();
        llvm::Value* src  = loadSource();
        llvm::Value* base = loadStart();
        llvm::Value* slen = loadLen();
        // idx32 = 0; loop while idx32 < slen
        auto* ptrAtFn = runtime_.declare("bz_array_ptr_at", ptrTy(), {ptrTy(), i64(), i64()});
        auto* idxSlot = entryAlloca(i32());
        builder_.CreateStore(builder_.getInt32(0), idxSlot);
        auto* condBB  = llvm::BasicBlock::Create(llvm_, "iof.c", currentFn_);
        auto* bodyBB  = llvm::BasicBlock::Create(llvm_, "iof.b", currentFn_);
        auto* foundBB = llvm::BasicBlock::Create(llvm_, "iof.f", currentFn_);
        auto* nextBB  = llvm::BasicBlock::Create(llvm_, "iof.n", currentFn_);
        auto* endBB   = llvm::BasicBlock::Create(llvm_, "iof.e", currentFn_);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(condBB);
        llvm::Value* idx32 = builder_.CreateLoad(i32(), idxSlot, "iof.i");
        builder_.CreateCondBr(
            builder_.CreateICmpSLT(idx32, slen), bodyBB, endBB);
        builder_.SetInsertPoint(bodyBB);
        llvm::Value* absIdx = builder_.CreateAdd(
            builder_.CreateSExt(base, i64()),
            builder_.CreateSExt(idx32, i64()), "iof.ai");
        llvm::Value* ep = builder_.CreateCall(ptrAtFn,
            {src, absIdx, builder_.getInt64(esz)}, "iof.ep");
        llvm::Value* el = builder_.CreateLoad(ety, ep, "iof.el");
        // #602 / §28.11 v0.134: spanElemRef and spanElemIsClass from policy hoist.
        llvm::Value* eq = emitRemoveElementEquality(el, v,
            spanElemRef, spanElemIsClass);
        if (!eq) return nullptr;
        builder_.CreateCondBr(eq, foundBB, nextBB);
        builder_.SetInsertPoint(nextBB);
        builder_.CreateStore(
            builder_.CreateAdd(idx32, builder_.getInt32(1)), idxSlot);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(foundBB);
        builder_.CreateBr(endBB);
        builder_.SetInsertPoint(endBB);
        auto* phi = builder_.CreatePHI(i32(), 2, "iof.r");
        phi->addIncoming(idx32, foundBB);  // found: return current local index
        phi->addIncoming(builder_.getInt32(-1), condBB);  // not found: -1
        releaseBorrowedStringQuery(call.args[0].value.get(), ownedStrQuery);
        return phi;
    }

    // -- Contains(value: T) → bool ---------------------------------------------
    if (m == "Contains" && call.args.size() == 1 && call.args[0].value) {
        // Reuse IndexOf: Contains = IndexOf >= 0
        // Build a synthetic IndexOf call result by inlining the same logic.
        // (Sharing code with the IndexOf path above would require factoring; for
        // clarity we simply check IndexOf's result here via an inline call.)
        // Re-enter tryLowerArraySpanCall with a temporary CallExpr? — too complex.
        // Instead, just inline: emit IndexOf and compare.
        // (This means two code-size copies, but both are inlined; acceptable.)
        llvm::Value* v = lowerExpr(*call.args[0].value);
        if (!v) return nullptr;
        // fix #4619 (§8.6/§25.2/§8.4, v0.307): §8.6-box a bare-value-typed
        // query into the Object/interface element slot ONCE, before the scan —
        // see `boxMembershipQuery` (LlvmBackend_Layout.cpp).
        // fix #8648 (§17.5, §28.9, v0.357): a +1 string query is borrowed by
        // the scan and released after it (`releaseBorrowedStringQuery`).
        llvm::Value* const ownedStrQuery = v;
        v = boxMembershipQuery(v, spanElemRef, call.args[0].value.get());
        int64_t esz = spanElemSize();
        llvm::Type* ety = spanElemTy();
        llvm::Value* src  = loadSource();
        llvm::Value* base = loadStart();
        llvm::Value* slen = loadLen();
        auto* ptrAtFn = runtime_.declare("bz_array_ptr_at", ptrTy(), {ptrTy(), i64(), i64()});
        auto* idxSlot = entryAlloca(i32());
        builder_.CreateStore(builder_.getInt32(0), idxSlot);
        auto* condBB  = llvm::BasicBlock::Create(llvm_, "cnt.c", currentFn_);
        auto* bodyBB  = llvm::BasicBlock::Create(llvm_, "cnt.b", currentFn_);
        auto* foundBB = llvm::BasicBlock::Create(llvm_, "cnt.f", currentFn_);
        auto* nextBB  = llvm::BasicBlock::Create(llvm_, "cnt.n", currentFn_);
        auto* endBB   = llvm::BasicBlock::Create(llvm_, "cnt.e", currentFn_);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(condBB);
        llvm::Value* idx32 = builder_.CreateLoad(i32(), idxSlot, "cnt.i");
        builder_.CreateCondBr(
            builder_.CreateICmpSLT(idx32, slen), bodyBB, endBB);
        builder_.SetInsertPoint(bodyBB);
        llvm::Value* absIdx = builder_.CreateAdd(
            builder_.CreateSExt(base, i64()),
            builder_.CreateSExt(idx32, i64()));
        llvm::Value* ep = builder_.CreateCall(ptrAtFn,
            {src, absIdx, builder_.getInt64(esz)});
        llvm::Value* el = builder_.CreateLoad(ety, ep);
        // #602 / §28.11 v0.134: spanElemRef and spanElemIsClass from policy hoist.
        llvm::Value* eq = emitRemoveElementEquality(el, v,
            spanElemRef, spanElemIsClass);
        if (!eq) return nullptr;
        builder_.CreateCondBr(eq, foundBB, nextBB);
        builder_.SetInsertPoint(nextBB);
        builder_.CreateStore(
            builder_.CreateAdd(idx32, builder_.getInt32(1)), idxSlot);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(foundBB);
        builder_.CreateBr(endBB);
        builder_.SetInsertPoint(endBB);
        auto* phi = builder_.CreatePHI(i1(), 2, "cnt.r");
        phi->addIncoming(builder_.getTrue(),  foundBB);
        phi->addIncoming(builder_.getFalse(), condBB);
        releaseBorrowedStringQuery(call.args[0].value.get(), ownedStrQuery);
        return phi;
    }

    // -- Fill(value: T) — ArraySpan<T> only ------------------------------------
    if (m == "Fill" && isWritable &&
        call.args.size() == 1 && call.args[0].value) {
        llvm::Value* v = lowerExpr(*call.args[0].value);
        if (!v) return nullptr;
        // fix #10570 (§5.1, v0.361): the fill value reaches every slot in the
        // span's DECLARED element type, so it is CONVERTED to it — §5.1's
        // implicit numeric conversion, the SAME shared helper the `.Add` /
        // `.Push` / `.Enqueue` / `.Insert` arms and the indexer setter apply
        // (`coerceArrayElementToElementType`). Without it the fill value kept
        // its SOURCE width and the store into the element-typed slot was a
        // width mismatch (an `int` fill at a `double` element) or a misdecoded
        // read back (MEASURED on the base, r30-c1: `span.Fill(1)` at an
        // `ArraySpan<double>` stored the `int` BITS and the read back decoded
        // them as a `double`).
        v = coerceArrayElementToElementType(v, spanElemRef,
                                            call.args[0].value.get());
        int64_t esz = spanElemSize();
        llvm::Value* src  = loadSource();
        llvm::Value* base = loadStart();
        llvm::Value* slen = loadLen();
        auto* ptrAtFn = runtime_.declare("bz_array_ptr_at", ptrTy(), {ptrTy(), i64(), i64()});
        auto* idxSlot = entryAlloca(i32());
        builder_.CreateStore(builder_.getInt32(0), idxSlot);
        llvm::AllocaInst* fillValSlot = entryAlloca(v->getType());  // fix #6557
        builder_.CreateStore(v, fillValSlot);
        auto* condBB = llvm::BasicBlock::Create(llvm_, "fill.c", currentFn_);
        auto* bodyBB = llvm::BasicBlock::Create(llvm_, "fill.b", currentFn_);
        auto* endBB  = llvm::BasicBlock::Create(llvm_, "fill.e", currentFn_);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(condBB);
        llvm::Value* idx32 = builder_.CreateLoad(i32(), idxSlot, "fill.i");
        builder_.CreateCondBr(
            builder_.CreateICmpSLT(idx32, slen), bodyBB, endBB);
        builder_.SetInsertPoint(bodyBB);
        llvm::Value* absIdx = builder_.CreateAdd(
            builder_.CreateSExt(base, i64()),
            builder_.CreateSExt(idx32, i64()));
        llvm::Value* ep = builder_.CreateCall(ptrAtFn,
            {src, absIdx, builder_.getInt64(esz)});
        // fix #10774 (§28.11 / §28.9 / §4.15, v0.361): a `Fill` writes the
        // ARRAY's slots (§4.15's span is a view over an `Array<T>`), so every
        // slot it replaces is an ARRAY element slot — and §28.11's
        // element-slot policy for the RUNTIME-MANAGED-REFERENCE row (a
        // `string` or a function type) is a PAIR: the store takes a
        // reference of the COLLECTION's own on the element it stores, and the
        // collection's free gives that reference back. The direct `a[i] := v`
        // path applies both halves; the raw store here applied NEITHER, so
        // the array's free-time walk released a reference the slot never took
        // — MEASURED on the base, r30-c1: `sp[0] := v; sp.Fill(v)` on an
        // `Array<string>` aborts with §28.9's "refcount over-release
        // (string)" fatal, and a function value there is a heap-use-after-free.
        //
        // The store is the SHARED helper the two indexer-set sites use
        // (`storeRuntimeManagedElementSlot`) — the same take / give-back pair,
        // spelled once.
        //
        // The take is PER SLOT (the fill writes N slots, and each of them
        // co-owns a reference of its own — the same discipline as N direct
        // `a[0] := v; a[1] := v;` stores), and the DISPLACED slot's
        // co-owned reference is given back by the DISPOSING setter, exactly
        // as the direct indexer-set does.
        //
        // A +1 PRODUCER's single reference is NOT transferred into a slot: it
        // can fill only ONE slot, so the fill RETAINS for every slot
        // (`transferRef = false`) and the producer's own reference is given
        // back after the loop (below) — the call CONSUMED it (§28.3.11's
        // unbound temporary is disposed by its CONSUMER), so the fill owns it.
        {
            const sema::TypeRef* fillElemR = resolveTypeParamRef(spanElemRef);
            const bool fillIsStr = isStringElementTypeRefResolved(fillElemR);
            const bool fillIsFn = !fillIsStr && isFunctionElementTypeRef(fillElemR);
            if (fillIsStr || fillIsFn) {
                llvm::Value* fillVal = builder_.CreateLoad(v->getType(),
                                                           fillValSlot, "fill.v");
                storeRuntimeManagedElementSlot(src, absIdx, fnValueRef(fillVal),
                                               /*valueExpr=*/nullptr,
                                               /*isStringSlot=*/fillIsStr,
                                               /*transferRef=*/false, esz);
            } else {
                // opaque ptr; store writes ety bytes (fix #6557: through
                // bz_array_set when the backing array may co-own the slot's
                // Key)
                storeSpanSlot(src, absIdx, ep, fillValSlot, v->getType(), esz);
            }
        }
        builder_.CreateStore(
            builder_.CreateAdd(idx32, builder_.getInt32(1)), idxSlot);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(endBB);
        // fix #10774 (§28.3.4 / §28.9, v0.361): the CALL CONSUMED a +1
        // PRODUCER's single reference — §28.3.4's producers table makes a
        // runtime-managed `string` producer carry EXACTLY +1 (one reference
        // the consumer discharges once, §28.9), and the fill is the consumer
        // here, so the producer's own release is NOT emitted for it. Every
        // slot the fill wrote holds a reference of its own (the takes above),
        // so the producer's single reference is the fill's to give back —
        // otherwise it is orphaned (a leak of one string per fill).
        //
        // A FUNCTION-typed producer is NOT released here: its reference is
        // disposed by the closure machinery's own cleanup (the managed-value
        // row's producer keeps its own disposal), so the fill's per-slot
        // retains are the slots' references and nothing else owns the
        // producer's.
        if (isStringElementTypeRefResolved(resolveTypeParamRef(spanElemRef)) &&
            isPlusOneStringProducer(call.args[0].value.get())) {
            llvm::Value* fillVal = builder_.CreateLoad(v->getType(), fillValSlot,
                                                       "fill.v");
            refs_->emitReleaseValue(fillVal, RcKind::String, nullptr,
                                    fullExprLoc_);
        }
        return llvm::ConstantInt::get(i32(), 0);  // unit
    }

    // -- CopyTo(destination: ArraySpan<T>) — both span types ------------------
    // -- CopyFrom(source: ReadOnlyArraySpan<T>) — ArraySpan<T> only ----------
    if ((m == "CopyTo" || (m == "CopyFrom" && isWritable)) &&
        call.args.size() == 1 && call.args[0].value) {
        llvm::Value* otherVal = lowerExpr(*call.args[0].value);
        if (!otherVal) return nullptr;
        // Spill the other span to an alloca.
        auto* otherSlot = entryAlloca(spanSt);
        builder_.CreateStore(otherVal, otherSlot);
        llvm::Value* dstSrc  = nullptr, *dstBase = nullptr, *dstLen = nullptr;
        llvm::Value* srcSrc  = nullptr, *srcBase = nullptr, *srcLen = nullptr;
        if (m == "CopyTo") {
            // copy THIS → dst (other)
            srcSrc  = loadSource(); srcBase = loadStart(); srcLen = loadLen();
            dstSrc  = builder_.CreateLoad(ptrTy(),
                builder_.CreateStructGEP(spanSt, otherSlot, 0));
            dstBase = builder_.CreateLoad(i32(),
                builder_.CreateStructGEP(spanSt, otherSlot, 1));
            dstLen  = builder_.CreateLoad(i32(),
                builder_.CreateStructGEP(spanSt, otherSlot, 2));
        } else {
            // CopyFrom: copy other (src) → THIS (dst)
            dstSrc  = loadSource(); dstBase = loadStart(); dstLen = loadLen();
            srcSrc  = builder_.CreateLoad(ptrTy(),
                builder_.CreateStructGEP(spanSt, otherSlot, 0));
            srcBase = builder_.CreateLoad(i32(),
                builder_.CreateStructGEP(spanSt, otherSlot, 1));
            srcLen  = builder_.CreateLoad(i32(),
                builder_.CreateStructGEP(spanSt, otherSlot, 2));
        }
        // lengths must match (§4.15 "lengths must match, else ArgumentException")
        emitGuardThrow(builder_.CreateICmpNE(srcLen, dstLen),
                       "ArgumentException");
        int64_t esz = spanElemSize();
        llvm::Type* ety = spanElemTy();
        auto* ptrAtFn = runtime_.declare("bz_array_ptr_at", ptrTy(), {ptrTy(), i64(), i64()});
        auto* idxSlot = entryAlloca(i32());
        builder_.CreateStore(builder_.getInt32(0), idxSlot);
        llvm::AllocaInst* cpyValSlot = entryAlloca(ety);  // fix #6557
        auto* condBB = llvm::BasicBlock::Create(llvm_, "cpy.c", currentFn_);
        auto* bodyBB = llvm::BasicBlock::Create(llvm_, "cpy.b", currentFn_);
        auto* endBB  = llvm::BasicBlock::Create(llvm_, "cpy.e", currentFn_);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(condBB);
        llvm::Value* idx32 = builder_.CreateLoad(i32(), idxSlot, "cpy.i");
        builder_.CreateCondBr(
            builder_.CreateICmpSLT(idx32, srcLen), bodyBB, endBB);
        builder_.SetInsertPoint(bodyBB);
        llvm::Value* si = builder_.CreateAdd(
            builder_.CreateSExt(srcBase, i64()),
            builder_.CreateSExt(idx32, i64()));
        llvm::Value* di = builder_.CreateAdd(
            builder_.CreateSExt(dstBase, i64()),
            builder_.CreateSExt(idx32, i64()));
        llvm::Value* sp = builder_.CreateCall(ptrAtFn,
            {srcSrc, si, builder_.getInt64(esz)});
        llvm::Value* dp = builder_.CreateCall(ptrAtFn,
            {dstSrc, di, builder_.getInt64(esz)});
        llvm::Value* val = builder_.CreateLoad(ety, sp);
        // fix #6557: the incoming element is read out into a private
        // temporary first — source and destination may be the same slot of the
        // same array — and stored through `storeSpanSlot`.
        builder_.CreateStore(val, cpyValSlot);
        // fix #10801 (§28.11 / §28.9 / §4.15, v0.363): the copy STORES into
        // the DESTINATION ARRAY's slots (§4.15's span is a view over an
        // `Array<T>`), and §28.11's element-slot policy for the
        // RUNTIME-MANAGED-REFERENCE row (a `string` or a function type) is a
        // PAIR: the store takes a reference of the COLLECTION's own on the
        // element it stores, and the collection's free (and every overwriting
        // store) gives that reference back.
        //
        // The raw store here applied NEITHER half: the destination slot named
        // the SOURCE slot's reference without taking one of its own, so the two
        // slots co-owned ONE reference — MEASURED on the base, r30-c1:
        // `sp.CopyFrom(other.AsReadOnlySpan())` on an `Array<string>` aborts
        // with §28.9's "refcount over-release (string) — two releases for one
        // reference" fatal, and a FUNCTION element aborts with the same fatal
        // for a closure ("refcount over-release (closure)"). This is the
        // sibling of #10774's `Fill` / indexer-set fix, on the two bulk-copy
        // arms.
        //
        // The store is the SHARED helper the two indexer-set sites use
        // (`storeRuntimeManagedElementSlot`) — the same take / give-back pair,
        // spelled once. The take is PER SLOT: every copied slot takes a
        // reference of its OWN (the source slot keeps its own), which is the
        // same discipline as N direct `a[0] := v; a[1] := v;` stores; and the
        // DISPLACED slot's co-owned reference is given back by the DISPOSING
        // setter, exactly as the indexer-set does.
        //
        // The take is a RETAIN, never a transfer: the copied value is a slot
        // READ, not a producer, so there is no single reference to move into
        // the destination (`transferRef = false`).
        {
            const sema::TypeRef* cpElemR = resolveTypeParamRef(spanElemRef);
            const bool cpIsStr = isStringElementTypeRefResolved(cpElemR);
            const bool cpIsFn = !cpIsStr && isFunctionElementTypeRef(cpElemR);
            if (cpIsStr || cpIsFn) {
                storeRuntimeManagedElementSlot(dstSrc, di, fnValueRef(val),
                                               /*valueExpr=*/nullptr,
                                               /*isStringSlot=*/cpIsStr,
                                               /*transferRef=*/false, esz);
            } else {
                // opaque ptr; store writes ety bytes (fix #6557: through
                // bz_array_set when the backing array may co-own the slot's
                // Key)
                storeSpanSlot(dstSrc, di, dp, cpyValSlot, ety, esz);
            }
        }
        builder_.CreateStore(
            builder_.CreateAdd(idx32, builder_.getInt32(1)), idxSlot);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(endBB);
        return llvm::ConstantInt::get(i32(), 0);  // unit
    }

    // -- Reverse() — ArraySpan<T> only ----------------------------------------
    if (m == "Reverse" && isWritable && call.args.empty()) {
        int64_t esz = spanElemSize();
        llvm::Type* ety = spanElemTy();
        llvm::Value* src  = loadSource();
        llvm::Value* base = loadStart();
        llvm::Value* slen = loadLen();
        auto* ptrAtFn = runtime_.declare("bz_array_ptr_at", ptrTy(), {ptrTy(), i64(), i64()});
        auto* idxSlot = entryAlloca(i32());
        builder_.CreateStore(builder_.getInt32(0), idxSlot);
        auto* condBB = llvm::BasicBlock::Create(llvm_, "sprev.c", currentFn_);
        auto* bodyBB = llvm::BasicBlock::Create(llvm_, "sprev.b", currentFn_);
        auto* endBB  = llvm::BasicBlock::Create(llvm_, "sprev.e", currentFn_);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(condBB);
        llvm::Value* idx32 = builder_.CreateLoad(i32(), idxSlot, "rv.i");
        llvm::Value* half  = builder_.CreateSDiv(slen, builder_.getInt32(2));
        builder_.CreateCondBr(
            builder_.CreateICmpSLT(idx32, half), bodyBB, endBB);
        builder_.SetInsertPoint(bodyBB);
        llvm::Value* j = builder_.CreateSub(
            builder_.CreateSub(slen, idx32), builder_.getInt32(1));
        llvm::Value* ai = builder_.CreateAdd(
            builder_.CreateSExt(base, i64()),
            builder_.CreateSExt(idx32, i64()));
        llvm::Value* aj = builder_.CreateAdd(
            builder_.CreateSExt(base, i64()),
            builder_.CreateSExt(j, i64()));
        llvm::Value* pa = builder_.CreateCall(ptrAtFn,
            {src, ai, builder_.getInt64(esz)});
        llvm::Value* pb = builder_.CreateCall(ptrAtFn,
            {src, aj, builder_.getInt64(esz)});
        llvm::Value* ta = builder_.CreateLoad(ety, pa);
        llvm::Value* tb = builder_.CreateLoad(ety, pb);
        builder_.CreateStore(tb, pa);  // opaque ptrs
        builder_.CreateStore(ta, pb);
        builder_.CreateStore(
            builder_.CreateAdd(idx32, builder_.getInt32(1)), idxSlot);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(endBB);
        // fix #5131 (§29.12, v0.308): Reverse() on a span view is a structural
        // modification of the collection it views — "a repositioning made through
        // a view is a structural modification of the collection it views" — so it
        // must invalidate a live enumerator over the backing collection.  The span
        // source is already in hand as `src`.  bz_array_note_repositioned no-ops
        // when count <= 1 (same guard bz_array_sort carries).
        {
            auto* bumpFn = runtime_.declare("bz_array_note_repositioned",
                                            llvm::Type::getVoidTy(llvm_), {ptrTy()});
            builder_.CreateCall(bumpFn, {src});
        }
        return llvm::ConstantInt::get(i32(), 0);  // unit
    }

    // -- SequenceEqual(other: ArraySpan<T> | ReadOnlyArraySpan<T>) → bool -----
    // #3849 DECISION: KEEP this arm as a single implementation serving both
    // the concrete cross-mode call (ArraySpan<T> receiver, ReadOnlyArraySpan<T>
    // argument, or vice versa) AND an argument already typed IReadOnlySpan<T>,
    // rather than adding a second, interface-routed emitter.
    //
    // v0.290 (proposal 0123 R3) retired the concrete cross-mode overloads
    // (`ArraySpan<T>.SequenceEqual(other: ReadOnlyArraySpan<T>)` and its
    // `ReadOnlyArraySpan<T>` mirror); stdlib §4.15 now states: "There is no
    // concrete cross-mode overload, and none is needed: the interface form
    // `SequenceEqual(other: IReadOnlySpan<T>)` admits a `ReadOnlyArraySpan<T>`
    // (and any other span family at element type `T`) directly, under the
    // call-bounded boxing of language spec §8.6". Stdlib §4.16 ("SequenceEqual
    // and the interface") spells out the naive translation of that rule: box
    // the argument into a heap `IReadOnlySpan<T>` object and read it back
    // through "one virtual-dispatched indexer read per element (the argument
    // side; the receiver's reads stay direct)".
    //
    // For a CONCRETE argument (ArraySpan<T>/ReadOnlyArraySpan<T>/Span<T>/
    // ReadOnlySpan<T> — the cross-mode case the issue was filed against) this
    // arm skips the box and the virtual dispatch entirely: `lowerExpr` already
    // produces the raw `{ptr source, i32 start, i32 length}` value every span
    // type shares (see the block comment at this function's top), so reading
    // it directly is a sound devirtualization stdlib §1 permits
    // ("Implementations are free to optimize") — provably the same bytes the
    // interface path's box would eventually hand back. This predates the
    // v0.290 retirement (the arm was never argument-kind-specific for a
    // CONCRETE argument, going back to the pre-split LlvmBackend_Calls.cpp),
    // so nothing needed to change here for that case.
    //
    // BUT an argument whose STATIC type is *already* `IReadOnlySpan<T>` (an
    // identity match against this method's own `(other: IReadOnlySpan<T>)`
    // overload — no further boxing conversion happens, it is already boxed)
    // is NOT the same value shape: `lowerExpr` returns the boxed heap pointer
    // `{vtable*, i64 rc, bz.arrayspan}` (see `ensureSpanBoxVtable`'s `loadSpan`
    // lambda, LlvmBackend_Setup.cpp — box+16 is the arrayspan slot), not the
    // bare struct. An earlier version of this comment claimed the direct read
    // was sound unconditionally; it was not measured against this case, and it
    // was wrong: storing that lone pointer into a `spanSt`-typed alloca fills
    // only the first field, leaving `start`/`length` as UNINITIALIZED stack
    // bytes — the fast-path length compare below then reads garbage, so the
    // call could return the wrong boolean (valgrind: "Conditional jump ...
    // depends on uninitialised value(s) ... created by a stack allocation").
    // Detect that case with `isIReadOnlySpanType` (the same predicate the
    // rest of the codegen uses to recognize a boxed span — no new "is this a
    // span" spelling) and unbox through the SAME box+16 offset `loadSpan`
    // uses, reusing its GEP shape rather than re-deriving the layout.
    // Regression tests (array_span_549_test.cpp): the `sequence_equal_*_
    // cross_mode_*_3849` rows pin the concrete cross-mode case; `sequence_
    // equal_boxed_ireadonlyspan_arg_3849` pins THIS case with an asserted
    // VALUE (was 0, must be 1) and was the row that failed without the unbox.
    // ⚠ A DIFFERENT, pre-existing bug shares this call shape: the argument's
    // box leaks (32 bytes) whether or not the unbox above is present — filed
    // separately as issue 3874 (not fixed here; the two rows above assert
    // VALUE only, not ASan-cleanliness, for exactly that reason).
    if (m == "SequenceEqual" && call.args.size() == 1 && call.args[0].value) {
        llvm::Value* otherVal = lowerExpr(*call.args[0].value);
        if (!otherVal) return nullptr;
        auto* otherSlot = entryAlloca(spanSt);
        // #3849: an already-boxed `IReadOnlySpan<T>` argument is a heap
        // pointer, not the raw arrayspan struct — unbox it first (see the
        // block comment above).
        if (isIReadOnlySpanType(ctx_.exprType(*call.args[0].value))) {
            llvm::Value* boxSpanPtr = builder_.CreateGEP(
                ptrTy(), otherVal, {builder_.getInt32(2)}, "se.box.span");
            otherVal = builder_.CreateLoad(spanSt, boxSpanPtr, "se.unboxed");
        }
        builder_.CreateStore(otherVal, otherSlot);
        llvm::Value* aLen = loadLen();
        llvm::Value* bLen = builder_.CreateLoad(i32(),
            builder_.CreateStructGEP(spanSt, otherSlot, 2), "se.blen");
        // Fast-path: different lengths → false.
        auto* fastFalse = llvm::BasicBlock::Create(llvm_, "se.ff", currentFn_);
        auto* loopEntry = llvm::BasicBlock::Create(llvm_, "se.le", currentFn_);
        auto* condBB    = llvm::BasicBlock::Create(llvm_, "se.c",  currentFn_);
        auto* bodyBB    = llvm::BasicBlock::Create(llvm_, "se.b",  currentFn_);
        auto* neqBB     = llvm::BasicBlock::Create(llvm_, "se.ne", currentFn_);
        auto* incBB     = llvm::BasicBlock::Create(llvm_, "se.i",  currentFn_);
        auto* endBB     = llvm::BasicBlock::Create(llvm_, "se.e",  currentFn_);
        builder_.CreateCondBr(
            builder_.CreateICmpNE(aLen, bLen), fastFalse, loopEntry);
        builder_.SetInsertPoint(fastFalse);
        builder_.CreateBr(endBB);
        builder_.SetInsertPoint(loopEntry);
        auto* idxSlot = entryAlloca(i32());
        builder_.CreateStore(builder_.getInt32(0), idxSlot);
        // Compute src/start pointers here (in loopEntry) BEFORE the branch to
        // condBB so that no instructions are inserted after a terminator.
        int64_t esz = spanElemSize();
        llvm::Type* ety = spanElemTy();
        llvm::Value* aSrc  = loadSource();
        llvm::Value* aBase = loadStart();
        llvm::Value* bSrc  = builder_.CreateLoad(ptrTy(),
            builder_.CreateStructGEP(spanSt, otherSlot, 0));
        llvm::Value* bBase = builder_.CreateLoad(i32(),
            builder_.CreateStructGEP(spanSt, otherSlot, 1));
        auto* ptrAtFn = runtime_.declare("bz_array_ptr_at", ptrTy(), {ptrTy(), i64(), i64()});
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(condBB);
        llvm::Value* idx32 = builder_.CreateLoad(i32(), idxSlot, "se.idx");
        builder_.CreateCondBr(
            builder_.CreateICmpSLT(idx32, aLen), bodyBB, endBB);
        builder_.SetInsertPoint(bodyBB);
        llvm::Value* ai = builder_.CreateAdd(
            builder_.CreateSExt(aBase, i64()),
            builder_.CreateSExt(idx32, i64()));
        llvm::Value* bi = builder_.CreateAdd(
            builder_.CreateSExt(bBase, i64()),
            builder_.CreateSExt(idx32, i64()));
        llvm::Value* ap = builder_.CreateCall(ptrAtFn,
            {aSrc, ai, builder_.getInt64(esz)});
        llvm::Value* bp = builder_.CreateCall(ptrAtFn,
            {bSrc, bi, builder_.getInt64(esz)});
        llvm::Value* aEl = builder_.CreateLoad(ety, ap);
        llvm::Value* bEl = builder_.CreateLoad(ety, bp);
        // #602 / §28.11 v0.134: spanElemRef and spanElemIsClass from policy hoist.
        llvm::Value* eq = emitRemoveElementEquality(aEl, bEl,
            spanElemRef, spanElemIsClass);
        if (!eq) return nullptr;
        builder_.CreateCondBr(eq, incBB, neqBB);
        builder_.SetInsertPoint(neqBB);
        builder_.CreateBr(endBB);
        builder_.SetInsertPoint(incBB);
        builder_.CreateStore(
            builder_.CreateAdd(idx32, builder_.getInt32(1)), idxSlot);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(endBB);
        auto* phi = builder_.CreatePHI(i1(), 3, "se.r");
        phi->addIncoming(builder_.getFalse(), fastFalse);
        phi->addIncoming(builder_.getFalse(), neqBB);
        phi->addIncoming(builder_.getTrue(),  condBB);
        return phi;
    }

    // -- Clear() — owning Span<classT> only (§4.14) ---------------------------
    // Dispose every owned element and leave each slot NULL (moved-from), so the
    // underlying OwningBuffer's scope-end disposal skips them (no double-free).
    if (m == "Clear" && isOwningSpan && call.args.empty()) {
        llvm::Function* disp =
            elementPolicyFor(spanElemRef, /*owningFamily=*/true).disposerThunk;
        int64_t esz = spanElemSize();
        llvm::Type* ety = spanElemTy();
        llvm::Value* src  = loadSource();
        llvm::Value* base = loadStart();
        llvm::Value* slen = loadLen();
        auto* setDispFn = runtime_.declare("bz_array_set_disposing",
            llvm::Type::getVoidTy(llvm_), {ptrTy(), i64(), ptrTy(), i64(), ptrTy()});
        auto* setFn = runtime_.declare("bz_array_set",
            llvm::Type::getVoidTy(llvm_), {ptrTy(), i64(), ptrTy(), i64()});
        auto* nullSlot = entryAlloca(ety);
        builder_.CreateStore(llvm::Constant::getNullValue(ety), nullSlot);
        auto* idxSlot = entryAlloca(i32());
        builder_.CreateStore(builder_.getInt32(0), idxSlot);
        auto* condBB = llvm::BasicBlock::Create(llvm_, "spclr.c", currentFn_);
        auto* bodyBB = llvm::BasicBlock::Create(llvm_, "spclr.b", currentFn_);
        auto* endBB  = llvm::BasicBlock::Create(llvm_, "spclr.e", currentFn_);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(condBB);
        llvm::Value* idx32 = builder_.CreateLoad(i32(), idxSlot, "clr.i");
        builder_.CreateCondBr(
            builder_.CreateICmpSLT(idx32, slen), bodyBB, endBB);
        builder_.SetInsertPoint(bodyBB);
        llvm::Value* ai = builder_.CreateAdd(
            builder_.CreateSExt(base, i64()),
            builder_.CreateSExt(idx32, i64()));
        // dispose-then-null (bz_array_set_disposing reads the old slot, disposes
        // it if non-null, then stores the new value — here NULL).
        if (disp)
            builder_.CreateCall(setDispFn,
                {src, ai, nullSlot, builder_.getInt64(esz), disp});
        else
            builder_.CreateCall(setFn, {src, ai, nullSlot, builder_.getInt64(esz)});
        builder_.CreateStore(
            builder_.CreateAdd(idx32, builder_.getInt32(1)), idxSlot);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(endBB);
        return llvm::ConstantInt::get(i32(), 0);  // unit
    }

    // -- MoveFrom(source: Span<T>) / MoveTo(destination: Span<T>) -------------
    // owning Span<classT> only (§4.14): move ownership slot-by-slot. The dest's
    // previously-owned element is disposed before the moved owner is stored; the
    // source slot is left NULL (moved-from). Lengths must match.
    if ((m == "MoveFrom" || m == "MoveTo") && isOwningSpan &&
        call.args.size() == 1 && call.args[0].value) {
        llvm::Value* otherVal = lowerExpr(*call.args[0].value);
        if (!otherVal) return nullptr;
        auto* otherSlot = entryAlloca(spanSt);
        builder_.CreateStore(otherVal, otherSlot);
        llvm::Value *srcSrc, *srcBase, *srcLen, *dstSrc, *dstBase, *dstLen;
        if (m == "MoveTo") {                 // this(src) → other(dst)
            srcSrc = loadSource(); srcBase = loadStart(); srcLen = loadLen();
            dstSrc  = builder_.CreateLoad(ptrTy(),
                builder_.CreateStructGEP(spanSt, otherSlot, 0));
            dstBase = builder_.CreateLoad(i32(),
                builder_.CreateStructGEP(spanSt, otherSlot, 1));
            dstLen  = builder_.CreateLoad(i32(),
                builder_.CreateStructGEP(spanSt, otherSlot, 2));
        } else {                             // MoveFrom: other(src) → this(dst)
            dstSrc = loadSource(); dstBase = loadStart(); dstLen = loadLen();
            srcSrc  = builder_.CreateLoad(ptrTy(),
                builder_.CreateStructGEP(spanSt, otherSlot, 0));
            srcBase = builder_.CreateLoad(i32(),
                builder_.CreateStructGEP(spanSt, otherSlot, 1));
            srcLen  = builder_.CreateLoad(i32(),
                builder_.CreateStructGEP(spanSt, otherSlot, 2));
        }
        emitGuardThrow(builder_.CreateICmpNE(srcLen, dstLen), "ArgumentException");
        llvm::Function* disp =
            elementPolicyFor(spanElemRef, /*owningFamily=*/true).disposerThunk;
        int64_t esz = spanElemSize();
        llvm::Type* ety = spanElemTy();
        auto* ptrAtFn = runtime_.declare("bz_array_ptr_at", ptrTy(), {ptrTy(), i64(), i64()});
        auto* setDispFn = runtime_.declare("bz_array_set_disposing",
            llvm::Type::getVoidTy(llvm_), {ptrTy(), i64(), ptrTy(), i64(), ptrTy()});
        auto* setFn = runtime_.declare("bz_array_set",
            llvm::Type::getVoidTy(llvm_), {ptrTy(), i64(), ptrTy(), i64()});
        auto* nullSlot = entryAlloca(ety);
        builder_.CreateStore(llvm::Constant::getNullValue(ety), nullSlot);
        auto* valSlot = entryAlloca(ety);
        auto* idxSlot = entryAlloca(i32());
        builder_.CreateStore(builder_.getInt32(0), idxSlot);
        auto* condBB = llvm::BasicBlock::Create(llvm_, "spmv.c", currentFn_);
        auto* bodyBB = llvm::BasicBlock::Create(llvm_, "spmv.b", currentFn_);
        auto* endBB  = llvm::BasicBlock::Create(llvm_, "spmv.e", currentFn_);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(condBB);
        llvm::Value* idx32 = builder_.CreateLoad(i32(), idxSlot, "mv.i");
        builder_.CreateCondBr(
            builder_.CreateICmpSLT(idx32, srcLen), bodyBB, endBB);
        builder_.SetInsertPoint(bodyBB);
        llvm::Value* si = builder_.CreateAdd(
            builder_.CreateSExt(srcBase, i64()),
            builder_.CreateSExt(idx32, i64()));
        llvm::Value* di = builder_.CreateAdd(
            builder_.CreateSExt(dstBase, i64()),
            builder_.CreateSExt(idx32, i64()));
        // read the moved element out of the source slot
        llvm::Value* sp = builder_.CreateCall(ptrAtFn,
            {srcSrc, si, builder_.getInt64(esz)});
        llvm::Value* v = builder_.CreateLoad(ety, sp, "mv.v");
        builder_.CreateStore(v, valSlot);
        // dispose displaced dest, then store the moved owner
        if (disp)
            builder_.CreateCall(setDispFn,
                {dstSrc, di, valSlot, builder_.getInt64(esz), disp});
        else
            builder_.CreateCall(setFn, {dstSrc, di, valSlot, builder_.getInt64(esz)});
        // leave the source slot moved-from (NULL)
        builder_.CreateCall(setFn, {srcSrc, si, nullSlot, builder_.getInt64(esz)});
        builder_.CreateStore(
            builder_.CreateAdd(idx32, builder_.getInt32(1)), idxSlot);
        builder_.CreateBr(condBB);
        builder_.SetInsertPoint(endBB);
        return llvm::ConstantInt::get(i32(), 0);  // unit
    }

    // §4.15 (#1358): byte-buffer accessors — Read*/TryRead*/Write*/TryWrite*
    // for all four span types (ArraySpan/ReadOnlyArraySpan/Span/ReadOnlySpan)
    // when the element type is `byte`.  Methods operate from the start of the
    // span (no offset parameter — callers use .Slice() to position; stdlib §4.15).
    //
    // Names: {Try}{Read|Write}{Int16|UInt16|Int32|UInt32|Int64|UInt64|
    //                          Float|Double}{LittleEndian|BigEndian}
    if (spanElemRef &&
        spanElemRef->kind == sema::TypeRef::Kind::Primitive &&
        spanElemRef->primitive == sema::PrimitiveType::Byte) {
        std::string_view mv(m);
        bool isTry  = mv.starts_with("Try");
        std::string_view op = isTry ? mv.substr(3) : mv;
        bool isRead  = op.starts_with("Read");
        bool isWrite = op.starts_with("Write");
        if ((isRead || isWrite) &&
            (op.ends_with("LittleEndian") || op.ends_with("BigEndian"))) {
            bool isBE    = op.ends_with("BigEndian");
            std::string_view inner = isWrite ? op.substr(5) : op.substr(4);
            // Map method name → LLVM integer type + byte width.
            int byteWidth = 0;
            llvm::Type* intTy   = nullptr;
            bool        isFloat = false;
            if      (inner.starts_with("Int16")  || inner.starts_with("UInt16"))
                { byteWidth = 2; intTy = llvm::Type::getInt16Ty(llvm_); }
            else if (inner.starts_with("Int32")  || inner.starts_with("UInt32"))
                { byteWidth = 4; intTy = i32(); }
            else if (inner.starts_with("Float"))
                { byteWidth = 4; intTy = i32();  isFloat = true; }
            else if (inner.starts_with("Int64")  || inner.starts_with("UInt64"))
                { byteWidth = 8; intTy = i64(); }
            else if (inner.starts_with("Double"))
                { byteWidth = 8; intTy = i64();  isFloat = true; }
            if (byteWidth > 0) {
                // isWritable was already set from rcn above.
                // Write*/TryWrite* require a writable span (sema enforces this;
                // we bail silently here if somehow wrong at codegen).
                if (isWrite && !isWritable) return nullptr;

                llvm::Value* src  = loadSource();
                llvm::Value* base = loadStart();
                llvm::Value* slen = loadLen();
                // Raw byte pointer: bz_array_ptr_at(src, i64(base), 1).
                auto* ptrAtFn = runtime_.declare(
                    "bz_array_ptr_at", ptrTy(), {ptrTy(), i64(), i64()});
                llvm::Value* base64 = builder_.CreateSExt(base, i64());
                llvm::Value* rawPtr = builder_.CreateCall(
                    ptrAtFn, {src, base64, builder_.getInt64(1)}, "bba.ptr");
                llvm::Value* slen64 = builder_.CreateSExt(slen, i64());
                llvm::Value* wid64  = builder_.getInt64(byteWidth);

                if (!isTry) {
                    // Non-try variants: throw IndexOutOfRangeException if too short.
                    emitGuardThrow(
                        builder_.CreateICmpSLT(slen64, wid64),
                        "IndexOutOfRangeException");
                    if (isRead) {
                        // Load integer value, bswap if BE, bitcast to float/double.
                        llvm::Value* raw = builder_.CreateLoad(intTy, rawPtr, "bba.raw");
                        if (isBE) {
                            auto* bswapFn = llvm::Intrinsic::getOrInsertDeclaration(
                                module_.get(), llvm::Intrinsic::bswap, {intTy});
                            raw = builder_.CreateCall(bswapFn, {raw}, "bba.bswap");
                        }
                        if (isFloat) {
                            llvm::Type* fpTy = byteWidth == 4
                                ? llvm::Type::getFloatTy(llvm_)
                                : llvm::Type::getDoubleTy(llvm_);
                            return builder_.CreateBitCast(raw, fpTy, "bba.fp");
                        }
                        return raw;
                    } else {
                        // Write: for float/double, bitcast the argument to int first.
                        if (call.args.empty() || !call.args[0].value) return nullptr;
                        llvm::Value* val = lowerExpr(*call.args[0].value);
                        if (!val) return nullptr;
                        if (isFloat) {
                            val = builder_.CreateBitCast(val, intTy, "bba.fi");
                        } else {
                            // Ensure correct bit-width for integer types.
                            if (val->getType() != intTy) {
                                if (intTy->getIntegerBitWidth() <
                                    val->getType()->getIntegerBitWidth())
                                    val = builder_.CreateTrunc(val, intTy, "bba.trunc");
                                else
                                    val = builder_.CreateZExt(val, intTy, "bba.zext");
                            }
                        }
                        if (isBE) {
                            auto* bswapFn = llvm::Intrinsic::getOrInsertDeclaration(
                                module_.get(), llvm::Intrinsic::bswap, {intTy});
                            val = builder_.CreateCall(bswapFn, {val}, "bba.bswap");
                        }
                        builder_.CreateStore(val, rawPtr);
                        return llvm::ConstantInt::get(i32(), 0);  // unit
                    }
                } else {
                    // Try variants: return false (no throw) if span too short.
                    auto* okBB   = llvm::BasicBlock::Create(llvm_, "bba.ok", currentFn_);
                    auto* failBB = llvm::BasicBlock::Create(llvm_, "bba.fail", currentFn_);
                    auto* endBB  = llvm::BasicBlock::Create(llvm_, "bba.end", currentFn_);
                    // fix #8300 (§22.3): the `out` argument is resolved BEFORE
                    // the branch below. `resolveBuiltinOutArg` may run the
                    // §22.3 copy-IN half of the accessor bracket, and that half
                    // EMITS instructions — the slot's zero-init store, plus the
                    // pinned receiver / index lowering — into the CURRENT
                    // block. Resolving it after the conditional branch appended
                    // them AFTER this block's terminator, so the block no
                    // longer ended with a terminator ("Basic Block in function
                    // 'main' does not have terminator!") and the malformed IR
                    // masked the phi-ordering defect below. The other five
                    // extraction-Try sites all resolve the out argument before
                    // their branch for exactly this reason; this one now does
                    // too. Only the accessor-mediated shape (`out a[0]`) emits
                    // anything here — the `out` local and `out _` shapes
                    // resolve to a true-alias slot / an entry-block scratch and
                    // are byte-identical to before.
                    llvm::Type* outTy = nullptr;
                    std::vector<AccessorRefArg> outArgs;
                    llvm::Value* outAddr = nullptr;
                    const bool hasOutArg =
                        isRead && !call.args.empty() &&
                        (call.args[0].value || call.args[0].isDiscard);
                    if (hasOutArg) {
                        // fix #2938 / §22.3: see TryGetValue in Calls.cpp.
                        // The pre-fix branch was `if (outAddr)` at both store
                        // sites, so a null lvalueAddr silently dropped the
                        // write. With the bracket, the slot is always present
                        // — only the writeback gating changes — so both stores
                        // run unconditionally and the bracket flushes at the
                        // merge block.
                        // fix #5289 (§17.13 / §22.6): `out _` → scratch of T.
                        outAddr = resolveBuiltinOutArg(
                            call.args[0],
                            isFloat ? (byteWidth == 4
                                           ? llvm::Type::getFloatTy(llvm_)
                                           : llvm::Type::getDoubleTy(llvm_))
                                    : static_cast<llvm::Type*>(intTy),
                            outTy, outArgs);
                        if (!outAddr) {
                            emitAccessorRefArgWriteBacks(outArgs,
                                                         /*emit=*/false);
                            return nullptr;
                        }
                    }
                    llvm::Value* hasRoom =
                        builder_.CreateICmpSGE(slen64, wid64, "bba.room");
                    builder_.CreateCondBr(hasRoom, okBB, failBB);
                    if (isRead) {
                        // TryRead*(out value: T): bool
                        // out parameter is call.args[0]
                        if (!hasOutArg) {
                            builder_.SetInsertPoint(okBB);
                            builder_.CreateBr(endBB);
                            builder_.SetInsertPoint(failBB);
                            builder_.CreateBr(endBB);
                            builder_.SetInsertPoint(endBB);
                            return builder_.getFalse();
                        }
                        // okBB: load, bswap if BE, bitcast, store to out, jump end
                        builder_.SetInsertPoint(okBB);
                        llvm::Value* raw =
                            builder_.CreateLoad(intTy, rawPtr, "bba.tryraw");
                        if (isBE) {
                            auto* bswapFn = llvm::Intrinsic::getOrInsertDeclaration(
                                module_.get(), llvm::Intrinsic::bswap, {intTy});
                            raw = builder_.CreateCall(bswapFn, {raw}, "bba.tbswap");
                        }
                        llvm::Value* result = raw;
                        if (isFloat) {
                            llvm::Type* fpTy = byteWidth == 4
                                ? llvm::Type::getFloatTy(llvm_)
                                : llvm::Type::getDoubleTy(llvm_);
                            result = builder_.CreateBitCast(raw, fpTy, "bba.tfp");
                        }
                        if (outAddr) builder_.CreateStore(result, outAddr);
                        builder_.CreateBr(endBB);
                        // failBB: store default (0/0.0) to out, jump end
                        builder_.SetInsertPoint(failBB);
                        if (outAddr) {
                            llvm::Type* storeTy = result->getType();
                            builder_.CreateStore(
                                llvm::Constant::getNullValue(storeTy), outAddr);
                        }
                        builder_.CreateBr(endBB);
                        builder_.SetInsertPoint(endBB);
                        // fix #8300 (§22.3): the result phi MUST be the FIRST
                        // instruction of this merge block — LLVM: "PHI nodes not
                        // grouped at top of basic block". The §22.3 copy-out
                        // flush below can SPLIT the block (the recipient
                        // setter's own bounds check branches), so the phi is
                        // created HERE, at the top of the merge block whose
                        // predecessors are exactly the phi's two incoming edges,
                        // and the flush runs after it.
                        auto* phi = builder_.CreatePHI(i1(), 2, "bba.tryres");
                        phi->addIncoming(builder_.getTrue(),  okBB);
                        phi->addIncoming(builder_.getFalse(), failBB);
                        // fix #2938 / §22.3: flush any bracket on the
                        // normal-return edge.
                        emitAccessorRefArgWriteBacks(outArgs, /*emit=*/true);
                        return phi;
                    } else {
                        // TryWrite*(value: T): bool
                        if (call.args.empty() || !call.args[0].value) {
                            builder_.SetInsertPoint(okBB);
                            builder_.CreateBr(endBB);
                            builder_.SetInsertPoint(failBB);
                            builder_.CreateBr(endBB);
                            builder_.SetInsertPoint(endBB);
                            return builder_.getFalse();
                        }
                        llvm::Value* val = lowerExpr(*call.args[0].value);
                        if (!val) {
                            builder_.SetInsertPoint(okBB);
                            builder_.CreateBr(endBB);
                            builder_.SetInsertPoint(failBB);
                            builder_.CreateBr(endBB);
                            builder_.SetInsertPoint(endBB);
                            return builder_.getFalse();
                        }
                        // okBB: bitcast/bswap, store, return true
                        builder_.SetInsertPoint(okBB);
                        llvm::Value* toStore = val;
                        if (isFloat) {
                            toStore = builder_.CreateBitCast(val, intTy, "bba.twfi");
                        } else if (toStore->getType() != intTy) {
                            if (intTy->getIntegerBitWidth() <
                                toStore->getType()->getIntegerBitWidth())
                                toStore = builder_.CreateTrunc(toStore, intTy);
                            else
                                toStore = builder_.CreateZExt(toStore, intTy);
                        }
                        if (isBE) {
                            auto* bswapFn = llvm::Intrinsic::getOrInsertDeclaration(
                                module_.get(), llvm::Intrinsic::bswap, {intTy});
                            toStore = builder_.CreateCall(
                                bswapFn, {toStore}, "bba.twbswap");
                        }
                        builder_.CreateStore(toStore, rawPtr);
                        builder_.CreateBr(endBB);
                        // failBB: no-op, jump end
                        builder_.SetInsertPoint(failBB);
                        builder_.CreateBr(endBB);
                        builder_.SetInsertPoint(endBB);
                        auto* phi = builder_.CreatePHI(i1(), 2, "bba.twres");
                        phi->addIncoming(builder_.getTrue(),  okBB);
                        phi->addIncoming(builder_.getFalse(), failBB);
                        return phi;
                    }
                }
            }
        }
    }

    return nullptr;
}

// ---------------------------------------------------------------------------
// §30.14/§30.15 (#600 phase c): Channel<T> and Domain.Spawn codegen.
//
// Handles:
//   Channel<T>:
//     NewSender()               → bz_channel_new_sender(ch)        → ptr (ChannelSender<T>)
//     Send(owned item)          → bz_channel_send(ch, item)        → void
//     Receive()                 → bz_channel_receive(ch, cce_vtable) → Task/OwningTask<T>
//     TryReceive(out item)      → bz_channel_try_receive(ch, &slot)  → bool
//     Count                     → bz_channel_count(ch)             → int
//     IsClosed                  → bz_channel_is_closed(ch)         → bool
//     Dispose()                 → bz_channel_dispose(ch, cce_vtable)→ void
//   ChannelSender<T>:
//     Send(owned item)          → bz_channel_sender_send(tx, item) → void
//     Dispose()                 → bz_channel_sender_release(tx, cce_vtable) → void
//   Domain.Spawn(entry, arg?)   → bz_domain_spawn(fn, arg, dfe_vtable, result_size) → OwningTask<R>
// ---------------------------------------------------------------------------
// #5305 / §30.14 (v0.313) / §30.15: the channel ITEM-WORD codec.
//
// `bz_channel_send` takes one ptr-sized `void*` per item and the receive side
// hands that same word back. A scalar value type rides the word directly
// (`zext`+`inttoptr` for an integer narrower than 64 bits, `inttoptr` for an
// i64, `bitcast`+`inttoptr` of a float/double's bits). An AGGREGATE value type
// — a sendable record or choice (§30.14 v0.313's value-type bullet names the
// two; the choice's own sendability rule is §35.12 v0.313), per
// `sema::isAggregateChannelElement` — has no such encoding: the pre-#5305
// `CreateBitCast(record, i64)` is not a legal LLVM instruction ("Invalid
// bitcast"), so `Channel<Record>` aborted the compiler at IR verification.
//
// The aggregate word is a POINTER to a fresh heap cell holding a copy of the
// value — §30.14's value-type bullet verbatim:
// "A sendable value crosses as a copy".
// The three Send sites encode through `encodeChannelItemWord` and the
// decode sites (TryReceive, the `await ch.Receive()` result, and the
// `ReceiveAll()` drain) decode through `decodeChannelItemWord`.
//
// THE CELL'S REFERENCES (fix #10880; §28.9 *Held while referenced*, §30.15,
// v0.368). This is the one statement of the rule; every site named here
// follows it.
//
//   What the cell holds: one reference to each `string` of the value in it,
//   for as long as the cell exists. "Each string" is the `LeafReach::Every`
//   walk of the element type's component plan, the same walk on both sides.
//
//   Who takes them: the encoder, always, whatever expression was sent. So
//   `Send` and `SendAsync` take nothing from their argument: a sent local,
//   parameter, field or temporary keeps whatever references it held. A
//   construction is not special: the cell takes its own references, and the
//   construction's are those of a temporary, as in any other call.
//
//   What this fix adds to a program is therefore one reference per string
//   per send, and a release only of what the cell itself took. It adds no
//   release of anything else, so it cannot free a string that was live
//   before it. In particular the escape walk is unchanged: `Send` of an
//   aggregate local still counts as an escape there, so the local's scope
//   does not release it. Its scope-end release is not backed by a reference
//   in every shape yet (`var b := new NS(h.S, 1)` releases a string it never
//   took, with or without a channel), so letting it run after a send would
//   turn clean programs into over-releases. The sent local's own references
//   leak instead, as before, until #9543.
//
//   Who gives them up:
//     * a refused send (a closed channel, a full bounded one), a `SendAsync`
//       still waiting for room when the channel closes, an item still
//       buffered when the channel is disposed, and an item that an abandoned
//       `Receive` gives back to a channel already disposed: the runtime
//       calls the channel's `dispose_elem`, which is `channelCellFreer`. It
//       releases by the walk and frees the cell.
//     * `TryReceive(out _)`: nothing receives the item, so the site calls
//       `channelCellFreer` itself.
//     * a delivered item (`TryReceive(out v)`, `await ch.Receive()`, the
//       `ReceiveAll()` drain): `decodeChannelItemWord` frees the cell only.
//       The references MOVE to the received value ("`Receive` produces it
//       owned", §30.15). No receiver releases them yet, so a received item
//       leaks its strings until every slot owns its references (#9543). It
//       is never released twice and never read after a release.
//     * a `Receive` abandoned or cancelled before an item reaches it holds
//       no cell. One that was handed a cell gives the cell back to the
//       channel whole (`bz_channel_receive_abandon`), references included.
//       (The bound task of #10923 is not covered.)
llvm::Value* Emitter::encodeChannelItemWord(llvm::Value* item,
                                            const sema::TypeRef* elemTy,
                                            const std::string& prefix) {
    if (!item) return nullptr;
    llvm::Type* ity = item->getType();
    // #5305 / #5305-ff2: the aggregate case, checked BEFORE the float/double
    // bitcast arm below (which is where the pre-fix malformed
    // `bitcast %record.P to i64` came from). #5305-ff2: the gate is
    // `sema::isAggregateChannelElement(elemTy)` over the channel's ELEMENT
    // TypeRef — the SAME predicate, on the SAME TypeRef, that every decode
    // site and the element disposer use. The pre-fix code tested the lowered
    // LLVM type `ity->isAggregateType()` here while the decoders keyed on the
    // sema predicate, and the two sets disagreed (§30.14 sends `decimal` and
    // `[N]T`, which lower to a struct/array, but the pre-fix sema predicate
    // named only Record and Choice): an element in one set and not the other
    // was boxed here and read back raw — silently wrong values plus a leaked
    // cell. Keying both halves on the one predicate is what makes "cannot
    // drift" true. `ity` is still used below to SIZE the cell, which is a
    // property of the value actually being sent.
    if (sema::isAggregateChannelElement(elemTy)) {
        // fix #10924 (§5.1 "Nullable conversions", v0.368): the cell holds the
        // ELEMENT, so an `SBox` sent to a `Channel<SBox?>` is converted first.
        // Stored as it was, the receiver read an `SBox?` past the cell's end.
        if (elemTy->nullable) {
            item = coerceToNullableSlot(lowerTypeRef(elemTy), item);
            ity = item->getType();
        }
        auto* allocFn = runtime_.declare("calloc", ptrTy(), {i64(), i64()});
        // The DataLayout's ALLOC size, not `Type::getPrimitiveSizeInBits()`:
        // for a STRUCT that intrinsic reports the size of the FIRST ELEMENT
        // alone (8 bits for `{i32, i32}`), which under-allocated every cell to
        // one byte and made the store below a heap-buffer-overflow.
        uint64_t cellBytes = module_->getDataLayout().getTypeAllocSize(ity);
        llvm::Value* cell = builder_.CreateCall(
            allocFn, {builder_.getInt64(1), builder_.getInt64(cellBytes)},
            prefix + ".cell");
        builder_.CreateStore(item, cell);
        // fix #10880: the cell takes its references (the rule above).
        emitPlanLeaves(cell, componentPlanOf(elemTy), RcKind::String,
                       LeafOp::Retain, LeafReach::Every);
        return cell;
    }
    if (ity->isIntegerTy() && !ity->isIntegerTy(64)) {
        // Zero-extend to i64 then inttoptr.
        llvm::Value* ext = builder_.CreateZExt(item, i64(), prefix + ".ext");
        return builder_.CreateIntToPtr(ext, ptrTy(), prefix + ".cast");
    }
    if (ity->isIntegerTy(64))
        return builder_.CreateIntToPtr(item, ptrTy(), prefix + ".cast");
    if (!ity->isPointerTy()) {
        // double/float: bitcast to i64 then inttoptr.
        llvm::Value* bits = builder_.CreateBitCast(item, i64(), prefix + ".bits");
        return builder_.CreateIntToPtr(bits, ptrTy(), prefix + ".cast");
    }
    return item;
}

// The disposer of ONE item cell of a channel whose element is `elemTy`: it
// gives up the references the cell holds and frees the cell (the rule at
// `encodeChannelItemWord`). Built at each site that needs one, not found
// again by name: under an active substitution the element's layout is the
// instantiation's, and a function of the same name could be another's.
llvm::Function* Emitter::channelCellFreer(const sema::TypeRef* elemTy) {
    auto* fn = llvm::Function::Create(
        llvm::FunctionType::get(llvm::Type::getVoidTy(llvm_), {ptrTy()},
                                /*isVarArg=*/false),
        llvm::Function::InternalLinkage, "bz$chanCellFree", module_.get());
    llvm::Argument* cell = &*fn->args().begin();
    auto* entry = llvm::BasicBlock::Create(llvm_, "entry", fn);
    auto* doBB = llvm::BasicBlock::Create(llvm_, "cell.do", fn);
    auto* retBB = llvm::BasicBlock::Create(llvm_, "cell.ret", fn);
    llvm::IRBuilder<> b(entry);
    b.CreateCondBr(
        b.CreateICmpEQ(cell, llvm::ConstantPointerNull::get(ptrTy())), retBB,
        doBB);
    // The walk emits through builder_ / currentFn_ (and may open blocks):
    // point both at this function, then restore.
    llvm::Function* savedFn = currentFn_;
    auto* savedBB = builder_.GetInsertBlock();
    auto savedIP = savedBB ? builder_.GetInsertPoint()
                           : decltype(savedBB->begin()){};
    currentFn_ = fn;
    builder_.SetInsertPoint(doBB);
    emitPlanLeaves(cell, componentPlanOf(elemTy), RcKind::String,
                   LeafOp::Release, LeafReach::Every);
    b.SetInsertPoint(builder_.GetInsertBlock());
    b.CreateCall(freeFn(), {cell});
    b.CreateBr(retBB);
    b.SetInsertPoint(retBB);
    b.CreateRetVoid();
    currentFn_ = savedFn;
    if (savedBB) builder_.SetInsertPoint(savedBB, savedIP);
    return fn;
}

// #5305 / §30.14 (v0.313) / §30.15: the decode twin of encodeChannelItemWord.
//
// `rawPtr` is the item word the runtime handed back, already a `void*`-typed
// value; `valTy` is the LLVM type of the element T. A scalar is decoded out of
// the word exactly as `encodeChannelItemWord` encoded it (the long-standing
// fix-#667 / §30.15 rule). An aggregate is loaded out of the cell the word
// points at, and the cell is released — the receiver is the item's owner from
// the moment the runtime hands it over (§30.15: `Send` consumes the value in
// the sending domain; `TryReceive` produces it in the receiving domain).
llvm::Value* Emitter::decodeChannelItemWord(llvm::Value* rawPtr,
                                            const sema::TypeRef* elemTy,
                                            llvm::Type* valTy,
                                            const std::string& prefix) {
    if (!rawPtr) return nullptr;
    // #5305 / #5305-ff2: the aggregate decode — the pre-fix fallback stored the
    // raw i64 and then asked `CreateIntCast` to coerce it to the record struct,
    // which is "Trunc only produces integer" at IR verification. #5305-ff2:
    // gated on `sema::isAggregateChannelElement(elemTy)`, the same predicate
    // and the same TypeRef the encoder and the element disposer use.
    if (sema::isAggregateChannelElement(elemTy)) {
        llvm::Value* v = builder_.CreateLoad(valTy, rawPtr, prefix + ".val");
        // fix #10880: the cell's references move with the value, so only the
        // cell's storage is freed (the rule at `encodeChannelItemWord`).
        // Before, the strings were released here and the value returned
        // still pointing at them.
        builder_.CreateCall(runtime_.declare("free", llvm::Type::getVoidTy(llvm_),
                                             {ptrTy()}),
                            {rawPtr});
        return v;
    }
    llvm::Value* asI64 =
        builder_.CreatePtrToInt(rawPtr, i64(), prefix + ".i64");
    if (valTy->isDoubleTy())
        return builder_.CreateBitCast(asI64, valTy, prefix + ".dbl");
    if (valTy->isFloatTy()) {
        llvm::Value* t32 = builder_.CreateTrunc(asI64, i32(), prefix + ".f32b");
        return builder_.CreateBitCast(t32, valTy, prefix + ".flt");
    }
    if (valTy->isIntegerTy(64))
        return asI64;
    if (valTy->isIntegerTy())
        return builder_.CreateTrunc(asI64, valTy, prefix + ".int");
    return asI64;
}

llvm::Value* Emitter::tryLowerChannelAndDomainCall(const ast::CallExpr& call) {
    if (!call.callee) return nullptr;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return nullptr;

    const std::string_view mname = ma->member;

    // Helper: get ChannelClosedException vtable constant (or null if not set up).
    auto getCCEVtable = [&]() -> llvm::Value* {
        auto vit = builtinVtable_.find("ChannelClosedException");
        if (vit == builtinVtable_.end())
            return llvm::ConstantPointerNull::get(ptrTy());
        return vit->second;
    };
    // v0.174 (#809): ChannelFullException vtable — raised by the sync Send on a
    // full bounded channel (via bz_exc, like the closed-channel path).
    auto getCFEVtable = [&]() -> llvm::Value* {
        auto vit = builtinVtable_.find("ChannelFullException");
        if (vit == builtinVtable_.end())
            return llvm::ConstantPointerNull::get(ptrTy());
        return vit->second;
    };
    // fix #10850 (§30.15, stdlib §6.9, v0.363): the runtime send entry
    // points' `borrowedStr` flag, decided by the element type AND the shape
    // of the argument, in ONE place for the three send sites below. stdlib
    // §6.9 drops the ownership modifiers for a `string` element (`Send(item:
    // T)`), so a NAMED argument (a local, a by-value parameter, a field read)
    // stays the caller's: the runtime takes a reference of the channel's own
    // (1), and a send that faults gives back only that one. A +1 PRODUCER
    // (`Mk(i)`, a concatenation) carries a reference no caller scope releases
    // — a builtin call has no call-argument disposal — so the channel takes
    // THAT one over (0), exactly as before. The split is the
    // `isPlusOneStringProducer` gate `Task.FromResult` and
    // `TaskCompletionSource<string>.SetResult` pass to the runtime (their
    // `argCarriesRef`); the escape walk's `Send` arm (LlvmBackend_Setup.cpp,
    // `channelSendBorrowsArg`) arms a named local's own scope-end release,
    // so the local's reference and the channel's have one owner each.
    // Every other element keeps 0: a class item is moved in by `owned`, an
    // aggregate item is a fresh cell (encodeChannelItemWord), a scalar has no
    // reference.
    auto sendBorrowedStrArg = [&](const sema::TypeRef* chTy,
                                  const ast::Expr* arg) -> llvm::Value* {
        const sema::TypeRef* el =
            chTy && !chTy->genericArgs.empty() ? chTy->genericArgs[0] : nullptr;
        // The element as WRITTEN: a bare type parameter bound to `string` is
        // left on the pre-fix transfer, because the escape walk's generic
        // formal summary (`isCalleeParamNonEscaping`) is read without the
        // binding and would keep the caller's argument escaped — a reference
        // taken here would then strand the caller's own.
        const bool borrowed = el && arg &&
                              el->kind == sema::TypeRef::Kind::Primitive &&
                              el->primitive == sema::PrimitiveType::String &&
                              !isPlusOneStringProducer(arg);
        return builder_.getInt32(borrowed ? 1 : 0);
    };
    auto getDFEVtable = [&]() -> llvm::Value* {
        auto vit = builtinVtable_.find("DomainFaultedException");
        if (vit == builtinVtable_.end())
            return llvm::ConstantPointerNull::get(ptrTy());
        return vit->second;
    };

    // -----------------------------------------------------------------------
    // Channel<T> instance methods (receiver type name == "Channel").
    // -----------------------------------------------------------------------
    {
        auto* recvTy = ctx_.exprType(*ma->target);
        bool isChannel = recvTy && recvTy->kind == sema::TypeRef::Kind::Named &&
                         builtinTypeName(recvTy) == "Channel";
        if (isChannel) {
            llvm::Value* ch = lowerExpr(*ma->target);
            if (!ch) return nullptr;

            // NewSender(): allocate a ChannelSender handle.
            if (mname == "NewSender" && call.args.empty()) {
                auto* fn = runtime_.declare("bz_channel_new_sender", ptrTy(), {ptrTy()});
                return builder_.CreateCall(fn, {ch}, "ch.newsender");
            }

            // Send(owned item): transfer ownership of item into the channel.
            // per fix #634 / §30.15: bz_channel_send now takes cce_vtable and
            // stores a ChannelClosedException in bz_exc when the channel is
            // closed; emitPendingCheck() unwinds on that path.
            if (mname == "Send" && call.args.size() == 1 && call.args[0].value) {
                llvm::Value* item = lowerExpr(*call.args[0].value);
                if (!item) return nullptr;
                // #5305 / §30.15 / #5305-ff2: the item WORD — the single
                // encoding shared by all three Send sites and every decode
                // site. Scalar value types ride the ptr-size word directly; an
                // aggregate rides it as a pointer to a fresh cell. (This arm is
                // not reachable from Bezel source — sema rejects
                // `Channel<T>.Send`, §6.9 / #640 — but it decodes through the
                // SAME helper so the two cannot drift.) #5305-ff2: the
                // element TypeRef T is threaded in so the codec gates on
                // `sema::isAggregateChannelElement(T)` rather than on the
                // lowered LLVM type.
                llvm::Value* itemArg = encodeChannelItemWord(
                    item, recvTy->genericArgs.empty() ? nullptr
                                                     : recvTy->genericArgs[0],
                    "send");
                auto* fn = runtime_.declare("bz_channel_send",
                                            llvm::Type::getVoidTy(llvm_),
                                            {ptrTy(), ptrTy(), ptrTy(), ptrTy(), i32()});
                builder_.CreateCall(fn, {ch, itemArg, getCCEVtable(),
                                         getCFEVtable(),
                                         sendBorrowedStrArg(
                                             recvTy, call.args[0].value.get())});
                emitPendingCheck();  // per fix #634 / v0.174 #809: bz_exc on closed or full
                return nullptr;  // void — handled; fallthrough is benign (no symbol match)
            }

            // Receive(): returns a Task<T> or OwningTask<T>.
            if (mname == "Receive" && call.args.empty()) {
                auto* fn = runtime_.declare("bz_channel_receive", ptrTy(),
                                            {ptrTy(), ptrTy()});
                return builder_.CreateCall(fn, {ch, getCCEVtable()}, "ch.recv");
            }

            // TryReceive(out owned item: T?) → bool.
            // The out-var slot was pre-created by ensureOutVarSlots.
            // fix #667 / §30.15 / stdlib §6.9: value-type payload decode.
            // The runtime stores value-typed items as inttoptr(zext(val,i64)).
            // The out-slot for T? is {i8 hasValue; T value} (nullable struct)
            // for primitive/enum T, or a pointer for class/string T.
            // We must decode rawItem correctly:
            //   - struct outEty (nullable value type): ptrtoint → trunc/bitcast
            //     to inner type, then build {i8=1, innerVal} and store.
            //   - pointer outEty (class/string): store rawItem directly.
            if (mname == "TryReceive" && call.args.size() == 1 &&
                (call.args[0].value || call.args[0].isDiscard)) {
                // The out argument's address. // fix #2938 / §22.3
                // Pre-fix the fallback was a temp slot — a null lvalueAddr
                // silently dropped the write. resolveOutAddrWithBracket falls
                // back to the §22.3 bracket, so the write lands in the
                // caller's property/indexer on normal return.
                llvm::Type* outEty = nullptr;
                std::vector<AccessorRefArg> outArgs;
                // fix #5289 (§17.13 / §22.6): an `out _` discard gets a scratch
                // `T?` slot, then disposes a received owned class value.
                const sema::TypeRef* chElem =
                    !recvTy->genericArgs.empty() ? recvTy->genericArgs[0]
                                                  : nullptr;
                llvm::Value* outSlot = resolveBuiltinOutArg(
                    call.args[0], tryOutNullableSlotTy(chElem), outEty,
                    outArgs);
                if (!outSlot) {
                    // The previous fallback path was a scratch slot; with the
                    // bracket, no fallback is needed — the slot is always
                    // present once resolution succeeds.
                    emitAccessorRefArgWriteBacks(outArgs, /*emit=*/false);
                    return nullptr;
                }
                // fix #10850 (§30.15, §22.3, stdlib §6.9, v0.363): a
                // pre-declared `string` recipient that owns its value — the
                // TRANSFERRING out of `Stack.TryPop` (#8268): the received item
                // carries the CHANNEL's reference (the send took one of its own,
                // or took a producer's over), which moves into the slot, and the
                // displaced value is released after the call. The escape walk
                // admits this slot (`isBuiltinTryOutStringSlot`), so the slot's
                // scope-end release is armed. The slot is nulled first, so an
                // empty channel leaves it null rather than holding the released
                // value.
                llvm::Value* trStrOld =
                    beginTryOutStringWrite(call.args[0], outSlot, outEty, outArgs);
                if (trStrOld)
                    builder_.CreateStore(
                        llvm::ConstantPointerNull::get(ptrTy()), outSlot);
                // Allocate a ptr-sized slot for the raw item pointer.
                llvm::AllocaInst* rawSlot = entryAlloca(ptrTy());
                builder_.CreateStore(llvm::ConstantPointerNull::get(ptrTy()),
                                     rawSlot);
                auto* fn = runtime_.declare("bz_channel_try_receive", i32(),
                                            {ptrTy(), ptrTy()});
                llvm::Value* ok = builder_.CreateCall(fn, {ch, rawSlot},
                                                      "ch.tryrecv");
                // If ok: decode and copy rawItem into outSlot (the caller's out-var).
                auto* okBB   = llvm::BasicBlock::Create(llvm_, "tryrecv.ok",
                                                         currentFn_);
                auto* contBB = llvm::BasicBlock::Create(llvm_, "tryrecv.cont",
                                                         currentFn_);
                llvm::Value* isOk = builder_.CreateICmpNE(ok, builder_.getInt32(0));
                builder_.CreateCondBr(isOk, okBB, contBB);
                builder_.SetInsertPoint(okBB);
                llvm::Value* rawItem = builder_.CreateLoad(ptrTy(), rawSlot);
                // fix #667 / §30.15: decode the stored void* into the out-slot type.
                // For nullable value types (outEty is a struct) the item was encoded
                // as inttoptr(zext(T_value, i64)) by the Send lowering above; decode
                // by ptrtoint + trunc/bitcast to the inner field type, then wrap in
                // the nullable struct {i8=1, innerVal}.
                // For pointer types (class, string) the item IS the raw pointer; store
                // directly (the slot holds a nullable pointer: non-null = has value).
                //
                // #5305-ff2: the AGGREGATE case is selected by
                // `sema::isAggregateChannelElement(chElem)` — the same
                // predicate, on the same element TypeRef, that the three Send
                // sites, the two async decode sites and the element disposer
                // use. The pre-fix gate here was `outEty->isStructTy()`, a test
                // of the OUT-SLOT's LLVM type, which is a different question:
                // §7.11 gives a nullable value type the tagged
                // `{i8 hasValue; T}` struct, but an inline array `[N]T?` is
                // NOT in `isNullableValueTy`, so it keeps its bare `[N x T]`
                // array lowering and failed the struct test. Such an element
                // therefore fell to the else arm below and stored the raw CELL
                // POINTER into the caller's array — valid IR, silently wrong
                // values, and a leaked cell. Gating on the element type is
                // what makes this site agree with the encoder by construction.
                if (call.args[0].isDiscard &&
                    sema::isAggregateChannelElement(chElem)) {
                    // fix #10880 (§30.15 / §22.6, v0.368): nothing receives a
                    // discarded item, so its cell is released as the channel
                    // releases an undelivered one.
                    builder_.CreateCall(channelCellFreer(chElem), {rawItem});
                } else if (sema::isAggregateChannelElement(chElem)) {
                    // The word is the CELL the Send allocated; the value is
                    // loaded out of it and the cell released here — the
                    // receiver owns the item from this point (§30.15).
                    // `valTy` is the ELEMENT's own lowering (`[N x T]` for an
                    // inline array, the record/choice struct, the
                    // `%bz.decimal` struct), which is what the cell holds.
                    llvm::Type* valTy = lowerTypeRef(chElem);
                    if (!valTy) valTy = i32();
                    llvm::Value* decoded = decodeChannelItemWord(
                        rawItem, chElem, valTy, "tr");
                    if (outEty && outEty->isStructTy() &&
                        outEty != valTy) {
                        // The out-slot is the TAGGED nullable struct
                        // `{i8 hasValue; T}` (§7.11) — wrap the decoded value.
                        auto* stTy = llvm::cast<llvm::StructType>(outEty);
                        llvm::Value* nv = llvm::UndefValue::get(stTy);
                        nv = builder_.CreateInsertValue(
                            nv, llvm::ConstantInt::get(nullablePrimHasValTy(), 1),
                            {0u}, "tr.hv");
                        nv = builder_.CreateInsertValue(nv, decoded, {1u},
                                                        "tr.nv");
                        builder_.CreateStore(nv, outSlot);
                    } else {
                        // The out-slot IS the element's own type (an inline
                        // array's bare `[N x T]`) — store it unwrapped.
                        builder_.CreateStore(decoded, outSlot);
                    }
                } else if (outEty && outEty->isStructTy()) {
                    // Nullable value type path.
                    auto* stTy = llvm::cast<llvm::StructType>(outEty);
                    llvm::Type* innerTy = stTy->getNumElements() > 1
                                         ? stTy->getElementType(1)
                                         : i32();
                    // #5305 / §30.15: the decode twin of the Send item word
                    // (decodeChannelItemWord). For a scalar inner type this is
                    // the unchanged fix-#667 rule (ptrtoint + trunc/bitcast into
                    // the word).
                    llvm::Value* decoded = decodeChannelItemWord(
                        rawItem, chElem, innerTy, "tr");
                    // Build the nullable struct {i8=1, decoded}.
                    llvm::Value* nv = llvm::UndefValue::get(stTy);
                    nv = builder_.CreateInsertValue(
                        nv,
                        llvm::ConstantInt::get(nullablePrimHasValTy(), 1), {0u},
                        "tr.hv");
                    nv = builder_.CreateInsertValue(nv, decoded, {1u}, "tr.nv");
                    builder_.CreateStore(nv, outSlot);
                } else {
                    // Pointer type (class, string): rawItem is the object pointer.
                    // Class elements use the dispose_elem mechanism (the channel's
                    // dispose_elem calls the class destructor on undelivered items;
                    // a received class item is handed off with no extra release in
                    // TryReceive — the caller's ownership is balanced by the
                    // out-slot's own scope-end disposal). For string elements: the
                    // string from the Send argument is a fresh +1 allocation (e.g.
                    // a string-interpolation $"s{i}" via emitStringConcat); Send
                    // transfers ownership to the channel; TryReceive transfers it
                    // to the caller. There is no extra release in TryReceive — the
                    // caller's out-slot receives the owned reference and the
                    // stringReleaseEligible_ mechanism discharges it at scope end.
                    builder_.CreateStore(rawItem, outSlot);
                }
                builder_.CreateBr(contBB);
                builder_.SetInsertPoint(contBB);
                // fix #2938 / §22.3: flush any bracket on the normal-return edge.
                emitAccessorRefArgWriteBacks(outArgs, /*emit=*/true);
                finishTryOutStringWrite(outSlot, trStrOld, /*borrowed=*/false);
                llvm::Value* tryRecvOk =
                    builder_.CreateICmpNE(ok, builder_.getInt32(0), "ch.try.r");
                if (call.args[0].isDiscard)
                    disposeDiscardedOwnedOut(outSlot, chElem);
                return tryRecvOk;
            }

            // Count → int64.
            if (mname == "Count" && call.args.empty()) {
                auto* fn = runtime_.declare("bz_channel_count", i64(), {ptrTy()});
                llvm::Value* c = builder_.CreateCall(fn, {ch}, "ch.count");
                // Truncate to i32 (Bezel int).
                return builder_.CreateTrunc(c, i32(), "ch.count.i");
            }

            // IsClosed → bool.
            if (mname == "IsClosed" && call.args.empty()) {
                auto* fn = runtime_.declare("bz_channel_is_closed", i32(), {ptrTy()});
                llvm::Value* r = builder_.CreateCall(fn, {ch}, "ch.isclosed");
                return builder_.CreateICmpNE(r, builder_.getInt32(0));
            }

            // Close() — §30.15 (v0.334) / stdlib §6.9 (#1807): receiver-
            // initiated graceful close. Puts the channel in the same closed
            // state as disposing the last sender: buffered items stay
            // receivable, subsequent Send faults with
            // ChannelClosedException, and a pending SendAsync's item is
            // disposed and its task faulted (all inside
            // bz_channel_close). Idempotent.
            //
            // NOT the Dispose arm below: no slot-nulling and no core_refs
            // release. Nulling the receiver slot here would make the
            // `using var` scope-exit skip `bz_channel_dispose`, and the
            // undelivered buffered items would never be released — the exact
            // leak §28.2's exactly-once rule exists to prevent. The channel
            // stays alive and receivable after Close(); disposing it is a
            // separate, later act.
            if (mname == "Close" && call.args.empty()) {
                auto* fn = runtime_.declare("bz_channel_close",
                                            llvm::Type::getVoidTy(llvm_),
                                            {ptrTy(), ptrTy()});
                builder_.CreateCall(fn, {ch, getCCEVtable()});
                return nullptr;  // void
            }

            // Dispose() — explicit dispose of the channel (frees backing struct).
            // Null the receiver slot after the call so any subsequent
            // using-var scope-exit reload sees null and skips (§28.2).
            if (mname == "Dispose" && call.args.empty()) {
                auto* fn = runtime_.declare("bz_channel_dispose",
                                            llvm::Type::getVoidTy(llvm_),
                                            {ptrTy(), ptrTy()});
                builder_.CreateCall(fn, {ch, getCCEVtable()});
                if (!checkedDisposal_) {
                    llvm::Type* slotTy = nullptr;
                    if (llvm::Value* slot = lvalueAddr(*ma->target, slotTy))
                        builder_.CreateStore(
                            llvm::ConstantPointerNull::get(ptrTy()), slot);
                }
                return nullptr;
            }

            // §30.15 / stdlib §6.9 v0.186 (#1724): ReceiveAll() — returns a
            // fresh IAsyncEnumerable<T>* / IOwningAsyncEnumerable<T>*
            // (vtable-backed enumerator). The drain enumerable mints a frame
            // per call (v0.258 §28.3 calls-mint) and is a separate object from
            // the channel — disposing it ends the enumeration without
            // affecting the channel. The owning variant (class T) uses
            // TakeCurrent at vtable slot 3; the borrowing variant (value/string T)
            // uses Current. Both share vtable slots 1 (Dispose) and 2
            // (MoveNextAsync). The IOE vtable is fetched at the call site
            // (single-consumer rule: a second ReceiveAll or a ReceiveAll begun
            // while a Receive task is parked raises IOE via bz_exc).
            if (mname == "ReceiveAll" && call.args.empty()) {
                llvm::Value* ioeVt = llvm::ConstantPointerNull::get(ptrTy());
                {   auto vit = builtinVtable_.find(
                        "InvalidOperationException");
                    if (vit != builtinVtable_.end()) ioeVt = vit->second;
                }
                // The owning flag is 1 for class-T channels, 0 for value-T
                // and string-T channels. Detect via the element type of the
                // receiver's genericArgs[0]: a Named-with-declaration type is a
                // class.
                int32_t is_owning = 0;
                if (recvTy && recvTy->kind == sema::TypeRef::Kind::Named &&
                    !recvTy->genericArgs.empty() && recvTy->genericArgs[0]) {
                    auto* elemTy = recvTy->genericArgs[0];
                    if (elemTy->kind == sema::TypeRef::Kind::Named &&
                        elemTy->declaration &&
                        elemTy->declaration->kind ==
                            ast::TypeDeclKind::Class)
                        is_owning = 1;
                }
                auto* fn = runtime_.declare("bz_channel_recv_all_init", ptrTy(),
                                            {ptrTy(), ptrTy(), i32()});
                llvm::Value* es = builder_.CreateCall(
                    fn, {ch, ioeVt, builder_.getInt32(is_owning)},
                    "ch.recvall");
                // Single-consumer violation surfaces as IOE via bz_exc on
                // the runtime side (see bz_channel_recv_all_init). Mirror the
                // TryReceive / Send arm and check bz_exc here so the exception
                // propagates into the caller's handler.
                emitPendingCheck();
                return es;
            }
        }
    }

    // -----------------------------------------------------------------------
    // ChannelSender<T> instance methods (receiver type name == "ChannelSender").
    // -----------------------------------------------------------------------
    {
        auto* recvTy = ctx_.exprType(*ma->target);
        bool isSender = recvTy && recvTy->kind == sema::TypeRef::Kind::Named &&
                        builtinTypeName(recvTy) == "ChannelSender";
        if (isSender) {
            llvm::Value* tx = lowerExpr(*ma->target);
            if (!tx) return nullptr;

            // Send(owned item): transfer ownership into the channel.
            // per fix #634 / §30.15: bz_channel_sender_send now takes cce_vtable
            // and signals ChannelClosedException via bz_exc when closed.
            // v0.174 (#809): cfe_vtable signals ChannelFullException via bz_exc on
            // a full bounded channel (the sync Send never blocks).
            if (mname == "Send" && call.args.size() == 1 && call.args[0].value) {
                llvm::Value* item = nullptr;
                // fix #5359 (§15.4, v0.313): lowerExpr returns null for a
                // CollectionLiteralExpr because it is not a general expression.
                // Handle inline array literals here the same way buildOrderedArgs
                // does: materialize element-by-element into a stack alloca.
                if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(
                        call.args[0].value.get())) {
                    const sema::TypeRef* elemTy =
                        !recvTy->genericArgs.empty() ? recvTy->genericArgs[0]
                                                     : nullptr;
                    if (elemTy && elemTy->kind == sema::TypeRef::Kind::InlineArray) {
                        llvm::Type* arrLlvmTy = lowerTypeRef(elemTy);
                        if (auto* aty = llvm::dyn_cast<llvm::ArrayType>(arrLlvmTy)) {
                            llvm::AllocaInst* aslot = entryAlloca(aty);
                            builder_.CreateStore(
                                llvm::ConstantAggregateZero::get(aty), aslot);
                            llvm::Type* elTy = aty->getElementType();
                            for (std::size_t k = 0;
                                 k < cl->elements.size() &&
                                 k < aty->getNumElements(); ++k) {
                                if (!cl->elements[k]) continue;
                                llvm::Value* ev = lowerExpr(*cl->elements[k]);
                                if (!ev) {
                                    ctx_.diagnostics().report(
                                        Severity::Error,
                                        cl->elements[k]->span.begin,
                                        "internal: lowerExpr returned null for "
                                        "inline-array element in ChannelSender.Send "
                                        "argument — #5359");
                                    continue;
                                }
                                // fix #10761 (§5.1 / §15.4 / §15.1, v0.361): the ONE element conversion
                                // (see lowerLocalDecl's inline-array literal arm, #10620).
                                ev = coerceArrayElementToElementType(ev, elemTy->arrayElement,
                                                                     cl->elements[k].get());
                                if (ev->getType() != elTy &&
                                    ev->getType()->isIntegerTy() &&
                                    elTy->isIntegerTy()) {
                                    unsigned eb = ev->getType()->getIntegerBitWidth();
                                    unsigned db = elTy->getIntegerBitWidth();
                                    ev = db > eb ? builder_.CreateSExt(ev, elTy)
                                                 : builder_.CreateTrunc(ev, elTy);
                                }
                                builder_.CreateStore(
                                    ev, builder_.CreateGEP(
                                           aty, aslot,
                                           {builder_.getInt32(0),
                                            builder_.getInt32(static_cast<unsigned>(k))}));
                            }
                            item = builder_.CreateLoad(aty, aslot);
                        }
                    }
                }
                if (!item) {
                    item = lowerExpr(*call.args[0].value);
                    if (!item) return nullptr;
                }
                // #5305 / §30.15 / #5305-ff2: shared item-word encoding (see
                // encodeChannelItemWord) — an aggregate element crosses as a
                // pointer to a fresh cell instead of the pre-fix illegal
                // `bitcast %record.P to i64`. #5305-ff2: the element TypeRef T
                // is threaded in so the codec gates on
                // `sema::isAggregateChannelElement(T)`.
                llvm::Value* itemArg = encodeChannelItemWord(
                    item, recvTy->genericArgs.empty() ? nullptr
                                                     : recvTy->genericArgs[0],
                    "send");
                auto* fn = runtime_.declare("bz_channel_sender_send",
                                            llvm::Type::getVoidTy(llvm_),
                                            {ptrTy(), ptrTy(), ptrTy(), ptrTy(), i32()});
                builder_.CreateCall(fn, {tx, itemArg, getCCEVtable(),
                                         getCFEVtable(),
                                         sendBorrowedStrArg(
                                             recvTy, call.args[0].value.get())});
                emitPendingCheck();  // fix #634 / v0.174 #809: bz_exc on closed or full
                return nullptr;
            }

            // v0.174 (#809) / §6.9: SendAsync(owned item): Task — awaits capacity.
            // Mirrors Send's item encoding but returns the awaitable Task the
            // runtime hands back (already-done when space is free / unbounded;
            // pending on a full bounded channel until a Receive frees a slot).
            // The close-while-waiting fault (ChannelClosedException) is delivered
            // THROUGH the task and surfaces at the caller's await site — so no
            // emitPendingCheck here (unlike the synchronous Send).
            if (mname == "SendAsync" && call.args.size() == 1 &&
                call.args[0].value) {
                llvm::Value* item = nullptr;
                // fix #5359 (§15.4, v0.313): same inline-array materialization as
                // the Send arm above — lowerExpr returns null for CollectionLiteralExpr.
                if (auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(
                        call.args[0].value.get())) {
                    const sema::TypeRef* elemTy =
                        !recvTy->genericArgs.empty() ? recvTy->genericArgs[0]
                                                     : nullptr;
                    if (elemTy && elemTy->kind == sema::TypeRef::Kind::InlineArray) {
                        llvm::Type* arrLlvmTy = lowerTypeRef(elemTy);
                        if (auto* aty = llvm::dyn_cast<llvm::ArrayType>(arrLlvmTy)) {
                            llvm::AllocaInst* aslot = entryAlloca(aty);
                            builder_.CreateStore(
                                llvm::ConstantAggregateZero::get(aty), aslot);
                            llvm::Type* elTy = aty->getElementType();
                            for (std::size_t k = 0;
                                 k < cl->elements.size() &&
                                 k < aty->getNumElements(); ++k) {
                                if (!cl->elements[k]) continue;
                                llvm::Value* ev = lowerExpr(*cl->elements[k]);
                                if (!ev) {
                                    ctx_.diagnostics().report(
                                        Severity::Error,
                                        cl->elements[k]->span.begin,
                                        "internal: lowerExpr returned null for "
                                        "inline-array element in ChannelSender.SendAsync "
                                        "argument — #5359");
                                    continue;
                                }
                                // fix #10761 (§5.1 / §15.4 / §15.1, v0.361): the ONE element conversion
                                // (see lowerLocalDecl's inline-array literal arm, #10620).
                                ev = coerceArrayElementToElementType(ev, elemTy->arrayElement,
                                                                     cl->elements[k].get());
                                if (ev->getType() != elTy &&
                                    ev->getType()->isIntegerTy() &&
                                    elTy->isIntegerTy()) {
                                    unsigned eb = ev->getType()->getIntegerBitWidth();
                                    unsigned db = elTy->getIntegerBitWidth();
                                    ev = db > eb ? builder_.CreateSExt(ev, elTy)
                                                 : builder_.CreateTrunc(ev, elTy);
                                }
                                builder_.CreateStore(
                                    ev, builder_.CreateGEP(
                                           aty, aslot,
                                           {builder_.getInt32(0),
                                            builder_.getInt32(static_cast<unsigned>(k))}));
                            }
                            item = builder_.CreateLoad(aty, aslot);
                        }
                    }
                }
                if (!item) {
                    item = lowerExpr(*call.args[0].value);
                    if (!item) return nullptr;
                }
                // #5305 / §30.15 / #5305-ff2: the SAME item-word encoding as the
                // sync Send above (encodeChannelItemWord) — SendAsync hands the
                // identical word to the identical runtime entry point, so it
                // gets the identical element TypeRef T.
                llvm::Value* itemArg = encodeChannelItemWord(
                    item, recvTy->genericArgs.empty() ? nullptr
                                                     : recvTy->genericArgs[0],
                    "sendasync");
                auto* fn = runtime_.declare("bz_channel_sender_send_async", ptrTy(),
                                            {ptrTy(), ptrTy(), ptrTy(), i32()});
                return builder_.CreateCall(
                    fn,
                    {tx, itemArg, getCCEVtable(),
                     sendBorrowedStrArg(recvTy, call.args[0].value.get())},
                    "ch.sendasync");
            }

            // Dispose() — release this sender handle (may close the channel).
            // Null the receiver slot after the call so any subsequent
            // using-var scope-exit reload sees null and skips (§28.2).
            //
            // narrow #6314 (§28.2 / §28.3, v0.357): in CHECKED disposal mode
            // too. `bz_channel_sender_release` deletes the handle — a sender
            // has no disposed flag and no quarantine — so the checked-mode
            // exemption the collection arms need (their guard reads the flag
            // through the slot) kept a dangling pointer here, and the handle
            // was then released again by the dispatcher's own `ChannelSender`
            // arm (this arm returns no value, so the call falls through to it)
            // and a third time by §28.3's scope-end auto-drop. With the slot
            // nulled both later releases reload null, which the runtime skips.
            if (mname == "Dispose" && call.args.empty()) {
                auto* fn = runtime_.declare("bz_channel_sender_release",
                                            llvm::Type::getVoidTy(llvm_),
                                            {ptrTy(), ptrTy()});
                builder_.CreateCall(fn, {tx, getCCEVtable()});
                if (ma) {
                    llvm::Type* slotTy = nullptr;
                    if (llvm::Value* slot = lvalueAddr(*ma->target, slotTy))
                        builder_.CreateStore(
                            llvm::ConstantPointerNull::get(ptrTy()), slot);
                }
                return nullptr;
            }
        }
    }

    // -----------------------------------------------------------------------
    // Domain.Spawn(entry, arg?) — static class "Domain".
    // The entry expression is a static method reference (a MemberAccessExpr
    // like `Worker.Compute` or `Producer.SendOne`). We:
    //   1. Resolve the MethodSymbol from the entry expression.
    //   2. Build a static adapter function: `void* adapter(void* arg)` that
    //      calls the actual method with the right ABI and returns the result
    //      as a void* (or null for void). The adapter is what bz_domain_spawn
    //      receives as its entry_fn.
    //   3. Lower the optional argument and pass it to bz_domain_spawn.
    // -----------------------------------------------------------------------
    {
        auto* targetId = dynamic_cast<const ast::IdentifierExpr*>(ma->target.get());
        if (targetId && targetId->name == "Domain" && mname == "Spawn" &&
            !call.args.empty()) {
            const ast::Expr* entryExpr = call.args[0].value.get();
            if (!entryExpr) return nullptr;

            // #3181 / §30.14 / bz_domain_spawn arg_ptr comment: a struct-
            // typed spawn value crosses the boundary as a heap copy of the
            // value (the address is passed as the spawn's void* arg); the
            // receiver loads it and frees the copy. Pointer-typed (class)
            // values pass through (ownership transfer); integer-typed values
            // pack their zero-extended bits into the slot; **floating-point
            // values** (`f32` / `f64`) — also sendable per §30.14 — use the
            // SAME heap-copy path the struct branch uses (one unified "any
            // value-type payload" lowering; bits-in-slot has no representation
            // for `float` and is meaningless for structs > 8 bytes). The pre-
            // fix `bitcast → i64` fallback hit the verifier for both structs
            // not exactly 8 bytes AND for f32/f64 (followed by a `zext`
            // extension on a non-integer, both illegal) — the float/double
            // case is a current-day verifier abort, not a future-type hazard.
            // sharpen #3181: unsupported LLVM types (anything that is not
            // pointer / integer / float / struct) now produce an explicit
            // codegen diagnostic instead of an opaque verifier abort.
            // fix #3239: `expectedTy` is the entry's actual parameter type.
            // For a float / double literal the static type (default f64) does
            // not match a f32 entry param — the pre-fix sender used
            // `val->getType()` for both the malloc size AND the heap-store
            // type, so an f64 literal → 8-byte slot stored as f64, while the
            // receiver read 4 bytes as f32 and got the lower 4 bytes of the
            // i64 (the low half of 3.25's double representation is all-zero).
            // Coerce first so the heap copy is the entry param's size and
            // representation; receiver-side castToParamTy already loads the
            // expected type, so the round-trip aligns.
            auto spawnValueToVoidPtr = [&](llvm::Value* val,
                                           llvm::Type*  expectedTy)
                                       -> llvm::Value* {
                if (val->getType()->isPointerTy()) return val;
                if (val->getType()->isIntegerTy(64))
                    return builder_.CreateIntToPtr(val, ptrTy(),
                                                   "spawn.arg.cast");
                if (val->getType()->isIntegerTy())
                    return builder_.CreateIntToPtr(
                        builder_.CreateZExt(val, i64()), ptrTy(),
                        "spawn.arg.cast");
                if (val->getType()->isFloatTy() ||
                    val->getType()->isDoubleTy() ||
                    val->getType()->isStructTy()) {
                    // Coerce f64 → f32 (or f32 → f64) when the literal's
                    // static type doesn't match the entry param.
                    if (expectedTy &&
                        (expectedTy->isFloatTy() ||
                         expectedTy->isDoubleTy())) {
                        if (val->getType()->isDoubleTy() &&
                            expectedTy->isFloatTy())
                            val = builder_.CreateFPTrunc(val, expectedTy,
                                "spawn.arg.coerce.f64tof32");
                        else if (val->getType()->isFloatTy() &&
                                 expectedTy->isDoubleTy())
                            val = builder_.CreateFPExt(val, expectedTy,
                                "spawn.arg.coerce.f32tof64");
                    }
                    // #3181 (struct) / sharpen #3181 (f32 / f64): heap-copy
                    // the value and pass the address. §30.14 says every
                    // sendable value type crosses as a copy; the runtime
                    // contract (bz_domain_spawn's arg_ptr comment) names the
                    // copy's ADDRESS as the spawn arg.
                    auto* mallocFn = runtime_.declare("malloc", ptrTy(), {i64()});
                    int64_t sz = static_cast<int64_t>(
                        module_->getDataLayout().getTypeAllocSize(
                            val->getType()));
                    llvm::Value* slot = builder_.CreateCall(
                        mallocFn, {builder_.getInt64(sz)},
                        "spawn.arg.slot");
                    builder_.CreateStore(val,
                        builder_.CreateBitCast(slot,
                            val->getType()->getPointerTo()));
                    return slot;
                }
                // sharpen #3181: the pre-fix `bitcast → i64` fallback
                // produced an opaque IR-verifier abort whenever a non-
                // pointer / non-integer type slipped past sema. Replace
                // with a loud codegen diagnostic that names the type — a
                // reviewer-facing failure rather than a silent wrong-IR
                // pass-through (and §30.14's sendability check at the call
                // site ought to have rejected anything that reaches here).
                if (call.args[1].value) {
                    ctx_.diagnostics().report(
                        Severity::Error, call.args[1].value->span.begin,
                        "internal: unsupported spawn-arg LLVM type in "
                        "Domain.Spawn marshalling — f32 / f64 / struct are "
                        "handled via heap copy, integer / pointer via bits "
                        "and passthrough, anything else is a codegen gap "
                        "(\xC2\xA7""30.14 / #3181)");
                }
                return builder_.CreateIntToPtr(
                    builder_.getInt64(0), ptrTy(),
                    "spawn.arg.cast.unreachable");
            };

            // Resolve the entry method symbol.
            sema::MethodSymbol* entryMs =
                dynamic_cast<sema::MethodSymbol*>(ctx_.exprSymbol(*entryExpr));

            // §30.14 / fix #1228, #1490: non-capturing lambda as Domain.Spawn
            // entry, with or without a value-typed spawn argument. The spec
            // admits `Domain.Spawn<A, R>(entry: (owned A) -> owned R, owned
            // arg: A)` and its by-value-`A` sibling (stdlib §6.8) — a single-
            // param non-capturing lambda entry, exactly like the zero-param
            // `() -> R` form fix #1228 already handled. A non-capturing lambda
            // lowers to a closure cell { fn_ptr, env_ptr=null, rc=1,
            // envdtor=null }. We build a spawn adapter that loads fn+env from
            // the cell, calls fn(env, arg...), releases the closure, and
            // marshals the result. per §30.14 / §27.5.
            if (!entryMs) {
                if (auto* lamExpr =
                        dynamic_cast<const ast::LambdaExpr*>(entryExpr)) {
                    // nExtra is 0 (`Domain.Spawn(() => …)`) or 1 (`Domain.Spawn(
                    // (a: A) => …, arg)`) per stdlib §6.8's Spawn overload set
                    // (at most one `arg: A`; multiple values are aggregated by
                    // the caller into one sendable type before this call).
                    std::size_t nExtra =
                        call.args.size() > 1 ? call.args.size() - 1 : 0;

                    // 1. Lower the lambda → closure cell (inline transient).
                    llvm::Value* closureCell = lowerLambda(*lamExpr);
                    if (!closureCell) return nullptr;

                    // 2. Compute the lambda fn's LLVM return type, mirroring
                    //    lowerLambda's retTy logic so the indirect call type-
                    //    checks in IR. fn signature: (ptr env_ptr, params...)
                    //    -> lamRetTy.
                    llvm::Type* lamRetTy = i32();  // default (unresolved)
                    if (lamExpr->isAsync) {
                        // async lambda: state machine wraps into Task → ptr.
                        lamRetTy = ptrTy();
                    } else if (lamExpr->exprBody) {
                        if (sema::TypeRef* rt =
                                ctx_.exprType(*lamExpr->exprBody))
                            lamRetTy = lowerTypeRef(rt);
                        else if (isLambdaExprBodyVoidBuiltin(*lamExpr))
                            lamRetTy = llvm::Type::getVoidTy(llvm_);
                    } else {
                        // Block-body: use the sema-inferred funcReturn.
                        if (sema::TypeRef* lamTy =
                                ctx_.exprType(*lamExpr)) {
                            if (lamTy->kind ==
                                    sema::TypeRef::Kind::Function &&
                                    lamTy->funcReturn) {
                                llvm::Type* inf =
                                    lowerTypeRef(lamTy->funcReturn);
                                if (inf != i32()) lamRetTy = inf;
                            }
                        }
                    }

                    // 2b. fix #1490: compute the lambda's user-parameter LLVM
                    // types (mirroring lowerLambda's explicit-annotation
                    // path) so the indirect call below is built with the
                    // exact signature lowerLambda gave the closure's fn —
                    // without this the adapter always called fn_ptr(env_ptr)
                    // with a single-arg function type, which is a type
                    // mismatch (undefined behavior) against the two-plus-arg
                    // function lowerLambda actually emitted for `(n: int) =>
                    // …`, corrupting the stack the pthread trampoline reads.
                    const std::vector<sema::Symbol*>* lamParamSyms =
                        ctx_.lambdaParams(lamExpr);
                    std::vector<llvm::Type*> lamParamTys;
                    if (lamParamSyms) {
                        for (sema::Symbol* ps : *lamParamSyms) {
                            auto* par =
                                dynamic_cast<sema::ParameterSymbol*>(ps);
                            llvm::Type* pty = i32();
                            if (par && par->declType) {
                                if (sema::TypeRef* rt =
                                        ctx_.resolvedType(*par->declType))
                                    pty = lowerTypeRef(rt);
                            } else if (par && par->resolvedDeclType) {
                                pty = lowerTypeRef(par->resolvedDeclType);
                            }
                            lamParamTys.push_back(pty);
                        }
                    }
                    // Lambda fn LLVM type: (ptr env_ptr, params...) -> lamRetTy.
                    std::vector<llvm::Type*> lamFnParamTys;
                    lamFnParamTys.push_back(ptrTy());
                    for (llvm::Type* t : lamParamTys) lamFnParamTys.push_back(t);
                    auto* lamFnTy = llvm::FunctionType::get(
                        lamRetTy, lamFnParamTys, false);

                    // 3. Build spawn adapter: void* adapter(void* arg).
                    //    nExtra==0: arg IS the closure cell (fix #1228 shape).
                    //    nExtra>=1: arg is a malloc'd void*[1+nExtra] array —
                    //    slot 0 the closure cell, slots 1.. the extra Spawn
                    //    args in call order (the cell itself is not sendable
                    //    data, so it cannot ride in the single-arg fast path
                    //    the static-method adapter below uses for one arg).
                    //    The adapter loads fn+env from the cell, calls
                    //    fn(env, arg...), releases the closure, and marshals
                    //    the result. per §30.14 / fix #1490/#1491.
                    std::string aName = "spawn.lam$" +
                        std::to_string(synthSeq_.spawnLambda++);
                    auto* aTy = llvm::FunctionType::get(
                        ptrTy(), {ptrTy()}, false);
                    auto* adapter = llvm::Function::Create(
                        aTy, llvm::Function::InternalLinkage,
                        aName, module_.get());

                    {
                        llvm::Function*   svFn   = currentFn_;
                        llvm::Value*      svThis = currentThis_;
                        llvm::BasicBlock* svBB   = builder_.GetInsertBlock();

                        currentFn_   = adapter;
                        currentThis_ = nullptr;
                        auto* aBB = llvm::BasicBlock::Create(
                            llvm_, "entry", adapter);
                        builder_.SetInsertPoint(aBB);

                        llvm::Value* argParam = adapter->getArg(0);

                        // Cast a packed void* slot value to the lambda
                        // param's expected type — mirrors the static-method
                        // adapter's castToParamTy below (that lambda is
                        // scoped to the entryMs-found branch, so it is not
                        // reachable here).
                        // fix #3237: mirror the static-method adapter's `castToParamTy` shape
                        // so a struct (or float / double) extra arg that the
                        // sender heap-copied is loaded back as the user
                        // param's actual type — not bitcast to i64. The
                        // pre-fix fall-through was `CreatePtrToInt(voidPtr,
                        // i64())`, which returned an i64 where the lambda's
                        // actual param type is `%choice.CInt { i32, {i8},
                        // {i32} }` (or f32 / f64); the indirect call to
                        // the lambda then mismatched the function-type's
                        // param against the i64 operand and the verifier
                        // aborted with `i32Call parameter type does not
                        // match function signature!`.
                        auto castSlotToParamTy =
                            [&](llvm::Value* voidPtr,
                                llvm::Type* paramTy) -> llvm::Value* {
                            if (paramTy->isPointerTy()) return voidPtr;
                            if (paramTy->isIntegerTy(64))
                                return builder_.CreatePtrToInt(voidPtr, i64());
                            if (paramTy->isIntegerTy(32)) {
                                llvm::Value* w =
                                    builder_.CreatePtrToInt(voidPtr, i64());
                                return builder_.CreateTrunc(w, i32());
                            }
                            if (paramTy->isFloatTy() ||
                                paramTy->isDoubleTy() ||
                                paramTy->isStructTy()) {
                                return builder_.CreateLoad(paramTy,
                                    builder_.CreateBitCast(voidPtr,
                                        paramTy->getPointerTo()));
                            }
                            return builder_.CreatePtrToInt(voidPtr, i64());
                        };

                        llvm::Value* cellArg;
                        llvm::Value* extraSlotVal = nullptr;
                        if (nExtra == 0) {
                            cellArg = argParam;
                        } else {
                            // #10424 (stdlib §6.8, §30.14, v0.361): nExtra is
                            // 0 or 1 — sema refuses a spawn that passes more
                            // than one `arg` (#10241: "Domain.Spawn takes at
                            // most one `arg`") and requires the entry lambda's
                            // arity to EQUAL the number of spawn arguments
                            // (#10205) — so the packed array holds the closure
                            // cell at slot 0 and THE ONE `arg` at slot 1. The
                            // multi-slot unpack this used to loop over is
                            // unreachable and is gone.
                            llvm::Value* cellSlotPtr =
                                builder_.CreateInBoundsGEP(
                                    ptrTy(), argParam, builder_.getInt64(0),
                                    "spawn.lam.cellslot");
                            cellArg = builder_.CreateLoad(
                                ptrTy(), cellSlotPtr, "spawn.lam.cell");
                            llvm::Value* slotPtr =
                                builder_.CreateInBoundsGEP(
                                    ptrTy(), argParam, builder_.getInt64(1),
                                    "spawn.lam.argslot");
                            extraSlotVal = builder_.CreateLoad(
                                ptrTy(), slotPtr, "spawn.lam.arg");
                            // Free the packed array now that everything is
                            // loaded out of it.
                            auto* freeFn = runtime_.declare(
                                "free", llvm::Type::getVoidTy(llvm_),
                                {ptrTy()});
                            builder_.CreateCall(freeFn, {argParam});
                        }

                        // Load fn_ptr from closure cell slot 0.
                        llvm::Value* fnPtr = builder_.CreateLoad(
                            ptrTy(), cellArg, "spawn.lam.fn");
                        // Load env_ptr from closure cell slot 1 (offset 8).
                        llvm::Value* envSlot = builder_.CreateGEP(
                            ptrTy(), cellArg,
                            {builder_.getInt32(1)},
                            "spawn.lam.env.slot");
                        llvm::Value* envPtr = builder_.CreateLoad(
                            ptrTy(), envSlot, "spawn.lam.env");

                        // Invoke lambda: fn_ptr(env_ptr, arg0) — the entry lambda
                        // has at most ONE parameter (#10205 / #10424).
                        std::vector<llvm::Value*> callArgs;
                        callArgs.push_back(envPtr);
                        if (extraSlotVal) {
                            llvm::Type* pty = lamParamTys.empty()
                                ? ptrTy() : lamParamTys[0];
                            callArgs.push_back(
                                castSlotToParamTy(extraSlotVal, pty));
                        }
                        llvm::Value* lamRet =
                            builder_.CreateCall(lamFnTy, fnPtr, callArgs);

                        // fix #3237: free each per-slot heap-copy the sender
                        // made for a struct / float / double extra arg AFTER
                        // the entry has consumed it. The static-method
                        // adapter already tracks these individually; the
                        // lambda adapter has to do the same now that the
                        // sender's `spawnValueToVoidPtr` heap-copies structs
                        // and floats instead of bitcasting them into i64 —
                        // without this every struct/float extra arg leaks
                        // (measured under LSan: one heap copy per spawn per
                        // arg).
                        auto* freeArgsFn = runtime_.declare(
                            "free", llvm::Type::getVoidTy(llvm_), {ptrTy()});
                        if (extraSlotVal) {
                            llvm::Type* pty = lamParamTys.empty()
                                ? nullptr : lamParamTys[0];
                            if (pty && (pty->isStructTy() ||
                                        pty->isFloatTy() ||
                                        pty->isDoubleTy())) {
                                builder_.CreateCall(freeArgsFn, {extraSlotVal});
                            }
                        }

                        // Release closure cell in the spawned domain.
                        // Non-capturing lambda: rc=1→0, env=null, envdtor=null
                        // → free(cell). Caller transfers ownership on spawn;
                        // no caller-side release → no double-free. §28.9/§27.5.
                        auto* relFn = runtime_.declare(
                            "bz_closure_release",
                            llvm::Type::getVoidTy(llvm_), {ptrTy()});
                        builder_.CreateCall(relFn, {cellArg});

                        // fix #1491: marshal the lambda's result into the
                        // adapter's void* return, mirroring the static-method
                        // adapter below. Per §30.14 / stdlib §6.8 a value entry
                        // (`() -> R`) joins as a Task<R> whose result the runtime
                        // reads back from these bytes; a class entry
                        // (`() -> owned R`) crosses as the ptr; a unit entry
                        // (`() -> ()`) crosses as null. Before this the adapter
                        // always returned null, so `() => 42` joined to 0.
                        // Async entries keep the null return here — the runtime
                        // is meant to await the returned Task in-domain rather
                        // than treat it as the result (#1490/#1492/#1493).
                        if (lamExpr->isAsync ||
                            lamRetTy->isVoidTy() ||
                            lamRet->getType()->isVoidTy()) {
                            builder_.CreateRet(
                                llvm::ConstantPointerNull::get(ptrTy()));
                        } else if (lamRet->getType()->isPointerTy()) {
                            builder_.CreateRet(lamRet);
                        } else if (lamRet->getType()->isIntegerTy()) {
                            llvm::Value* wide = lamRet;
                            if (!wide->getType()->isIntegerTy(64))
                                wide = builder_.CreateZExt(wide, i64());
                            builder_.CreateRet(
                                builder_.CreateIntToPtr(wide, ptrTy()));
                        } else if (lamRet->getType()->isStructTy()) {
                            // fix #8400 (§35.12 / §30.14 / stdlib §6.8,
                            // v0.357): an AGGREGATE result — a sendable record
                            // or a value-like choice — crosses as a COPY of
                            // the value itself. The pre-fix code bitcast it
                            // (`Invalid bitcast` on `%record.Pt`), so a
                            // lambda entry returning a record did not compile.
                            // Same shape as the static-method adapter's
                            // aggregate arm below: heap-copy the value into a
                            // block, return the block's ADDRESS, and let
                            // `bz_domain_spawn`'s `result_size` copy the
                            // value's bytes into the join task's result
                            // buffer.
                            uint64_t aggBytes = module_->getDataLayout()
                                                    .getTypeAllocSize(
                                                        lamRet->getType());
                            auto* aggMalloc =
                                runtime_.declare("malloc", ptrTy(), {i64()});
                            llvm::Value* aggCell = builder_.CreateCall(
                                aggMalloc,
                                {builder_.getInt64((int64_t)aggBytes)},
                                "spawn.lam.ret.cell");
                            builder_.CreateStore(lamRet, builder_.CreateBitCast(
                                aggCell, lamRet->getType()->getPointerTo()));
                            builder_.CreateRet(aggCell);
                        } else {
                            // Floating-point / other value result: reinterpret
                            // the bits as i64, then inttoptr (the join reads the
                            // low bytes back out under the result type).
                            llvm::Value* bits =
                                builder_.CreateBitCast(lamRet, i64());
                            builder_.CreateRet(
                                builder_.CreateIntToPtr(bits, ptrTy()));
                        }

                        currentFn_   = svFn;
                        currentThis_ = svThis;
                        if (svBB) builder_.SetInsertPoint(svBB);
                    }

                    // 4. Lower the Spawn argument(s) and pass to
                    //    bz_domain_spawn. nExtra==0: the closure cell is the
                    //    arg directly (fix #1228 shape). nExtra==1: pack the
                    //    closure cell + THE ONE `arg` into a malloc'd void*[2]
                    //    array; the adapter frees it. Either way ownership of
                    //    the cell (and any class-typed extra arg — moved per
                    //    §30.14) transfers to the spawned domain's adapter; no
                    //    caller-side release.
                    llvm::Value* spawnArg = closureCell;
                    if (nExtra == 1) {
                        // #10424 (stdlib §6.8, §30.14, v0.361): nExtra is 0 or
                        // 1 — sema refuses a spawn that passes more than one
                        // `arg` (#10241: "Domain.Spawn takes at most one
                        // `arg`") and requires the entry lambda's arity to
                        // EQUAL the number of spawn arguments (#10205) — so
                        // the packed array holds the closure cell at slot 0 and
                        // THE ONE `arg` at slot 1. The multi-slot packing this
                        // used to loop over is unreachable and is gone.
                        auto* mallocFn = runtime_.declare("malloc", ptrTy(), {i64()});
                        llvm::Value* arrSize = builder_.getInt64(2 * 8u);
                        llvm::Value* arr = builder_.CreateCall(
                            mallocFn, {arrSize}, "spawn.lam.argpack");
                        llvm::Value* cellSlotPtr = builder_.CreateInBoundsGEP(
                            ptrTy(), arr, builder_.getInt64(0),
                            "spawn.lam.cellslot.store");
                        builder_.CreateStore(closureCell, cellSlotPtr);
                        const auto& a = call.args[1];
                        if (a.value) {
                            llvm::Value* val = lowerExpr(*a.value);
                            if (!val) {
                                // #1386: ICE — lowerExpr returned null for a
                                // Domain.Spawn argument; the expression kind
                                // is not yet handled by codegen.
                                ctx_.diagnostics().report(
                                    Severity::Error, a.value->span.begin,
                                    "internal: lowerExpr returned null for "
                                    "Domain.Spawn argument — #1386");
                            } else {
                                // fix #3237: use the same `spawnValueToVoidPtr`
                                // unified marshalling the static-method adapter
                                // uses, so a struct (or float / double) extra
                                // arg rides on the heap-copy path instead of the
                                // pre-fix `bitcast → i64` fallback. The fallback
                                // is invalid IR for any struct not exactly 8
                                // bytes — a choice like `%choice.CInt { i32,
                                // {i8}, {i32} }` is 12 bytes, so `bitcast … to
                                // i64` is `Invalid bitcast`; the inttoptr
                                // cascade then produces `Referring to an
                                // argument in another function!` and `Function
                                // return type does not match operand type of
                                // return inst!` errors when the receiver (whose
                                // castSlotToParamTy also needs the struct case
                                // — fixed below) tries to round-trip the value.
                                // The expected type is the lambda's user-param
                                // type so an f64 literal is coerced to an f32
                                // entry param just like in the static-method fix
                                // #3239.
                                llvm::Type* expectedTy = lamParamTys.empty()
                                    ? nullptr : lamParamTys[0];
                                llvm::Value* asPtr =
                                    spawnValueToVoidPtr(val, expectedTy);
                                llvm::Value* slotPtr =
                                    builder_.CreateInBoundsGEP(
                                        ptrTy(), arr, builder_.getInt64(1),
                                        "spawn.lam.argslot.store");
                                builder_.CreateStore(asPtr, slotPtr);
                            }
                        }
                        spawnArg = arr;
                    } else if (nExtra >= 2) {
                        // #10424 (stdlib §6.8, §30.14, v0.361): UNREACHABLE —
                        // the multi-argument PACKING this branch used to do is
                        // gone; see the sender-side guard in the static-method
                        // path below for the full argument.
                        ctx_.diagnostics().report(
                            Severity::Error, call.span.begin,
                            "internal: multi-argument Domain.Spawn reached "
                            "codegen — stdlib §6.8 declares no Spawn row that "
                            "binds more than one `arg` (§6.8, §30.14, "
                            "#10424)");
                    }

                    // 5. bz_domain_spawn(adapter, spawnArg, dfe_vtable,
                    //    result_size).
                    auto* spawnFn = runtime_.declare("bz_domain_spawn", ptrTy(),
                                                     {ptrTy(), ptrTy(), ptrTy(), i64()});
                    // fix #8400 (§35.12 / §30.14 / stdlib §6.8, v0.357): the
                    // aggregate result's byte size (0 = the ptr-sized
                    // contract) — see the static-method call site below.
                    llvm::Value* spawnResultSize = builder_.getInt64(0);
                    if (lamRetTy->isStructTy()) {
                        spawnResultSize = builder_.getInt64((int64_t)
                            module_->getDataLayout().getTypeAllocSize(
                                lamRetTy));
                    }
                    return builder_.CreateCall(
                        spawnFn,
                        {adapter, spawnArg, getDFEVtable(), spawnResultSize},
                        "domain.spawn");
                }
                return nullptr;
            }

            // Find the actual LLVM function for the method.
            auto mfIt = methodFns_.find(entryMs);
            if (mfIt == methodFns_.end()) return nullptr;
            llvm::Function* origFn = mfIt->second;

            // Compute the number of extra arguments (args beyond pos 0).
            // Each extra arg is owned-transferred into the spawned domain.
            // §30.14 / #693: the `arg` at pos 1 is owned-consumed — it is the
            // ONLY `arg` a stdlib §6.8 row binds (#10424).
            std::size_t nExtra = call.args.size() > 1 ? call.args.size() - 1 : 0;
            std::size_t nOrigParams = origFn->arg_size();

            // Build the adapter: `void* adapter(void* arg)`.
            // The adapter's body:
            //   - N==0 params: call origFn(), ignore arg.
            //   - N==1 param:  call origFn(arg) — arg IS the single param value.
            //   - N>=2 params: arg is a malloc'd void*[N] array; unpack each slot,
            //     free the array, then call origFn(p0, p1, …).
            // Return value: origFn's result cast to void* (or null for void).
            // per §30.14 / #693
            //
            // #10424 (stdlib §6.8, §30.14, v0.361): the N>=2 shape used to
            // serve a MULTI-ARGUMENT spawn, and that is unreachable now — sema
            // requires the entry's arity to EQUAL the number of spawn
            // arguments (#10205 for a lambda entry, #10210 for a method
            // reference) and refuses a spawn that passes more than one `arg`
            // (#10241), so a spawn entry has at most ONE parameter. The N>=2
            // arm is kept, because it is still reachable by another route (see
            // the comment on the arm itself).
            std::string adaptName = "spawn.adapter$" +
                std::to_string(synthSeq_.spawnAdapter++);
            auto* adaptFnTy = llvm::FunctionType::get(ptrTy(), {ptrTy()}, false);
            auto* adapter = llvm::Function::Create(
                adaptFnTy, llvm::Function::InternalLinkage,
                adaptName, module_.get());

            // Emit the adapter body.
            {
                llvm::Function* savedFn = currentFn_;
                llvm::Value*    savedThis = currentThis_;
                llvm::BasicBlock* savedBB = builder_.GetInsertBlock();

                currentFn_   = adapter;
                currentThis_ = nullptr;
                auto* entryBB = llvm::BasicBlock::Create(llvm_, "entry", adapter);
                builder_.SetInsertPoint(entryBB);

                llvm::Value* argParam = adapter->getArg(0);  // void* arg

                // Helper: cast a void* to the expected param type.
                // For struct-typed params (#3181: a value-like sendable
                // choice or sendable record) and for f32 / f64 sendable
                // primitives (sharpen #3181), the void* is the ADDRESS of a
                // heap copy the caller malloc'd; load the value out of it.
                // The caller records the same slot in heapCopiesToFree so
                // we free it after the entry call returns. The pre-fix
                // ptrtoint fallback is invalid for any non-trivial struct
                // and silently wrong for any 8-byte struct; for f32 / f64
                // the pre-fix code hit the verifier with `ptrtoint` of a
                // pointer-as-i64 fed into a float call.
                auto castToParamTy = [&](llvm::Value* voidPtr,
                                         llvm::Type*  paramTy) -> llvm::Value* {
                    if (paramTy->isPointerTy()) return voidPtr;
                    if (paramTy->isIntegerTy(64))
                        return builder_.CreatePtrToInt(voidPtr, i64());
                    if (paramTy->isIntegerTy(32)) {
                        llvm::Value* w = builder_.CreatePtrToInt(voidPtr, i64());
                        return builder_.CreateTrunc(w, i32());
                    }
                    if (paramTy->isFloatTy() ||
                        paramTy->isDoubleTy() ||
                        paramTy->isStructTy()) {
                        // #3181 (struct) / sharpen #3181 (f32 / f64):
                        // heap-copy of the value — load it.
                        return builder_.CreateLoad(paramTy,
                            builder_.CreateBitCast(voidPtr,
                                paramTy->getPointerTo()));
                    }
                    return builder_.CreatePtrToInt(voidPtr, i64());
                };

                // Track void* slots that the sender malloc'd as heap copies
                // — we free each one after the entry call returns.
                // Pointer / int args do not allocate (the slot itself
                // carries the value or pointer bits); struct args DO, and
                // f32 / f64 sendable primitives DO (sharpen #3181 — they
                // ride on the same heap-copy path as structs). The
                // multi-arg packed array's slots are freed together with
                // the array below; we only need to track each heap copy
                // individually here.
                std::vector<llvm::Value*> heapCopiesToFree;
                auto* freeFn = runtime_.declare("free",
                                                llvm::Type::getVoidTy(llvm_),
                                                {ptrTy()});

                std::vector<llvm::Value*> callArgs;
                if (nOrigParams == 1) {
                    // Single-argument entry: arg IS the param value (single void*).
                    llvm::Type* pTy = origFn->getArg(0)->getType();
                    callArgs.push_back(castToParamTy(argParam, pTy));
                    if (pTy->isStructTy() || pTy->isFloatTy() ||
                        pTy->isDoubleTy())
                        heapCopiesToFree.push_back(argParam);
                } else if (nOrigParams >= 2) {
                    // #10424 (stdlib §6.8, §30.14, v0.361): the MULTI-ARGUMENT
                    // spawn this arm used to serve is UNREACHABLE — sema
                    // requires a spawn entry's arity to EQUAL the number of
                    // spawn arguments (#10205 for a lambda entry, #10210 for a
                    // method reference) and refuses a spawn that passes more
                    // than one `arg` (#10241), so an entry with two or more
                    // parameters can no longer be reached with two or more
                    // spawn arguments.
                    //
                    // The arm is KEPT because it is still reachable by a
                    // DIFFERENT route, which is NOT a multi-argument spawn:
                    // codegen's `isMain` (LlvmBackend_impl.hpp) is name-based,
                    // so a static method NAMED `Main` is given the process C
                    // ABI (argc/argv) even when sema (§33.2) does not make it
                    // an entry point — its LLVM arity is then 2 while its
                    // DECLARED arity is 1, and a one-argument spawn of it
                    // lands here (measured: `Domain.Spawn(C.Main, 1)` lowers
                    // with nOrigParams == 2 and nExtra == 1). That divergence
                    // is its own defect (filed separately); removing the arm
                    // here would only change HOW such a program fails, so the
                    // arm stays until that defect is fixed.
                    //
                    // Multi-argument entry: arg is a void*[N] malloc'd array.
                    // Unpack each slot from the array, then free the array
                    // AND any per-slot heap-copies the sender made.
                    for (std::size_t i = 0; i < nOrigParams; ++i) {
                        // GEP into the void*[] at index i.
                        llvm::Value* slotPtr = builder_.CreateInBoundsGEP(
                            ptrTy(), argParam,
                            builder_.getInt64(static_cast<uint64_t>(i)),
                            "spawn.slot" + std::to_string(i));
                        llvm::Value* slotVal = builder_.CreateLoad(
                            ptrTy(), slotPtr, "spawn.val" + std::to_string(i));
                        llvm::Type* pTy = origFn->getArg(i)->getType();
                        callArgs.push_back(castToParamTy(slotVal, pTy));
                        if (pTy->isStructTy() || pTy->isFloatTy() ||
                            pTy->isDoubleTy())
                            heapCopiesToFree.push_back(slotVal);
                    }
                    // Free the packed-arg array after unpacking.
                    builder_.CreateCall(freeFn, {argParam});
                }
                // else: nOrigParams == 0 — no-arg entry, no call args.

                llvm::Value* ret = builder_.CreateCall(origFn, callArgs);
                // #3181 / sharpen #3181: free every heap-copy the sender
                // made for a struct / f32 / f64 arg AFTER the entry has
                // consumed it (the entry runs synchronously here, so the
                // copy is no longer needed).
                for (llvm::Value* p : heapCopiesToFree)
                    builder_.CreateCall(freeFn, {p});
                if (origFn->getReturnType()->isVoidTy()) {
                    builder_.CreateRet(llvm::ConstantPointerNull::get(ptrTy()));
                } else if (origFn->getReturnType()->isPointerTy()) {
                    builder_.CreateRet(ret);
                } else if (ret->getType()->isStructTy()) {
                    // fix #8400 (§35.12 / §30.14 / stdlib §6.8, v0.357): an
                    // AGGREGATE result — a sendable record or a value-like
                    // choice (`Result<T, E>`) — crosses as a COPY of the
                    // value itself (§30.14: "A sendable value crosses as a
                    // copy"). The pre-fix code zext'd it
                    // (`ZExt only operates on integer` — an IR-verification
                    // abort on `%record.Pt` / `%"choice.Result$spec0"`), so
                    // such an entry did not compile at all.
                    //
                    // The adapter heap-copies the value into a block and
                    // returns the block's ADDRESS; `bz_domain_spawn`'s
                    // `result_size` (the byte size of the value) tells the
                    // runtime to copy the block's BYTES into the join task's
                    // result buffer (and free the block), so the await site
                    // reads the aggregate back as the type it is — the same
                    // shape an ordinary async method's result takes
                    // (`emitAsyncComplete` spills the value and completes
                    // the task with `getTypeAllocSize`), not as a pointer.
                    uint64_t aggBytes = module_->getDataLayout()
                                            .getTypeAllocSize(ret->getType());
                    auto* aggMalloc = runtime_.declare("malloc", ptrTy(), {i64()});
                    llvm::Value* aggCell = builder_.CreateCall(
                        aggMalloc, {builder_.getInt64((int64_t)aggBytes)},
                        "spawn.ret.cell");
                    builder_.CreateStore(ret, builder_.CreateBitCast(
                        aggCell, ret->getType()->getPointerTo()));
                    builder_.CreateRet(aggCell);
                } else {
                    // Value result: inttoptr. fix #3239: the pre-fix code
                    // did `ZExt(ret, i64)` unconditionally for any non-
                    // integer type, which is a verifier abort for a float /
                    // double entry (`ZExt only operates on integer`); the
                    // IR builder accepts the call silently under -DNDEBUG
                    // and the verifier catches it downstream. For a float
                    // entry the bitcast → int → zext → i64 path puts the
                    // float bits in the low 4 bytes of an i64 (the same
                    // shape the lambda adapter's else branch uses); the
                    // await site's `CreateLoad(resTy, resPtr)` reads
                    // `resultTy` bytes from offset 0, so a Task<float> sees
                    // the original f32 bits. For double: bitcast f64 → i64
                    // directly (both are 8 bytes; no zext needed). For an
                    // integer result the existing ZExt → i64 path keeps
                    // working.
                    llvm::Value* wide = ret;
                    if (wide->getType()->isFloatTy()) {
                        // f32 → i32 (bitcast) → i64 (zext).
                        wide = builder_.CreateBitCast(wide, i32(),
                            "spawn.ret.f32toi32");
                        wide = builder_.CreateZExt(wide, i64(),
                            "spawn.ret.zext");
                    } else if (wide->getType()->isDoubleTy()) {
                        // f64 → i64 (bitcast; same size).
                        wide = builder_.CreateBitCast(wide, i64(),
                            "spawn.ret.f64toi64");
                    } else if (!wide->getType()->isIntegerTy(64)) {
                        wide = builder_.CreateZExt(wide, i64(),
                            "spawn.ret.zext");
                    }
                    builder_.CreateRet(
                        builder_.CreateIntToPtr(wide, ptrTy()));
                }

                // Restore emitter state.
                currentFn_   = savedFn;
                currentThis_ = savedThis;
                if (savedBB) builder_.SetInsertPoint(savedBB);
            }

            // Lower the argument(s) to pass to bz_domain_spawn.
            // N==0: null.
            // N==1: the single extra arg as void*.
            // N>=2: malloc a void*[N] array, store each arg, pass the array.
            // per §30.14 / #693
            llvm::Value* argVal = llvm::ConstantPointerNull::get(ptrTy());
            if (nExtra == 1 && call.args[1].value) {
                // Single extra arg — heap-copy path for struct / float / double
                // (fix #3181 + sharpen #3181: `spawnValueToVoidPtr` is the
                // unified value-type payload lowering; the pre-fix
                // `bitcast → i64` fallback hit the verifier for any struct not
                // exactly 8 bytes, and the sharpen added f32 / f64 + an
                // explicit diagnostic for unsupported types). The fallback
                // below (now `--begin unreachable--`) is the same diagnostic-
                // gated path the lambda uses upstream.
                llvm::Value* argExprV = lowerExpr(*call.args[1].value);
                if (argExprV) {
                    // fix #3239: pass the entry's first param type so a
                    // double-typed literal is truncated to a float param (the
                    // pre-fix spawn used the literal's static type for both
                    // the heap-copy size and the heap-store type, so the
                    // receiver's 4-byte f32 read got the lower half of an
                    // 8-byte f64 heap copy and observed 0.0).
                    llvm::Type* expectedTy = nOrigParams >= 1
                        ? origFn->getArg(0)->getType() : nullptr;
                    argVal = spawnValueToVoidPtr(argExprV, expectedTy);
                } else {
                    // #1386: ICE — lowerExpr returned null for a single
                    // Domain.Spawn argument; arg silently passed as null.
                    ctx_.diagnostics().report(
                        Severity::Error, call.args[1].value->span.begin,
                        "internal: lowerExpr returned null for single-arg "
                        "Domain.Spawn argument — #1386");
                }
            } else if (nExtra >= 2) {
                // #10424 (stdlib §6.8, §30.14, v0.361): UNREACHABLE — the
                // multi-argument PACKING this branch used to do is gone.
                // sema refuses a Domain.Spawn that passes more than one `arg`
                // (#10241: "Domain.Spawn takes at most one `arg`" — stdlib §6.8
                // declares no row that binds more than one `arg`), and the
                // driver lowers to codegen only when the front-end is clean
                // (src/driver/Driver.cpp gates the codegen pass on
                // `!diagnostics.hasErrors()`), so no multi-argument spawn ever
                // reaches this lowering. The guard is kept — with the packing
                // removed — so that a future loosening of the call-site refusal
                // reports a located diagnostic instead of handing the adapter a
                // null argument.
                ctx_.diagnostics().report(
                    Severity::Error, call.span.begin,
                    "internal: multi-argument Domain.Spawn reached codegen — "
                    "stdlib §6.8 declares no Spawn row that binds more than "
                    "one `arg` (§6.8, §30.14, #10424)");
            }

            auto* spawnFn = runtime_.declare("bz_domain_spawn", ptrTy(),
                                             {ptrTy(), ptrTy(), ptrTy(), i64()});
            // fix #8400 (§35.12 / §30.14 / stdlib §6.8, v0.357): the result
            // SIZE the runtime must copy into the join task's result buffer.
            // 0 = the long-standing ptr-sized contract (a class pointer or the
            // scalar bits ride in the adapter's void* return). A non-zero
            // size = the adapter returned the ADDRESS of a block holding the
            // value's bytes (the aggregate case above), and the runtime
            // copies those bytes — so the await site reads the aggregate back
            // as the type it is.
            llvm::Value* spawnResultSize = builder_.getInt64(0);
            if (origFn->getReturnType()->isStructTy()) {
                spawnResultSize = builder_.getInt64((int64_t)
                    module_->getDataLayout().getTypeAllocSize(
                        origFn->getReturnType()));
            }
            return builder_.CreateCall(spawnFn,
                {adapter, argVal, getDFEVtable(), spawnResultSize},
                "domain.spawn");
        }
    }

    return nullptr;
}

// ---------------------------------------------------------------------------
// §30.12 (v0.179 / #1522): would-park guard shared by Mutex.Acquire()/
// TryAcquire(timeout) and Semaphore.Acquire()/TryAcquire(timeout).
//
// Both types' blocking forms are rejected LEXICALLY inside `async` methods/
// lambdas by sema (ExprTypecheck_Calls.cpp, next to the Task.Wait()/.Result
// reject of §30.3/#1362). This is the runtime layer for the case static
// rejection can't see: a non-`async` helper invoked from a domain
// continuation. Mirrors the Task guard's shape (LlvmBackend_Exprs.cpp
// `.Result`, LlvmBackend_Calls2.cpp `t.Wait()`) but a Mutex/Semaphore core has
// no side-effect-free "is available" peek the way `bz_task_is_done` is for a
// task, so availability is tested by actually attempting a non-blocking
// acquire (`tryAcquireFnName(handle, 0)`) — the probe result IS the
// acquisition on success, avoiding a separate blocking call and a TOCTOU race
// between "check" and "acquire".
//
// - Outside a domain (startup thread / FFI, stdlib §6.2/§6.3 "outside any
//   domain"): behavior is unchanged — `timeoutMs == nullptr` calls the plain
//   blocking Acquire(); a non-null `timeoutMs` calls TryAcquire with the
//   REQUESTED timeout (a timeout -> null is a legitimate outcome, not a
//   guard fire).
// - Inside a domain continuation: probe with timeout=0 regardless of the
//   caller's requested timeout — even a bounded wait still parks a pool
//   worker (§30.12: "never parks a thread inside a domain continuation").
//   An immediately-available acquisition succeeds exactly as it would
//   outside a domain (spec: "proceeds as before"); an unavailable one raises
//   InvalidOperationException instead of blocking.
// ---------------------------------------------------------------------------
llvm::Value* Emitter::emitGuardedBlockingAcquire(
        llvm::Value* handle, const char* tryAcquireFnName,
        const char* acquireFnName, llvm::Value* timeoutMs) {
    auto* tryFn = runtime_.declare(tryAcquireFnName, ptrTy(), {ptrTy(), i64()});
    auto* curDomFn = runtime_.declare("bz_current_domain_ptr", ptrTy(), {});
    llvm::Value* dom = builder_.CreateCall(curDomFn, {}, "acq.dom");
    llvm::Value* inDomain = builder_.CreateICmpNE(
        dom, llvm::Constant::getNullValue(ptrTy()), "acq.indomain");

    auto* curFn = currentFn_;
    auto* domBB = llvm::BasicBlock::Create(llvm_, "acq.dom.probe", curFn);
    auto* outBB = llvm::BasicBlock::Create(llvm_, "acq.outdom", curFn);
    auto* joinBB = llvm::BasicBlock::Create(llvm_, "acq.join", curFn);
    builder_.CreateCondBr(inDomain, domBB, outBB);

    // Inside a domain: non-blocking probe (timeout=0). Unavailable -> would
    // park a worker -> InvalidOperationException (§30.12) instead of blocking.
    builder_.SetInsertPoint(domBB);
    llvm::Value* probeResult = builder_.CreateCall(
        tryFn, {handle, llvm::ConstantInt::get(i64(), 0)}, "acq.probe");
    llvm::Value* probeFailed = builder_.CreateICmpEQ(
        probeResult, llvm::Constant::getNullValue(ptrTy()), "acq.probe.fail");
    emitGuardThrow(probeFailed, "InvalidOperationException");
    llvm::BasicBlock* domEndBB = builder_.GetInsertBlock();
    builder_.CreateBr(joinBB);

    // Outside a domain: unchanged behavior — full blocking Acquire(), or
    // TryAcquire's real requested timeout.
    builder_.SetInsertPoint(outBB);
    llvm::Value* outResult;
    if (timeoutMs) {
        outResult = builder_.CreateCall(tryFn, {handle, timeoutMs}, "acq.tryacq");
    } else {
        auto* blockFn = runtime_.declare(acquireFnName, ptrTy(), {ptrTy()});
        outResult = builder_.CreateCall(blockFn, {handle}, "acq.block");
    }
    builder_.CreateBr(joinBB);

    builder_.SetInsertPoint(joinBB);
    auto* phi = builder_.CreatePHI(ptrTy(), 2, "acq.result");
    phi->addIncoming(probeResult, domEndBB);
    phi->addIncoming(outResult, outBB);
    return phi;
}

// ---------------------------------------------------------------------------
// §6.2 / issue #647: Mutex instance methods.
//
//   Acquire()                 → bz_mutex_acquire(mx)             → ptr (owned Lock)
//   TryAcquire(timeout: ts)   → bz_mutex_try_acquire(mx, ms)     → ptr? (owned Lock?)
//   AcquireAsync(token?)      → bz_mutex_acquire_async(mx,t,oce) → ptr (OwningTask<Lock>)
//   TryAcquireAsync(ts,tok?)  → bz_mutex_try_acquire_async(...)  → ptr (OwningTask<Lock?>)
//   Dispose()                 → handled in the explicit-Dispose block above.
//
// TryAcquire lowers the TimeSpan argument to milliseconds (i64) using
// bz_timespan_total_milliseconds, truncated to int64_t. A null return from the
// runtime (timeout) is returned as a null ptr to the Bezel nullable owned Lock?.
// Acquire() and TryAcquire() are additionally guarded by
// emitGuardedBlockingAcquire (§30.12 / #1522, above).
// ---------------------------------------------------------------------------
llvm::Value* Emitter::tryLowerMutexLockCall(const ast::CallExpr& call) {
    if (!call.callee) return nullptr;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return nullptr;

    const std::string_view mname = ma->member;
    const sema::TypeRef* recvTy = ctx_.exprType(*ma->target);
    if (!recvTy || builtinTypeName(recvTy) != "Mutex") return nullptr;

    llvm::Value* mx = lowerExpr(*ma->target);
    if (!mx) return nullptr;

    if (mname == "Acquire" && call.args.empty()) {
        // Acquire(): blocks until the mutex is available, returns owned Lock.
        // per §6.2: the non-null return makes the guard idiom straightforward.
        // §30.12 (v0.179 / #1522): guarded by emitGuardedBlockingAcquire — a
        // non-async helper reached from a domain continuation raises
        // InvalidOperationException instead of parking when the mutex is not
        // immediately available; outside a domain the blocking call is
        // unchanged (stdlib §6.2 "Blocking discipline").
        return emitGuardedBlockingAcquire(
            mx, "bz_mutex_try_acquire", "bz_mutex_acquire", nullptr);
    }

    if (mname == "TryAcquire" && call.args.size() == 1 && call.args[0].value) {
        // TryAcquire(timeout: TimeSpan): owned Lock?
        // Convert the TimeSpan (i64 tick value) to milliseconds (i64) and
        // call bz_mutex_try_acquire(mutex, timeout_ms). Returns null on timeout.
        llvm::Value* tsVal = lowerExpr(*call.args[0].value);
        if (!tsVal) return nullptr;
        // TimeSpan is stored as an i64 tick value (100-ns units).
        // Convert to milliseconds via bz_timespan_total_milliseconds (returns double).
        // Then truncate to i64 for the runtime's timeout_ms parameter.
        if (!tsVal->getType()->isIntegerTy(64)) {
            // Coerce to i64 if needed (e.g. i32 zero-extension).
            tsVal = builder_.CreateSExtOrTrunc(tsVal, i64(), "ts.i64");
        }
        auto* msFn = runtime_.declare("bz_timespan_total_milliseconds",
                                       llvm::Type::getDoubleTy(llvm_), {i64()});
        llvm::Value* msDouble = builder_.CreateCall(msFn, {tsVal}, "ts.ms");
        // Truncate double to i64 (floor towards zero per standard C conv).
        llvm::Value* msI64 = builder_.CreateFPToSI(
            msDouble, i64(), "ts.ms.i64");
        // §30.12 (v0.179 / #1522): guarded — inside a domain continuation, a
        // busy mutex is probed non-blocking (timeout=0) instead of waiting out
        // `msI64`, since a bounded park still pins a worker; unavailable ->
        // InvalidOperationException. Outside a domain, `msI64` is honored as
        // before (a legitimate timeout -> null is unaffected).
        return emitGuardedBlockingAcquire(
            mx, "bz_mutex_try_acquire", "bz_mutex_acquire", msI64);
    }

    // §6.2 / #647 / v0.139: AcquireAsync / TryAcquireAsync.
    //
    // AcquireAsync(token := CancellationToken.None): OwningTask<Lock>
    //   → bz_mutex_acquire_async(mx, token, oce_vtable)
    // TryAcquireAsync(timeout: TimeSpan,
    //                  token := CancellationToken.None): OwningTask<Lock?>
    //   → bz_mutex_try_acquire_async(mx, timeout_ms, token, oce_vtable)
    //
    // token is the last argument (optional with default CancellationToken.None).
    // If the argument is absent or the runtime default applies, emit a null ptr
    // (CancellationToken.None = null per §6.1 runtime convention).
    //
    // oce_vtable: retrieve from builtinVtable_ for OperationCanceledException;
    // fall back to null (disables OCE object construction, fault still fires).

    // Helper: retrieve the OCE vtable value (same as in tryLowerStaticCall /
    // Task.Delay cancelable path).
    auto getOceVtable = [&]() -> llvm::Value* {
        auto vit = builtinVtable_.find("OperationCanceledException");
        if (vit != builtinVtable_.end())
            return builder_.CreateBitCast(vit->second, ptrTy());
        return llvm::ConstantPointerNull::get(ptrTy());
    };

    // Helper: extract the token argument (last arg, optional).
    // If not provided or evaluates to a null-typed expr, return null ptr
    // (CancellationToken.None).
    auto getTokenArg = [&](size_t argIdx) -> llvm::Value* {
        if (argIdx < call.args.size() && call.args[argIdx].value) {
            llvm::Value* tok = lowerExpr(*call.args[argIdx].value);
            if (tok) return tok;
        }
        // Default: CancellationToken.None = null ptr.
        return llvm::ConstantPointerNull::get(ptrTy());
    };

    if (mname == "AcquireAsync") {
        // AcquireAsync(token := CancellationToken.None)
        // token is args[0] if provided; otherwise null.
        llvm::Value* token = getTokenArg(0);
        llvm::Value* oceVtable = getOceVtable();
        auto* fn = runtime_.declare("bz_mutex_acquire_async",
                                     ptrTy(), {ptrTy(), ptrTy(), ptrTy()});
        return builder_.CreateCall(fn, {mx, token, oceVtable}, "mx.acq.async");
    }

    if (mname == "TryAcquireAsync" && !call.args.empty() && call.args[0].value) {
        // TryAcquireAsync(timeout: TimeSpan,
        //                  token := CancellationToken.None)
        // timeout is args[0]; token is args[1] if present.
        llvm::Value* tsVal = lowerExpr(*call.args[0].value);
        if (!tsVal) return nullptr;
        // Convert TimeSpan (i64 ticks, 100-ns units) to milliseconds.
        if (!tsVal->getType()->isIntegerTy(64))
            tsVal = builder_.CreateSExtOrTrunc(tsVal, i64(), "ts.i64");
        auto* msFn = runtime_.declare("bz_timespan_total_milliseconds",
                                       llvm::Type::getDoubleTy(llvm_), {i64()});
        llvm::Value* msDouble = builder_.CreateCall(msFn, {tsVal}, "ts.ms");
        llvm::Value* msI64 = builder_.CreateFPToSI(msDouble, i64(), "ts.ms.i64");
        llvm::Value* token = getTokenArg(1);
        llvm::Value* oceVtable = getOceVtable();
        auto* fn = runtime_.declare("bz_mutex_try_acquire_async",
                                     ptrTy(), {ptrTy(), i64(), ptrTy(), ptrTy()});
        return builder_.CreateCall(fn,
            {mx, msI64, token, oceVtable}, "mx.tryacq.async");
    }

    return nullptr;
}

// ---------------------------------------------------------------------------
// §6.3 / issue #647: Semaphore instance methods.
//
//   Acquire()                 → bz_semaphore_acquire(sem)             → ptr (SemaphoreToken)
//   TryAcquire(timeout: ts)   → bz_semaphore_try_acquire(sem, ms)     → ptr? (SemaphoreToken?)
//   AcquireAsync(token?)      → bz_semaphore_acquire_async(sem,t,oce) → ptr (OwningTask<SemaphoreToken>)
//   TryAcquireAsync(ts,tok?)  → bz_semaphore_try_acquire_async(...)   → ptr (OwningTask<SemaphoreToken?>)
//   Dispose()                 → handled in the explicit-Dispose block above.
//
// Mirrors tryLowerMutexLockCall exactly, substituting Semaphore/SemaphoreToken
// for Mutex/Lock and the bz_semaphore_* runtime functions.
// ---------------------------------------------------------------------------
llvm::Value* Emitter::tryLowerSemaphoreTokenCall(const ast::CallExpr& call) {
    if (!call.callee) return nullptr;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return nullptr;

    const std::string_view mname = ma->member;
    const sema::TypeRef* recvTy = ctx_.exprType(*ma->target);
    if (!recvTy || builtinTypeName(recvTy) != "Semaphore") return nullptr;

    llvm::Value* sem = lowerExpr(*ma->target);
    if (!sem) return nullptr;

    if (mname == "Acquire" && call.args.empty()) {
        // Acquire(): blocks until a permit is available, returns owned SemaphoreToken.
        // §30.12 (v0.179 / #1522): guarded — see tryLowerMutexLockCall's
        // Acquire() case; identical discipline for Semaphore (stdlib §6.3).
        return emitGuardedBlockingAcquire(
            sem, "bz_semaphore_try_acquire", "bz_semaphore_acquire", nullptr);
    }

    if (mname == "TryAcquire" && call.args.size() == 1 && call.args[0].value) {
        // TryAcquire(timeout: TimeSpan): owned SemaphoreToken?
        // Convert TimeSpan to milliseconds (i64) and call bz_semaphore_try_acquire.
        llvm::Value* tsVal = lowerExpr(*call.args[0].value);
        if (!tsVal) return nullptr;
        if (!tsVal->getType()->isIntegerTy(64))
            tsVal = builder_.CreateSExtOrTrunc(tsVal, i64(), "ts.i64");
        auto* msFn = runtime_.declare("bz_timespan_total_milliseconds",
                                       llvm::Type::getDoubleTy(llvm_), {i64()});
        llvm::Value* msDouble = builder_.CreateCall(msFn, {tsVal}, "ts.ms");
        llvm::Value* msI64 = builder_.CreateFPToSI(msDouble, i64(), "ts.ms.i64");
        // §30.12 (v0.179 / #1522): guarded — see tryLowerMutexLockCall's
        // TryAcquire() case.
        return emitGuardedBlockingAcquire(
            sem, "bz_semaphore_try_acquire", "bz_semaphore_acquire", msI64);
    }

    // §6.3 / #647 / v0.140: AcquireAsync / TryAcquireAsync.
    //   AcquireAsync(token?)   → bz_semaphore_acquire_async(sem, token, oce_vtable)
    //   TryAcquireAsync(ts, token?) → bz_semaphore_try_acquire_async(...)
    auto getOceVtable = [&]() -> llvm::Value* {
        auto vit = builtinVtable_.find("OperationCanceledException");
        if (vit != builtinVtable_.end())
            return builder_.CreateBitCast(vit->second, ptrTy());
        return llvm::ConstantPointerNull::get(ptrTy());
    };
    auto getTokenArg = [&](size_t argIdx) -> llvm::Value* {
        if (argIdx < call.args.size() && call.args[argIdx].value) {
            llvm::Value* tok = lowerExpr(*call.args[argIdx].value);
            if (tok) return tok;
        }
        return llvm::ConstantPointerNull::get(ptrTy());
    };

    if (mname == "AcquireAsync") {
        llvm::Value* token = getTokenArg(0);
        llvm::Value* oceVtable = getOceVtable();
        auto* fn = runtime_.declare("bz_semaphore_acquire_async",
                                     ptrTy(), {ptrTy(), ptrTy(), ptrTy()});
        return builder_.CreateCall(fn, {sem, token, oceVtable}, "sem.acq.async");
    }

    if (mname == "TryAcquireAsync" && !call.args.empty() && call.args[0].value) {
        llvm::Value* tsVal = lowerExpr(*call.args[0].value);
        if (!tsVal) return nullptr;
        if (!tsVal->getType()->isIntegerTy(64))
            tsVal = builder_.CreateSExtOrTrunc(tsVal, i64(), "ts.i64");
        auto* msFn = runtime_.declare("bz_timespan_total_milliseconds",
                                       llvm::Type::getDoubleTy(llvm_), {i64()});
        llvm::Value* msDouble = builder_.CreateCall(msFn, {tsVal}, "ts.ms");
        llvm::Value* msI64 = builder_.CreateFPToSI(msDouble, i64(), "ts.ms.i64");
        llvm::Value* token = getTokenArg(1);
        llvm::Value* oceVtable = getOceVtable();
        auto* fn = runtime_.declare("bz_semaphore_try_acquire_async",
                                     ptrTy(), {ptrTy(), i64(), ptrTy(), ptrTy()});
        return builder_.CreateCall(fn,
            {sem, msI64, token, oceVtable}, "sem.tryacq.async");
    }

    return nullptr;
}


// §6.4 / issue #647: Atomic<T> / AtomicInteger<T> instance methods.
//
// Handles:
//   Exchange(value: T): T      → bz_atomic_exchange(atom, val, cell_size)
//   CompareExchange(expected: T, replacement: T): T
//                              → bz_atomic_compare_exchange(atom, exp, rep, cell_size)
//   Increment(): T             → bz_atomic_add(atom,  1, signed_, cell_size, ove)
//   Decrement(): T             → bz_atomic_add(atom, -1, signed_, cell_size, ove)
//   Add(delta: T): T           → bz_atomic_add(atom, delta, signed_, cell_size, ove)
//
// The Value property setter `atom.Value := v` is handled in LlvmBackend_Stmts.cpp
// (tryLowerAtomicValueSet) so it intercepts before the plain lvalue path.
// The Value getter is handled in LlvmBackend_Exprs.cpp (cn == "Atomic" branch).
llvm::Value* Emitter::tryLowerAtomicCall(const ast::CallExpr& call) {
    // Callee must be a MemberAccessExpr whose target type is Atomic<T> or
    // AtomicInteger<T>.
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return nullptr;
    auto* recvTy = ctx_.exprType(*ma->target);
    std::string_view rbn = builtinTypeName(recvTy);
    if (rbn != "Atomic" && rbn != "AtomicInteger") return nullptr;

    const std::string mname(ma->member);
    llvm::Value* atom = lowerExpr(*ma->target);
    if (!atom) return nullptr;

    // Helper: compute cell_size from T (genericArgs[0]).
    auto getCellSize = [&]() -> int {
        if (!recvTy->genericArgs.empty() && recvTy->genericArgs[0]) {
            const sema::TypeRef* tArg = recvTy->genericArgs[0];
            if (tArg->kind == sema::TypeRef::Kind::Primitive) {
                using P = sema::PrimitiveType;
                switch (tArg->primitive) {
                    case P::Bool: case P::Byte: case P::SByte: return 1;
                    case P::Short: case P::UShort:             return 2;
                    case P::Long: case P::ULong:               return 8;
                    default: return 4;
                }
            }
            return 8;  // IntPtr/UIntPtr
        }
        return 4;
    };

    // Helper: is T a signed type (for overflow detection in bz_atomic_add).
    auto isSigned = [&]() -> bool {
        if (!recvTy->genericArgs.empty() && recvTy->genericArgs[0]) {
            const sema::TypeRef* tArg = recvTy->genericArgs[0];
            if (tArg->kind == sema::TypeRef::Kind::Primitive) {
                using P = sema::PrimitiveType;
                auto p = tArg->primitive;
                return (p == P::SByte || p == P::Short ||
                        p == P::Int   || p == P::Long);
            }
        }
        return true;  // default: int (signed)
    };

    // Helper: get T's LLVM type for truncation.
    auto getTTy = [&]() -> llvm::Type* {
        if (!recvTy->genericArgs.empty() && recvTy->genericArgs[0])
            if (auto* ty = lowerTypeRef(recvTy->genericArgs[0])) return ty;
        return i32();
    };

    // Helper: truncate an i64 result to T's width.
    auto truncResult = [&](llvm::Value* v64, const char* name) -> llvm::Value* {
        llvm::Type* tTy = getTTy();
        if (tTy->isIntegerTy() && !tTy->isIntegerTy(64))
            return builder_.CreateTrunc(v64, tTy, name);
        return v64;
    };

    int cs = getCellSize();

    if (mname == "Exchange" && !call.args.empty() && call.args[0].value) {
        // Exchange(value: T): T — seq-cst swap, returns old value.
        llvm::Value* rawVal = lowerExpr(*call.args[0].value);
        if (!rawVal) return nullptr;
        // #2605 / §7.4: a flow-narrowed `T?` operand (proved non-null by a
        // preceding null-check) lowers to its tagged-optional {i8,T} struct;
        // unwrap to the bare T payload before widening — the same unwrap the
        // user-method binding path performs (unwrapNarrowedNullable, mirrors
        // the narrowed value-type receiver at LlvmBackend_Calls2.cpp ~6623).
        // An un-narrowed `T?` is rejected by sema (#2602), so codegen only
        // sees a narrowed or plain-T operand here; the helper is a no-op for
        // a plain primitive.
        rawVal = unwrapNarrowedNullable(rawVal, getTTy());
        // Widen arg to i64.
        llvm::Value* v64 = rawVal;
        if (rawVal->getType()->isIntegerTy() && !rawVal->getType()->isIntegerTy(64))
            v64 = builder_.CreateZExt(rawVal, i64(), "exch.v64");
        auto* fn = runtime_.declare("bz_atomic_exchange", i64(), {ptrTy(), i64(), i32()});
        llvm::Value* old64 = builder_.CreateCall(
            fn, {atom, v64, builder_.getInt32(cs)}, "atom.exch");
        return truncResult(old64, "atom.exch.v");
    }

    if (mname == "CompareExchange" &&
        call.args.size() >= 2 && call.args[0].value && call.args[1].value) {
        // CompareExchange(expected: T, replacement: T): T — strong CAS.
        llvm::Value* expVal = lowerExpr(*call.args[0].value);
        llvm::Value* repVal = lowerExpr(*call.args[1].value);
        if (!expVal || !repVal) return nullptr;
        // #2605 / §7.4: unwrap a flow-narrowed `T?` (expected/replacement)
        // to its bare payload before widening — see Exchange above.
        expVal = unwrapNarrowedNullable(expVal, getTTy());
        repVal = unwrapNarrowedNullable(repVal, getTTy());
        auto widen = [&](llvm::Value* v) -> llvm::Value* {
            if (v->getType()->isIntegerTy() && !v->getType()->isIntegerTy(64))
                return builder_.CreateZExt(v, i64());
            return v;
        };
        auto* fn = runtime_.declare("bz_atomic_compare_exchange",
                                     i64(), {ptrTy(), i64(), i64(), i32()});
        llvm::Value* obs64 = builder_.CreateCall(
            fn, {atom, widen(expVal), widen(repVal), builder_.getInt32(cs)},
            "atom.cas");
        return truncResult(obs64, "atom.cas.v");
    }

    // AtomicInteger<T> arithmetic (§6.4): Increment, Decrement, Add.
    // bz_atomic_add(atom, delta, signed_, cell_size, ove_vtable) → post-add as i64.
    if (rbn == "AtomicInteger") {
        auto getOveVtable = [&]() -> llvm::Value* {
            auto vit = builtinVtable_.find("OverflowException");
            if (vit != builtinVtable_.end())
                return builder_.CreateBitCast(vit->second, ptrTy());
            return llvm::ConstantPointerNull::get(ptrTy());
        };
        auto* addFn = runtime_.declare("bz_atomic_add",
                                        i64(), {ptrTy(), i64(), i32(), i32(), ptrTy()});
        int sg = isSigned() ? 1 : 0;

        if (mname == "Increment" && call.args.empty()) {
            llvm::Value* res = builder_.CreateCall(
                addFn,
                {atom, builder_.getInt64(1), builder_.getInt32(sg),
                 builder_.getInt32(cs), getOveVtable()},
                "atom.incr");
            emitPendingCheck();  // OverflowException from bz_atomic_add
            return truncResult(res, "atom.incr.v");
        }
        if (mname == "Decrement" && call.args.empty()) {
            llvm::Value* res = builder_.CreateCall(
                addFn,
                {atom, builder_.getInt64(-1LL), builder_.getInt32(sg),
                 builder_.getInt32(cs), getOveVtable()},
                "atom.decr");
            emitPendingCheck();
            return truncResult(res, "atom.decr.v");
        }
        if (mname == "Add" && !call.args.empty() && call.args[0].value) {
            llvm::Value* deltaRaw = lowerExpr(*call.args[0].value);
            if (!deltaRaw) return nullptr;
            // #2605 / §7.4: unwrap a flow-narrowed `T?` delta to its bare
            // payload before widening — see Exchange above.
            deltaRaw = unwrapNarrowedNullable(deltaRaw, getTTy());
            // Sign-extend to i64 for signed T; zero-extend for unsigned T.
            llvm::Value* delta64 = deltaRaw;
            if (deltaRaw->getType()->isIntegerTy() &&
                !deltaRaw->getType()->isIntegerTy(64)) {
                delta64 = sg ? builder_.CreateSExt(deltaRaw, i64(), "add.d64")
                             : builder_.CreateZExt(deltaRaw, i64(), "add.d64");
            }
            llvm::Value* res = builder_.CreateCall(
                addFn,
                {atom, delta64, builder_.getInt32(sg),
                 builder_.getInt32(cs), getOveVtable()},
                "atom.add");
            emitPendingCheck();
            return truncResult(res, "atom.add.v");
        }
    }

    return nullptr;
}


// §6.6 / issue #974: TaskCompletionSource<T> / OwningTaskCompletionSource<T> /
// TaskCompletionSource (non-generic) instance method lowering.
//
// Handled methods:
//   TrySetResult(result: T): bool  → bz_tcs_try_set_result(tcs, &val, sizeof(T)) → i1
//   SetResult(result: T)           → same + emitGuardThrow(IOE) if already done
//   TrySetException(exc): bool     → bz_tcs_try_set_exception(tcs, exc_obj)      → i1
//   SetException(exc)              → same + emitGuardThrow(IOE) if already done
//   TrySetCancelled(): bool        → bz_tcs_try_set_cancelled(tcs, oce_vtable)   → i1
//   SetCancelled()                 → same + emitGuardThrow(IOE) if already done
//   Dispose()                      → no-op here; real work done by emitDisposals
//
// Detection: receiver builtin type name "TaskCompletionSource" or
// "OwningTaskCompletionSource" (both map to a bz_tcs_t* opaque pointer).
llvm::Value* Emitter::tryLowerTcsCall(const ast::CallExpr& call) {
    LegacyOwnership legacyStr(*this, RcKind::String);  // #9543 P0.4
    if (!call.callee) return nullptr;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return nullptr;

    const std::string_view mname = ma->member;
    const sema::TypeRef* recvTy = ctx_.exprType(*ma->target);
    std::string_view rcn = builtinTypeName(recvTy);
    if (rcn != "TaskCompletionSource" && rcn != "OwningTaskCompletionSource")
        return nullptr;

    llvm::Value* tcs = lowerExpr(*ma->target);
    if (!tcs) return nullptr;

    // Helper: get InvalidOperationException vtable for Set* guard throws.
    auto getIoeVtable = [&]() -> llvm::Value* {
        auto vit = builtinVtable_.find("InvalidOperationException");
        if (vit != builtinVtable_.end())
            return builder_.CreateBitCast(vit->second, ptrTy());
        return llvm::ConstantPointerNull::get(ptrTy());
    };
    (void)getIoeVtable;  // used only in SetCancelled via emitGuardThrow

    // Helper: get OperationCanceledException vtable for TrySetCancelled.
    auto getOceVtable = [&]() -> llvm::Value* {
        auto vit = builtinVtable_.find("OperationCanceledException");
        if (vit != builtinVtable_.end())
            return builder_.CreateBitCast(vit->second, ptrTy());
        return llvm::ConstantPointerNull::get(ptrTy());
    };

    // §30.11 (v0.338): the NON-GENERIC `TaskCompletionSource` has the same shape
    // minus the `result` parameter, so `SetResult()` / `TrySetResult()` take no
    // argument and complete the task with no value. Pre-fix this zero-argument
    // call fell through the arm below (guarded on `!call.args.empty()`) and
    // emitted nothing: a static-field receiver compiled to a silent no-op and
    // an awaiting task never completed (#5984). A null result with size 0 is
    // the void completion: bz_task_complete copies nothing when result_size is 0.
    // Restricted to the non-generic form (no generic arguments) so the generic
    // `TaskCompletionSource<T>` is untouched.
    if ((mname == "TrySetResult" || mname == "SetResult") &&
        call.args.empty() && recvTy->genericArgs.empty()) {
        auto* tryFn = runtime_.declare("bz_tcs_try_set_result", i32(),
                                        {ptrTy(), ptrTy(), i64()});
        llvm::Value* ok32 = builder_.CreateCall(tryFn,
            {tcs, llvm::ConstantPointerNull::get(ptrTy()), builder_.getInt64(0)},
            "tcs.trysetvoid");
        llvm::Value* ok1 = builder_.CreateICmpNE(
            ok32, llvm::ConstantInt::get(i32(), 0), "tcs.trysetvoid.b");
        if (mname == "SetResult") {
            // Already terminal: throw InvalidOperationException (as the
            // generic arm does, per §30.11).
            llvm::Value* fail = builder_.CreateNot(ok1, "tcs.setvoid.fail");
            emitGuardThrow(fail, "InvalidOperationException");
            return nullptr;  // unit return
        }
        return ok1;
    }

    // TrySetResult / SetResult — pass the value through a stack slot.
    // Pattern mirrors Task.FromResult (LlvmBackend_Calls.cpp §6.7 arm above).
    // For OwningTaskCompletionSource<T>, T is a class pointer — same layout as
    // any other pointer-width value; ownership transfer is the caller's concern.
    if ((mname == "TrySetResult" || mname == "SetResult") &&
        !call.args.empty() && call.args[0].value) {
        llvm::Value* val = lowerExpr(*call.args[0].value);
        if (!val) return nullptr;
        llvm::Type* valTy = val->getType();
        // §30.3 / §28.9 (v0.362): a `TaskCompletionSource<string>` — the inner
        // task's result slot takes a reference of its OWN (the runtime's
        // bz_tcs_try_set_result_str retains nothing and takes the operand's
        // reference over, and arms the string-element release thunk so the
        // slot gives that reference back at the inner task's teardown — the
        // TCS owns the inner task). The plain bz_tcs_try_set_result copies the
        // bytes BARE, so a `.Result` read of such a task found a slot that
        // owned no reference — and the sharing read's own reference was then
        // the only one, with nothing to give it back (MEASURED, fix-forward
        // of #10771: a clean TCS read became a 7290 B / 400-allocation leak).
        //
        // Which reference the slot takes is `Task.FromResult`'s rule
        // (LlvmBackend_Calls.cpp): a +1 PRODUCER rvalue operand carries a
        // reference this call site does not release, so the slot takes THAT
        // one over (and a losing call gives it back); every other operand — a
        // NAMED local (the string escape walk's TCS row reads it as a
        // call-bounded borrow, so it keeps its own scope-end release), a
        // by-value parameter, a field or index read — keeps its reference with
        // its owner, and a WINNING call's slot retains one of its own while a
        // LOSING call touches nothing. Consuming a borrowed operand on the
        // losing edge freed a string the caller still held (MEASURED, review
        // of #10771's fix-forward: `TrySetResult(s)` twice on one source — a
        // heap-use-after-free at the second, losing call; the
        // `operandOwnedHere` gate below keeps the OWNING twin off the same
        // hazard).
        const sema::TypeRef* tcsElem =
            recvTy->genericArgs.empty() ? nullptr : recvTy->genericArgs[0];
        //
        // fix #10810 (§30.11, §28.9, §14.1, v0.363): inside a GENERIC body the
        // receiver is `TaskCompletionSource<T>`, and the slot is a
        // `string` one when the active substitution binds the bare `T` to
        // (non-nullable) `string` — read the element through the
        // substitution (`resolveTypeParamRef`), as Task.FromResult's arm
        // does. Without it `SetG<T>(tcs, x: T)`'s `tcs.SetResult(x)` at
        // T=string copied the by-value parameter's borrow into the slot BARE
        // (MEASURED: a heap-use-after-free on the first `.Result` read).
        const sema::TypeRef* tcsElemRes =
            tcsElem && !tcsElem->nullable && isBareTypeParamRef(tcsElem)
                ? resolveTypeParamRef(tcsElem)
                : tcsElem;
        //
        // fix #10834 (§30.11, §30.3, §28.9, §7.1, v0.363): a
        // `TaskCompletionSource<string?>` slot is the SAME runtime-managed
        // slot: `string?` is `string` plus `null` (§7.1), and the runtime
        // treats a null operand as nothing to retain or give back
        // (bz_string_retain / bz_string_release ignore null, and the armed
        // disposer is not run on a null slot). Excluding the nullable element
        // sent it down the BARE byte copy above, so the slot owned no
        // reference: a by-value `string?` parameter stored there dangled once
        // the caller released its temporary (MEASURED: `SetN(tcs, x: string?)`
        // fed `Pick(i)`, a heap-use-after-free on the first `.Result` read —
        // generic `TaskCompletionSource<T>` at T=string? alike), and a +1
        // temporary operand was never given back (a 3645 B / 200-allocation
        // leak per 200 calls).
        const bool tcsStringResult =
            tcsElemRes &&
            tcsElemRes->kind == sema::TypeRef::Kind::Primitive &&
            tcsElemRes->primitive == sema::PrimitiveType::String;
        llvm::AllocaInst* slot = builder_.CreateAlloca(valTy, nullptr,
                                                        "tcs.setres.slot");
        builder_.CreateStore(val, slot);
        llvm::Value* ok1 = nullptr;
        if (tcsStringResult) {
            const int32_t argCarriesRef =
                isPlusOneStringProducer(call.args[0].value.get()) ? 1 : 0;
            auto* tryStrFn = runtime_.declare("bz_tcs_try_set_result_str", i32(),
                                              {ptrTy(), ptrTy(), i32()});
            llvm::Value* ok32 = builder_.CreateCall(
                tryStrFn,
                {tcs, val, llvm::ConstantInt::get(i32(), argCarriesRef)},
                "tcs.trysetstr");
            ok1 = builder_.CreateICmpNE(
                ok32, llvm::ConstantInt::get(i32(), 0), "tcs.trysetstr.b");
        } else {
            int64_t sz = static_cast<int64_t>(
                module_->getDataLayout().getTypeAllocSize(valTy));
            auto* tryFn = runtime_.declare("bz_tcs_try_set_result", i32(),
                                            {ptrTy(), ptrTy(), i64()});
            llvm::Value* ok32 = builder_.CreateCall(tryFn,
                {tcs, builder_.CreateBitCast(slot, ptrTy()), builder_.getInt64(sz)},
                "tcs.trysetres");
            ok1 = builder_.CreateICmpNE(
                ok32, llvm::ConstantInt::get(i32(), 0), "tcs.trysetres.b");
        }
        // §30.11 (stdlib §6.6): `OwningTaskCompletionSource<T>.TrySetResult(
        // owned result: T)` — "If `TrySetResult` returns `false` because the
        // task is already in a terminal state, the implementation disposes
        // `result` before returning. The caller has no further obligation —
        // ownership was transferred at the call, and the implementation is
        // responsible for releasing it on every path." Pre-fix the value was
        // lowered into the slot, handed to bz_tcs_try_set_result, and DROPPED
        // on the false path: bz_tcs_try_set_result returns 0 without copying
        // (its compare_exchange on tcs->completed fails first), so nothing
        // downstream reclaimed it and every rejected hand-over leaked one
        // instance for the life of the process.
        //
        // Only the OWNING twin takes `owned`; on `TaskCompletionSource<T>` T is
        // a non-class value (§30.11's intrinsic restriction), so there is
        // nothing to release and that arm is deliberately left untouched.
        //
        // `SetResult` shares the SAME obligation, on its throwing edge (ruling of
        // record): "ownership was transferred at the call, and the
        // implementation is responsible for releasing it on every path" is a
        // general duty of the `owned` parameter, not a remark scoped to the
        // `TrySetResult`-returns-`false` branch. A terminal source makes
        // `SetResult` throw InvalidOperationException, but the operand was still
        // handed over at the call, so it is released there too. Measured before
        // this arm: the counter read 2 inside the source's scope (the task's own
        // result plus the thrown operand, which nothing reclaimed) and LSan
        // reported the 16-byte instance. The disposal is emitted BEFORE the
        // `emitGuardThrow` below, so the operand is released on the edge that
        // throws.
        //
        // Both members additionally require `operandOwnedHere` — see the
        // SOUNDNESS GATE below, which is what keeps the disposal off an operand
        // some other owner (the caller's named local) will dispose.
        // SOUNDNESS GATE (measured). Disposing the rejected operand here is
        // correct ONLY for an operand this call expression owns outright. If
        // the caller passed a NAMED local (`var held := new Probe();
        // tcs.TrySetResult(held);`), that local still carries its own
        // scope-end disposal, and disposing here double-frees: MEASURED
        // heap-use-after-free under `--sanitize=address` on
        // `OwningTaskCompletionSource<Probe>.TrySetResult(held)` after a
        // rejected hand-over, where the SAME program on base (this arm absent)
        // exits 0. Nothing in codegen moves the value out of the caller's
        // local — there is no move-out machinery (`grep movedFrom|moveOut|
        // isMoved` over src/codegen: no hits) — so the local's disposal is
        // still registered and still fires. Disposing both is a use-after-free,
        // which is strictly worse than the leak this arm fixes.
        //
        // So mirror the guard the `operator` overload already uses for exactly
        // this hazard (LlvmBackend_Exprs.cpp `isOwnedTempOperand` +
        // `paramConsumes`, fix #3189): admit ONLY an operand the expression
        // itself owns — a bare `new ClassType(...)`, a chained owned-returning
        // operator, or an `owned`-returning call result. A borrowed read of a
        // local, field or index has some other owner that will dispose it, so
        // this arm must leave it alone and that owner does the work.
        //
        // This also settles the `Object`-typed question the operator guard's
        // first line already answers: `Object` is a class (§8.1), so an
        // `Object`-typed local holding a user instance is NOT an
        // `isOwnedTempOperand` (it is an identifier, not a `new`), and is left
        // to its own owner. A bare `new Object()` handed straight to the call
        // IS admitted, and reclaims the 8-byte instance §8.1 defines. The
        // §8.6-box hazard `LlvmBackend_Disposal.cpp`'s `objectReclaim` arm
        // guards against cannot arise here: a box only exists inside an
        // `Object`-TYPED slot, and such a slot's value is reached by an
        // identifier or field read — never by the `new`/owned-call forms
        // admitted below.
        // `isFreshOwnedClassProducer` is the SHARED, documented classifier for exactly
        // this question ("a literal `new T(...)` or a call to a method declared
        // to return `owned T`, whose STATIC result type is a heap CLASS. A
        // variable / field / `this` / property receiver is neither" —
        // common/OwnershipFacts.hpp). Reusing it keeps this arm on the same
        // definition the rest of codegen uses, instead of a fourth hand-rolled
        // copy. `resolveParam` is the documented shared resolver hook; passing
        // a null resolver reproduces the weakest-copy behaviour (a `new T()` in
        // a monomorphized body is conservatively NOT a fresh producer —
        // leak-but-sound), which is the safe direction here.
        const bool operandOwnedHere = common::isFreshOwnedClassProducer(
            call.args[0].value.get(), ctx_, nullptr);
        if ((mname == "TrySetResult" || mname == "SetResult") &&
            rcn == "OwningTaskCompletionSource" && operandOwnedHere) {
            // Guarded on `!ok` AND a non-null handed-over pointer:
            // emitDynamicDispose reads word 0 as the vtable, so a null would
            // fault. The slot is nulled after, so the disposal is reachable at
            // most once even if the caller's expression is re-entered.
            llvm::Value* handed = builder_.CreateLoad(valTy, slot, "tcs.hand");
            llvm::Value* isNull = builder_.CreateICmpEQ(
                handed, llvm::ConstantPointerNull::get(ptrTy()),
                "tcs.hand.null");
            llvm::Value* doDispose = builder_.CreateAnd(
                builder_.CreateNot(ok1, "tcs.hand.rejected"),
                builder_.CreateNot(isNull, "tcs.hand.live"), "tcs.hand.go");
            llvm::BasicBlock* rejBB = llvm::BasicBlock::Create(
                llvm_, "tcs.hand.rejected.bb", currentFn_);
            llvm::BasicBlock* contBB = llvm::BasicBlock::Create(
                llvm_, "tcs.hand.cont", currentFn_);
            builder_.CreateCondBr(doDispose, rejBB, contBB);
            builder_.SetInsertPoint(rejBB);
            // The OBJECT POINTER, not the slot: emitDisposeAndReclaim reads
            // word 0 of its argument as the vtable (that is a Bezel object's
            // layout) and hands the same pointer to the runtime helpers.
            emitDisposeAndReclaim(handed);
            builder_.CreateStore(
                llvm::ConstantPointerNull::get(ptrTy()), slot);
            builder_.CreateBr(contBB);
            builder_.SetInsertPoint(contBB);
        }
        if (mname == "SetResult") {
            // SetResult: throw InvalidOperationException if already completed.
            llvm::Value* fail = builder_.CreateNot(ok1, "tcs.setres.fail");
            emitGuardThrow(fail, "InvalidOperationException");
            return nullptr;  // unit return
        }
        return ok1;
    }

    // TrySetException / SetException — pass the exception object directly.
    if ((mname == "TrySetException" || mname == "SetException") &&
        !call.args.empty() && call.args[0].value) {
        llvm::Value* exc = lowerExpr(*call.args[0].value);
        if (!exc) return nullptr;
        auto* tryFn = runtime_.declare("bz_tcs_try_set_exception", i32(),
                                        {ptrTy(), ptrTy()});
        llvm::Value* ok32 = builder_.CreateCall(tryFn, {tcs, exc},
                                                 "tcs.trysetexc");
        llvm::Value* ok1 = builder_.CreateICmpNE(
            ok32, llvm::ConstantInt::get(i32(), 0), "tcs.trysetexc.b");
        if (mname == "SetException") {
            llvm::Value* fail = builder_.CreateNot(ok1, "tcs.setexc.fail");
            emitGuardThrow(fail, "InvalidOperationException");
            return nullptr;
        }
        return ok1;
    }

    // TrySetCancelled / SetCancelled — build OCE from vtable in the runtime.
    if (mname == "TrySetCancelled" || mname == "SetCancelled") {
        auto* tryFn = runtime_.declare("bz_tcs_try_set_cancelled", i32(),
                                        {ptrTy(), ptrTy()});
        llvm::Value* ok32 = builder_.CreateCall(tryFn, {tcs, getOceVtable()},
                                                 "tcs.trysetcxl");
        llvm::Value* ok1 = builder_.CreateICmpNE(
            ok32, llvm::ConstantInt::get(i32(), 0), "tcs.trysetcxl.b");
        if (mname == "SetCancelled") {
            llvm::Value* fail = builder_.CreateNot(ok1, "tcs.setcxl.fail");
            emitGuardThrow(fail, "InvalidOperationException");
            return nullptr;
        }
        return ok1;
    }

    // Dispose() — real work is done by the using-var emitDisposals path.
    // An explicit tcs.Dispose() call in user code is a no-op here; the
    // disposal contract (bz_tcs_fault_if_pending + inner task fire-and-forget +
    // bz_tcs_free) is enforced by the Disposal.tcs emitDisposals arm.
    if (mname == "Dispose") {
        return nullptr;
    }

    return nullptr;
}


// §15.1.2 / §17.5 / #1342: lower an inline-array `[N]T` built-in intrinsic:
//   ToArray()    — copies all N slots into a fresh bz_array_t* (owned Array<T>).
//                  String elements are +1 retained (bz_array_retain_strings).
//   Contains(v)  — linear scan over the N slots; returns i1.  Element equality
//                  uses emitRemoveElementEquality (§9.2: value-eq for values,
//                  content-eq for strings, identity/Equals for classes, structural
//                  for records).
//   ToString()   — (§8.5 v0.182, #1579) the compiler-generated default:
//                  "[N]T"-style, the type's name — a compile-time constant.
//
// The receiver is an InlineArray-typed expression that lowers to an LLVM
// `[N x elemTy]` value (usually an lvalue, but we spill to a temp alloca when
// it is a computed expression).  The same pattern is used by lowerArrayFor.
llvm::Value* Emitter::tryLowerInlineArrayCall(const ast::CallExpr& call) {
    if (!call.callee) return nullptr;
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(call.callee.get());
    if (!ma || !ma->target) return nullptr;

    const std::string_view m = ma->member;
    // #3091 (§15.1.2 v0.249): an inline-array `a.Equals(b)` and
    // `a.GetHashCode()` must lower through §15.1.2's structural equality and
    // hash-combining rules, exactly as the `=` operator already does at
    // LlvmBackend_Exprs.cpp ~L8520. Before this fix the methods fell through to
    // a generic dispatch that returned a constant 0 / false (no inline-array
    // member existed), so two equal inline arrays compared unequal and the
    // hash was unconditionally 0 — the structural-equality / hashable
    // contract of §3.6 (auto-hashable), §8.3 and §15.1.2 was silently broken.
    if (m != "ToArray" && m != "Contains" && m != "ToString" &&
        m != "Equals" && m != "GetHashCode") return nullptr;

    const sema::TypeRef* recvTy = ctx_.exprType(*ma->target);
    // §9.2 *Through a type parameter* (v0.338, #5806): "the three kinds read at
    // the instantiation" — a receiver typed by a bare type parameter `T` that
    // this monomorphization binds to an inline array is that inline array here,
    // so `a.Equals(b)` / `a.Equals(o)` / `a.GetHashCode()` reach §15.1.2's
    // element-wise members exactly as on a directly-typed `[N]T` receiver.
    // The dead template body (no substitution active) keeps the unresolved `T`
    // and declines below, as before.
    if (recvTy && recvTy->kind == sema::TypeRef::Kind::Named &&
        !recvTy->declaration && !recvTy->nullable) {
        const sema::TypeRef* c = resolveTypeParamRef(recvTy);
        if (c && c != recvTy && c->kind == sema::TypeRef::Kind::InlineArray &&
            !c->nullable)
            recvTy = c;
    }
    if (!recvTy || recvTy->kind != sema::TypeRef::Kind::InlineArray) return nullptr;

    sema::TypeRef* elemRef = recvTy->arrayElement;
    int64_t N = recvTy->arraySizeValue;

    // §8.5 (v0.182, #1579, v0.240 move-only form): the compiler-generated
    // default `ToString` for an inline array is the type's name, "[3]int"-
    // style — deliberately NOT an element listing (elements may be class-typed
    // borrows whose formatting is not the container's business). The "all
    // forms" wording in §8.5 is explicit, and §15.1.1/§15.3 make `owned` part
    // of the type — so an owning `[2 owned]R` is a DIFFERENT type from `[2]R`
    // and must render DIFFERENTLY: `[2 owned]R`, not `[2]R`. N and the element
    // type are both static, so the whole result is a compile-time string
    // constant; the receiver's runtime VALUE is never read (its EXPRESSION is
    // still evaluated — see fix #3445 in the arm itself). Handled here (rather
    // than the general array-address path below) because the ANSWER needs
    // neither `arrAddr` nor `elemTy`/`esz`.
    //
    // #2959 (§8.5 v0.240): the direct-call arm used to build the name by hand
    // (`"[" + N + "]" + <element name>`) and so silently dropped the `owned`
    // marker, while the interpolation arm and the box thunk both already routed
    // through `inlineArrayTypeSpelling` (which keeps it). One §8.5 answer, three
    // renderers, disagreed on one cell. Delegate here too — same spelling,
    // single authority.
    if (m == "ToString" && call.args.empty()) {
        // fix #3445 (§7.5 / §22.3 / §22.5 / §8.2, v0.283): "the receiver's
        // runtime VALUE is never read" is NOT "the receiver EXPRESSION needs no
        // evaluating". The comment above conflated the two and this arm acted on
        // the conflation: it answered §8.5 from the static type and returned
        // WITHOUT ever handing `ma->target` to `lowerExpr`, so
        // `C.MakeArray().ToString()` deleted the call from the program — the
        // `CreateCall` was never emitted, `"[3]int"` was still exactly right, and
        // the whole thing was silent (measured on 0c5ecd1: the issue's repro
        // printed `A`, `[3]int`, `B` and never the receiver's own
        // `Console.WriteLine("side-arr")`, exit 0, no diagnostic).
        //
        // This is #3431's defect one type over. Those two are the WHOLE blast
        // radius: measured with a side-effecting producer, only the two §8.5
        // arms whose answer is a compile-time constant (`()` and `[N]T`) skipped
        // it; a record, an `int` and an `owned Array<int>` receiver all ran
        // their producer, because every arm that has to READ the receiver lowers
        // it as a side effect of needing it. Within THIS function `ToArray`,
        // `Contains`, `Equals` and `GetHashCode` all fall through to the
        // `arrAddr` computation below and so were never affected.
        //
        // A receiver is an evaluated operand, and none of the rules that say so
        // carves out a receiver whose §8.5 answer is static:
        //   * §7.5 "Evaluation": "`?.` short-circuits. The receiver is evaluated
        //     first; if it is null the access does not occur and **nothing to
        //     its right in the chain is evaluated**" — a rule that a NULL receiver
        //     SUPPRESSES the rest presupposes a non-null one's expression RUNS,
        //     and `.` has no short-circuit at all.
        //   * §22.3, the `ref`/`out` argument-locations passage: "the receiver
        //     and every index expression are evaluated exactly once, in §22.5's
        //     call-site textual order". Exactly once — not zero times.
        //   * §22.5 "Evaluation order": "The order is observable through
        //     side-effecting arguments and non-constant defaults … and is
        //     normative …" (the sentence continues "; it matches C#'s
        //     treatment of supplied arguments" — truncated, not ended).
        //   * §8.2 is the closest thing to a licence for answering a universal
        //     from the static type, and is explicit about what it removes: "the
        //     call is answered from the static type with no observable boxing".
        //     It removes the BOX, not the receiver.
        //
        // So: lower the receiver for its effects, EXACTLY ONCE, and then answer
        // §8.5's constant. `lowerExpr` (rather than the `lvalueAddr`-first
        // sequence the `arrAddr` block below uses) is deliberate: that sequence
        // can emit IR and THEN decline — the §12.7 arm and the `a[i]` arm both
        // do, see lvalueAddr's own ⚠ note — so falling back from it would risk
        // evaluating a side-effecting sub-expression TWICE, which for this arm
        // would be a worse defect than the one being fixed. One `lowerExpr` is
        // one evaluation. Its result is discarded rather than tested because a
        // null here must not resurrect the drop: §8.5's answer does not depend
        // on the value, so a receiver this backend cannot value-lower still gets
        // its correct rendering.
        (void)lowerExpr(*ma->target);  // per §22.3 / §7.5 / §22.5
        // lowerStringLiteral expects Bezel string-literal SOURCE TEXT
        // (including the surrounding quotes); a type name is always a plain
        // identifier sequence (plus "[", "]", "?"), none of which need
        // escaping for a non-verbatim literal.
        return lowerStringLiteral(
            "\"" + inlineArrayTypeSpelling(recvTy) + "\"", /*verbatim=*/false);
    }

    llvm::Type* elemTy = elemRef ? lowerTypeRef(elemRef) : i64();
    if (!elemTy) elemTy = i64();

    // Compute element byte size (mirrors collectionElemSize logic).
    auto elemSzOf = [&](llvm::Type* et) -> int64_t {
        if (!et) return 8;
        if (et->isIntegerTy(32) || et->isFloatTy()) return 4;
        if (et->isIntegerTy(1) || et->isIntegerTy(8)) return 1;
        if (et->isIntegerTy(16)) return 2;
        if (et->isStructTy())
            return (int64_t)module_->getDataLayout().getTypeAllocSize(et);
        return 8;  // ptr, i64, double
    };
    int64_t esz = elemSzOf(elemTy);

    // Get the receiver array address: try lvalue first, spill if needed.
    // Same pattern as lowerArrayFor (§15.1.2 iteration, LlvmBackend_Stmts.cpp).
    llvm::Type* arrSlotTy = nullptr;
    llvm::Value* arrAddr = lvalueAddr(*ma->target, arrSlotTy);
    if (!arrAddr || !arrSlotTy) {
        llvm::Value* v = lowerExpr(*ma->target);
        if (!v) return nullptr;
        auto* at = llvm::dyn_cast<llvm::ArrayType>(v->getType());
        if (!at) return nullptr;
        llvm::AllocaInst* tmp = entryAlloca(at);
        builder_.CreateStore(v, tmp);
        arrAddr = tmp;
        arrSlotTy = at;
        // fix #3465 / §28.2 / §28.3 / §15.3 (v0.283): when the receiver is an
        // owning inline array, the spilled temporary holds owned class elements
        // that must be disposed at scope end. Register the disposal here — the
        // normal path (lowerCall's disposeFreshNewReceiverTemp) is bypassed
        // because tryLowerInlineArrayCall returns early for ToString/ToArray/
        // Contains/Equals/GetHashCode without reaching emitMethodCall.
        if (recvTy->arrayOwned && !disposeStack_.empty()) {
            Disposal d{tmp, nullptr};
            d.inlineOwnedArray = true;
            d.inlineSlotCount = static_cast<unsigned>(N);
            disposeStack_.back().push_back(d);
        }
    }
    auto* arrTy = llvm::dyn_cast<llvm::ArrayType>(arrSlotTy);
    if (!arrTy) return nullptr;

    // -----------------------------------------------------------------------
    // ToArray(): allocate a bz_array_t, copy N elements, retain strings.
    // -----------------------------------------------------------------------
    if (m == "ToArray" && call.args.empty()) {
        auto* allocFn = runtime_.declare("bz_array_alloc", ptrTy(), {i64(), i64()});
        llvm::Value* result = builder_.CreateCall(
            allocFn,
            {builder_.getInt64(esz), builder_.getInt64(N > 0 ? N : 0)},
            "ia.toarr");

        if (N > 0) {
            auto* addFn = runtime_.declare("bz_array_add",
                                           llvm::Type::getVoidTy(llvm_),
                                           {ptrTy(), ptrTy(), i64()});
            // Emit a counted loop: for i in 0..N-1: arr.add(&src[i], esz).
            auto* idxSlot = entryAlloca(i32());
            builder_.CreateStore(builder_.getInt32(0), idxSlot);
            auto* condBB = llvm::BasicBlock::Create(llvm_, "iat.cond", currentFn_);
            auto* bodyBB = llvm::BasicBlock::Create(llvm_, "iat.body", currentFn_);
            auto* endBB  = llvm::BasicBlock::Create(llvm_, "iat.end",  currentFn_);
            builder_.CreateBr(condBB);

            builder_.SetInsertPoint(condBB);
            llvm::Value* idx = builder_.CreateLoad(i32(), idxSlot);
            builder_.CreateCondBr(
                builder_.CreateICmpSLT(idx,
                    builder_.getInt32(static_cast<uint32_t>(N))),
                bodyBB, endBB);

            builder_.SetInsertPoint(bodyBB);
            llvm::Value* cur = builder_.CreateLoad(i32(), idxSlot);
            llvm::Value* ep = builder_.CreateGEP(
                arrTy, arrAddr, {builder_.getInt64(0), cur});
            builder_.CreateCall(addFn, {result, ep, builder_.getInt64(esz)});
            builder_.CreateStore(
                builder_.CreateAdd(cur, builder_.getInt32(1)), idxSlot);
            builder_.CreateBr(condBB);

            builder_.SetInsertPoint(endBB);

            // §15.1.2 / #1342: string elements — after filling, retain each
            // element +1 so the Array<string> co-owns a refcount per slot.
            // Mirrors the LINQ ToArray string path (tryLowerLazyLinqCall).
            // fix #9064 / §3.6 / §28.9 / §28.11 (v0.359): the `!nullable` gate
            // is GONE — a `string?` element is the same §28.11 *runtime-managed
            // reference* row as a `string` one, so the result array co-owns a
            // +1 per element and its free gives one back per slot.
            // fix-forward #9100 / §3.6 rule 2 / §28.11 (v0.359): the TAKE
            // half of the result `Array<T>`'s pair reads the SUBSTITUTED
            // element type, as its free does.
            const sema::TypeRef* iaStrRef = resolveTypeParamRef(elemRef);
            if (iaStrRef &&
                iaStrRef->kind == sema::TypeRef::Kind::Primitive &&
                iaStrRef->primitive == sema::PrimitiveType::String) {
                auto* rf = runtime_.declare("bz_array_retain_strings",
                                            llvm::Type::getVoidTy(llvm_), {ptrTy()});
                builder_.CreateCall(rf, {result});
            }
            // fix-forward #9104 (§28.11, §15.1.2, v0.359): the FUNCTION-typed
            // twin — the result `Array<() -> R>` gives one closure reference
            // back per slot at its free (`functionElementReleaseThunk`), so it
            // takes one per slot here; the inline array keeps its own.
            if (isFunctionElementSlotPaired("Array", elemRef)) {
                auto* rf = runtime_.declare("bz_array_retain_closures",
                                            llvm::Type::getVoidTy(llvm_), {ptrTy()});
                builder_.CreateCall(rf, {result});
            }
        }
        return result;
    }

    // -----------------------------------------------------------------------
    // Contains(v): linear scan, element-type equality per §9.2.
    // -----------------------------------------------------------------------
    if (m == "Contains" && call.args.size() == 1 && call.args[0].value) {
        llvm::Value* target = lowerExpr(*call.args[0].value);
        if (!target) return nullptr;
        // fix #4619 (§8.6/§25.2/§8.4, v0.307): §8.6-box a bare-value-typed
        // query into the Object/interface element slot ONCE, before the scan —
        // see `boxMembershipQuery` (LlvmBackend_Layout.cpp).
        // fix #8648 (§17.5, §28.9, v0.357): a +1 string query is borrowed by
        // the scan and released after it (`releaseBorrowedStringQuery`).
        llvm::Value* const ownedStrQuery = target;
        target = boxMembershipQuery(target, elemRef, call.args[0].value.get());

        // Empty array always returns false.
        if (N == 0) {
            releaseBorrowedStringQuery(call.args[0].value.get(), ownedStrQuery);
            return builder_.getFalse();
        }

        bool elemIsClass = elemRef &&
            elemRef->kind == sema::TypeRef::Kind::Named &&
            elemRef->declaration &&
            (elemRef->declaration->kind == ast::TypeDeclKind::Class ||
             elemRef->declaration->kind == ast::TypeDeclKind::Interface);

        auto* idxSlot = entryAlloca(i32());
        builder_.CreateStore(builder_.getInt32(0), idxSlot);
        auto* condBB  = llvm::BasicBlock::Create(llvm_, "iac.cond",  currentFn_);
        auto* bodyBB  = llvm::BasicBlock::Create(llvm_, "iac.body",  currentFn_);
        auto* foundBB = llvm::BasicBlock::Create(llvm_, "iac.found", currentFn_);
        auto* nextBB  = llvm::BasicBlock::Create(llvm_, "iac.next",  currentFn_);
        auto* endBB   = llvm::BasicBlock::Create(llvm_, "iac.end",   currentFn_);
        builder_.CreateBr(condBB);

        builder_.SetInsertPoint(condBB);
        llvm::Value* idx = builder_.CreateLoad(i32(), idxSlot);
        builder_.CreateCondBr(
            builder_.CreateICmpSLT(idx,
                builder_.getInt32(static_cast<uint32_t>(N))),
            bodyBB, endBB);

        builder_.SetInsertPoint(bodyBB);
        llvm::Value* cur = builder_.CreateLoad(i32(), idxSlot);
        llvm::Value* ep = builder_.CreateGEP(
            arrTy, arrAddr, {builder_.getInt64(0), cur});
        llvm::Value* el = builder_.CreateLoad(elemTy, ep);
        llvm::Value* eq = emitRemoveElementEquality(el, target, elemRef, elemIsClass);
        if (!eq) return nullptr;
        builder_.CreateCondBr(eq, foundBB, nextBB);

        builder_.SetInsertPoint(foundBB);
        builder_.CreateBr(endBB);

        builder_.SetInsertPoint(nextBB);
        llvm::Value* inc = builder_.CreateAdd(cur, builder_.getInt32(1));
        builder_.CreateStore(inc, idxSlot);
        builder_.CreateBr(condBB);

        builder_.SetInsertPoint(endBB);
        auto* phi = builder_.CreatePHI(i1(), 2, "iac.result");
        phi->addIncoming(builder_.getTrue(),  foundBB);
        phi->addIncoming(builder_.getFalse(), condBB);
        releaseBorrowedStringQuery(call.args[0].value.get(), ownedStrQuery);
        return phi;
    }

    // -----------------------------------------------------------------------
    // Equals(other): structural equality on the whole array (§15.1.2 v0.249,
    // #3091). The argument must be the same inline-array type; sema enforces
    // the constraint, here we assume it. Two arrays are equal iff every
    // element-pair compares equal under the element type's equality (§8.3,
    // §9.2). Reuses emitInlineArrayEquality — the same helper the `=` operator
    // dispatches to (LlvmBackend_Exprs.cpp ~L8520) — so the two paths cannot
    // diverge on a corner case (e.g. a nested inline array, a string slot).
    // Both sides need to be the loaded ArrayType VALUE (CreateExtractValue,
    // which emitInlineArrayEquality uses to read slots, requires the SSA value,
    // not a pointer).
    // -----------------------------------------------------------------------
    if (m == "Equals" && call.args.size() == 1 && call.args[0].value) {
        // Receiver: already lowered above as arrAddr (lvalue) or spilled to
        // an alloca (rvalue) — same path as ToArray/Contains above. Load the
        // value from the address.
        llvm::Value* lhsVal = builder_.CreateLoad(arrTy, arrAddr, "iae.l");

        // §9.2 *Through a type parameter* (v0.338, #5806) / §8.3 / §8.6: the
        // SECOND kind — an argument whose static type is not an inline array
        // (`Object?`, `Object`, a boxed value) is read at the boxed-argument
        // rule: "a boxed S of the same type compares element-wise, and any
        // other argument compares unequal" (null included). Box the receiver
        // and dispatch through its box vtable's Equals thunk
        // (ensureInlineArrayBoxVtable), which owns exactly that rule, instead
        // of reading the argument pointer as an unboxed array. Both boxes are
        // dead after the pure thunk returns (`pureBoxBindings_`), so each is
        // released here.
        {
            const sema::TypeRef* at = ctx_.exprType(*call.args[0].value);
            if (at && at->kind == sema::TypeRef::Kind::Named &&
                !at->declaration && !at->nullable)
                if (const sema::TypeRef* c = resolveTypeParamRef(at))
                    at = c;
            if (at && at->kind != sema::TypeRef::Kind::InlineArray) {
                llvm::Value* mint = nullptr;
                llvm::Value* other =
                    lowerUniversalEqualsArg(*call.args[0].value, &mint);
                llvm::Value* savedMint = lastBoxMint_;
                llvm::Value* box = boxValue(lhsVal, recvTy);
                lastBoxMint_ = savedMint;
                if (!other || !box || !box->getType()->isPointerTy())
                    return nullptr;
                llvm::Value* r = lowerObjectEquals(box, other);
                if (!r) return nullptr;
                refs_->emitBoxRelease(box);
                if (mint) refs_->emitBoxRelease(mint);  // null-safe (§28.9)
                return r;
            }
        }

        // Argument: same lowering shape — lvalue first, spill to alloca if
        // the call site is a computed expression (e.g. method return).
        llvm::Value* otherRaw = lowerExpr(*call.args[0].value);
        if (!otherRaw) return nullptr;
        llvm::Value* rhsVal = nullptr;
        if (otherRaw->getType()->isArrayTy() &&
            otherRaw->getType() == arrTy) {
            rhsVal = otherRaw;  // already an ArrayType value
        } else if (otherRaw->getType()->isPointerTy()) {
            // Pointer-shaped (lvalue / spilled temporary): load.
            rhsVal = builder_.CreateLoad(arrTy, otherRaw, "iae.r");
        } else {
            return nullptr;
        }
        // §15.1.2: equality by element, in slot order, no special cases.
        // Returns i1 (true = equal). The pre-fix path returned a constant
        // false (no member recognised at all), which is what made two
        // equal inline arrays compare unequal.
        return emitInlineArrayEquality(lhsVal, rhsVal, arrTy, elemRef);
    }

    // -----------------------------------------------------------------------
    // GetHashCode(): combine slot hashes with the §9.1 record-style
    // combiner (h = h*31 + slotHash), seeded with 17 — the same recipe
    // emitValueHashCode uses for a field-typed inline array
    // (LlvmBackend_String.cpp ~L3925), so a record containing an inline
    // array field hashes identically with the field extracted and hashed
    // in isolation. The pre-fix path returned a constant 0.
    // -----------------------------------------------------------------------
    if (m == "GetHashCode" && call.args.empty()) {
        // Empty inline arrays are not a valid type (§15.1 — `[0]T` is a
        // compile error), so N >= 1 always. Seed = 17 (non-zero per §8.3
        // hashable contract), then h = h*31 + elemHash for each slot, the
        // same recipe emitValueHashCode uses for a field-typed inline
        // array (LlvmBackend_String.cpp ~L3925) and the record-hash combiner
        // (§9.1/§9.2) — so a record containing an inline-array field
        // hashes identically with the field extracted and hashed in
        // isolation, and the `a.Equals(b)` ↔ `a.GetHashCode() = b.GetHashCode()`
        // invariant holds (equal arrays hash equal).
        llvm::Value* lhsVal = builder_.CreateLoad(arrTy, arrAddr, "iah.l");
        llvm::Value* h = builder_.getInt32(17);
        for (unsigned i = 0; i < arrTy->getNumElements(); ++i) {
            llvm::Value* ei = builder_.CreateExtractValue(lhsVal, {i}, "iah.e");
            llvm::Value* eh = emitValueHashCode(ei, elemRef);
            h = builder_.CreateAdd(
                builder_.CreateMul(h, builder_.getInt32(31)), eh, "iah.fold");
        }
        return h;
    }

    return nullptr;
}


}  // namespace bezel::codegen
