#include "codegen/ExprQueries.hpp"

#include <algorithm>

#include "codegen/SymbolQueries.hpp"

namespace bezel::codegen::expr_queries {

bool goesThroughWrittenAccessor(const ast::Expr& e,
                                const sema::SemaContext& ctx) {
    auto* ps = dynamic_cast<const sema::PropertySymbol*>(ctx.exprSymbol(e));
    if (!ps) return false;
    if (ps->isIndexer) return true;
    if (symbol_queries::isVirtualProperty(ps)) {
        // §12.3: `base.P` calls the accessor of the class it names.
        auto* access = dynamic_cast<const ast::MemberAccessExpr*>(&e);
        auto* object = access ? dynamic_cast<const ast::IdentifierExpr*>(
                                    access->target.get())
                              : nullptr;
        if (!object || object->name != "base") return false;
    }
    // SEAM-ACCESSOR: a property of this compilation shows its form; the
    // record of an imported one says whether it is the storage of an object.
    if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(ps->decl))
        return pd->bodyKind != ast::PropertyBodyKind::Auto;
    return ctx.isImported(ps) && !ctx.importedPropertyIsAutoStorage(ps) &&
           std::find(ps->modifiers.begin(), ps->modifiers.end(), "static") ==
               ps->modifiers.end();
}

const ast::Expr* setterValueReadInPlace(const ast::AssignmentStmt& set,
                                        const sema::SemaContext& ctx) {
    if (set.op != ":=" || !set.target || !set.value ||
        !goesThroughWrittenAccessor(*set.target, ctx))
        return nullptr;
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(set.value.get());
    if (!id) return nullptr;
    const sema::Symbol* sym = ctx.exprSymbol(*id);
    return dynamic_cast<const sema::LocalSymbol*>(sym) ||
                   dynamic_cast<const sema::ParameterSymbol*>(sym)
               ? set.value.get()
               : nullptr;
}

// fix #5173 / §28.11 (v0.315): TRUE when every element source of a collection
// literal is a FRESH producer — a `new` expression, or a nested collection
// literal. Such a literal's class elements are held by nobody else, so a
// borrowing array disposing them at scope end is exactly-once and cannot
// collide with another holder's obligation.
//
// A literal element that NAMES an existing binding (`[c]`, `[obj.f]`) is a
// BORROW of that holder. Per spec §28.11 "Borrowing collections", a
// borrowing collection "store[s] references whose holders continue to own the
// elements. Element disposal is the arrangement of whoever owns the elements
// — owned bindings, owned fields, or an owning-family collection; it never
// happens through the borrowing collection", and the slot table's borrow
// column for `Dispose()` of the collection is "no user-visible work; elements
// untouched". Installing a class-element disposer on such an array therefore
// makes the array a SECOND disposer of an element it only borrows: the named
// holder still discharges its own obligation at its own scope end, and the
// two collide (measured: `using var c := new Connection(); var conns:
// Array<Connection> := [c];` printed `1`, then SEGV'd in the second dispose
// — corpus row s15_4_0007, exit 139).
//
// This is the same all-fresh test the #5106 flat-dict-value free uses;
// it is the §15.4 "name the source first" shape
// (s15_4_0007) that is a borrow, and the §15.4 fresh-literal shape
// (array_class_element_literal_disposal_leak_5414) that is fresh.
//
// An EMPTY literal is NOT "all fresh": the loop below has nothing to admit, so
// the vacuous answer `true` used to reach the caller. That stamped a
// class-element disposer on a BORROWING `Array<T>` (`var a: Array<C> := [];`),
// which §28.11 forbids — a borrowing collection's Dispose leaves elements
// untouched, the holder keeps the obligation. The array then became a SECOND
// disposer of every element a later `.Add(...)` put in, and since each `Add`
// argument is a fresh unbound owned temporary the §28.3 K8 boundary already
// reclaims, the scope-end `bz_array_free(arr, elemDispose)` walked freed
// pointers. MEASURED (single module, no import): `var arr: Array<Cell> := [];
// arr.Add(Cell.MakeIt(1));` → heap-use-after-free, READ of size 8 in
// `bz$elemDispose` <- the runtime's `bz_array_free`);
// exit 1, no leak traded for it. The same program with `new Array<Cell>()` in
// place of the `[]` literal is CLEAN (exit 0) — isolating the stamp to the
// literal path. Elements reach the array only through `.Add`, which stores
// BORROWS (§28.11), so there is never anything for the header to own.
//
// `lit->elements.empty()` is therefore rejected outright. The non-empty
// all-fresh literal keeps its stamp (#5414's 168 B/3-alloc leak stays closed).
bool collectionLiteralElementsAllFresh(const ast::CollectionLiteralExpr* lit) {
    if (!lit || lit->isDict) return false;
    // Vacuous truth is not freshness: see the UAF note above.
    if (lit->elements.empty()) return false;
    for (const auto& el : lit->elements) {
        const ast::Expr* x = el.get();
        if (!x) return false;
        if (dynamic_cast<const ast::NewExpr*>(x)) continue;
        if (dynamic_cast<const ast::CollectionLiteralExpr*>(x)) continue;
        return false;  // names an existing holder — a borrow, not a fresh source
    }
    return true;
}

// fix #10748 (§15.4 / §7.7 / §28.9 / §28.11, v0.361): the COLLECTION LITERAL
// of a DEGENERATE `??` initializer — `null ?? [1, 2, 3]`.
//
// §15.4: a collection literal has no standalone type; §7.7: the DEGENERATE
// join's result type is the RIGHT operand's type. So the literal inside the
// degenerate `??` IS the local's initializer's collection literal, and the
// local solely owns its backing exactly as it does for a DIRECT literal
// (`var xs: Array<T> := [ ... ]`, #1871) — the scope-end reclaim must fire
// for BOTH shapes, or the backing (spine + data) leaks.
//
// The DEGENERATE join is the shape whose LEFT arm is statically null: the
// left is never null, so the join has exactly one reachable arm and the
// result IS the right operand's value (§7.7's typing, #9575's degenerate
// path). A `??` whose left arm is a VALUE keeps its own target type — the
// left operand's type `T` (§7.7) — and is NOT this shape.
//
// The chain: a degenerate join's right operand may be ANOTHER degenerate join
// (`null ?? (null ?? [1, 2, 3])`), and §7.7's "the result type is the right
// operand's type" carries the CONTEXT's target type down the chain to the
// literal at its end. The walk descends ONLY through degenerate joins: a
// general join (a typed left arm) has a target type of its own, and the
// general path materializes its literal against it.
const ast::CollectionLiteralExpr* degenerateCoalesceCollectionLiteral(
    const ast::Expr* init) {
    const ast::Expr* e = init;
    while (e) {
        const auto* bin = dynamic_cast<const ast::BinaryExpr*>(e);
        if (!bin || bin->op != "??") return nullptr;
        if (!bin->left ||
            !dynamic_cast<const ast::NullLiteralExpr*>(bin->left.get()))
            return nullptr;
        if (auto* lit =
                dynamic_cast<const ast::CollectionLiteralExpr*>(bin->right.get()))
            return lit;
        // descend into the right operand — only if it is itself a `??`
        e = dynamic_cast<const ast::BinaryExpr*>(bin->right.get())
                ? bin->right.get()
                : nullptr;
    }
    return nullptr;
}

// fix #10748 (§15.4 / §7.7, v0.361): the collection literal of a local's
// initializer — the literal ITSELF, or the literal inside a degenerate `??`
// (the twin of `degenerateCoalesceCollectionLiteral` above). ONE recognizer
// for both shapes, so the disposal-eligibility predicates
// (`isBorrowingArrayLiteralLocal` / `isBorrowingSetLiteralLocal` /
// `isBorrowingDictLiteralLocal`) and the literal-tree candidates cannot drift
// on which shapes they admit.
const ast::CollectionLiteralExpr* localInitCollectionLiteral(
    const ast::Expr* init) {
    if (!init) return nullptr;
    if (auto* lit = dynamic_cast<const ast::CollectionLiteralExpr*>(init))
        return lit;
    return degenerateCoalesceCollectionLiteral(init);
}

// fix #9479 (§28.9 / §28.14, v0.360): the null-forgiving `!` is TRANSPARENT
// (§17.12) — `e!` yields `e`'s own pointer (a null-checked borrow of the same
// reference) — so every question about the VALUE `e!` names is the question
// about `e`.
//
// ONE helper, so the discharge sites cannot drift apart in the one thing they
// must agree on: whether the `!` is there at all. The sites that ask
// "is this a closure producer?" peel it through here; the site that asks
// "is this a mixed closure conditional?" peels it through here as well (the
// borrow arm of a mixed merge may itself be `!`-wrapped).
const ast::Expr* peelPostfixBang(const ast::Expr* e) {
    while (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(e))
        e = pb->operand.get();
    return e;
}

const ast::Expr* peelMoveAndBang(const ast::Expr* e) {
    while (true) {
        const auto* moved = dynamic_cast<const ast::UnaryExpr*>(e);
        if (const auto* bang = dynamic_cast<const ast::PostfixBangExpr*>(e))
            e = bang->operand.get();
        else if (moved && moved->op == "move")
            e = moved->operand.get();
        else
            return e;
    }
}

// fix #10035 (§8.6 / §28.9, v0.361): is this source expression the `null`
// LITERAL? A null literal is the ABSENCE of a value: it holds neither a §8.6
// box nor a value of unknown provenance, so every "what kind of thing does
// this slot hold now?" question must answer "definitely not a box" for it.
//
// The null literal's static type is the polymorphic-null annotation `Object?`
// (ExprTypecheck_Exprs.cpp), so a source-kind test that asks only about the
// STATIC TYPE cannot tell it from an `Object`-typed value of unknown
// provenance — the answer "unknown", which every consumer reads as "cannot be
// managed" (a leak). That is the whole defect this predicate closes: the null
// source is the one source whose KIND IS KNOWN.
//
// Asked by `boxLocalAssignmentSourceKind` (the LOCAL / `for`-variable slot) and
// `isBoxFieldLvalue` (the FIELD slot).
bool isNullLiteral(const ast::Expr* e) {
    return e && dynamic_cast<const ast::NullLiteralExpr*>(e) != nullptr;
}

const ast::Expr* throughAsAndBang(const ast::Expr* e) {
    for (;;) {
        auto* b = dynamic_cast<const ast::PostfixBangExpr*>(e);
        auto* t = dynamic_cast<const ast::TypeTestExpr*>(e);
        if (b)
            e = b->operand.get();
        else if (t && t->op == "as")
            e = t->operand.get();
        else
            return e;
    }
}

// fix #4653 (§28.3 K1.5 "Calls lend by default", §21.1 *Runtime `const` locals*
// "Ownership", v0.307): the four materializer recognizers
// (`isFreshBorrowingArrayMaterializerLocal`, `isFreshGroupByToArrayLocal`,
// `isFreshOwnerlessArrayMaterializerExpr`,
// `isFreshOwnerlessDictMaterializerExpr`) recognize the stdlib
// intrinsics `ToArray` / `Sorted` / `Reversed` / `Split` / `ToDictionary`
// STRUCTURALLY, by member NAME, because those builtins have no resolved
// MethodSymbol. Each of their soundness comments already states that premise —
// "these are stdlib builtins with no resolved user MethodSymbol", "excluding …
// any user type with a same-named method" — but nothing enforced it, and the
// premise is FALSE for a user method that merely shares the name:
//
//     class Box
//       private owned _items: Array<int>;
//       public method ToArray(): Array<int> return _items; end ToArray;
//     end Box;
//     using var b := new Box();
//     const t := b.ToArray();          // <- recognized as a FRESH materializer
//
// `ToArray` here is a user instance method with a PLAIN (non-`owned`) class-
// typed return, so per K1.5 its result is a **borrow whose source is the
// receiver** — `b._items`, which `b` still owns and disposes. §21.1's runtime-
// `const` ownership clause admits the binding for exactly that reason: "the
// binding never takes a disposal obligation … and **borrows** — the binding is
// then a borrow carrying the initializer's source-liveness constraints". The
// recognizers nevertheless emitted a scope-end `bz_array_free` over it, so the
// field's backing was freed once per such binding AND once by `b`'s disposal:
// measured on the pre-fix compiler, `free(): invalid pointer` / SIGABRT (134)
// for the bound form and SIGSEGV (139) for the unbound-receiver form
// (`b.ToArray().Length`), with ASan reporting the fault inside
// `__asan::Allocator::Deallocate` <- `free` <- `bz_array_free` <- `main`.
// Renaming the method to `Grab` made the identical program exit cleanly — the
// signature of a name-keyed check.
//
// This restores the missing half of the premise: a callee that resolves to a
// `sema::MethodSymbol` is a USER method (declared here or imported — the symbol
// exists for both, only its `decl` is null for a non-generic imported type, see
// `common::calleeMethodDecl`), never one of the intrinsics, so the structural
// name match must not fire. The stdlib LINQ/`Array` materializers stay
// recognized: they are compiler intrinsics with no `MethodSymbol` at all (sema
// types them in `ExprTypecheck_Calls.cpp`'s builtin arms; `LinqStdlibOverloads
// .hpp` is a *diagnostic* name table, not a symbol table), so this predicate is
// false for them and every existing reclaim is unchanged.
//
// A user method that genuinely DOES mint — `method ToArray(): owned Array<int>`
// — is unaffected in substance: its unbound temporaries are reclaimed by
// `isUnboundOwnedBorrowingArrayCallExpr` (which reads the `owned` marker through
// `common::calleeReturnsOwned`, the K1.5-sanctioned authority), and a plain
// `var` binding of it carries a §28.3 owned-local discharge obligation the
// ordinary owned-local disposal path discharges. The marker, not the name, is
// the sound discriminator — exactly the argument `isFreshOwnedClassProducer`
// records in `common/OwnershipFacts.cpp`.
//
// ⚠ THE TEST IS "SEMA RESOLVED *NOTHING*", NOT "NO MethodSymbol", and the
// difference is a second measured double-free rather than a style preference.
// `common::isBuiltinOwnedMaterializerCall` (OwnershipFacts.cpp, #2709/#2749)
// already states and justifies exactly this gate for the SAME member-name set
// on the sema/ownership channels: "The builtin member-call typing path in sema
// lives entirely inside `if (!calleeSym)` … so every one of the eight above
// reaches its declaration-less collection return type with NOTHING attached to
// the callee. Anything sema DID resolve is therefore, by construction, not one
// of these builtins." It records why the narrower cast is wrong: "A
// `MethodSymbol`-only cast … is too weak: it lets a FUNCTION-TYPED FIELD
// through. `public Split: (string) -> Array<string>;` attaches a `FieldSymbol`
// — not a MethodSymbol — and the call is typed from the field's `funcReturn`,
// whose plain `Array<string>` slot is declaration-less, so the result-head gate
// below passes too." Measured here on a `MethodSymbol`-only build of this fix:
// a `public Split: (Src) -> Array<string>` field whose lambda returns a borrow
// of a `Src`'s `owned` field still SEGV'd in `bz_array_free` <- `Src$DisposeCore`.
// Using the same gate as OwnershipFacts keeps the three channels — sema's
// §21.1 rejection, the ownership pass, and this codegen reclaim — answering
// one question the same way, which is the property #2749 was closed to get.
bool calleeResolvedBySema(const ast::CallExpr& call,
                          const sema::SemaContext& ctx) {
    if (!call.callee) return false;
    return ctx.exprSymbol(*call.callee) != nullptr;
}

const sema::TypeRef::FuncParam* functionValueParam(
    const ast::CallExpr& call, std::size_t pos, const sema::SemaContext& ctx) {
    if (!call.callee ||
        dynamic_cast<const sema::MethodSymbol*>(ctx.exprSymbol(*call.callee)))
        return nullptr;
    const sema::TypeRef* fnTy = ctx.exprType(*call.callee);
    if (!fnTy || fnTy->kind != sema::TypeRef::Kind::Function ||
        pos >= fnTy->funcParams.size())
        return nullptr;
    return &fnTy->funcParams[pos];
}

symbol_queries::ConstructorChoice calledConstructor(
    const ast::NewExpr& creation, const sema::TypeRef* created,
    const sema::SemaContext& ctx) {
    if (const sema::ConstructorSymbol* cs = ctx.resolvedNewCtor(&creation.args)) {
        // SEAM-ACCESSOR: an imported constructor is answered by its symbol.
        if (auto* cd = dynamic_cast<const ast::ConstructorDecl*>(cs->decl))
            return {cd, nullptr};
        return {nullptr, cs};
    }
    // §22.6: the primary constructor has no symbol and no declaration.
    if (ctx.newCtorSelection(&creation.args) ==
        sema::SemaContext::NewCtorSelection::Primary)
        return {};
    if (!created || !created->declaration) return {};
    return symbol_queries::constructorByArity(created->declaration,
                                              creation.args.size());
}

const sema::TypeRef* inlineOutRecipientType(const ast::NewExpr& creation,
                                            const sema::TypeRef* created,
                                            std::size_t pos,
                                            const sema::SemaContext& ctx) {
    if (auto* loc = dynamic_cast<const sema::LocalSymbol*>(
            ctx.exprSymbol(*creation.args[pos].value));
        loc && loc->declType)
        return loc->declType;
    const symbol_queries::ConstructorChoice ctor =
        calledConstructor(creation, created, ctx);
    if (ctor.decl && pos < ctor.decl->params.size() &&
        ctor.decl->params[pos].type)
        return ctx.resolvedType(*ctor.decl->params[pos].type);
    // An imported constructor: `declareImportedCtor` builds the callee's
    // signature from this same type (§2.5).
    if (ctor.symbol && pos < ctor.symbol->params.size())
        if (auto* ps = dynamic_cast<const sema::ParameterSymbol*>(
                ctor.symbol->params[pos]))
            return ps->resolvedDeclType;
    return nullptr;
}

// fix #7114 (round 2, §23.4): the index expression in a RECEIVER position —
// the target of a member access, of a call, of another index — or null.
//
// A receiver CHAIN is walked, so `x[0].V.W` finds the index at its root.
// An index expression that is a VALUE (`x[0]` on its own) is NOT in receiver
// position: the collection path lowers it, and the §23.4 question is asked
// there.
const ast::IndexExpr* indexExprInReceiverChain(const ast::Expr* e) {
    if (!e) return nullptr;
    const ast::Expr* recv = nullptr;
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e))
        recv = ma->target.get();
    else if (auto* nm = dynamic_cast<const ast::NullCondMemberExpr*>(e))
        recv = nm->target.get();
    else if (auto* ix = dynamic_cast<const ast::IndexExpr*>(e))
        recv = ix->target.get();
    else if (auto* ce = dynamic_cast<const ast::CallExpr*>(e)) {
        // `x[0].M()` — the receiver is the CALLEE's target.
        if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(
                ce->callee.get()))
            recv = ma->target.get();
    } else if (auto* ce = dynamic_cast<const ast::NullCondCallExpr*>(e)) {
        if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(
                ce->callee.get()))
            recv = ma->target.get();
    } else if (auto* pb = dynamic_cast<const ast::PostfixBangExpr*>(e)) {
        // `x[0]!.V` — the null-forgiving operator (§7.8) keeps the operand's
        // type, so the operand is still the receiver.
        recv = pb->operand.get();
    }
    if (!recv) return nullptr;
    if (auto* rix = dynamic_cast<const ast::IndexExpr*>(recv)) return rix;
    return indexExprInReceiverChain(recv);
}

}  // namespace bezel::codegen::expr_queries
