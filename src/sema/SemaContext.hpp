#pragma once

// SemaContext — global state passed through the semantic-analysis passes.
// Owns every Symbol allocated during compilation; later passes attach
// annotations (resolved TypeRefs, resolved-symbol pointers, ownership
// states) to the AST via side tables keyed on `const ast::Node*`.
//
// The context is deliberately the long-lived owner: symbols outlive the
// declaring AST node (e.g. so a future serialization pass can persist
// symbols without dragging the AST along). This is the architectural
// decision called out in the implementation plan as "AST mutation vs side
// tables" — we pick side tables.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ast/Node.hpp"
#include "common/ErasedBodyUse.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"
#include "support/Diagnostic.hpp"

namespace bezel::sema {

// fix #2391 (§14.2/§2.8.2, v0.236): constraints on an IMPORTED generic base
// method's type parameters — reconstructed from MetaMember::genericParams's
// per-param `constraintTypes`/`specialConstraints` payload (which the metadata
// builder has carried since #1579/v0.182). The loader stashes one entry per
// generic parameter, positionally aligned with `MethodSymbol::genericParams`,
// so `Resolver::checkOverrideSignatureMatch`'s §14.2 override-restatement
// check can compare against an imported generic base method's clause set the
// way it already does against a same-module base's `ast::GenericConstraint`
// set. The metadata builder folds the modifier form (`where T is owned`) into
// the same `specialConstraints` list as the regular-kind items
// (`where T: class`), so this struct deliberately does NOT split them — the
// override check compares a combined multiset (see
// `derivedConstraintMatchesImported`), which is equivalent to the AST-vs-AST
// `constraintSetsEquivalent` for every valid input (the grammar admits items
// XOR a modifier on a single clause).
struct ImportedGenericConstraint {
    std::string_view typeParam;  // generic parameter name
    std::vector<std::string_view> specialConstraints;  // "class"/"value"/"new"/...
    std::vector<TypeRef*> constraintTypes;  // resolved type-constraint TypeRefs
};

// fix #10892 (stdlib §4.19 / spec §3.6 rule 2, v0.376): one parameter of a
// generic declaration's SCOPE, with the owner that binds it.
//
// The scope is the set of type parameters in scope where a §4.19 element
// type was written, each with the owner that binds it: the chain's remaining
// links (§3.6 rule 2's "through any chain of such declarations"). The
// recorder (the Resolver) publishes it; the chain walk (the ExprTC pass)
// reads it to name the owner of a parameter the substituted element still
// names when the instantiation site's own scope does not bind it.
struct FrozenArrayScopeParam {
    const void* owner = nullptr;
    std::string name;
};

class SemaContext {
public:
    // fix #10849 (§12.1 / §2.8.2, v0.363): `importedReparse` marks a context
    // that holds an IMPORTER-side re-parse of an imported declaration's
    // RECONSTRUCTION — never user source. See `isImportedReparse()` below.
    explicit SemaContext(DiagnosticEngine& diagnostics,
                          bool importedReparse = false)
        : diagnostics_(diagnostics), importedReparse_(importedReparse) {}

    SemaContext(const SemaContext&) = delete;
    SemaContext& operator=(const SemaContext&) = delete;

    // fix #10849 (§12.1 / §2.8.2, v0.363): true when this context holds an
    // importer-side re-parse of an imported declaration's RECONSTRUCTION —
    // never user source. The reconstruction carries the exported surface only
    // (§2.8.2: the artifact carries the exported surface plus the virtual
    // slots and the generic bodies' members, not the ancestor chain), so it
    // DROPS the class's base clause: a reconstructed class is BASE-LESS even
    // when the class it reconstructs has ancestors. §12.1's override-matching
    // rule ("an `override` matches exactly one virtual member") therefore
    // cannot be judged on a reconstruction — the negative ("no ancestor
    // declares a member of that name") is not establishable there — while it
    // IS establishable for a base-less class in user source, whose ancestor
    // set is empty and known to be so.
    bool isImportedReparse() const { return importedReparse_; }

    // §22.16 (v0.250, #3038): a stable-address LocalSymbol standing in for
    // the contextual keyword `result` inside an `ensures` clause. Owned by
    // the SemaContext (lifetime = whole compilation) so the pointer stays
    // valid for codegen to read after the ExprTC that created the binding
    // is destroyed. The symbol's `declType` is rebound (not preserved) to
    // the current method's return type at every IdentifierExpr visit; a
    // single instance is reused across every `result` reference in every
    // clause of every method.
    LocalSymbol* syntheticResultLocal() {
        if (!syntheticResultLocal_) {
            syntheticResultLocal_ = makeSymbol<LocalSymbol>();
            syntheticResultLocal_->name = "result";
        }
        return syntheticResultLocal_;
    }

    DiagnosticEngine& diagnostics() { return diagnostics_; }

    // §28.3 *Diagnostics* "The trust-admission report" (v0.307, #4605): when
    // true, the ownership pass emits a Warning at every site where it makes an
    // admission resting on a K4.3-recorded trust clause. Set from
    // `--report-trust-admissions` by the driver before the pipeline runs;
    // false (the default) leaves every diagnostic exactly as it was.
    bool reportTrustAdmissions() const { return reportTrustAdmissions_; }
    void setReportTrustAdmissions(bool v) { reportTrustAdmissions_ = v; }

    // fix #10640 (§33.6 / §2.8.4 rule 1, v0.376): true when this compilation
    // is a LIBRARY build — the `-c` route (`Driver::compileObject`), the one a
    // dependency module is compiled through (§2.5).
    //
    // §2.8.4 rule 1: "Whether a compilation produces an executable or a
    // library … is a property of the build request, not of the source text."
    // §33.6: "A library build has no entry point (§2.8.4); a qualifying
    // `Main` in a library compilation is an ordinary method."
    //
    // So a qualifying `Main`'s `int` result is a PROCESS EXIT CODE only in an
    // EXECUTABLE build. In a library build it is an ordinary `int` — the
    // §33.3 8-bit range check has nothing to check there, and a `return 999`
    // in a library's `Main` is an ordinary value, not a refusal.
    //
    // The flag is a property of the BUILD, so the driver sets it (the library
    // path sets it true; the executable path leaves it false) before the sema
    // pipeline runs. Codegen asks the same question through the artifact kind
    // it already carries: `Emitter::isMain` reads `isMainModule_ &&
    // sema::isQualifyingMain(*ms)`, and the library path forces `isMainModule`
    // false (§33.1/§2.4/§33.6).
    bool isLibraryBuild() const { return libraryBuild_; }
    void setLibraryBuild(bool v) { libraryBuild_ = v; }

    // Allocate-and-own a symbol of the requested kind. Returns a raw pointer
    // that's stable for the lifetime of the context. The new symbol is
    // appended to the global symbol list (queryable via symbols()).
    template <typename S, typename... Args>
    S* makeSymbol(Args&&... args) {
        auto owned = std::make_unique<S>(std::forward<Args>(args)...);
        S* raw = owned.get();
        symbols_.push_back(std::move(owned));
        return raw;
    }

    // Read-only view of every allocated symbol. Ordering is allocation
    // order — useful for assertions in tests; iteration order is not part
    // of the symbol-collection contract.
    const std::vector<std::unique_ptr<Symbol>>& symbols() const {
        return symbols_;
    }

    // The module symbol introduced by the SourceFile's ModuleDecl. Null
    // until symbol collection runs; one ModuleSymbol per SourceFile.
    ModuleSymbol* module() { return module_; }
    void setModule(ModuleSymbol* m) { module_ = m; }

    // Reserve and return a fresh ScopeId. Caller is responsible for
    // attaching the ID to the symbols it creates inside that scope.
    ScopeId newScope() { return nextScope_++; }

    // Allocate-and-own a resolved TypeRef. Returned pointer is stable
    // for the lifetime of the context. Populated by type-resolution and
    // queried by later passes via `resolvedType(...)`.
    template <typename... Args>
    TypeRef* makeTypeRef(Args&&... args) {
        auto owned = std::make_unique<TypeRef>(std::forward<Args>(args)...);
        TypeRef* raw = owned.get();
        typeRefs_.push_back(std::move(owned));
        return raw;
    }

    // Record that `ast` resolves to `ref`. Replaces any prior binding.
    void setResolvedType(const ast::Type* ast, TypeRef* ref) {
        resolvedTypes_[ast] = ref;
    }

    // Look up the resolved TypeRef for an AST type node. Null when
    // type-resolution hasn't run or the node wasn't visitable.
    TypeRef* resolvedType(const ast::Type& ast) const {
        auto it = resolvedTypes_.find(&ast);
        return it == resolvedTypes_.end() ? nullptr : it->second;
    }

    // fix #3235 (§30.14 / §14.2): the §14.2 `where T: sendable` sites
    // `Resolver::checkOneConstraint` defers during `resolveTypes()` so
    // the late pass at the tail of `typecheckExpressions()` can replay
    // them when `FieldSymbol::posParamBodyRef` is populated (see
    // `bezel::sema::checkSendableConstraintsLate` / `Resolver::
    // checkSendableConstraintsLate`). The list lives on `SemaContext`
    // rather than on `Resolver` because the late pass is invoked from
    // `typecheckExpressions()` (ExprTypecheck.cpp) through a fresh
    // `Resolver` wrapper — the `Resolver` instance that recorded the
    // sites is no longer in scope, but the sites themselves (location,
    // param name, argument spelling, resolved TypeRef) are still valid
    // for the late replay. Each entry stores the same fields the
    // in-place `report` lambda in `checkOneConstraint` would have read.
    struct PendingSendableConstraint {
        SourceLocation loc;
        std::string param;     // constraint's type-parameter name
        std::string argName;   // argument spelling (diagnostic)
        TypeRef* arg = nullptr;
    };
    void addPendingSendableConstraint(PendingSendableConstraint p) {
        pendingSendableConstraints_.push_back(std::move(p));
    }
    std::vector<PendingSendableConstraint>& pendingSendableConstraints() {
        return pendingSendableConstraints_;
    }

    // Record the typecheck-pass-inferred type of an expression. Used by
    // the expression-typecheck pass and queried by later passes
    // (ownership, definite-assignment).
    void setExprType(const ast::Expr* e, TypeRef* t) {
        exprTypes_[e] = t;
    }
    TypeRef* exprType(const ast::Expr& e) const {
        auto it = exprTypes_.find(&e);
        return it == exprTypes_.end() ? nullptr : it->second;
    }

    // Slice 3b: per-Expression resolved symbol (IdentifierExpr →
    // local/parameter/type/member). Null when the expression doesn't
    // carry a symbol reference or lookup failed.
    void setExprSymbol(const ast::Expr* e, Symbol* s) {
        exprSymbols_[e] = s;
    }
    Symbol* exprSymbol(const ast::Expr& e) const {
        auto it = exprSymbols_.find(&e);
        return it == exprSymbols_.end() ? nullptr : it->second;
    }
    // §14/#662c: iterate all expr→symbol entries (used by ModuleLoader to
    // remap fresh-context symbols to imported symbols after re-parsing a ctor body).
    const std::unordered_map<const ast::Expr*, Symbol*>& allExprSymbols() const {
        return exprSymbols_;
    }

    // fix #3628 (§22.15 rule 6 / §25.1 / §17.6, v0.286): the STATEMENT
    // operator forms — compound assignment (`a += b`) and increment/decrement
    // (`t++`) — each invoke a §25 overload exactly as the expression forms do
    // (`setExprSymbol` above, added by narrow #3610), but neither
    // `ExprTypecheck.cpp` site that resolves the overload records it anywhere:
    // the compound-assignment result-type check and the IncrementStmt
    // overload-existence check each look the `MethodSymbol` up by hand and
    // let it fall out of scope once their own local question is answered.
    // `PureBodyWalker`'s rule-6 arm can only ask `callTargetIsPure` about a
    // fact it can read, so this table publishes the SAME resolution those two
    // sites already compute — keyed on the `AssignmentStmt` / `IncrementStmt`
    // node (both derive from `ast::Stmt`, so one table serves both; no
    // per-statement-kind duplication).
    //
    // Unlike `patternSymbols_`/`lambdaParams_`, this table needs NO entry in
    // ModuleLoader's body-reconstruction remap loops: it is read only by
    // `checkPureBodies`, which is invoked from exactly 3 call sites, all in
    // `Driver.cpp`, always with the driver's own top-level `SemaContext` —
    // never with `ModuleLoader`'s `freshCtx` (0 occurrences of
    // `checkPureBodies` in ModuleLoader.cpp). ⚠ Unlike
    // `newExprPositionalBindings_`'s `new`-site half, the WRITE here CAN
    // reach a reparsed dependency body: `a += b` / `t++` inside an imported
    // generic method/ctor/dtor body populates `freshCtx.stmtOperatorSymbols_`
    // exactly as it would the driver's own context, because
    // `ExprTypecheck.cpp`'s resolution runs unconditionally inside
    // `typecheckExpressions`. It is the READ, not the write, that never
    // reaches it: `checkPureBodies` walks only `ctx.module()`'s own declared
    // types (`forEachTypeAndNested`), never a dependency's re-parsed AST, so
    // `freshCtx`'s copy of this table is never consulted by anything. See
    // the `semacontext_ast_side_table_snapshot_test.cpp` entry for the full
    // argument, including a pre-existing, orthogonal gap this exposes for
    // generic pure methods.
    void setStmtOperatorSymbol(const ast::Stmt* s, Symbol* sym) {
        stmtOperatorSymbols_[s] = sym;
    }
    Symbol* stmtOperatorSymbol(const ast::Stmt& s) const {
        auto it = stmtOperatorSymbols_.find(&s);
        return it == stmtOperatorSymbols_.end() ? nullptr : it->second;
    }

    // §19.3 (v0.226, #1853): per-Pattern resolved symbol. A bare-name
    // NamedPattern that resolves to a LOCAL `const` carries no Expr node for
    // exprSymbol() to key on (a Pattern is not an Expr), so codegen's const
    // pattern resolver cannot recover the scope-correct LocalSymbol from the
    // name alone (locals are not in `symbols()` and a flat name search would
    // mis-handle shadowing). Sema records the resolved symbol here during
    // checkTopLevelNamedPattern; codegen's constValueForPatternName reads it
    // to fold the local const's compile-time value. Currently set only for a
    // compile-time-classified local const pattern (§17.14).
    void setPatternSymbol(const ast::Pattern* p, Symbol* s) {
        patternSymbols_[p] = s;
    }
    Symbol* patternSymbol(const ast::Pattern& p) const {
        auto it = patternSymbols_.find(&p);
        return it == patternSymbols_.end() ? nullptr : it->second;
    }

    // fix #3196 (§22.5 "Optional parameters and named arguments" / §22.10
    // "primary constructors", v0.254): a per-NewExpr side table that records
    // the §22.5 named-vs-positional BINDING of the call's arguments to the
    // target class's positional primary-ctor field slots. Each entry is a
    // vector parallel to `recordPositionalFieldSymbols(t)` — index j holds the
    // (0-based) argument index from `ne.args` that supplies field slot j, or
    // `-1` when the call OMITS that slot (left to default-fill or calloc-zero).
    //
    // The binding has exactly one body — `checkPositionalNewArgsFromSymbols`
    // in sema, which already computed it as a local `fieldToArg` vector
    // (§22.5 positional/named resolution over the symbol-side
    // `recordPositionalFieldSymbols` list) — and is published here so codegen
    // reads the SAME mapping sema accepted. Without this, codegen's
    // `storePrimaryCtorPositionalArgs` could only do the trivial "argument i
    // stores into field i" pairing, which silently zeroes every slot when the
    // call uses a named argument (`new PBox(W := 4, V := 3)` — §22.5 admits
    // the spelling, sema binds `W→1, V→0`, but codegen pairs `ne.args[0]`
    // with field 0 and `ne.args[1]` with field 1 and stores `4` into V, `3`
    // into W).
    //
    // Published by `checkPositionalNewArgsFromSymbols` for any `new T(...)`
    // whose target T has positional primary-ctor fields (LOCAL class primary
    // ctor, IMPORTED class primary ctor, IMPORTED record — all use the same
    // binding rule §22.5). Read by codegen's `storePrimaryCtorPositionalArgs`
    // for classes; records do not currently call that helper.
    //
    // Keys are the NewExpr nodes of the importer's / single-module AST (kept
    // alive by the SourceFile); values point into the map's own storage.
    // Unlike the four remap-required side tables (#2839/#2818/#2857/#2857),
    // this one lives ONLY on the call site — a `new` for an imported type
    // occurs in the IMPORTER, never in the dependency's re-parsed body — so
    // `ModuleLoader`'s body-reconstruction remap does not need to copy it.
    //
    // fix #3583 (§22.8 step 0 / §22.10, v0.286): the key is the CALL SITE, and
    // a `new T(...)` is not the only one. §22.8 says step 0 runs inside the
    // chained-to primary constructor, so the OTHER site that fills these slots
    // is a convenience constructor's `this(...)` chain call — an
    // `ast::CallExpr`, not an `ast::NewExpr`. The map is keyed on
    // `const ast::Expr*` so both sites publish to and read from ONE table with
    // ONE binder body (`bindArgsToParams` over `FormalsView::of(fields)`),
    // rather than the chain site growing a second, weaker pairing rule of its
    // own. The `NewExpr` overloads below are kept so the existing call sites
    // are unchanged.
    void setPositionalBinding(const ast::Expr* site, std::vector<int> binding) {
        newExprPositionalBindings_[site] = std::move(binding);
    }
    const std::vector<int>* positionalBinding(const ast::Expr& site) const {
        auto it = newExprPositionalBindings_.find(&site);
        return it == newExprPositionalBindings_.end() ? nullptr
                                                      : &it->second;
    }
    void setNewExprPositionalBinding(const ast::NewExpr* ne,
                                     std::vector<int> binding) {
        setPositionalBinding(ne, std::move(binding));
    }
    const std::vector<int>* newExprPositionalBinding(
        const ast::NewExpr& ne) const {
        return positionalBinding(ne);
    }
    // fix #3423 (§22.5, v0.283): the §22.5 binding of a NAMED ARGUMENT on a
    // BUILTIN member or constructor call. Sema computes `paramToArg` in
    // `checkBuiltinNamedArgs` / `checkBuiltinCtorNamedArgs` but discarded it;
    // publishing it here lets codegen pre-evaluate arguments in textual order,
    // pin each result, and dispatch the builtin arm with a parameter-ordered
    // view of the call — so §22.5's evaluation-order rule is honoured without
    // permuting the AST.
    void setBuiltinCallBinding(const ast::Expr* site, std::vector<int> binding) {
        builtinCallBindings_[site] = std::move(binding);
    }
    const std::vector<int>* builtinCallBinding(const ast::Expr& site) const {
        auto it = builtinCallBindings_.find(&site);
        return it == builtinCallBindings_.end() ? nullptr : &it->second;
    }
    // fix #10640 (§22.5, v0.376): the §22.5 binding of an `extern` CALL's
    // arguments to the extern declaration's parameter slots.
    //
    // §22.5: "naming an argument changes which parameter it binds to" — and
    // an extern call is neither of the two positions the rule admits no named
    // argument in ("an invocation through a function-typed value, and an index
    // position"), so a named argument at an extern call site binds the
    // parameter it NAMES, whatever its written position.
    //
    // The producer is the ONE binder body (`ExprTC::bindArgsToParams` over
    // `FormalsView::of(params)`) — the same body the ordinary method call
    // path runs — and the vector is the same shape the tables above carry:
    // entry `j` holds the 0-based index into the call's `ast::CallArgument`
    // list that supplies parameter `j`, or -1 when no argument binds it.
    //
    // WHY A TABLE. Codegen lowers the extern call from the DECLARATION's
    // parameter list, and it must place each argument in the slot the §22.5
    // binding gives it — otherwise the boundary receives the wrong value in
    // the wrong slot (`strcmp(b := c2, a := c1)` compared "abd" with "abc").
    // The pairing is computed ONCE, here, by the one binder, and read by both
    // sides: sema's own call-site checks ask the §5.1 / §32.5 question of the
    // argument that actually binds the parameter, and codegen lowers the call
    // from the same map. A second pairing rule in codegen could disagree
    // with sema's — which is the defect this table removes.
    //
    // The table holds an entry only for a call whose binding is WELL-FORMED
    // (every declared parameter bound, every argument bound to a parameter).
    // An ill-formed binding — a name matching no parameter, a parameter bound
    // twice, a positional argument after a named one — is a §22.5 violation
    // with no diagnostic at an extern call site yet; such a call keeps the
    // POSITIONAL pairing the boundary has always used, and the missing
    // diagnostic is filed separately.
    void setExternCallBinding(const ast::Expr& site,
                              std::vector<int> binding) {
        externCallBindings_[&site] = std::move(binding);
    }
    const std::vector<int>* externCallBinding(const ast::Expr& site) const {
        auto it = externCallBindings_.find(&site);
        return it == externCallBindings_.end() ? nullptr : &it->second;
    }
    // fix #4491 (§22.5 "Optional parameters and named arguments" / §22.8
    // step 0 / §22.10, v0.306): the §22.10 INHERITANCE-CLAUSE twin of the
    // table above — the §22.5 binding of `class D(v: int) : B(s := "c",
    // n := v)`'s clause arguments to `B`'s primary-constructor parameter
    // slots. Vector entry `j` holds the 0-based index into
    // `ast::TypeDecl::primaryBaseCtorArgs` that supplies base positional
    // field `j`, or -1 when the clause omits that slot — the same shape and
    // the same producer (`bindArgsToParams` over
    // `FormalsView::of(recordPositionalFieldSymbols(base))`) as the
    // `new`-site and `base(...)`-chain halves above.
    //
    // WHY A SEPARATE TABLE rather than a third key on
    // `newExprPositionalBindings_`. That table is keyed on
    // `const ast::Expr*`, and the inheritance clause has NO `ast::Expr` node
    // of its own: its arguments are a bare `std::vector<ast::CallArgument>`
    // hanging off the `ast::TypeDecl`. The only Expr-shaped pointer available
    // is a clause ARGUMENT's own value expression, and that collides — in
    // `class D(v: int) : B(s := new Q(b := 1, a := 2), n := v)` the first
    // argument's value IS a `NewExpr` that `checkPositionalNewArgsFromSymbols`
    // already publishes its own §22.5 binding for.
    //
    // WHY THE KEY IS THE ARGUMENT VECTOR'S ADDRESS and not the declaring
    // `ast::TypeDecl*`. Both identify the clause, but only this one is
    // reachable from codegen WITHOUT a `dynamic_cast<const ast::TypeDecl*>(
    // t->decl)` — the #3152 imported-symbol seam read, which answers null for
    // every imported class. Codegen already holds exactly this pointer: it
    // reads the clause through `sema::primaryBaseCtorArgsOf(t)`, the one
    // accessor that returns the LOCAL `&td->primaryBaseCtorArgs` for a local
    // class and the ModuleLoader-replayed
    // `&t->importedPrimaryBaseCtorArgs` (#3911) for an imported one. Keying
    // on what that accessor returns makes the local/imported split a POINTER
    // IDENTITY rather than a second hand-written guard: sema publishes only
    // for the local vector, so an imported class's replayed vector finds no
    // entry and codegen keeps its textual-order fallback, with nothing to
    // keep in sync and no seam read added.
    void setInheritanceClauseBinding(
        const std::vector<ast::CallArgument>* clauseArgs,
        std::vector<int> binding) {
        if (clauseArgs) inheritanceClauseBindings_[clauseArgs] = std::move(binding);
    }
    const std::vector<int>* inheritanceClauseBinding(
        const std::vector<ast::CallArgument>* clauseArgs) const {
        if (!clauseArgs) return nullptr;
        auto it = inheritanceClauseBindings_.find(clauseArgs);
        return it == inheritanceClauseBindings_.end() ? nullptr : &it->second;
    }
    // fix #4520 (§22.5 "Optional parameters and named arguments" / §22.8
    // step 1 / §22.10, v0.306): the THIRD §22.5 site of the inheritance-clause
    // family, and the reason it cannot share the table right above.
    //
    // That table holds a clause's binding to the base's PRIMARY parameter
    // list. A clause may instead bind an EXPLICIT base constructor
    // (`class D(v: int) : B(b := "e", a := v)` over
    // `B.constructor(a: int, b: string)`), which codegen resolves with
    // `Emitter::baseClauseExplicitCtor` and CALLS — a different formal list,
    // a different resolution path, and a different lowering site
    // (`emitImplicitBase`, not `prePopulateBasePositionalFields`). Both are
    // keyed by the same clause, so publishing a PRIMARY-parameter binding for
    // a call that binds a convenience constructor's list would be precisely
    // the mispairing #3562 removed. Hence a table of its own, keyed the same
    // way (the argument vector's address — see the rationale above for why
    // that, and not the declaring `ast::TypeDecl*`).
    //
    // THE CONSTRUCTOR IS PART OF THE VALUE, not a comment. Sema picks the
    // callee by ARITY (`formalParamCount`); codegen picks it with
    // `ctorForArgs`, which also discriminates an overload set by argument
    // type. The two agree on every shape reachable here, but they are two
    // predicates, so the consumer checks POINTER IDENTITY against the
    // constructor this binding was computed for and falls back to today's
    // positional pairing if they ever disagree — a disagreement then costs
    // the by-name fix, not a wrong-slot store.
    struct InheritanceClauseCtorBinding {
        // Non-const because codegen's `BaseClauseExplicitCtor::cs` is a
        // non-const `ConstructorSymbol*` (it is handed to `ctorFns_` and to
        // `unitValueForCtorParam`), and a `const_cast` at the consumer would
        // be a worse record of the same fact.
        ConstructorSymbol* ctor = nullptr;
        // Entry `j` is the 0-based index into the clause's argument vector
        // that supplies the constructor's parameter `j`, or -1 when unbound —
        // the same shape `bindArgsToParams` returns for every other site.
        std::vector<int> paramToArg;
    };
    void setInheritanceClauseCtorBinding(
        const std::vector<ast::CallArgument>* clauseArgs,
        ConstructorSymbol* ctor, std::vector<int> binding) {
        if (!clauseArgs || !ctor) return;
        inheritanceClauseCtorBindings_[clauseArgs] =
            InheritanceClauseCtorBinding{ctor, std::move(binding)};
    }
    const InheritanceClauseCtorBinding* inheritanceClauseCtorBinding(
        const std::vector<ast::CallArgument>* clauseArgs) const {
        if (!clauseArgs) return nullptr;
        auto it = inheritanceClauseCtorBindings_.find(clauseArgs);
        return it == inheritanceClauseCtorBindings_.end() ? nullptr
                                                          : &it->second;
    }
    // fix #4853 (§22.6 "Implicit conversions and tie-breaking" / §22.7,
    // v0.307): the constructor sema's §22.6 resolution SELECTED for a
    // `new T(...)` over an overloaded local constructor set
    // (`ExprTC::checkNewExprArgs`'s `ctors.size() > 1` arm — a unique
    // `resolveOverload` winner, or the only candidate the §22.5 binder
    // admitted). Codegen's `Emitter::ctorForArgs` consumes it instead of
    // re-deriving the choice through its type-class proxy, which cannot
    // express §22.6's exact-match ranking (`(a: Animal)` declared before
    // `(d: Dog)` won for a `Dog` argument) and admitted a §5.1 narrowing
    // (`new C(big)` with `big: long` ran a `(n: int)` constructor and
    // truncated the value).
    //
    // Keyed by the ADDRESS of the `NewExpr::args` vector, the one handle
    // `ctorForArgs(cls, args)` has on its call site (every `new`-site caller
    // passes `ne.args` by reference) — the same key shape, for the same
    // reason, as `inheritanceClauseBindings_` above. A chain call is keyed by
    // its `CallExpr::args` and an inheritance clause by its argument list
    // (fix #11104); a synthesized list finds no entry. The consumer also
    // checks that the symbol is a member of the class it is resolving, which
    // guards the class only. An address can come back: the re-parsed copy of
    // an imported body that is not taken is freed. So each of the three sites
    // drops what an earlier one left before it resolves
    // (`forgetSelectedCtor`).
    void forgetSelectedCtor(const std::vector<ast::CallArgument>* args) {
        resolvedNewCtors_.erase(args);
        newCtorSelections_.erase(args);
    }
    void setResolvedNewCtor(const std::vector<ast::CallArgument>* newArgs,
                            ConstructorSymbol* ctor) {
        if (newArgs && ctor) resolvedNewCtors_[newArgs] = ctor;
    }
    ConstructorSymbol* resolvedNewCtor(
        const std::vector<ast::CallArgument>* newArgs) const {
        if (!newArgs) return nullptr;
        auto it = resolvedNewCtors_.find(newArgs);
        return it == resolvedNewCtors_.end() ? nullptr : it->second;
    }
    const std::unordered_map<const std::vector<ast::CallArgument>*,
                             ConstructorSymbol*>&
    allResolvedNewCtors() const {
        return resolvedNewCtors_;
    }
    // fix #8134 (§22.6 "Overloading" / §22.15 "The throw carve-out" /
    // §22.10 "Primary constructors", v0.355): the §22.6 WINNER of a
    // `new E(...)` call against a class that has BOTH a primary constructor
    // (§22.10) and body constructors — the LOCAL combined form.
    //
    // WHY A TABLE OF ITS OWN. `resolvedNewCtors_` above is #4853's: codegen
    // reads it to lower the constructor sema chose. The LOCAL combined form
    // DEFERS to codegen (`ExprTC::checkNewExprArgs`'s
    // `hasExplicitCtor && !ctx_.isImported(t)` arm — the primary's and the
    // body constructors' parameter lists share the call site, #3163's wider
    // work), so codegen's `ctorForArgs` still selects for it, and publishing
    // into `resolvedNewCtors_` would change WHAT CODEGEN LOWERS. The
    // pure-body throw carve-out (§22.15's condition (a) — "the INVOKED
    // constructor of `E` is `pure`-declared") needs the same answer and must
    // not move codegen's selection, so the winner is published HERE.
    //
    // The KEY is the address of the `NewExpr::args` vector — the same key
    // shape and the same soundness argument as `resolvedNewCtors_` above.
    //
    // The VALUE is the winning BODY constructor, or — when the class PRIMARY
    // won — nullptr with the primary marker set: the primary carries NO
    // ConstructorSymbol (§22.10's parameter list lives on the TypeDecl and
    // on the positional FIELD symbols), so it cannot be published as one.
    void setPureNewCtor(const std::vector<ast::CallArgument>* newArgs,
                         ConstructorSymbol* ctor) {
        if (newArgs && ctor) pureNewCtors_[newArgs] = ctor;
    }
    void setPureNewCtorIsPrimary(const std::vector<ast::CallArgument>* newArgs) {
        if (newArgs) pureNewCtorPrimaries_.insert(newArgs);
    }
    // fix #8134 (§22.6 / §22.15, v0.355): the ranking found NO winner — two
    // APPLICABLE candidates that neither §22.6's exact-match ranking nor its
    // defaulted-arity tie-break separates (or none applicable at all). The
    // invoked constructor is then genuinely unidentifiable, and the carve-out
    // says so with its generic reason. (The typecheck pass rejects such a
    // call itself; this marker only tells the carve-out what to say.)
    void setPureNewCtorAmbiguous(
        const std::vector<ast::CallArgument>* newArgs) {
        if (newArgs) pureNewCtorAmbiguous_.insert(newArgs);
    }
    ConstructorSymbol* pureNewCtor(
        const std::vector<ast::CallArgument>* newArgs) const {
        if (!newArgs) return nullptr;
        auto it = pureNewCtors_.find(newArgs);
        return it == pureNewCtors_.end() ? nullptr : it->second;
    }
    bool pureNewCtorIsPrimary(
        const std::vector<ast::CallArgument>* newArgs) const {
        if (!newArgs) return false;
        return pureNewCtorPrimaries_.count(newArgs) != 0;
    }
    bool pureNewCtorAmbiguous(
        const std::vector<ast::CallArgument>* newArgs) const {
        if (!newArgs) return false;
        return pureNewCtorAmbiguous_.count(newArgs) != 0;
    }
    // fix #8852 (§9.1 / §9.3 / §28.3.8, v0.359): WHICH constructor a `new`
    // site selected, for a target that has BOTH a GENERATED PRIMARY
    // constructor (§9.1) and DECLARED constructors (§9.3) — the COMBINED
    // form, whose resolution §22.6 ranks over the primary together with the
    // declared ones.
    //
    // WHY A TABLE OF ITS OWN, and not `pureNewCtors_` above. That table
    // answers §22.15's throw carve-out ("the INVOKED constructor of `E` is
    // `pure`-declared") and is published for CLASSES ONLY; the question this
    // table answers is a different one — §28.3.8's *Function-typed holders*
    // names ONE store site, "an argument for a record component at every call
    // of the record's GENERATED PRIMARY constructor (§9.1)", so the rule
    // fires at a primary-constructor call and NOT at a call that resolved to
    // a DECLARED constructor (a record body may declare a constructor with a
    // different parameter list beside the generated primary — §9.3, line
    // 1424). The two tables answer different questions about the same
    // ranking, and the pure carve-out's own text (§22.15, a CLASS rule) says
    // nothing about a record's components.
    //
    // The KEY is the address of the `NewExpr::args` vector — the same key
    // shape and the same soundness argument as `resolvedNewCtors_` and
    // `pureNewCtors_` above (no AST node is freed while sema and the
    // ownership pass run, so an address is never reused for another site's
    // arguments).
    //
    // The VALUE is the compiler's OWN §22.6 answer, published by
    // `ExprTC::resolvePrimaryBodyCtorOverload` — the ranking that already
    // exists for this exact candidate set. It is NOT re-derived by the
    // consumer: a second ranking, built in the consumer, is how
    // r40-rev-8134's FINDING 1 happened (that copy had no APPLICABILITY
    // stage, so it could not tell "inapplicable" from "converting").
    enum class NewCtorSelection {
        // The selection was NOT determined: the target is not a local
        // combined form (no AST `TypeDecl`, no positional fields), or the
        // ranking DEFERRED (a call-site modifier, a `ref`/`out` formal, or
        // candidates whose ownership modes differ — the shapes §22.6's
        // applicability stage does not model here), or the ranking found no
        // winner. A consumer that needs the invoked constructor treats this
        // as "not the primary": the store rule fires only where the spec
        // names the site.
        Unknown = 0,
        // The GENERATED PRIMARY constructor is the invoked constructor.
        Primary,
        // A DECLARED constructor is the invoked constructor.
        Declared,
    };
    void setNewCtorSelection(const std::vector<ast::CallArgument>* newArgs,
                             NewCtorSelection sel) {
        if (newArgs) newCtorSelections_[newArgs] = sel;
    }
    NewCtorSelection newCtorSelection(
        const std::vector<ast::CallArgument>* newArgs) const {
        if (!newArgs) return NewCtorSelection::Unknown;
        auto it = newCtorSelections_.find(newArgs);
        return it == newCtorSelections_.end() ? NewCtorSelection::Unknown
                                               : it->second;
    }
    // fix #4084 (§28.3 / §23.4 / §14.1, v0.294): per-IndexExpr substituted
    // indexer-parameter TypeRefs — see `indexerSubstitutedParamTypes_` below
    // for the rationale. Populated by the typecheck pass from
    // `checkIndexArgNullability`'s `declaredIndexParam` lambda (which already
    // computed the substitution for its own §7 nullability check); read by
    // the ownership pass from `recordCallArgDirectLambdaTargetsFromIndexer`
    // (Ownership_Checks.cpp, fix #4075/#4084). Length is exactly
    // `ix.indices.size()`; slot k is `nullptr` when the typecheck pass
    // couldn't substitute one (non-user-indexer case, or no declared form for
    // that slot). Mirrors `setPositionalBinding` / `pos positionalBinding`'s
    // `const std::vector<int>*`-returning shape so the call site can null-
    // check without a special-case for "indexer not yet processed".
    void setIndexerSubstitutedParamTypes(const ast::IndexExpr* ix,
                                         std::vector<TypeRef*> types) {
        indexerSubstitutedParamTypes_[ix] = std::move(types);
    }
    const std::vector<TypeRef*>* indexerSubstitutedParamTypes(
        const ast::IndexExpr& ix) const {
        auto it = indexerSubstitutedParamTypes_.find(&ix);
        return it == indexerSubstitutedParamTypes_.end()
                   ? nullptr
                   : &it->second;
    }
    // fix #5019 (§27.6, v0.307): the §27.6 / #4978 overload selector picks
    // the chosen overload's MethodSymbol — for a method reference against a
    // target function type, the formation-site selector returns a unique
    // winner. The selection is recorded here, keyed by the bare-method-access
    // expression (IdentifierExpr or MemberAccessExpr — whichever is the
    // typecheck-pass source for `exprSymbol`), so codegen's method-thunk
    // emission can read it and bind the chosen overload rather than the
    // first-declared overload bound by `lookupMember`. Pre-#5019 the
    // thunk-emission code (LlvmBackend_Exprs.cpp CG60, L6989 / L6900) read
    // `ctx_.exprSymbol(e)` and emitted a thunk that crashed at runtime
    // (SIGSEGV) when the chosen overload was not the first-declared one —
    // the bound MethodSymbol's signature did not match the call site's
    // argument types.
    //
    // Populated by `selectMethodRefOverload` on its `Unique` return, in the
    // same SemaContext pass that already publishes the chosen overload's
    // Function TypeRef to `exprType` (the `selFrom = chosen` line at
    // ExprTypecheck.cpp:5276). Read by `LlvmBackend_Exprs.cpp`'s
    // method-thunk emission site. A miss (no entry for the expression) is
    // the existing pre-#5019 behaviour — the bound MethodSymbol is used
    // — and is correct for every method reference that is NOT a
    // target-typed overload selection: a non-overloaded reference, a
    // single-overload class, an overload set whose first declaration
    // matches the target by accident. Key shape mirrors `setExprSymbol` /
    // `exprSymbol` (above), and the lifetime argument is the same
    // (`exprSymbols_` comment): the AST node outlives this context.
    void setMethodRefSelectedOverload(const ast::Expr* e, MethodSymbol* ms) {
        if (e && ms) methodRefSelectedOverloads_[e] = ms;
    }
    MethodSymbol* methodRefSelectedOverload(const ast::Expr& e) const {
        auto it = methodRefSelectedOverloads_.find(&e);
        return it == methodRefSelectedOverloads_.end() ? nullptr : it->second;
    }
    // fix #5208 (§27.6, v0.313): the formation-site record of a method
    // reference: the referenced overload's own Function TypeRef (`source`)
    // and the target function type it was checked against (`target`), set by
    // checkAssignable's fresh-reference-formation arm once the §5.1 slot
    // checks pass. Codegen's makeMethodThunk reads it to synthesize the §27.6
    // adapter ("formation bridges a conversion") for a slot whose §5.1
    // conversion changes representation. A miss means no adapter is known
    // for that expression (the pre-#5208 behaviour). Keyed like
    // `methodRefSelectedOverloads_`; carried by every re-parse path.
    struct MethodRefFormation {
        const TypeRef* source = nullptr;
        const TypeRef* target = nullptr;
    };
    void setMethodRefFormation(const ast::Expr* e, const TypeRef* source,
                               const TypeRef* target) {
        if (e && source && target) methodRefFormations_[e] = {source, target};
    }
    const MethodRefFormation* methodRefFormation(const ast::Expr& e) const {
        auto it = methodRefFormations_.find(&e);
        return it == methodRefFormations_.end() ? nullptr : &it->second;
    }
    const std::unordered_map<const ast::Expr*, MethodRefFormation>&
    allMethodRefFormations() const {
        return methodRefFormations_;
    }
    // fix #6674 (§7.4 / §22.6, v0.339): a read of a nullable VALUE-type
    // binding (`k` with `k: int?`, a record or an enum `?`) that §7.4 has
    // narrowed non-null, at a position where `checkAssignable` admitted it
    // against a NON-nullable target. §22.6: "a read of a binding §7.4 has
    // narrowed non-null is of its non-nullable type". Sema keeps the read's
    // exprType at the declared `T?` (null tests and `is` on the variable read
    // it), so the narrowing must reach codegen through this table: there the
    // read still loads the declared `{i8 hasValue; T}` carrier, and
    // `Emitter::lowerExpr` extracts the payload for every expression named
    // here. Keyed like `methodRefFormations_`; carried by every re-parse path.
    void markNarrowedValueRead(const ast::Expr* e) {
        if (e) narrowedValueReads_.insert(e);
    }
    bool isNarrowedValueRead(const ast::Expr& e) const {
        return narrowedValueReads_.count(&e) > 0;
    }
    bool hasNarrowedValueReads() const { return !narrowedValueReads_.empty(); }
    // §36.3, §36.5 (v0.371), #8193, #6710: what the local named by this returned
    // expression (its `!` peeled) holds at the `return`. `fresh`: a freshly
    // produced value, so an unmarked return has no owner for it (row 4).
    // `lends`: on some path a borrow, so an `owned` return has none to give
    // (row 1). Both, when the assignments mismatch. Recorded by ExprTC as it
    // visits the writes; the method, getter and lambda checks read it.
    struct LocalReturn {
        bool fresh = false;
        bool lends = false;
    };
    void setLocalReturn(const ast::Expr& name, LocalReturn holds) {
        localReturns_[&name] = holds;
    }
    LocalReturn localReturn(const ast::Expr& name) const {
        auto it = localReturns_.find(&name);
        return it == localReturns_.end() ? LocalReturn{} : it->second;
    }
    // fix #6721 (§9.4 / §22.7 rule 3, v0.340): a lambda formed in a record
    // constructor body whose body names `this` — explicitly or through a bare
    // instance-member read resolving to the receiver. Its capture copies the
    // receiver value at formation, a whole-value read of `this` that §22.7
    // rule 1 gates (DefiniteAssignment). Recorded by ExprTC on the OUTERMOST
    // such lambda (a nested lambda's capture is taken from the outer one's).
    void markCtorLambdaCapturesThis(const ast::LambdaExpr* l) {
        if (l) ctorLambdasCapturingThis_.insert(l);
    }
    bool ctorLambdaCapturesThis(const ast::LambdaExpr& l) const {
        return ctorLambdasCapturingThis_.count(&l) > 0;
    }
    const std::unordered_set<const ast::Expr*>& allNarrowedValueReads() const {
        return narrowedValueReads_;
    }
    // §14.1/#783: iterate all AST-type→TypeRef and expr→TypeRef entries. Used by
    // ModuleLoader to COPY a re-parsed generic method body's resolved/expr types
    // from the fresh context into the main context, so codegen's per-instantiation
    // monomorphization (which queries resolvedType/exprType on the body's nodes)
    // sees them. The TypeRef* values stay valid because the fresh context is kept
    // alive alongside the re-parsed AST (ownImportedSemaContext).
    const std::unordered_map<const ast::Type*, TypeRef*>& allResolvedTypes()
        const {
        return resolvedTypes_;
    }
    const std::unordered_map<const ast::Expr*, TypeRef*>& allExprTypes() const {
        return exprTypes_;
    }
    // fix #5019/#4978 (§27.6 v0.307): the seventh AST-keyed side table
    // (semacontext_ast_side_table_snapshot_test.cpp). CARRIED verbatim by
    // every re-parse path, mirroring `allExprTypes()` immediately above —
    // the same reasoning applies: a method reference formed inside a
    // re-parsed generic method/ctor/dtor/field-init body resolves its
    // overload in `freshCtx`, and codegen's method-thunk emission
    // (LlvmBackend_Exprs.cpp) later reads `ctx_.methodRefSelectedOverload`
    // on the SAME `ast::Expr*` node from `mainCtx` — with no entry it binds
    // the first-declared overload instead, the exact silent-wrong-code
    // shape #5019 exists to close, just relocated to a cross-module
    // generic-body reparse. `MethodSymbol*` values are stable across
    // contexts (a declaration-level symbol, not a per-instantiation Local),
    // so the copy needs no remap, matching `resolvedTypes_`/`exprTypes_`.
    const std::unordered_map<const ast::Expr*, MethodSymbol*>&
    allMethodRefSelectedOverloads() const {
        return methodRefSelectedOverloads_;
    }

    // A small primitive-type cache: looking up the same primitive shape
    // (Int, Bool, String, …) should return the same TypeRef so equality
    // comparisons are cheap. The cache is populated lazily on first
    // request.
    TypeRef* primitiveTypeRef(PrimitiveType p, bool nullable = false);

    // §A.7 Lambda expressions — per-lambda parameter symbol list. Sema
    // populates this during expression type-checking; codegen uses it to
    // bind each lambda parameter to its LLVM argument.
    void setLambdaParams(const ast::LambdaExpr* lam,
                         std::vector<Symbol*> syms) {
        lambdaParams_[lam] = std::move(syms);
    }
    // fix #5226 (§22.12 / §14.1, v0.313): the type whose member body lexically
    // encloses a lambda (sema's `currentType_` while checking it). Codegen
    // emits member bodies lazily from OTHER members, so any emitter-global
    // "current method" is stale there; this table is the lexical answer.
    void setLambdaEnclosingType(const ast::LambdaExpr* lam,
                                const TypeSymbol* ts) {
        lambdaEnclosingType_[lam] = ts;
    }
    const TypeSymbol* lambdaEnclosingType(const ast::LambdaExpr* lam) const {
        auto it = lambdaEnclosingType_.find(lam);
        return it == lambdaEnclosingType_.end() ? nullptr : it->second;
    }
    const std::vector<Symbol*>* lambdaParams(
        const ast::LambdaExpr* lam) const {
        auto it = lambdaParams_.find(lam);
        return it == lambdaParams_.end() ? nullptr : &it->second;
    }
    // fix #9811 (§27.6 / §26.5 rule 2, v0.360): a TYPE-QUALIFIED reference
    // over an INSTANCE property (`string.Length`, `DateTime.Year`, a user
    // `Box.Size`) "produces the getter; its type is `(Receiver) ->
    // PropertyType`". Sema forms it as the getter lambda the reference
    // denotes — `lambda(r: Receiver) => r.P` — and keys that synthesized
    // lambda on the reference's MemberAccessExpr; codegen lowers the lambda in
    // the reference's place. The context owns the synthesized AST.
    void setTypeQualifiedPropertyRef(const ast::Expr* ref,
                                     std::unique_ptr<ast::LambdaExpr> lam) {
        typeQualifiedPropertyRefs_[ref] = lam.get();
        typeQualifiedPropertyRefAst_.push_back(std::move(lam));
    }
    // fix #9811: owns a synthesized type node (the built-in receiver's
    // `T` spelling a type-qualified property reference's getter takes).
    ast::Type* ownSyntheticTypeNode(std::unique_ptr<ast::Type> t) {
        ast::Type* raw = t.get();
        typeQualifiedPropertyRefTypes_.push_back(std::move(t));
        return raw;
    }
    // §27.6 (#10910): owns the body of a reference to a built-in type's method
    // (`MethodSymbol::builtinAdapter`).
    void ownSyntheticLambda(std::unique_ptr<ast::LambdaExpr> lam) {
        typeQualifiedPropertyRefAst_.push_back(std::move(lam));
    }
    // The built-in method symbols by receiver head, one owner for each
    // constructed receiver type. sema/BuiltinMethodSymbols fills it.
    // They are signatures without a layout or a body, so they are in neither
    // `symbols()` nor `importedSymbols()`: codegen makes a vtable for a class
    // it finds there.
    template <typename S>
    S* makeBuiltinMethodSymbol() {
        auto owned = std::make_unique<S>();
        S* raw = owned.get();
        builtinMethodSymbols_.push_back(std::move(owned));
        return raw;
    }
    // The extension block a method of the built-in type `target` reads as one
    // of: the symbols above name their receiver type through it.
    const ast::ExtensionDecl* makeSyntheticExtension(const TypeRef* target) {
        auto ext = std::make_unique<ast::ExtensionDecl>();
        ext->targetType = std::make_unique<ast::Type>();
        setResolvedType(ext->targetType.get(), const_cast<TypeRef*>(target));
        syntheticExtensions_.push_back(std::move(ext));
        return syntheticExtensions_.back().get();
    }
    using BuiltinMethodOwners =
        std::vector<std::pair<const TypeRef*, TypeSymbol*>>;
    std::unordered_map<std::string, BuiltinMethodOwners>& builtinMethodOwners() {
        return builtinMethodOwners_;
    }
    const ast::LambdaExpr* typeQualifiedPropertyRef(const ast::Expr* ref) const {
        if (!ref) return nullptr;
        auto it = typeQualifiedPropertyRefs_.find(ref);
        return it == typeQualifiedPropertyRefs_.end() ? nullptr : it->second;
    }
    // Gate-2 fix-forward for #9811 (§2.8.2 clause 2, §27.6, v0.361): ModuleLoader's
    // body reconstruction forms the getter in a FRESH context, which OWNS the
    // synthesized lambda and is kept alive with the re-parsed AST
    // (`ownImportedAuxiliary`). The importer's context records the same
    // reference -> getter pairs without owning them, so codegen, reading the
    // importer's context, lowers the getter instead of a degraded zero.
    void carryTypeQualifiedPropertyRef(const ast::Expr* ref,
                                       const ast::LambdaExpr* lam) {
        if (ref && lam) typeQualifiedPropertyRefs_[ref] = lam;
    }
    const std::unordered_map<const ast::Expr*, const ast::LambdaExpr*>&
    allTypeQualifiedPropertyRefs() const {
        return typeQualifiedPropertyRefs_;
    }
    // fix #2839 (§14.1/#783, §14/#662c, v0.240): iterate all lambda→param-list
    // entries. Used by ModuleLoader to COPY a re-parsed imported generic body's
    // lambda parameter lists from the fresh context into the main one — the
    // fourth AST-keyed side table the body-reconstruction remap loops must
    // carry, alongside allExprSymbols/allResolvedTypes/allExprTypes. Without it
    // `lambdaParams(&lam)` is null in the importer, codegen's lowerLambda
    // declares the closure with NO user parameters, and the lambda's value is
    // lost. The keys are the re-parsed ast::LambdaExpr nodes (kept alive by
    // ownImportedAst) and the values point into the fresh context's symbol
    // arena (kept alive by ownImportedAuxiliary).
    const std::unordered_map<const ast::LambdaExpr*, std::vector<Symbol*>>&
    allLambdaParams() const {
        return lambdaParams_;
    }

    // fix #2857 (§19.3/#1853 / §2.8.2 clause 2, v0.240): patternSymbols_ is the
    // FIFTH AST-keyed side table the body-reconstruction remap loops must carry
    // — the last one nothing copied. Without it `patternSymbol(p)` is null in
    // the importer and codegen's `constValueForPatternName` cannot fold the
    // local const's compile-time value, so a `case` arm whose pattern is a
    // bare-name local `const` is rejected outright. Unlike its two silent
    // siblings (#2818, #2839) this one fails LOUDLY — but it is still the same
    // §2.8.2 clause 2 divergence: a body that compiles as ONE module fails to
    // compile through the artifact boundary.
    //
    // Keys are the re-parsed ast::Pattern nodes (kept alive by ownImportedAst);
    // values point into the fresh context's symbol arena (kept alive by
    // ownImportedAuxiliary). Copied verbatim for the same reason as #2818's
    // LocalSymbols: the symbol is declared INSIDE the re-parsed body and has no
    // importer-side twin to remap to.
    const std::unordered_map<const ast::Pattern*, Symbol*>&
    allPatternSymbols() const {
        return patternSymbols_;
    }

    // --- Cross-module imports (§2.2 / §2.5, issue #328 increment 3) ---------
    //
    // A dependency's `.bezel.meta` is loaded (ModuleLoader) into THIS context,
    // reconstructing its exported public interface as TypeSymbol*/MemberSymbol*
    // and resolved TypeRef*. Those imported symbols are owned here in a list
    // SEPARATE from `symbols_`, so codegen — which iterates `symbols()` to
    // declare and EMIT bodies for the local module's declarations — never
    // tries to emit a body for an imported (externally-defined) symbol. Codegen
    // declares imported callables as `external` on demand (see importedTypes()).
    //
    // The registry is keyed by §2.1 dotted module name so a file's `import X;`
    // (§2.2) can expose exactly the named module's exported types. An imported
    // TypeSymbol carries its normal `kind`/members so name resolution and
    // type-checking treat it like any other type; the `imported_` set records
    // that it is externally defined.

    // Allocate-and-own an imported symbol (kept out of `symbols_`).
    template <typename S, typename... Args>
    S* makeImportedSymbol(Args&&... args) {
        auto owned = std::make_unique<S>(std::forward<Args>(args)...);
        S* raw = owned.get();
        importedSymbols_.push_back(std::move(owned));
        imported_.insert(raw);
        return raw;
    }

    // Allocate-and-own a TypeRef used by an imported signature (kept out of the
    // local `typeRefs_` lifetime concerns; same owner semantics as makeTypeRef).
    template <typename... Args>
    TypeRef* makeImportedTypeRef(Args&&... args) {
        auto owned = std::make_unique<TypeRef>(std::forward<Args>(args)...);
        TypeRef* raw = owned.get();
        importedTypeRefs_.push_back(std::move(owned));
        return raw;
    }

    // fix #2516 (§9.2/§9.3/§2.8.3 rule 4): allocate a synthetic ast::Param
    // for an imported positional FieldSymbol — mirrors the LOCAL path's
    // `posParam = &pf` at SymbolCollection.cpp:309, but the importer has no
    // AST to borrow from so we synthesize one. Kept alive by `importedParams_`.
    ast::Param* makeImportedParam() {
        auto owned = std::make_unique<ast::Param>();
        ast::Param* raw = owned.get();
        importedParams_.push_back(std::move(owned));
        return raw;
    }

    // fix #3144 (§35.1 / §35.3 / §35.4, family F9 of umbrella #3152): allocate
    // a synthetic ast::ChoiceCase for an imported ChoiceCaseSymbol — the exact
    // shape of #2516's `makeImportedParam` above, for the exact same reason.
    // `ChoiceCaseSymbol::caseDecl` is where BOTH sides keep a case's payload
    // list (91 reads across sema, ownership and codegen), so reconstructing the
    // node the imported symbol points at is what makes the imported and local
    // answers come from ONE predicate rather than two that must be kept in
    // step. The case's own payload `ast::Param`s (and their `ast::Type` nodes)
    // live inside it by value; the resolved type of each payload node is
    // published through `setResolvedType`, so `ctx.resolvedType(*pf.type)` —
    // what every payload consumer already calls — answers for an imported case
    // exactly as it does for a local one. Kept alive by `importedChoiceCases_`,
    // which outlives every symbol that references it.
    ast::ChoiceCase* makeImportedChoiceCase() {
        auto owned = std::make_unique<ast::ChoiceCase>();
        ast::ChoiceCase* raw = owned.get();
        importedChoiceCases_.push_back(std::move(owned));
        return raw;
    }

    // Register an imported TypeSymbol under its module's §2.1 dotted name.
    // One module may export many types. Called for both top-level types (in
    // `ModuleLoader::loadMetadataPass1`) and §11.6 NESTED types (in
    // `ModuleLoader::reconstructTypeSymbol`, where the full type is built
    // and published under its qualified name).
    //
    // fix #3581 (§11.6 / §2.8.3 rule 3 / §2.8.2, v0.286): the match key
    // matters. Pre-#3581 only TOP-LEVEL types were registered, and the
    // cross-module lookup matched on the SIMPLE name — so an `Outer.Box`
    // reference in a DEPENDENCY's signature (Mid importing Base, Mid's
    // `Make` returning `owned Outer.Box`) could not bind through this
    // table: `registerImportedType` had never seen Base.Outer.Box and
    // `lookupImportedTypeByName("Outer.Box")` walked a vector that held
    // only Outer, with `Outer.name == "Outer"` mismatching the qualified
    // `Outer.Box`. The TypeRef's `declaration` stayed null and codegen took
    // the i32 default (#495's silent truncation), so the consumer's binary
    // was built but every `Outer.Box`-typed parameter was passed as a
    // 32-bit argument. Now: the writer (top-level pass 1; nested pass 2)
    // and the reader (`lookupImportedTypeByName`, also #3581) both key on
    // `qualifiedTypeName()`, the one authority on the surface form, so a
    // nested-type lookup succeeds iff the corresponding nested type has
    // been registered.
    //
    // The upgrade-by-qualified-name branch below is defensive: the current
    // call sites (pass 1 for top-level, `reconstructTypeSymbol` for
    // nested) only write each qualified name once, so a slot to upgrade
    // never appears in practice. It exists to keep the table free of
    // duplicate qualified entries if a future caller ever does write twice
    // (a second copy would either shadow the first, wasting the lookup,
    // or pin a stale symbol in place).
    //
    // fix #10463 (§2.8.3 rule 3 / §2.2, v0.361): the key is the type's
    // IDENTITY KEY — its qualified type name WITH its generic arity — not
    // the bare qualified name. §2.8.3 rule 3 identifies a type by "its
    // declaring module name, its qualified type name ..., and its generic
    // arity", so a module's non-generic `Box` and its generic `Box<T>` are
    // TWO types: the bare-name key made the second REPLACE the first, and
    // the non-generic twin was then unreachable from every importer (the
    // module's export list held one of the two). With the identity key both
    // twins are published, and §2.2's arity selection among a module's
    // exports (#10446's `selectExportedTypeByArity`) can finally reach the
    // one a reference fixes.
    //
    // The key is `TypeSymbol::arityEnclosingPath()`, which reads the arity
    // from `genericArity` — the field the importer fills in PASS 1, before
    // the parameter SYMBOLS exist (the arity is in the METADATA from the
    // first moment).
    void registerImportedType(const std::string& moduleName, TypeSymbol* t) {
        auto& vec = importedByModule_[moduleName];
        const std::string key = t->arityEnclosingPath();
        for (TypeSymbol*& slot : vec) {
            if (slot && slot->arityEnclosingPath() == key) {
                slot = t;
                return;
            }
        }
        vec.push_back(t);
    }

    // §26 / §2.5 (#735): register an imported `public extension T` block under
    // its defining module's §2.1 dotted name. Kept in its own registry (NOT in
    // ModuleSymbol::children) for two reasons: the importing file's own module
    // symbol must keep holding only ITS OWN declarations (the §23.2 / §26.3
    // per-block checks in TypeResolution walk `children` and must not re-check
    // a dependency's already-checked block), and §26.5 step 2 visibility is
    // `import`-gated exactly like an imported type's.
    void registerImportedExtension(const std::string& moduleName,
                                   ExtensionSymbol* e) {
        importedExtensionsByModule_[moduleName].push_back(e);
    }

    // The imported extension blocks of a loaded module, or null if the module
    // was never loaded (§26.5 step 2 — consulted only for `import`ed modules).
    const std::vector<ExtensionSymbol*>* importedExtensionsOf(
        const std::string& moduleName) const {
        auto it = importedExtensionsByModule_.find(moduleName);
        return it == importedExtensionsByModule_.end() ? nullptr : &it->second;
    }

    // fix #2335 (§2.8.3 rule 3 / §26, v0.315): reverse lookup from an
    // ExtensionDecl to its ExtensionSymbol, so `Emitter::functionName` can
    // reach the moduleName field of an extension method's owning extension.
    ExtensionSymbol* extensionSymbolOf(const ast::ExtensionDecl* ext) const {
        auto it = importedExtensionsByDecl_.find(ext);
        return it != importedExtensionsByDecl_.end() ? it->second : nullptr;
    }
    // fix #2335: register the ExtensionDecl→ExtensionSymbol reverse mapping.
    // Called from both local symbol collection and the module loader for imported
    // extensions, so `extensionSymbolOf` works for all extension methods.
    void registerExtensionForDecl(const ast::ExtensionDecl* ext,
                                  ExtensionSymbol* sym) {
        importedExtensionsByDecl_[ext] = sym;
    }

    // §14 / #662c: take ownership of a re-parsed SourceFile that holds
    // ctor/dtor AST nodes for imported generic classes.  The SourceFile's
    // lifetime is tied to this SemaContext so that symbol decl pointers
    // remain valid through codegen.
    void ownImportedAst(std::unique_ptr<ast::SourceFile> sf) {
        importedCtorAst_.push_back(std::move(sf));
    }

    // §14 / #662c: keep the synthetic source string alive so that all
    // std::string_view fields in the re-parsed AST (IdentifierExpr::name,
    // AssignmentStmt::op, etc.) remain valid for the lifetime of this context.
    void ownImportedSource(std::string src) {
        importedSources_.push_back(std::move(src));
    }

    // §14.1 / #783: keep an arbitrary heap object (the fresh SemaContext +
    // DiagnosticEngine used to re-parse and type-resolve an imported generic
    // method body) alive for the lifetime of this context. The body's
    // resolved/expr TypeRefs (copied into resolvedTypes_/exprTypes_ via
    // setResolvedType/setExprType) point into the fresh context's TypeRef arena,
    // so the fresh context must outlive codegen. Type-erased via shared_ptr<void>
    // so SemaContext need not be a complete type at the member declaration.
    void ownImportedAuxiliary(std::shared_ptr<void> obj) {
        importedAuxiliary_.push_back(std::move(obj));
    }

    // The exported types of a loaded module, or null if the module was never
    // loaded. Used by name resolution to expose `import X;` targets.
    const std::vector<TypeSymbol*>* importedTypesOf(
        const std::string& moduleName) const {
        auto it = importedByModule_.find(moduleName);
        return it == importedByModule_.end() ? nullptr : &it->second;
    }

    // §2.5 / §12 / §11.3 (issue #1223, fix #3581): resolve a type name across
    // ALL already-loaded modules. Used by the module loader when a MetaType::Named
    // refers to a type from a different module (e.g. a base class exported by
    // module A, referenced in module B's `Extended: Base` metadata). The local
    // `localTypes` map only covers the current module being loaded; cross-module
    // base references must fall back to this search.
    //
    // fix #3581 (§11.6 / §2.8.3 rule 3, v0.286): the MATCH KEY IS THE QUALIFIED
    // TYPE NAME, not the simple name. §2.8.3 rule 3 identifies a type by "its
    // declaring module name, its qualified type name (including any enclosing-
    // type path, §11.6), and its generic arity"; pre-#3581 the matching was on
    // `t->name` (the simple identifier) and `registerImportedType` was called
    // for top-level types only — so an `Outer.Box` reference could never bind
    // through this path because no entry carried `Outer.Box` AND no entry's
    // simple name was `Outer.Box`. The TypeRef's `declaration` stayed null and
    // codegen took the i32 default (#495's silent truncation). Matching on
    // `qualifiedTypeName()` (the same authority #3529 introduced for the
    // emitted symbol namespace and #3540 for the same-module type resolution)
    // makes the key byte-identical to what the loader's `localTypes` already
    // uses, so the writer and reader cannot drift.
    //
    // Keying on the simple name would not be an option: #3529 is the record of
    // `Outer1.Box` and `Outer2.Box` being two unrelated types under rule 3,
    // and with differing layouts a mismatch is unsound, not merely wrong — one
    // type's `bz.string*` would be read as the other's `int`.
    //
    // For §11.6 nested types specifically, this is the path that turns a
    // pre-#3581 silently-truncating reference into a 64-bit-pointer-passing
    // reference: the cross-module dep's `reconstructTypeSymbol` runs in
    // dependency order BEFORE the consumer's pass 2, and by that point it
    // has published the FULL nested type into `importedByModule_` (under
    // its qualified name, also #3581 in `reconstructTypeSymbol`) so the
    // consumer's `lookupNamed("Outer.Box")` finds a populated symbol rather
    // than a shell or null. (Same-module siblings in the #3540 sense — a
    // `Outer.A.Combine(b: Outer.B)` where `B` is declared LATER in `Outer`
    // — go through the `pendingNamed` + `resolvePendingNamed` path, NOT
    // this one, because pass 1 does not pre-register nested shells in
    // `importedByModule_`: pre-registering would satisfy `lookupNamed` too
    // early for the same-module sibling case and leave the ref pointing at
    // an incomplete shell that subsequent `reconstructTypeSymbol` calls
    // can no longer upgrade through the ref pointer. The pass-2-side
    // registration publishers into a table that always holds the populated
    // symbol — pass 1's `loadMetadataPass1` only writes `md.types`, never
    // nested shells.)
    //
    // Returns the first match; in a well-formed program each qualified name is
    // unique across the import closure (the spec forbids ambiguous top-level
    // names within a module and inter-module top-level conflicts are a
    // separate error, and a nested name's enclosing-type path scopes it under
    // a unique enclosing top-level), so first-match is correct. A top-level
    // type's `qualifiedTypeName()` is its simple name (its `enclosingTypePath`
    // is empty), so the byte shape of every pre-#3581 lookup is unchanged for
    // every top-level and builtin reference — only the NEWLY-reachable nested
    // population is affected.
    //
    // fix #10463 (§2.8.3 rule 3 / §2.2, v0.361): the match is on the type's
    // IDENTITY KEY — the qualified type name WITH the generic arity the
    // reference fixes — so a reference to a module's non-generic `Box` and a
    // reference to another module's generic `Box<T>` reach their OWN types.
    // The bare-name match bound BOTH to the same symbol (whichever module the
    // walk reached first), which made the consumer's own view of the
    // dependency's signature disagree with the source-level resolution of the
    // same name. `arity` is the arity the reference fixes — §2.2: "a
    // reference resolves to the first, in that rule's order, whose arity its
    // type-argument list fixes" — so a reference with no type arguments fixes
    // arity 0, and a caller with no arity to state (a bare name) uses the
    // default.
    TypeSymbol* lookupImportedTypeByName(std::string_view name,
                                         std::size_t arity = 0) const {
        const std::string key = TypeSymbol::arityKeyFor(name, arity);
        for (const auto& [modName, types] : importedByModule_) {
            for (TypeSymbol* t : types) {
                if (t && t->arityEnclosingPath() == key) return t;
            }
        }
        return nullptr;
    }

    // Every imported symbol (across all loaded modules), in load order. Codegen
    // walks this to emit external declarations for imported callables.
    std::vector<Symbol*> importedSymbols() const {
        std::vector<Symbol*> out;
        out.reserve(importedSymbols_.size());
        for (const auto& s : importedSymbols_) out.push_back(s.get());
        return out;
    }

    // §2.8.2: withhold every imported symbol made from position `first` on from
    // `importedSymbols()`. A non-exported type that an interface carries is known
    // through the references to it, never by its name.
    std::size_t importedSymbolCount() const { return importedSymbols_.size(); }
    void withholdImportedSymbolsFrom(std::size_t first) {
        const auto from =
            importedSymbols_.begin() + static_cast<std::ptrdiff_t>(first);
        std::move(from, importedSymbols_.end(),
                  std::back_inserter(withheldSymbols_));
        importedSymbols_.erase(from, importedSymbols_.end());
    }

    std::vector<Symbol*> withheldImportedSymbols() const {
        std::vector<Symbol*> out;
        out.reserve(withheldSymbols_.size());
        for (const auto& s : withheldSymbols_) out.push_back(s.get());
        return out;
    }

    // True once at least one dependency module has been loaded — lets the local
    // (non-import) path stay byte-for-byte unchanged when there are no imports.
    bool hasImports() const { return !importedByModule_.empty(); }

    // fix #3358 (§2.8.3 rule 4, §8.6, v0.240): the per-module registry of
    // imported TypeSymbols, exposed to codegen so the consumer-side block in
    // `declareVtables` can iterate module names (the cross-module span box
    // vtable fix needs the dependency's `bvt$spanbox$<module>.<head>`
    // declared in its own `bz$vtable$table` regardless of whether the
    // consumer's source mentions Span — which `importedSymbols()` does NOT
    // surface when the consumer only sees the dependency as a typed result
    // reaching through `Object`/`IReadOnlySpan`). Read-only view; the map
    // itself stays private (writes go through `registerImportedType`).
    const std::unordered_map<std::string, std::vector<TypeSymbol*>>&
    importedByModule() const { return importedByModule_; }

    // §26.5 step 2 (#2573): true once at least one imported `public extension`
    // block has been registered. An extension-only dependency (one whose public
    // surface carries extension blocks but no exported types) never populates
    // importedByModule_, so hasImports() alone must not gate extension
    // visibility — the typecheck pass consults this to enter its
    // extension-population loop even when no types were imported.
    bool hasImportedExtensions() const {
        return !importedExtensionsByModule_.empty();
    }

    // fix #5009 (§14.1 / §14.2 / §2.8.3 rule 4, v0.307): an imported generic
    // method whose body ModuleLoader attached on the constraint route (a
    // method-level `new()` bound or a bound the exporting module declares).
    // Codegen turns any INTERNAL lowering degrade inside such a body into the
    // #1943 reject rather than a silent zero; see emitInlineGenericMethod.
    void markConstraintRouteBody(const Symbol* ms) {
        constraintRouteBodies_.insert(ms);
    }
    bool isConstraintRouteBody(const Symbol* ms) const {
        return constraintRouteBodies_.count(ms) != 0;
    }

    // fix #11040 (§2.8.3 rule 4, v0.366): what the one body that the defining
    // module compiled for a member of a generic class uses of the instantiation
    // (common/ErasedBodyUse.hpp). The code generator records it for a member of
    // this module, and the metadata carries it; ModuleLoader records it for an
    // imported member. Null when it is unknown: the member has no compiled body,
    // or the artifact was written before the fact existed.
    void setErasedBodyUse(const Symbol* member, common::ErasedBodyUse use) {
        erasedBodyUse_[member] = std::move(use);
    }
    const common::ErasedBodyUse* erasedBodyUse(const Symbol* member) const {
        auto it = erasedBodyUse_.find(member);
        return it == erasedBodyUse_.end() ? nullptr : &it->second;
    }

    // fix #6947 (§17.11 / §2.8.2 clause 1, v0.340): the type parameters whose
    // UNCONSTRAINED `default(T)` the body of a method takes. The ExprTC pass
    // that checks a method body records them per owner decl (owner = the
    // ast::MethodDecl); ModuleLoader copies the set of a re-parsed imported
    // body onto the imported MethodSymbol so the importing pass can discharge
    // the same per-instantiation obligation a same-module call does.
    void noteUnconstrainedDefaultParam(const void* ownerDecl,
                                       std::string param) {
        auto& v = unconstrainedDefaultParamsByOwner_[ownerDecl];
        for (const auto& e : v)
            if (e == param) return;
        v.push_back(std::move(param));
    }
    const std::vector<std::string>*
    unconstrainedDefaultParamsOfOwner(const void* ownerDecl) const {
        auto it = unconstrainedDefaultParamsByOwner_.find(ownerDecl);
        return it == unconstrainedDefaultParamsByOwner_.end() ? nullptr
                                                              : &it->second;
    }
    // fix #10004 (stdlib §4.19 / spec §3.6 rule 2, v0.363): the element
    // types a generic METHOD writes `FrozenArray<…>` over that are not decided
    // at the declaration — its own parameter (`T`), or a type that contains it
    // (`Box<T>`, `[2]T`, #9982).
    //
    // §3.6 rule 2 (v0.363): "a use of a generic method's own parameter ... is
    // checked at each instantiation of the method, a call at explicit or
    // inferred type arguments or a method-reference formation at its type
    // arguments (§27.6) among them." So the obligation belongs to the
    // METHOD's instantiations, not to its declaration — and the two halves
    // live in two passes: the Resolver sees the declaration (the
    // `FrozenArray<T>` spelling over the method's own parameter) while only
    // the ExprTC pass sees the call sites and their type arguments. The
    // Resolver PUBLISHES the obligation here (keyed on the declaring
    // ast::MethodDecl, the key the ExprTC pass's generic-method
    // instantiation sites use) and the ExprTC pass discharges it at each
    // instantiation site.
    //
    // Same shape as `noteUnconstrainedDefaultParam` above (the §17.11
    // `default(T)` obligation, which the same two passes split the same
    // way).
    // fix #10892/#10893/#10894 (stdlib §4.19 / spec §3.6 rule 2, v0.376):
    // ONE published §4.19 obligation, for a generic TYPE's own parameter and
    // for a generic METHOD's own parameter alike.
    //
    // The obligation is "the element type must be a sendable value type or
    // `string` at every instantiation that binds the parameter it names"
    // (stdlib §4.19), read at each instantiation (spec §3.6 rule 2). The
    // Resolver sees the DECLARATION and publishes the obligation here; the
    // ExprTC pass sees the INSTANTIATION SITES and discharges it — the same
    // two-pass split the §17.11 `default(T)` obligation uses.
    struct FrozenArrayElementUse {
        const TypeRef* element = nullptr;
        // TRUE when the owner is a TYPE: a use of a generic type's parameter,
        // in any member body, is a requirement of the CONSTRUCTED type
        // (§3.6 rule 2), checked at every site that names it. FALSE when the
        // owner is a METHOD: a use of a generic method's own parameter is
        // checked at each instantiation of the method — and a generic
        // extension block's parameters count, for this rule, as parameters of
        // each of its members (§26.4), so an extension member's obligation
        // names the BLOCK's parameter.
        bool ownerIsType = false;
        // The parameters in scope where the element was written, each with
        // the owner that binds it: the chain's remaining links (§3.6 rule 2's
        // "through any chain of such declarations"). The chain walk uses it
        // to name the owner of a parameter the substituted element still
        // names when the instantiation site's own scope does not bind it.
        std::vector<FrozenArrayScopeParam> scope;
    };
    void noteFrozenArrayElement(const void* ownerDecl, const TypeRef* element,
                                bool ownerIsType,
                                std::vector<FrozenArrayScopeParam> scope) {
        frozenArrayElementsByOwner_[ownerDecl].push_back(
            {element, ownerIsType, std::move(scope)});
    }
    // Every published obligation, by owner.
    const std::unordered_map<const void*, std::vector<FrozenArrayElementUse>>&
    frozenArrayElementsByOwner() const {
        return frozenArrayElementsByOwner_;
    }
    void setImportedUnconstrainedDefaultParams(const Symbol* ms,
                                               std::vector<std::string> names) {
        importedUnconstrainedDefaultParams_[ms] = std::move(names);
    }
    const std::vector<std::string>*
    importedUnconstrainedDefaultParams(const Symbol* ms) const {
        auto it = importedUnconstrainedDefaultParams_.find(ms);
        return it == importedUnconstrainedDefaultParams_.end() ? nullptr
                                                               : &it->second;
    }

    // Is `s` an imported (externally-defined) symbol? Codegen consults this to
    // emit an external declaration rather than a definition.
    bool isImported(const Symbol* s) const {
        return imported_.count(const_cast<Symbol*>(s)) != 0;
    }
    // fix #3748 (§22.8 / §2.8.2, v0.286): a sibling TypeSymbol registered
    // via `registerImportedType` for the load-time field-init reconstruction
    // is the SAME imported symbol already in mainCtx — but freshCtx's
    // `isImported` predicate (a private set) does not know that without
    // this entry, so the `else if (!md && ctx_.isImported(ms))` arm of
    // sema's CallExpr typecheck (ExprTypecheck_Calls.cpp ~3477) does not
    // fire on the reconstructed H.Str() call, leaving its exprType null,
    // and the §4.6 "+" requires both operands to be string" check rejects
    // the whole binary at construction time. Idempotent — re-inserting
    // an already-present symbol is a no-op.
    void markImported(const Symbol* s) {
        if (s) imported_.insert(const_cast<Symbol*>(s));
    }

    // Intern a string so a Symbol's string_view `name` (which does not own its
    // bytes) can point at storage that lives for the whole compilation. Used by
    // the loader, whose source ModuleMetadata is a transient by-value blob.
    std::string_view internString(const std::string& s) {
        internedStrings_.push_back(std::make_unique<std::string>(s));
        return *internedStrings_.back();
    }

    // An imported method/field's resolved type cannot ride the ast::Type-keyed
    // `resolvedTypes_` side table (an imported symbol has no ast::Type node), so
    // the loader records it keyed by the symbol. Codegen / overload resolution
    // read it via the accessors. (`returnOwned` mirrors §28 `owned T` returns.)
    void setImportedReturnType(const Symbol* m, TypeRef* t, bool returnOwned) {
        importedReturnTypes_[m] = t;
        if (returnOwned) importedReturnOwned_.insert(m);
    }
    TypeRef* importedReturnType(const Symbol* m) const {
        auto it = importedReturnTypes_.find(m);
        return it == importedReturnTypes_.end() ? nullptr : it->second;
    }
    bool importedReturnOwned(const Symbol* m) const {
        return importedReturnOwned_.count(m) != 0;
    }
    void setImportedMemberType(const Symbol* m, TypeRef* t) {
        importedMemberTypes_[m] = t;
    }
    TypeRef* importedMemberType(const Symbol* m) const {
        auto it = importedMemberTypes_.find(m);
        return it == importedMemberTypes_.end() ? nullptr : it->second;
    }
    // fix #2391 (§14.2/§2.8.2, v0.236): per-generic-parameter constraint
    // payload for an IMPORTED generic base method, populated by ModuleLoader
    // from MetaMember::genericParams. Positionally aligned with the method's
    // `MethodSymbol::genericParams`. Absent (nullptr) for any non-generic
    // import or a method imported from a pre-#1579 blob — in either case the
    // §14.2 override-restatement check has nothing to compare against and
    // (preserving the long-standing accept behavior for unrecognized shapes)
    // skips the imported-base path; the same-module path is unaffected.
    void setImportedGenericConstraints(const Symbol* m,
                                       std::vector<ImportedGenericConstraint> v) {
        importedGenericConstraints_[m] = std::move(v);
    }
    const std::vector<ImportedGenericConstraint>* importedGenericConstraints(
        const Symbol* m) const {
        auto it = importedGenericConstraints_.find(m);
        return it == importedGenericConstraints_.end() ? nullptr : &it->second;
    }

    // fix #8184 (spec §14.2 *Constraints on overrides and interface
    // implementations*, v0.355): the §11.2 instance-conformance WITNESS the
    // Resolver's `checkAbstractImplementations` chose for each interface
    // obligation `im` of the local type `t` (the method whose full signature
    // matches `im` under the obligation's substitution). Several witnesses may
    // be recorded for one (t, im): a generic interface listed at two
    // instantiations has one obligation per instantiation. Read by
    // `ExprTC::currentMethodTypeParamMayInherit`, which asks whether a method
    // IMPLEMENTS `im` (and so inherits its `where` set) rather than merely
    // shares its name and arity. `nullptr` means no witness was recorded for
    // (t, im) — the conformance check did not run or did not reach it — and
    // the reader keeps its shape-based answer.
    void recordInterfaceWitness(const Symbol* t, const Symbol* im,
                                const Symbol* impl) {
        interfaceWitnesses_[{t, im}].push_back(impl);
    }
    const std::vector<const Symbol*>* interfaceWitnesses(
        const Symbol* t, const Symbol* im) const {
        auto it = interfaceWitnesses_.find({t, im});
        return it == interfaceWitnesses_.end() ? nullptr : &it->second;
    }

    // fix #2400 (§23/§2.8.2/§2.8.3 rule 4): whether an imported Property (or
    // Indexer) member declares a setter — MetaMember::hasSetter (see its field
    // comment in ModuleMetadata.hpp for why this cannot be recovered from
    // `modifiers` alone, unlike a field's "readonly"). Absent (never set) for
    // any non-property import, and for a property imported from a pre-#2400
    // blob (no 11th MEMBER_BLOCK scalar) — both correctly default to `false`
    // ("no cross-module setter"), the safe direction.
    void setImportedPropertyHasSetter(const Symbol* m, bool hasSetter) {
        importedPropertyHasSetter_[m] = hasSetter;
    }
    bool importedPropertyHasSetter(const Symbol* m) const {
        auto it = importedPropertyHasSetter_.find(m);
        return it != importedPropertyHasSetter_.end() && it->second;
    }

    // fix #2415 (§13.6/§23.3/§2.8.2 clause 1/§2.8.3 rule 4): an imported
    // Property (or Indexer) member's setter's EFFECTIVE visibility —
    // MetaMember::setterVisibility (see its field comment in
    // ModuleMetadata.hpp). `hasSetter` above only recovers whether a setter
    // EXISTS; this recovers WHO may call it — without it, a `private set` /
    // `protected set` / `internal set` on an imported property was
    // unenforceable at the cross-module `:=` assignment site (the identical
    // same-module shape was, correctly, already rejected). Absent (never
    // set, e.g. any non-property import) defaults to `ast::Visibility::
    // Private` — the reject-conservative direction, so an unrecognized
    // shape is refused rather than silently permitted (§2.8.2 clause 1).
    void setImportedPropertySetterVisibility(const Symbol* m,
                                             ast::Visibility v) {
        importedPropertySetterVisibility_[m] = v;
    }
    ast::Visibility importedPropertySetterVisibility(const Symbol* m) const {
        auto it = importedPropertySetterVisibility_.find(m);
        return it != importedPropertySetterVisibility_.end()
            ? it->second
            : ast::Visibility::Private;
    }

    // The visibility of an imported property's or indexer's getter (§13.6), which an
    // override of the member is compared with (§12.1, v0.376). `None` when the
    // metadata has none.
    void setImportedPropertyGetterVisibility(const Symbol* m,
                                             ast::Visibility v) {
        importedPropertyGetterVisibility_[m] = v;
    }
    ast::Visibility importedPropertyGetterVisibility(const Symbol* m) const {
        auto it = importedPropertyGetterVisibility_.find(m);
        return it != importedPropertyGetterVisibility_.end()
            ? it->second
            : ast::Visibility::None;
    }

    // fix #2478 (§9.2/§22.8): whether an imported Property member is declared
    // in AUTO form (a real instance-storage member, §9.2) — MetaMember::
    // isAutoProperty (see its field comment in ModuleMetadata.hpp for the
    // full rationale and the confirmed live memory-safety hazard this
    // closes). `sema::hasAstAutoPropertyDecl` is decl-dependent and always
    // returns `false` for an imported PropertySymbol (no ast::PropertyDecl
    // crosses the module boundary); THIS side table is the wire-carried
    // fallback that the one storage predicate
    // `sema::isAutoPropertyStorageSymbol` (sema/Symbol.hpp — called by
    // `collectInstanceStorage`/`collectRecordStorage` and by sema alike)
    // consults for a decl-null Property. Absent
    // (never set — any non-property import, or a property imported from a
    // pre-#2478 blob with no 13th MEMBER_BLOCK scalar) defaults to `false`
    // — the SAME "not storage" behavior already exhibited today, not a new
    // regression for a stale dependency.
    void setImportedPropertyIsAutoStorage(const Symbol* m, bool isAuto) {
        importedPropertyIsAutoStorage_[m] = isAuto;
    }
    bool importedPropertyIsAutoStorage(const Symbol* m) const {
        auto it = importedPropertyIsAutoStorage_.find(m);
        return it != importedPropertyIsAutoStorage_.end() && it->second;
    }

    // fix #2461 (§22.3/§23): whether an imported Property (or Indexer) member
    // declares a getter — MetaMember::hasGetter (the getter-presence twin of
    // #2400's hasSetter above). §22.3: "for `ref`, the getter is called once
    // to produce the callee's slot value (for `out` no getter call occurs)",
    // so a write-only property (setter but no getter) is a legal `out` target
    // but NOT a legal `ref` target. checkRefOutPropertyOperand consults this
    // to reject a write-only imported property used as `ref` with a clean
    // §22.3/§23 diagnostic; without it, the operand fell through sema to a
    // raw linker error (undefined `...$propget`). Absent (never set — any
    // non-property import, or a property imported from a pre-#2461 blob with
    // no 14th MEMBER_BLOCK scalar) defaults to `true` — NOT `false` like
    // hasSetter: a false default would false-reject a legitimate `ref` to a
    // read-write property from a stale dependency, while `true` preserves the
    // pre-#2461 behavior for a stale dependency (see the hasGetter field
    // comment in ModuleMetadata.hpp for the full rationale).
    void setImportedPropertyHasGetter(const Symbol* m, bool hasGetter) {
        importedPropertyHasGetter_[m] = hasGetter;
    }
    bool importedPropertyHasGetter(const Symbol* m) const {
        auto it = importedPropertyHasGetter_.find(m);
        return it == importedPropertyHasGetter_.end() || it->second;
    }

    // fix #2421 (§24/§2.8.2): an imported Event member's static/async
    // classification — MetaMember::isEventStatic/isEventAsync (see their
    // field comments in ModuleMetadata.hpp). ast::EventDecl is the SOLE
    // carrier in the local path (SymbolCollection.cpp never copies these onto
    // EventSymbol::modifiers), and an imported EventSymbol has no decl at all
    // (ModuleLoader reconstructs it without one). The codegen event-dispatch
    // path's `eventIsStatic`/`eventIsAsync` helpers (LlvmBackend_impl.hpp)
    // consult THIS side table as the decl-null fallback for an imported event,
    // so collectInstanceStorage/emitOwnFieldInit/ctor-cleanup (isStatic) and
    // the ifaceEventIndex_ mirror + itab$C$I build (isAsync) classify an
    // imported event IDENTICALLY to the exporter's real layout — the only way
    // to avoid an itable/struct-layout mismatch. Absent (never set — any
    // non-event import, or an event imported from a pre-#2421 blob with no
    // 15th/16th MEMBER_BLOCK scalar) defaults to `false` for both — the
    // classification a plain instance sync event carries (the common case),
    // so a stale not-yet-recompiled dependency keeps its already-broken pre-
    // fix behavior rather than guessing and risking the mismatch.
    void setImportedEventIsStatic(const Symbol* m, bool isStatic) {
        importedEventIsStatic_[m] = isStatic;
    }
    bool importedEventIsStatic(const Symbol* m) const {
        auto it = importedEventIsStatic_.find(m);
        return it != importedEventIsStatic_.end() && it->second;
    }
    void setImportedEventIsAsync(const Symbol* m, bool isAsync) {
        importedEventIsAsync_[m] = isAsync;
    }
    bool importedEventIsAsync(const Symbol* m) const {
        auto it = importedEventIsAsync_.find(m);
        return it != importedEventIsAsync_.end() && it->second;
    }

    // §22.12 (issue #328 FINDING [3] BUG A): an imported class-level `const` has
    // no storage symbol in the library — a const initializer is a compile-time
    // constant expression, so the library emits no global. The loader records
    // the const's textual value here, keyed by the imported ConstMemberSymbol;
    // codegen folds it at the cross-module read site. Absent → no folded value.
    void setImportedConstValue(const Symbol* m, std::string_view text) {
        importedConstValues_[m] = std::string(text);
    }
    const std::string* importedConstValue(const Symbol* m) const {
        auto it = importedConstValues_.find(m);
        return it == importedConstValues_.end() ? nullptr : &it->second;
    }

    // fix #2860 (§2.8.2 "No restrictions beyond visibility" / §22.8 step 2,
    // v0.240): the source text of an IMPORTED GENERIC class's INSTANCE field
    // initializer (MetaMember::fieldInitText, recorded by ModuleLoader). A
    // generic class exports no `bz$<Type>$init`, so the consumer monomorphizes
    // construction and replays each initializer itself — but it can only replay
    // one that crossed the boundary as a foldable constant (importedConstValue
    // above). This table says "this field HAS an initializer", so a construction
    // site whose replay produced no store can name the shape in a diagnostic
    // (§2.8.2) instead of silently observing the §7.9 default. Absent → the
    // field genuinely has no initializer and its §7.9 default is correct.
    void setImportedInstanceFieldInitText(const Symbol* m,
                                          std::string_view text) {
        importedInstanceFieldInitTexts_[m] = std::string(text);
    }
    const std::string* importedInstanceFieldInitText(const Symbol* m) const {
        auto it = importedInstanceFieldInitTexts_.find(m);
        return it == importedInstanceFieldInitTexts_.end() ? nullptr
                                                           : &it->second;
    }

    // fix #2874 (§2.8.2 / §22.8 step 2, v0.240): a load-time-reconstructed
    // ast::Expr* for an IMPORTED GENERIC class's INSTANCE field initializer —
    // set by ModuleLoader when the field's `fieldInitText` (#2860) was
    // successfully re-parsed and sema-typed in a fresh context, and remapped
    // into mainCtx. Lives in the loader's imported-AST arena (ownImportedAst
    // keeps the SourceFile alive; the Expr* is a node in that SourceFile).
    // The codegen path `emitOwnFieldInit` reads this BEFORE consulting
    // `importedInstanceFieldInitText` so a successful reconstruction runs the
    // initializer instead of firing the construction-site diagnostic. A parse
    // or sema failure leaves this null and the diagnostic still fires —
    // matching the "failure path must not become a load-time reject" rule
    // (a mere import of the module must still build, #2351 / §2.8.2).
    void setImportedInstanceFieldInitExpr(const Symbol* m,
                                          const ast::Expr* e) {
        importedInstanceFieldInitExprs_[m] = e;
    }
    const ast::Expr* importedInstanceFieldInitExpr(const Symbol* m) const {
        auto it = importedInstanceFieldInitExprs_.find(m);
        return it == importedInstanceFieldInitExprs_.end() ? nullptr
                                                           : it->second;
    }

    // fix #10554 / #10559 (§22.5 / §15.4, v0.361): a load-time-reconstructed
    // ast::Expr* for an IMPORTED formal's default value, set by ModuleLoader
    // when the formal's wire text (`MetaParam::defaultText`) is a COLLECTION
    // LITERAL and the loader re-parsed it.
    //
    // The KEY is the imported `ParameterSymbol`; the VALUE is the re-parsed
    // `ast::Expr`. The side table is the same shape as
    // `importedInstanceFieldInitExpr` above (#2874): the parsed AST's
    // `std::string_view` members point into the loader's heap-allocated source
    // buffer, which `ownImportedAuxiliary` keeps alive for the lifetime of this
    // SemaContext — so the pointer is valid through codegen.
    //
    // WHY A SIDE TABLE AND NOT A FIELD: the importer's own `ast::Param` list is
    // the LOCAL source of a formal's default (`ast::Param::defaultValue`), and
    // an imported formal has none — the side table is the import-only twin,
    // beside the symbol rather than inside it, so no local consumer can
    // mistake it for a source-written default.
    void setImportedParamDefaultExpr(const Symbol* p, const ast::Expr* e) {
        importedParamDefaultExprs_[p] = e;
    }
    const ast::Expr* importedParamDefaultExpr(const Symbol* p) const {
        auto it = importedParamDefaultExprs_.find(p);
        return it == importedParamDefaultExprs_.end() ? nullptr
                                                      : it->second;
    }

    // §9.8 / §2.3 / issue #922: allocate-and-cache a compiler-intrinsic
    // TypeSymbol for a builtin class name (e.g. "Range", "DateTime",
    // "TimeSpan").  The SAME pointer is returned on every call with the same
    // name so `declaration == ctx_.builtinClassSym("Range")` pointer-equality
    // checks (e.g. in ExprTypecheck_Exprs.cpp and isRangeType) work correctly
    // across both the TypeResolution pass (annotation path) and the
    // ExprTypecheck pass (inferred-form path).  isValueBuiltin is set for the
    // same names that ExprTC::builtinClassSym historically marked (DateTime,
    // TimeSpan, Guid, CancellationToken, Range — all are stack-allocated value
    // types with no disposal obligation per §28).
    TypeSymbol* builtinClassSym(std::string_view name);

    // #1115 / §2.8–§2.9 / #975 / stdlib §5: a compiler-synthesized REAL Interface
    // TypeSymbol for the auto-imported builtin generic interfaces IComparable<T>
    // / IEquatable<T> / IEqualityComparer<T>, so they lower as ordinary heap
    // interface references through the existing user-generic-interface itable path
    // (every codegen layer keys off declaration->kind==Interface). The SAME
    // pointer is cached/returned per name (pointer-equality guards). Each carries
    // one generic param `T` and one or more member MethodSymbols backed by real
    // abstract ast::MethodDecls so methodFnType resolves the itable signature:
    //   IComparable:       CompareTo(other: T): int
    //   IEquatable:        Equals(other: T): bool
    //   IEqualityComparer: Equals(a: T, b: T): bool; GetHashCode(value: T): int
    // Returns nullptr for any non-builtin-interface name.
    TypeSymbol* builtinInterfaceSym(std::string_view name);
    // fix #3023 (§11.2 / §14.1 / §2.8.4 rule 5, v0.240): a non-creating
    // lookup for the synthesized builtin interface symbol. Returns the cached
    // TypeSymbol or `nullptr` if none has been minted yet — never mints one,
    // which `builtinInterfaceSym` does as a side effect and which mutates
    // `symbols_` (a `push_back` can reallocate). The only call site that needs
    // this is `declareVtables` Pass B (LlvmBackend_Setup.cpp:3874), which is
    // iterating `ctx_.symbols()` and would otherwise invalidate its iterators
    // by triggering a reallocation from inside the loop body. Every other
    // caller of `builtinInterfaceSym` is past sema and outside any
    // `symbols_` iteration, so the creating form is correct for them.
    TypeSymbol* builtinInterfaceSymIfCached(std::string_view name) const {
        auto it = builtinInterfaceCache_.find(std::string(name));
        return it != builtinInterfaceCache_.end() ? it->second : nullptr;
    }

    // fix #9369 (§8.1 / §2.7 *Enclosing-type members*, v0.359): the root
    // `Object`'s UNIVERSAL SURFACE as SYMBOLS.
    //
    // §8.1 declares the root `Object`:
    //
    //     public class Object
    //       public method GetType(): Type;
    //       public virtual method Equals(other: Object?): bool;
    //       public virtual method GetHashCode(): int;
    //       public virtual method ToString(): string;
    //       public static method ReferenceEquals(a: Object?, b: Object?): bool;
    //     end Object;
    //
    // and §8.1 adds: "`Object` is the universal root. Every type derives from
    // it: classes ... directly through the inheritance chain". So those four
    // INSTANCE members are members of EVERY CLASS, inherited — and §2.7's
    // *Enclosing-type members* paragraph admits them to rule 1's bare-name
    // lookup ("the enclosing type's accessible members (inherited included;
    // instance and static, ...) participate in rule 1's bare-name lookup").
    //
    // The compiler has NO `Object` TypeDecl to hang them on (§8.1: "`Object` is
    // a compiler intrinsic; method bodies are provided by the runtime"), and
    // the root is modelled as the PRIMITIVE `PrimitiveType::Object` — so no
    // class's member table nor its `baseTypes` chain carries them, and the
    // enclosing-type lookup could not reach them. These two factories are the
    // symbols that close that gap.
    //
    // `ReferenceEquals` — the ONE static of §8.1's block — is NOT here: §22.12
    // reaches a static member through the TYPE (`Object.ReferenceEquals(a, b)`),
    // and #9021 owns the BARE spelling of it.
    TypeSymbol* rootObjectClassSym();
    MethodSymbol* rootObjectMethodSym(std::string_view name);
    // Is `s` one of the root `Object`'s universal members (the identity test
    // is `parent == rootObjectClassSym()`, so it can never be confused with a
    // user member)?
    bool isRootObjectSurfaceMethod(const Symbol* s) const {
        const auto* ms = dynamic_cast<const MethodSymbol*>(s);
        return ms && rootObjectClass_ && ms->parent == rootObjectClass_;
    }

    // #2776 / #2787: the CLOSED set of builtin interfaces that get a REAL
    // synthesized Interface TypeSymbol (see TypeResolution_Names.cpp's
    // name-resolution site for why each is on the list). Factored into one
    // predicate rather than copied, because #1867's convention is that these
    // are matched by IDENTITY against `builtinInterfaceSym` — so every place
    // that must produce or recognise that identity has to agree on the same
    // set, and a second hand-written copy is how they drift apart (#2787).
    static bool isSynthesizedBuiltinInterfaceName(std::string_view n) {
        return n == "IComparable" || n == "IEquatable" ||
               n == "IEqualityComparer" || n == "IReadOnlySpan" ||
               n == "INumber" || n == "ISteppable" || n == "IParsable" ||
               // §31.4 (v0.360, #8414): the built-in failure marker.
               n == "IFailure";
    }

    // §26.5 (#714): store/retrieve the free-type-variable binding that was
    // inferred when a generic extension method matched via ancestor lookup.
    // `e` is the MemberAccessExpr node of the member access (the `.MyCount`
    // in `xs.MyCount()`).  Each entry is a list of (paramName, concreteTypeRef)
    // pairs, e.g. [("T", TypeRef*{int})].  The list is consumed by typeCall
    // (return-type substitution) and by codegen (genericSubst_ setup).
    void setExprExtBinding(
        const ast::Expr* e,
        std::vector<std::pair<std::string, TypeRef*>> binding) {
        exprExtBindings_[e] = std::move(binding);
    }
    const std::vector<std::pair<std::string, TypeRef*>>*
    exprExtBinding(const ast::Expr& e) const {
        auto it = exprExtBindings_.find(&e);
        return it == exprExtBindings_.end() ? nullptr : &it->second;
    }

private:
    DiagnosticEngine& diagnostics_;
    std::vector<std::unique_ptr<Symbol>> symbols_;
    std::vector<std::unique_ptr<TypeRef>> typeRefs_;
    // fix #3235 (§30.14 / §14.2): pending sendable-constraint sites for
    // the late pass at the tail of `typecheckExpressions()`. See the
    // `addPendingSendableConstraint` / `pendingSendableConstraints`
    // accessors above for the full rationale. The list survives across
    // Resolver instances because the late pass is invoked through a
    // fresh Resolver wrapper (see `bezel::sema::checkSendableConstraintsLate`).
    std::vector<PendingSendableConstraint> pendingSendableConstraints_;
    std::unordered_map<const ast::Type*, TypeRef*> resolvedTypes_;
    std::unordered_map<const ast::Expr*, TypeRef*> exprTypes_;
    std::unordered_map<const ast::Expr*, Symbol*> exprSymbols_;
    // §22.16 (v0.250, #3038): see `syntheticResultLocal()` accessor. Lazy so
    // the symbol is only created when an `ensures` clause actually uses
    // `result` (the common program has no clauses at all).
    LocalSymbol* syntheticResultLocal_ = nullptr;
    // §19.3 (#1853): see setPatternSymbol — a bare-name local-const NamedPattern.
    std::unordered_map<const ast::Pattern*, Symbol*> patternSymbols_;
    std::unordered_map<const ast::LambdaExpr*, std::vector<Symbol*>> lambdaParams_;
    // fix #9811: see setTypeQualifiedPropertyRef.
    std::unordered_map<const ast::Expr*, const ast::LambdaExpr*> typeQualifiedPropertyRefs_;
    std::vector<std::unique_ptr<ast::LambdaExpr>> typeQualifiedPropertyRefAst_;
    std::unordered_map<std::string, BuiltinMethodOwners> builtinMethodOwners_;
    std::vector<std::unique_ptr<Symbol>> builtinMethodSymbols_;
    std::vector<std::unique_ptr<ast::ExtensionDecl>> syntheticExtensions_;
    std::vector<std::unique_ptr<ast::Type>> typeQualifiedPropertyRefTypes_;
    std::unordered_map<const ast::LambdaExpr*, const TypeSymbol*> lambdaEnclosingType_;  // #5226
    // fix #3196 (§22.5 / §22.10 / v0.254): per-NewExpr §22.5 binding of call
    // arguments to positional primary-ctor field slots. Populated by
    // `checkPositionalNewArgsFromSymbols`, read by codegen's
    // `storePrimaryCtorPositionalArgs`. See the setter/getter comments above
    // for the rationale and lifetime story. Local-only — never copied by
    // ModuleLoader's body-reconstruction remap (the `new` site lives in the
    // importer, not in a dependency's re-parsed body).
    // fix #3583: keyed on `const ast::Expr*` — the `new` site's `NewExpr` AND
    // a convenience constructor's `this(...)` chain `CallExpr` (§22.8 step 0
    // has two call sites, one binder).
    std::unordered_map<const ast::Expr*, std::vector<int>>
        newExprPositionalBindings_;
    // fix #3423 (§22.5, v0.283): see `setBuiltinCallBinding` / `builtinCallBinding`
    // accessors above for the rationale. Local-only — never copied by ModuleLoader's
    // body-reconstruction remap (builtin calls have no cross-module surface).
    std::unordered_map<const ast::Expr*, std::vector<int>>
        builtinCallBindings_;
    // fix #10640 (§22.5, v0.376): see `setExternCallBinding` /
    // `externCallBinding` accessors above for the rationale. Keyed on the
    // extern call's `CallExpr` — an AST node the driver's own AST owns, so
    // the key outlives the table (the same lifetime story as the tables
    // above). Never copied by ModuleLoader's body-reconstruction remap: an
    // importer does not see a dependency's `extern` declaration, so it types
    // no such call in a re-parsed body.
    std::unordered_map<const ast::Expr*, std::vector<int>>
        externCallBindings_;
    // fix #4491 (§22.5 / §22.8 step 0 / §22.10, v0.306): the §22.10
    // inheritance clause's §22.5 argument binding, keyed on the ADDRESS of
    // the clause's own `ast::TypeDecl::primaryBaseCtorArgs` vector — the
    // pointer `sema::primaryBaseCtorArgsOf` hands both sides. Populated by
    // `ExprTC::visitTopDecl`'s primary-base-ctor-args walk, read by codegen's
    // `Emitter::prePopulateBasePositionalFields` (case (a)). See the
    // setter/getter comments above for why this is a table of its own rather
    // than a third key shape on `newExprPositionalBindings_`, and why the key
    // is the vector rather than the declaration.
    //
    // ⚠ AST-KEYED, and the snapshot test knows it. `ast::CallArgument` is not
    // an `ast::Node`, so this declaration does not spell
    // `std::unordered_map<const ast::…>` like the tables around it;
    // `tests/module/semacontext_ast_side_table_snapshot_test.cpp` was widened
    // to a second needle for exactly this shape so the table cannot slip past
    // the "record a reconstruction disposition" gate on a spelling.
    std::unordered_map<const std::vector<ast::CallArgument>*, std::vector<int>>
        inheritanceClauseBindings_;
    // fix #4520 (§22.5 / §22.8 step 1 / §22.10, v0.306): the same clause's
    // §22.5 binding when it binds an EXPLICIT base constructor rather than the
    // base's primary parameter list — see the setter/getter above for why this
    // is a second table on the same key type rather than a second entry in the
    // one above, and why the resolved `ConstructorSymbol` travels with the
    // binding. Published by `ExprTC::visitTopDecl`'s primary-base-ctor-args
    // walk, read by codegen's `Emitter::emitImplicitBase`
    // (`baseClauseExplicitCtor` arm).
    //
    // ⚠ AST-KEYED, and the snapshot test knows it — same second needle as its
    // sibling above, same reconstruction judgement recorded beside it in
    // tests/module/semacontext_ast_side_table_snapshot_test.cpp.
    std::unordered_map<const std::vector<ast::CallArgument>*,
                       InheritanceClauseCtorBinding>
        inheritanceClauseCtorBindings_;
    // fix #4853 (§22.6 / §22.7, v0.307): sema's selected constructor for an
    // overloaded local `new T(...)`, keyed by the address of `NewExpr::args`.
    // Written by `ExprTC::checkNewExprArgs`, read by codegen's
    // `Emitter::ctorForArgs`. See the setter's comment for the rationale and
    // tests/module/semacontext_ast_side_table_snapshot_test.cpp for the
    // reconstruction disposition.
    std::unordered_map<const std::vector<ast::CallArgument>*,
                       ConstructorSymbol*>
        resolvedNewCtors_;
    // fix #8134 (§22.6 / §22.15 / §22.10, v0.355): the §22.6 winner of a
    // `new E(...)` call against a class that has BOTH a primary constructor
    // (§22.10) and body constructors — the LOCAL combined form. See
    // `setPureNewCtor` above for why this is a table of its own and not
    // `resolvedNewCtors_`.
    std::unordered_map<const std::vector<ast::CallArgument>*,
                       ConstructorSymbol*>
        pureNewCtors_;
    // The calls whose §22.6 winner is the class PRIMARY (which carries no
    // ConstructorSymbol — see `setPureNewCtor` above).
    std::unordered_set<const std::vector<ast::CallArgument>*>
        pureNewCtorPrimaries_;
    // The calls whose §22.6 ranking found NO winner (see
    // `setPureNewCtorAmbiguous` above).
    std::unordered_set<const std::vector<ast::CallArgument>*>
        pureNewCtorAmbiguous_;
    // fix #8852 (§9.1 / §9.3 / §28.3.8, v0.359): WHICH constructor a
    // `new` site selected, for a target with both a generated PRIMARY
    // constructor and DECLARED ones — the combined form. Written by
    // `ExprTC::resolvePrimaryBodyCtorOverload` (the compiler's own §22.6
    // ranking of that candidate set), read by the ownership pass from
    // `MethodOwnership::checkRecordFnComponentStore` (§28.3.8's
    // *Function-typed holders* names the generated primary constructor's call
    // as the store site). See `setNewCtorSelection` above for the key shape
    // and the soundness argument.
    std::unordered_map<const std::vector<ast::CallArgument>*,
                       NewCtorSelection>
        newCtorSelections_;
    // fix #4084 (§28.3 / §23.4 / §14.1, v0.294): per-IndexExpr substituted
    // indexer-parameter TypeRefs. Populated by the typecheck pass at the
    // SAME site it computes `substituteMemberType` for the §7
    // nullability check (ExprTypecheck_Exprs.cpp's `declaredIndexParam`
    // lambda inside `checkIndexArgNullability`), so the ownership pass
    // (`MethodOwnership::recordCallArgDirectLambdaTargetsFromIndexer`,
    // Ownership_Checks.cpp) can read the SAME post-substitution TypeRef
    // without re-deriving the generic-instantiation context. Mirrors the
    // function-value sibling of #4075's resolver, which avoids the same
    // re-derivation by reading `ctx_.exprType` (the typecheck pass caches
    // per-expression types — #4074's mirror); this is the per-indexer-
    // parameter-slot equivalent for the §23.4 case, where no such cache
    // previously existed. Entry is exactly `ix.indices.size()` long; slot k
    // is `nullptr` when the typecheck pass didn't substitute one
    // (non-user-indexer case, or no declared form for slot k). Lifetime
    // matches `exprTypes_` — keys are AST nodes kept alive by the owning
    // source file / `ownImportedAst`.
    std::unordered_map<const ast::IndexExpr*, std::vector<TypeRef*>>
        indexerSubstitutedParamTypes_;
    // fix #5019 (§27.6, v0.307): per-bare-method-access expression, the
    // overload's MethodSymbol that the §27.6 / #4978 formation-site selector
    // chose. See `setMethodRefSelectedOverload` / `methodRefSelectedOverload`
    // above.
    std::unordered_map<const ast::Expr*, MethodSymbol*>
        methodRefSelectedOverloads_;
    // fix #5208 (§27.6, v0.313): see `setMethodRefFormation` above.
    std::unordered_map<const ast::Expr*, MethodRefFormation>
        methodRefFormations_;
    // fix #6674 (§7.4 / §22.6, v0.339): see `markNarrowedValueRead` above.
    std::unordered_set<const ast::Expr*> narrowedValueReads_;
    std::unordered_map<const ast::Expr*, LocalReturn> localReturns_;  // #8193
    std::unordered_set<const ast::LambdaExpr*> ctorLambdasCapturingThis_;  // #6721
    // fix #3628 (§22.15 rule 6 / §25.1 / §17.6, v0.286): resolved §25
    // operator for a STATEMENT operator form (`a += b`, `t++`). See
    // `setStmtOperatorSymbol`/`stmtOperatorSymbol` above.
    std::unordered_map<const ast::Stmt*, Symbol*> stmtOperatorSymbols_;
    // Cache for the common primitive TypeRefs. Key is `(p << 1) | nullable`.
    std::unordered_map<std::uint32_t, TypeRef*> primitiveCache_;
    // §2.5 imports (issue #328 inc 3): owned imported symbols + their TypeRefs,
    // kept separate from `symbols_`/`typeRefs_` (see the import block above),
    // plus the module-name → exported-type registry and the imported-symbol set.
    std::vector<std::unique_ptr<Symbol>> importedSymbols_;
    std::vector<std::unique_ptr<Symbol>> withheldSymbols_;
    std::vector<std::unique_ptr<TypeRef>> importedTypeRefs_;
    // fix #2516 (§9.2/§9.3/§2.8.3 rule 4): synthetic ast::Param instances
    // attached to imported positional FieldSymbols so `fs->posParam != nullptr`
    // distinguishes positional from body fields cross-module (mirrors the
    // LOCAL SymbolCollection.cpp:295-313 path, which points posParam at a real
    // td.positionalFields[i]). The Params live at least as long as the
    // FieldSymbols that reference them.
    std::vector<std::unique_ptr<ast::Param>> importedParams_;
    // fix #3144 (§35.1, family F9 of #3152): synthetic ast::ChoiceCase nodes
    // attached to imported ChoiceCaseSymbols (see makeImportedChoiceCase). They
    // own their payload Params and those Params' ast::Type nodes, so this one
    // vector keeps the whole reconstructed case alive.
    std::vector<std::unique_ptr<ast::ChoiceCase>> importedChoiceCases_;
    std::unordered_map<std::string, std::vector<TypeSymbol*>> importedByModule_;
    // §26 / §2.5 (#735): imported extension blocks, keyed by defining module.
    std::unordered_map<std::string, std::vector<ExtensionSymbol*>>
        importedExtensionsByModule_;
    // fix #2335: reverse map from ExtensionDecl* to its ExtensionSymbol*, so
    // `Emitter::functionName` can reach the moduleName field for extension
    // methods on primitive/builtin targets.
    std::unordered_map<const ast::ExtensionDecl*, ExtensionSymbol*>
        importedExtensionsByDecl_;
    std::unordered_set<Symbol*> imported_;
    std::unordered_set<const Symbol*> constraintRouteBodies_;  // fix #5009
    std::unordered_map<const Symbol*, common::ErasedBodyUse> erasedBodyUse_;
    // fix #6947
    std::unordered_map<const void*, std::vector<std::string>>
        unconstrainedDefaultParamsByOwner_;
    // fix #10004 (stdlib §4.19 / spec §3.6 rule 2, v0.363): the §4.19
    // `FrozenArray<T>` element restriction over a generic declaration's own
    // parameter, bare or inside the element - published by the Resolver,
    // discharged by the ExprTC pass at the declaration's instantiation sites.
    // fix #10892/#10893/#10894 (v0.376): the TYPE's own parameter joins the
    // METHOD's here, so ONE pass discharges both.
    std::unordered_map<const void*, std::vector<FrozenArrayElementUse>>
        frozenArrayElementsByOwner_;
    std::unordered_map<const Symbol*, std::vector<std::string>>
        importedUnconstrainedDefaultParams_;
    std::vector<std::unique_ptr<std::string>> internedStrings_;
    std::unordered_map<const Symbol*, TypeRef*> importedReturnTypes_;
    std::unordered_set<const Symbol*> importedReturnOwned_;
    std::unordered_map<const Symbol*, TypeRef*> importedMemberTypes_;
    // fix #2391 (§14.2/§2.8.2, v0.236): imported generic base method's
    // per-parameter constraint payload, from MetaMember::genericParams.
    std::unordered_map<const Symbol*, std::vector<ImportedGenericConstraint>>
        importedGenericConstraints_;
    // fix #8184: (local type, interface obligation) -> its §11.2 witness(es).
    // Looked up only, never iterated, so the pointer ordering is harmless.
    std::map<std::pair<const Symbol*, const Symbol*>,
             std::vector<const Symbol*>>
        interfaceWitnesses_;
    // fix #2400 (§23/§2.8.2/§2.8.3 rule 4): imported property/indexer setter
    // presence, from MetaMember::hasSetter.
    std::unordered_map<const Symbol*, bool> importedPropertyHasSetter_;
    // fix #2415 (§13.6/§23.3/§2.8.2 clause 1/§2.8.3 rule 4): imported
    // property/indexer setter EFFECTIVE visibility, from
    // MetaMember::setterVisibility.
    std::unordered_map<const Symbol*, ast::Visibility>
        importedPropertySetterVisibility_;
    // MetaMember::getterVisibility (§13.6).
    std::unordered_map<const Symbol*, ast::Visibility>
        importedPropertyGetterVisibility_;
    // fix #2478 (§9.2/§22.8): imported property AUTO-storage classification,
    // from MetaMember::isAutoProperty.
    std::unordered_map<const Symbol*, bool> importedPropertyIsAutoStorage_;
    // fix #2461 (§22.3/§23): imported property/indexer getter presence, from
    // MetaMember::hasGetter.
    std::unordered_map<const Symbol*, bool> importedPropertyHasGetter_;
    // fix #2421 (§24/§2.8.2): imported event static/async classification,
    // from MetaMember::isEventStatic/isEventAsync.
    std::unordered_map<const Symbol*, bool> importedEventIsStatic_;
    std::unordered_map<const Symbol*, bool> importedEventIsAsync_;
    // §22.12 imported const values (issue #328 FINDING [3] BUG A), textual.
    std::unordered_map<const Symbol*, std::string> importedConstValues_;
    // fix #2860 (§2.8.2): imported GENERIC class instance-field initializer
    // source text, keyed by the reconstructed FieldSymbol. See the accessors.
    std::unordered_map<const Symbol*, std::string>
        importedInstanceFieldInitTexts_;
    // fix #2874 (§2.8.2 / §22.8 step 2, v0.240): a load-time-reconstructed
    // ast::Expr* for an imported GENERIC class's instance field initializer,
    // set when parseAndAttachFieldInit succeeded for a non-static member
    // (the same parse path #2351 wrote for static members, without the final
    // `importedFs->decl = parsedFd` attach that would re-route the imported
    // member's LAYOUT through a TypeRef resolved in the throwaway context —
    // see #2860's own decline comment). The Expr* rides in
    // importedCtorAst_'s SourceFile (the fresh context's parsed SourceFile,
    // kept alive via ownImportedAuxiliary), so the side-table pointer is
    // valid for the lifetime of this SemaContext.
    std::unordered_map<const Symbol*, const ast::Expr*>
        importedInstanceFieldInitExprs_;
    // fix #10554 / #10559 (§22.5 / §15.4, v0.361): the imported formal's
    // default-value EXPRESSION, re-parsed by ModuleLoader — see the public
    // accessors above. The member lives here with the other imported-AST side
    // tables.
    std::unordered_map<const Symbol*, const ast::Expr*>
        importedParamDefaultExprs_;
    // §14 / #662c: imported SourceFile objects that own re-parsed ctor/dtor
    // AST nodes for imported generic classes.  The re-parsed AST carries
    // ConstructorDecl / DestructorDecl nodes whose decl pointers are attached
    // to the reconstructed ConstructorSymbol / DestructorSymbol; the SourceFile
    // must stay alive for the lifetime of this SemaContext so those pointers
    // remain valid.  Completely independent of the importer's own SourceFile.
    std::vector<std::unique_ptr<ast::SourceFile>> importedCtorAst_;
    // Backing storage for synthetic source strings whose string_view fields
    // are referenced by re-parsed AST nodes in importedCtorAst_.
    std::vector<std::string> importedSources_;
    // §14.1 / #783: type-erased heap objects kept alive for this context's
    // lifetime (the fresh SemaContext + DiagnosticEngine that own a re-parsed
    // generic method body's resolved/expr TypeRefs).
    std::vector<std::shared_ptr<void>> importedAuxiliary_;
    // §26.5 (#714): per MemberAccessExpr, the free-type-variable → concrete-TypeRef
    // binding inferred when a generic extension method matched a builtin receiver
    // through the ancestor chain (e.g. `extension IEnumerable<T>` on `Array<int>`
    // binds T → int).  Set by ExprTypecheck (lookupExtensionMember/resolveExtension)
    // and consumed by typeCall (return-type substitution) and codegen
    // (genericSubst_ setup via exprExtBinding).
    std::unordered_map<const ast::Expr*,
                       std::vector<std::pair<std::string, TypeRef*>>>
        exprExtBindings_;
    // §9.8 / issue #922: shared cache for compiler-intrinsic TypeSymbol stubs
    // allocated by builtinClassSym().  Shared so the annotation-resolution pass
    // (TypeResolution) and the typecheck pass (ExprTypecheck) return the SAME
    // pointer for the same builtin name, enabling pointer-equality guards.
    std::unordered_map<std::string, TypeSymbol*> builtinClassCache_;
    // fix #9369 (§8.1 / §2.7, v0.359): the synthesized root `Object` class
    // symbol and its universal-surface member symbols (see rootObjectClassSym
    // / rootObjectMethodSym). One instance each, cached for the lifetime of
    // the context, so the identity test `parent == rootObjectClass_` is stable
    // across sema and codegen.
    TypeSymbol* rootObjectClass_ = nullptr;
    std::unordered_map<std::string, MethodSymbol*> rootObjectMethods_;
    // #1115: cache + owning AST storage for builtinInterfaceSym. The synthesized
    // ast::TypeDecl transitively owns its MethodDecl + Type + QualifiedName
    // nodes; ms->decl and ParameterSymbol::declType point into it, so it must
    // outlive this SemaContext (which it does — same lifetime).
    std::unordered_map<std::string, TypeSymbol*> builtinInterfaceCache_;
    std::vector<std::unique_ptr<ast::TypeDecl>> builtinInterfaceAst_;
    ModuleSymbol* module_ = nullptr;
    // Scope IDs are assigned in DFS order. `kModuleScope` (=1) is the
    // initial module scope; everything nested gets a fresh ID > 1.
    ScopeId nextScope_ = kModuleScope + 1;
    // §28.3 *Diagnostics* trust-admission report mode (v0.307, #4605).
    bool reportTrustAdmissions_ = false;
    // fix #10640 (§33.6 / §2.8.4 rule 1, v0.376): this compilation is a
    // LIBRARY build — see `isLibraryBuild()` above.
    bool libraryBuild_ = false;
    // fix #10849 (§12.1 / §2.8.2, v0.363): this context holds an importer-side
    // re-parse of an imported declaration's RECONSTRUCTION, never user source.
    bool importedReparse_ = false;
};

inline TypeRef* SemaContext::primitiveTypeRef(PrimitiveType p, bool nullable) {
    const std::uint32_t key =
        (static_cast<std::uint32_t>(p) << 1) | (nullable ? 1u : 0u);
    auto it = primitiveCache_.find(key);
    if (it != primitiveCache_.end()) return it->second;
    auto* ref = makeTypeRef();
    ref->kind = TypeRef::Kind::Primitive;
    ref->primitive = p;
    ref->nullable = nullable;
    primitiveCache_.emplace(key, ref);
    return ref;
}

// §9.8 / issue #922: return (and cache) a compiler-intrinsic TypeSymbol for
// a builtin class name.  isValueBuiltin is set for the scalar/struct value
// types that carry no disposal obligation (§28): DateTime, TimeSpan, Guid,
// CancellationToken, and Range (§9.8 — a pair of integer bounds, stack-
// allocated).  All other names default to isValueBuiltin=false.
inline TypeSymbol* SemaContext::builtinClassSym(std::string_view name) {
    auto key = std::string(name);
    auto it = builtinClassCache_.find(key);
    if (it != builtinClassCache_.end()) return it->second;
    auto* ts = makeSymbol<TypeSymbol>();
    ts->kind = ast::TypeDeclKind::Class;
    ts->name = name;
    ts->decl = nullptr;
    if (name == "DateTime" || name == "TimeSpan" ||
        name == "Guid"     || name == "CancellationToken" ||
        name == "Range"    || name == "DateOnly" || name == "TimeOnly") {
        ts->isValueBuiltin = true;
    }
    builtinClassCache_[key] = ts;
    return ts;
}

// fix #9369 (§8.1 / §2.7 *Enclosing-type members*, v0.359): the root
// `Object`'s class symbol — the parent every universal-surface member carries,
// and the identity that tells them apart from any user member.
inline TypeSymbol* SemaContext::rootObjectClassSym() {
    if (!rootObjectClass_) {
        auto* ts = makeSymbol<TypeSymbol>();
        ts->kind = ast::TypeDeclKind::Class;
        ts->name = "Object";
        ts->decl = nullptr;
        rootObjectClass_ = ts;
    }
    return rootObjectClass_;
}

// fix #9369 (§8.1 / §2.7 *Enclosing-type members*, v0.359): one of the root
// `Object`'s universal INSTANCE members, as a MethodSymbol. §8.1's declaration
// block, transcribed:
//
//     public method GetType(): Type;
//     public virtual method Equals(other: Object?): bool;
//     public virtual method GetHashCode(): int;
//     public virtual method ToString(): string;
//
// The ONE static of that block (`ReferenceEquals`) is deliberately absent: §22.12
// reaches a static member through the TYPE, and #9021 owns the bare spelling.
//
// The symbols carry no AST (`decl` is null — the root is a compiler intrinsic,
// §8.1), so the DECLARED return type rides the symbol-keyed side table that
// `methodReturnResolvedType` / `buildMethodRefType` already read for an
// imported method (the same channel, the same accessors); the declared
// parameter rides `params` as an ordinary ParameterSymbol with its resolved
// type. `ReferenceEquals` is not here, so no parameter list is needed but
// `Equals`'s one.
inline MethodSymbol* SemaContext::rootObjectMethodSym(std::string_view name) {
    auto key = std::string(name);
    auto it = rootObjectMethods_.find(key);
    if (it != rootObjectMethods_.end()) return it->second;
    const bool isGetType     = name == "GetType";
    const bool isEquals      = name == "Equals";
    const bool isGetHashCode = name == "GetHashCode";
    const bool isToString    = name == "ToString";
    if (!isGetType && !isEquals && !isGetHashCode && !isToString)
        return nullptr;
    auto* ms = makeSymbol<MethodSymbol>();
    ms->name = internString(key);
    ms->parent = rootObjectClassSym();
    ms->visibility = ast::Visibility::Public;
    ms->decl = nullptr;
    if (isEquals) {
        // `public virtual method Equals(other: Object?): bool;`
        auto* ps = makeSymbol<ParameterSymbol>();
        ps->name = internString("other");
        ps->resolvedDeclType = primitiveTypeRef(PrimitiveType::Object,
                                                /*nullable=*/true);
        ms->params.push_back(ps);
    }
    TypeRef* ret = nullptr;
    if (isToString) {
        ret = primitiveTypeRef(PrimitiveType::String);
    } else if (isGetHashCode) {
        ret = primitiveTypeRef(PrimitiveType::Int);
    } else if (isEquals) {
        ret = primitiveTypeRef(PrimitiveType::Bool);
    } else {
        // `public method GetType(): Type;` — the `Type` builtin class
        // (stdlib §2.13).
        ret = makeTypeRef();
        ret->kind = TypeRef::Kind::Named;
        ret->declaration = builtinClassSym("Type");
    }
    setImportedReturnType(ms, ret, /*returnOwned=*/false);
    rootObjectMethods_[key] = ms;
    return ms;
}

// #1463 / §4.2 / §14.4: returns true when `name` is a value-builtin whose
// Named TypeRef intentionally carries `declaration=null` after TypeResolution
// (DateTime/TimeSpan/DateOnly/TimeOnly/Guid/CancellationToken keep
// declaration=null so that lowerNew()'s `!rt->declaration` gate fires for
// `new T(...)`; see TypeResolution_Names.cpp ~line 1040).  The function
// consolidates the authoritative value-builtin-name set so that callers such
// as the owning-collection element-type check do not maintain separate hand-
// lists that diverge as new value-builtins are added.  Range/Buffer/IntPtr/
// UIntPtr/ReadOnlyStringSpan/Boolean/Span/ReadOnlyArraySpan/ArraySpan are
// also value-or-record types that must be excluded from owning collections.
inline bool isValueBuiltinByName(std::string_view n) {
    // Primary: synthetic value-type builtins (isValueBuiltin=true in
    // builtinClassSym) that reach TypeResolution checks with declaration=null.
    if (n == "DateTime" || n == "TimeSpan" ||
        n == "DateOnly" || n == "TimeOnly" ||
        n == "Guid"     || n == "CancellationToken")
        return true;
    // Secondary: other non-class/non-interface builtins that have no
    // disposal obligation (value records, FFI value types, span views).
    if (n == "Range"    || n == "__Buffer" ||
        n == "IntPtr"   || n == "UIntPtr"  ||
        n == "ReadOnlyStringSpan" || n == "Boolean" ||
        n == "Span"     || n == "ReadOnlySpan" ||
        n == "ArraySpan" || n == "ReadOnlyArraySpan")
        return true;
    return false;
}

// fix #11328 (§14.4 / stdlib §4.2, v0.376): the STDLIB VALUE TYPES the
// compiler knows intrinsically that `isValueBuiltinByName` does NOT name —
// the stdlib RECORDS the compiler resolves either to a declaration-less
// Named ref (no user TypeDecl) or to a compiler-minted symbol:
//
//   * `DictionaryEntry<K, V>` (stdlib §4.8) — `public record
//     DictionaryEntry<K, V>(Key: K, Value: V);`
//   * `ExceptionInfo` (spec §31.4) — `public record ExceptionInfo(
//     TypeName: string, Message: string, StackTrace: string);`
//   * `JsonOptions` (stdlib §2.15) — `public record JsonOptions(…)`
//   * `Ptr<T>` (stdlib §10.5) — a "compiler-intrinsic value record"
//
// §14.4's "Class-only restriction on owning generics" restricts an owning
// collection's element type to class and interface types ("Value types are
// rejected at the instantiation site"), and `Resolver::owningElementBadDesc`
// asks exactly that question of the element type.
//
// This is a DELTA to `isValueBuiltinByName`, NOT a copy of it: the names
// that predicate already carries are read through it. The two sets are
// deliberately SEPARATE because `isValueBuiltinByName` answers a DIFFERENT
// question — "a value-shaped builtin that carries no borrow" — which
// `DictionaryEntry<K, V>` does NOT answer for a string-valued key (the
// record's `Key: K` component is a `string`, a runtime-managed reference,
// §37.8), so the record must NOT enter that set.
// per §14.4, stdlib §4.2/§4.8/§2.15/§10.5, spec §31.4, v0.376, #11328
inline bool isStdlibValueRecordBuiltinName(std::string_view n) {
    return n == "DictionaryEntry" || n == "ExceptionInfo" ||
           n == "JsonOptions" || n == "Ptr";
}

// fix #11193 (§12.4, stdlib §1 *Extensibility*, v0.370): the standard
// library's OPEN compiler-known base classes — the classes stdlib §1's
// Extensibility row opens to user subclasses: `Encoding` (stdlib §3.2),
// `Stream` (§7.1), `TextReader` and `TextWriter` (§7.4).  §12.4 (v0.370):
// "A compiler-known class — a class of the standard library, or `Exception`
// and the built-in exception types (§31.4) — is a valid base class only where
// the text that declares it states that user code may derive from it: stdlib
// §1 (Extensibility) lists the library classes so opened, and §31.4 opens the
// exception family."  `Object` is NOT a compiler-known class in this sense
// (§12.4) and is not listed here.
//
// The ONE list for the opened set: `Resolver::isClosedCompilerKnownClass`
// (src/sema/TypeResolution_Names.cpp) asks the same question from the other
// side — whether a name is a compiler-known class CLOSED to inheritance — and
// reads this predicate rather than a second copy of the four names.
inline bool isBuiltinOpenBaseClassName(std::string_view n) {
    return n == "Encoding" || n == "Stream" || n == "TextReader" ||
           n == "TextWriter";
}

// fix #11193 (§5.1 "Reference conversions", §12.4, §31.4, v0.370): is `n` the
// name of a COMPILER-KNOWN BUILT-IN CLASS HEAD — a heap-class of the standard
// library, or `Exception` and the built-in exception types (§31.4)?
//
// THE POPULATION comes from the compiler's own registry:
//   * the heap-pointer built-in table (`common::isHeapPointerReferenceBuiltin`)
//     MINUS the built-in interface heads (`common::isBuiltinInterfaceHead`) —
//     an interface is not a class (§3.1);
//   * the built-in exception family (`common::isBuiltinExceptionName`, §31.4).
//
// This is the population the BUILT-IN → BUILT-IN arms of `checkAssignable`
// read (#6684's unrelated-pair refusal, #4733's built-in → user-class gate):
// for those pairs the compiler must know the built-in class HIERARCHY to tell
// an upcast from an unrelated pair, and it knows it only for the exception
// family (`common::builtinExceptionParentOf`). The standard library's OPEN
// abstract base classes (`Stream`, `TextReader`, `TextWriter`, `Encoding`)
// are therefore NOT in this population — stdlib §7.2's `FileStream: Stream`
// is an upcast the compiler has no table for — and they are reached through
// `isCompilerKnownClassName` below, which is the population a USER class is
// measured against (the user class's own ancestor chain answers that side).
//
// The standard library's VALUE built-ins (`isValueBuiltinByName` above:
// `DateTime`, `Guid`, `CancellationToken`, the span views, …) are RECORDS —
// value types (§3.1), not classes — and are NOT excluded here: two of them
// (`CancellationToken`, `__Buffer`) sit in the heap table, and the arms that
// read this predicate OWN their wording for them (see the carve-out in
// `checkAssignable`'s #10024 arm).  A caller that needs the CLASS-only
// population asks the TYPE-level discriminator instead —
// `isStdlibValueBuiltinType` — which is the house test for "this TypeRef is
// a stdlib value builtin".
inline bool isBuiltinClassHeadName(std::string_view n) {
    if (n.empty()) return false;
    if (common::isBuiltinInterfaceHead(n)) return false;
    if (common::isBuiltinExceptionName(n)) return true;
    return common::isHeapPointerReferenceBuiltin(n);
}

// fix #11193 (§5.1 "Reference conversions", §12.4, §31.4, v0.370): is `n` the
// name of a COMPILER-KNOWN CLASS — a class of the standard library, or
// `Exception` and the built-in exception types (§31.4)?
//
// §12.4 (v0.370): "A compiler-known class — a class of the standard library,
// or `Exception` and the built-in exception types (§31.4) — is a valid base
// class only where the text that declares it states that user code may derive
// from it: stdlib §1 (Extensibility) lists the library classes so opened, and
// §31.4 opens the exception family."
//
// This is `isBuiltinClassHeadName` PLUS the standard library's OPEN abstract
// base classes (`isBuiltinOpenBaseClassName` above: `Encoding`, `Stream`,
// `TextReader`, `TextWriter`) — classes the heap-pointer table does not
// carry, because a value of those types is a USER subclass's instance
// (§12.4).  `Object` is NOT a compiler-known class in this sense (§12.4) and
// is not listed.
//
// A USER class reaches a compiler-known class only where that class is on the
// user class's own ancestor chain (§5.1's "class to base class, transitively"),
// and the chain is read from the USER class's declaration — so the built-in
// side needs the NAME only, and this population is the right one for it.
inline bool isCompilerKnownClassName(std::string_view n) {
    return isBuiltinClassHeadName(n) || isBuiltinOpenBaseClassName(n);
}

// fix #8591 (spec §14.2 bounds table; stdlib §2.5 `TimeSpan`, §2.6 `Guid`;
// v0.357): is `t` a STDLIB VALUE BUILTIN — one of the compiler-intrinsic
// value types the standard library declares as a `public record`?
//
// §14.2's `class` row admits "Non-nullable reference types only — classes
// (including `Array<T>`, `OwningArray<T>`, and other heap collection types),
// interfaces, `string`, function types", and its `value` row admits
// "Non-nullable value types — records, enums, choices (§35), primitives,
// inline arrays (all forms), the unit type". The stdlib value builtins —
// DateTime, TimeSpan, DateOnly and TimeOnly (stdlib §2.5), Guid (§2.6),
// CancellationToken (§6.1), Range (§9.8), IntPtr/UIntPtr (§10.0) and the
// span views (§4.14/§4.15) — are RECORDS, so they are VALUE types: a
// `where T: class` bound REFUSES them.
//
// The compiler-intrinsic symbol the compiler mints for those names
// (`builtinClassSym` above) carries `kind = ast::TypeDeclKind::Class` — a
// deliberate simplification ("They carry kind==Class so that the sema and
// codegen paths that inspect class-typed member accesses continue to work
// unchanged") — so a classifier that reads the KIND alone reads a value
// builtin as a reference type. The discriminator is the flag
// `builtinClassSym` sets on that same symbol: `isValueBuiltin`.
//
// The three shapes a built-in reaches a program in (the §2.6 `Guid` note in
// sema/BuiltinValueTypes.hpp):
//   (a) the synthetic `builtinClassSym(name)` symbol — `declaration` set and
//       `isValueBuiltin` true;
//   (b) the DECLARATION-LESS Named ref (#1463, above) — `declaration` null;
//   (c) a metadata spelling (`importedName`).
//
// A USER type of the same name is NOT the built-in: `isUserDeclaredTypeSym`
// (sema/Symbol.hpp) is the house discriminator for that (#5272).
inline bool isStdlibValueBuiltinType(const TypeRef* t) {
    if (!t || t->kind != TypeRef::Kind::Named) return false;
    if (t->declaration) {
        if (isUserDeclaredTypeSym(t->declaration)) return false;  // a user type
        return t->declaration->isValueBuiltin;
    }
    // fix #9033 (§27.8, v0.359): an alias is transparent, and the alias
    // restore leaves the use-site name (`TS`) in `astNode`; the underlying
    // head rides in `aliasResolvedHead`, so read it first.
    if (!t->aliasResolvedHead.empty())
        return isValueBuiltinByName(t->aliasResolvedHead);
    // The DECLARATION-LESS shape: the NAME decides. The LAST path part is
    // the head (`System.Guid` names the same built-in as `Guid`).
    if (t->astNode && t->astNode->name && !t->astNode->name->parts.empty())
        return isValueBuiltinByName(t->astNode->name->parts.back());
    if (!t->astNode && !t->importedName.empty())
        return isValueBuiltinByName(t->importedName);
    return false;
}

// fix #11328 (§14.4 / stdlib §4.2, v0.376): is this TypeRef a BUILT-IN VALUE
// TYPE — a stdlib record or other value-shaped builtin the compiler knows
// intrinsically, and therefore a type with no disposal obligation that
// §14.4's "Class-only restriction on owning generics" refuses as an owning
// collection's element type?
//
// The set is `isValueBuiltinByName`'s (the scalar/struct value builtins and
// the span views) PLUS the stdlib RECORDS that predicate does not name
// (`isStdlibValueRecordBuiltinName` above): `DictionaryEntry<K, V>`,
// `ExceptionInfo`, `JsonOptions` and `Ptr<T>`.
//
// The shapes the answer must read:
//
//   (a) a Named carrying a compiler-minted symbol (`builtinClassSym`) — the
//       flag `isValueBuiltin` is set for the scalar value builtins; `Ptr<T>`
//       (stdlib §10.5) is a value RECORD whose symbol carries
//       `kind == Class` and NO flag, so the name decides there;
//   (b) a DECLARATION-LESS Named — the NAME decides, read as the alias head
//       (§27.8: an alias is transparent), else the LAST name part (a
//       qualified spelling `System.Collections.Generic.DictionaryEntry`
//       names the same built-in as `DictionaryEntry`), else the imported
//       name.
//
// TWO exclusions the house rules demand:
//
//   * a USER type of the same name is NOT the built-in — §2.2 gives the bare
//     name to the user's declaration, and `isUserDeclaredTypeSym`
//     (sema/Symbol.hpp, the #5272 discriminator) is the reader;
//   * a TYPE PARAMETER of the same name is NOT the built-in either — §27.8
//     (v0.355) and #8213: `class Box<Guid>` binds `Guid` to the type's own
//     parameter, and `TypeRef::typeParam` records the resolver's own answer
//     ("Param" / "NotParam" / "Unknown"). The NAME cannot tell the two apart
//     (`class Box<Guid>` makes the names equal), so the resolver's answer
//     decides — reading the name alone is what made `OwningArray<Guid>`
//     inside `class Box<Guid>` a FALSE REJECTION.
// per §14.4, stdlib §4.2, §27.8, v0.376, #11328
inline bool isBuiltinValueTypeRef(const TypeRef* t) {
    if (!t || t->kind != TypeRef::Kind::Named) return false;
    if (t->declaration) {
        // A USER declaration wins the bare name (§2.2): its own kind decides,
        // and this predicate does not decide it.
        if (isUserDeclaredTypeSym(t->declaration)) return false;
        if (t->declaration->isValueBuiltin) return true;
        return isStdlibValueRecordBuiltinName(t->declaration->name);
    }
    // §27.8 (v0.355) / #8213: a spelling the resolver bound to a TYPE
    // PARAMETER is that parameter, whatever its NAME says.
    if (t->isResolvedTypeParam()) return false;
    std::string_view n;
    if (!t->aliasResolvedHead.empty()) {
        n = t->aliasResolvedHead;  // an alias is transparent (§27.8)
    } else if (t->astNode && t->astNode->name &&
               !t->astNode->name->parts.empty()) {
        n = t->astNode->name->parts.back();  // the LAST part is the head
    } else if (!t->importedName.empty()) {
        n = t->importedName;
    } else {
        n = t->headName();
    }
    if (n.empty()) return false;
    return isValueBuiltinByName(n) || isStdlibValueRecordBuiltinName(n);
}

// fix #10719 (§5.1 / §27.6, v0.361): the head NAME of a stdlib VALUE
// BUILTIN — a built-in value type the standard library declares as a record
// (stdlib §2.5 `DateTime` / `DateOnly` / `TimeOnly`, §2.6 `Guid`, §6.1
// `CancellationToken`, §9.8 `Range`, §10.0 `IntPtr` / `UIntPtr`, §4.14–§4.15
// the span views) — read in EITHER of the two spellings the built-in reaches
// a program in:
//
//   (a) the DECLARATION-LESS Named an annotation resolves to (#1463, above —
//       the value builtins keep `declaration = nullptr` so `lowerNew()`'s
//       gate fires);
//   (b) the Named carrying the built-in's synthetic `builtinClassSym` symbol
//       a built-in member read forms (#10712 — `DateTime.Parse` forms
//       `(string) -> DateTime`).
//
// BOTH name ONE type, so a §5.1 conversion between the two spellings is a
// conversion of that one type WITH ITSELF — and §5.1's nullable-conversion
// row ("for any type `T`, `T` implicitly converts to `T?`") applies to it.
// Empty for every other type, and for a USER type of the same name, which is
// never the built-in (`isUserDeclaredTypeSym`, the #5272 discriminator).
//
// The DECLARATION-LESS name is read with `headName()` — the ONE reader the
// codegen's value-builtin machinery uses (`Emitter::valueBuiltinName`, which
// keys the tagged `{i8 hasValue; T}` carrier layout). The sema rule and the
// carrier must agree on the SAME set of heads, or a formation sema admits
// would reach a carrier that does not exist.
inline std::string_view stdlibValueBuiltinHeadName(const TypeRef* t) {
    if (!t || t->kind != TypeRef::Kind::Named) return {};
    if (t->declaration) {
        if (isUserDeclaredTypeSym(t->declaration)) return {};  // a user type
        if (!t->declaration->isValueBuiltin) return {};
        return t->declaration->name;
    }
    const std::string_view n = t->headName();
    if (n.empty() || !isValueBuiltinByName(n)) return {};
    return n;
}

// fix #7028 (stdlib §3.2, v0.355): is this TypeRef the stdlib §3.2
// `Encoding` — the BUILT-IN, and not a user class of that name (§11.3
// reserves no names)?
//
// The builtin reaches a program in TWO shapes, and a predicate that reads
// only one of them misses half the surface:
//   (a) the synthetic `builtinClassSym("Encoding")` — the type the
//       `Encoding.UTF8` singleton read carries;
//   (b) the DECLARATION-LESS Named ref the builtin-name admission in
//       TypeResolution produces (TypeResolution_Names.cpp's `Encoding` row)
//       — the type of an `Encoding`-annotated local, parameter or field.
// A user type is excluded by `isUserDeclaredTypeSym` (#5272's discriminator:
// a real `ast::TypeDecl` in-module, or a populated `moduleName` when
// imported), which is #3022's rule for the `Encoding` head.
inline bool isStdlibEncodingType(const TypeRef* t) {
    if (!t || t->kind != TypeRef::Kind::Named) return false;
    if (t->declaration) {
        if (isUserDeclaredTypeSym(t->declaration)) return false;  // a user type
        return t->declaration->name == "Encoding";
    }
    return t->headName() == "Encoding";
}

// fix #4191 / #4196 (v0.298): the predicate that scopes "no disposal
// obligation when directly held or moved" — a strictly narrower question
// than `isValueBuiltinByName`, which answers "excluded from owning-
// collection element types" (a question where Buffer is correctly
// admitted as a value-shaped element type even though it owns its
// backing buffer). The OWNERSHIP classification of a directly-held value
// differs from its COLLECTION-ELEMENT classification for exactly one stdlib
// type — `Buffer<T>` (the #545 arity-1 compiler-intrinsic primitive):
// `new Buffer<T>(n)` allocates a heap buffer with a real disposal
// obligation (measured: ASan reports a 4016-byte leak per `const b3 := move
// b2;` over a `Buffer<int>(1000)`, fed168b's wrong fix's #4196 evidence),
// yet `isValueBuiltinByName` lists it for owning-collection-element
// reasons (a `Buffer` slot in a non-owning array is correctly a value-typed
// copy with no obligation at the slot). All other `isValueBuiltinByName`
// names ALSO carry no disposal obligation when directly held (they are
// records, span views, FFI value types, or trivial primitives) and so
// this predicate covers them all; only `Buffer` is excluded.
//
// `CancellationToken` (stdlib §6.1) is the live structural exception that
// drove this split — it is a `public record` that is "borrow-bearing" with
// no `Dispose()` and no destructor (so no disposal obligation when held),
// yet is also pointer-represented (its record wraps a reference to shared
// cancellation-source state), so it sits in `kHeapPointerReferenceBuiltins`
// and the ownership pass needs a name-level filter to keep it Borrowed
// under `move`. The full `isValueBuiltinByName` set is broader than the
// ownership question demands (it includes `Buffer`, which IS disposal-
// bearing when held) so the predicate is hand-listed here for the 15
// names that share CancellationToken's "no disposal obligation when held"
// property, with `Buffer` intentionally omitted. // per §28.3, v0.298,
// #4191, #4196
inline bool isNoDisposalObligationBuiltinName(std::string_view n) {
    // §28.3 ownership classification of a directly-held value — the
    // string-typed contract for this predicate, narrower than the
    // collection-element question `isValueBuiltinByName` answers.
    return n == "CancellationToken" ||
           n == "DateTime" || n == "TimeSpan" ||
           n == "DateOnly" || n == "TimeOnly" ||
           n == "Guid" ||
           n == "Range" ||
           n == "IntPtr" || n == "UIntPtr" ||
           n == "ReadOnlyStringSpan" || n == "Boolean" ||
           n == "Span" || n == "ReadOnlySpan" ||
           n == "ArraySpan" || n == "ReadOnlyArraySpan";
}

// #1115 / §2.8–§2.9 / #975 (stdlib §5): synthesize (and cache) a real Interface
// TypeSymbol for the builtin generic interfaces IComparable<T> / IEquatable<T> /
// IEqualityComparer<T>, mirroring the shape SymbolCollection produces for a user
// `interface I<T> method M(...): R`, so they join the existing user-interface
// itable codegen path with no new codegen. The contract members are:
//   IComparable:       CompareTo(other: T): int
//   IEquatable:        Equals(other: T): bool
//   IEqualityComparer: Equals(a: T, b: T): bool; GetHashCode(value: T): int
// each backed by a real abstract ast::MethodDecl (methodFnType needs the decl to
// build the itable signature; every return-type node is pre-resolved so it lowers
// to int/bool, not the i32 fallback). Each generic-`T` parameter gets its own
// Type node so per-use substitution (T → the instantiation argument) is keyed
// independently. The synthesized interface dispatches identically to a user
// `interface` with the same shape — IEqualityComparer is a user-IMPLEMENTED
// agent (stdlib §5); the Dictionary/Set comparer-constructor overloads that
// would *consume* one are a separate, still-deferred feature.

// fix #3308 / §22.3 / §22.4 (v0.268): the SECOND MethodSymbol-construction
// path in builtinInterfaceSym (the IComparable / IEquatable /
// IEqualityComparer / IReadOnlySpan synthesized-family arm, ~line 1345) used
// to inline the ParameterSymbol construction without setting `ps->modifier`.
// #2641's codegen fix had to install an `ast::MethodDecl`-side AST fall-
// back for this exact reason. Centralizing the per-parameter construction in
// this helper so BOTH the path #2 loop AND the test seam drive the same
// `ps->modifier = param.modifier;` assignment is the fix.
//
// The helper is intentionally free (not a SemaContext method) so the test
// can drive it directly with a constructed `ast::Param` carrying a non-
// empty `modifier` (the four synthesized interfaces' parameters all carry
// no modifier in the spec, so reading them through the helper would always
// see "" — which is correct, but observationally equivalent to a missing
// assignment). The test constructs an `ast::Param` with `modifier = "out"`
// and asserts the symbol carries it through: pre-fix the helper would
// leave `ps->modifier` default-empty (FAIL), post-fix it propagates the
// modifier (PASS).
inline ParameterSymbol* buildBuiltinInterfaceParamSymbol(
    SemaContext& ctx,
    const ast::Param& param) {
    auto* ps = ctx.makeSymbol<ParameterSymbol>();
    ps->name = param.name;
    // per §22.3/§22.4 (v0.268, #3308) — populate the formal modifier from
    // the synthesized ast::Param so downstream codegen (#2641's
    // registerOutVarStringRelease) reads the modifier from the SYMBOL
    // rather than falling back to the AST. Today the four synthesized
    // builtin interfaces' parameters carry no spec-side modifier, so the
    // value is empty; the assignment closes the seam gap.
    ps->modifier = param.modifier;
    // per §22.4/#1585 (v0.268, #3313) — populate the `when true`/`when
    // false` out-nullability postcondition from the synthesized
    // ast::Param so the caller-side narrowing (narrowFromOutPostcond)
    // sees the same postcondition path #1 (~line 1216) writes. Today
    // the four synthesized interfaces carry no spec-side postcondition,
    // so the value defaults to None; the assignment closes the parallel
    // seam gap mirrored by #3308.
    ps->outNullPostcond = param.outNullPostcond;
    ps->declType = param.type.get();
    return ps;
}

inline TypeSymbol* SemaContext::builtinInterfaceSym(std::string_view name) {
    // §31.4 (v0.360, #8414): the built-in failure marker
    //
    //     public interface IFailure
    //     end IFailure;
    //
    // "It declares no members and is matched by identity", in module System.
    // A real, non-generic, memberless Interface TypeSymbol, so a class can list
    // it (it lands in `baseTypes`), an interface can extend it, a catch arm /
    // `is` / `as` can name it, and `where TEx: Exception, IFailure` resolves
    // as a bound — all by identity with this one cached symbol, exactly as the
    // other synthesized built-in interfaces below. No itable slots: it has no
    // members.
    if (name == "IFailure") {
        auto key = std::string(name);
        auto it = builtinInterfaceCache_.find(key);
        if (it != builtinInterfaceCache_.end()) return it->second;
        auto typeDecl = std::make_unique<ast::TypeDecl>();
        typeDecl->kind = ast::TypeDeclKind::Interface;
        typeDecl->visibility = ast::Visibility::Public;
        typeDecl->name = "IFailure";
        ast::TypeDecl* tdRaw = typeDecl.get();
        builtinInterfaceAst_.push_back(std::move(typeDecl));
        auto* ts = makeSymbol<TypeSymbol>();
        ts->kind = ast::TypeDeclKind::Interface;
        ts->name = tdRaw->name;
        ts->visibility = ast::Visibility::Public;
        ts->decl = tdRaw;
        ts->isSynthesizedBuiltinInterface = true;
        ts->moduleName = "System";
        builtinInterfaceCache_[key] = ts;
        return ts;
    }
    // stdlib §2.19 / spec §11.8 (v0.176, #807): the static-abstraction
    // interfaces INumber<T> / ISteppable<T> / IParsable<T>. All members are
    // STATIC (abstract-only static methods + static operators, §11.8), so —
    // unlike the instance-member builtin interfaces below — they contribute
    // NO itable slots (declareVtables Pass 0 excludes statics/operators).
    // They exist as real Interface TypeSymbols so that:
    //   • `class Meters: INumber<Meters>` resolves and lands in baseTypes,
    //   • `where T: INumber<T>` resolves as a constraint bound,
    //   • the §11.8 conformance check and T.Member dispatch read the member
    //     signatures (each backed by a real abstract ast node).
    // The member sets are the §2.19 declarations verbatim.
    if (name == "INumber" || name == "ISteppable" || name == "IParsable") {
        auto key = std::string(name);
        auto it = builtinInterfaceCache_.find(key);
        if (it != builtinInterfaceCache_.end()) return it->second;

        // One member spec: a static method (isOp=false, name) or a static
        // operator (isOp=true, token). Type spellings admitted: "T", "T?",
        // "bool", "long", "string" — the §2.19 surface.
        struct SParam {
            const char* pname;
            const char* type;
            const char* mod;
            // §22.4/#1585 (stdlib §1): a shape-(a) Try out-parameter's
            // `when true` nullability postcondition, or None when absent.
            ast::OutNullWhen postcond = ast::OutNullWhen::None;
        };
        struct SMember {
            bool isOp;
            const char* nameOrToken;
            std::vector<SParam> params;
            const char* ret;
            // §28.1 / §11.8 (v0.196, #2048): the producer members of these
            // static-abstraction interfaces declare `owned T` per stdlib §2.19
            // — at a class/interface conformer the marker is the explicit
            // ownership transfer; at a value/runtime-managed conformer the
            // substitution ERASES the marker (the per-instantiation erasure of
            // §28.1). The matching logic accounts for both.
            bool retOwned = false;
        };
        std::vector<SMember> smembers;
        if (name == "INumber") {
            smembers = {
                {false, "Zero", {}, "T", true},
                {false, "One",  {}, "T", true},
                {true,  "+", {{"a", "T", ""}, {"b", "T", ""}}, "T", true},
                {true,  "-", {{"a", "T", ""}, {"b", "T", ""}}, "T", true},
                {true,  "*", {{"a", "T", ""}, {"b", "T", ""}}, "T", true},
                {true,  "/", {{"a", "T", ""}, {"b", "T", ""}}, "T", true},
                {true,  "<", {{"a", "T", ""}, {"b", "T", ""}}, "bool", false},
            };
        } else if (name == "ISteppable") {
            smembers = {
                {false, "Step", {{"value", "T", ""}, {"by", "long", ""}}, "T", true},
                {true,  "<", {{"a", "T", ""}, {"b", "T", ""}}, "bool", false},
            };
        } else {  // IParsable
            // stdlib §1 / §2.19: `TryParse` is a shape-(a) Try — its `out`
            // parameter is `T?` and carries the `when true` nullability
            // postcondition (elided from the stdlib listing for brevity but
            // normative for "the §11.8 `TryParse` companions"). Without it the
            // §22.4 caller narrowing never fires for the generic `T.TryParse`
            // bridge, so `if T.TryParse(s, out var v) then … return v; end`
            // wrongly sees `v` as still-nullable `T?` (regression from #1597,
            // which correctly stopped stripping the `?` off the recipient).
            smembers = {
                {false, "Parse", {{"s", "string", ""}}, "T", true},
                {false, "TryParse",
                 {{"s", "string", ""},
                  {"value", "T?", "out", ast::OutNullWhen::WhenTrue}},
                 "bool", false},
            };
        }

        // Build one ast::Type node for a spelling, returning the raw node.
        auto typeDecl = std::make_unique<ast::TypeDecl>();
        typeDecl->kind = ast::TypeDeclKind::Interface;
        typeDecl->visibility = ast::Visibility::Public;
        typeDecl->name = name == "INumber" ? "INumber"
                        : name == "ISteppable" ? "ISteppable" : "IParsable";
        typeDecl->genericParams.push_back(ast::GenericParam{"", "T"});
        auto makeTypeNode = [&](const char* spelling) -> std::unique_ptr<ast::Type> {
            auto t = std::make_unique<ast::Type>();
            t->kind = ast::TypeKind::Named;
            t->name = std::make_unique<ast::QualifiedName>();
            std::string_view sp(spelling);
            if (sp == "T?") {
                t->name->parts.push_back("T");
                t->nullable = true;
            } else {
                t->name->parts.push_back(sp);
            }
            return t;
        };
        // Pre-resolve a node: primitives → the cached primitive TypeRef;
        // `T`/`T?` → a declaration-less Named TypeRef carrying the node (so
        // the §11.8 substitution machinery keys off astNode->name).
        auto preResolve = [&](ast::Type* node) {
            std::string_view n = node->name->parts[0];
            PrimitiveType p = PrimitiveType::None;
            if (n == "bool") p = PrimitiveType::Bool;
            else if (n == "long") p = PrimitiveType::Long;
            else if (n == "string") p = PrimitiveType::String;
            if (p != PrimitiveType::None) {
                setResolvedType(node, primitiveTypeRef(p, false));
            } else {
                TypeRef* tr = makeTypeRef();
                tr->kind = TypeRef::Kind::Named;
                tr->astNode = node;
                tr->nullable = node->nullable;
                setResolvedType(node, tr);
            }
        };
        // Raw AST pointers, parallel to smembers, to back the symbols.
        struct RawM {
            ast::Member* m;
            std::vector<ast::Type*> paramTypes;
        };
        std::vector<RawM> raws;
        for (const auto& sm : smembers) {
            RawM rm;
            if (sm.isOp) {
                auto od = std::make_unique<ast::OperatorDecl>();
                od->visibility = ast::Visibility::None;  // implicit public
                od->opToken = sm.nameOrToken;
                od->bodyKind = ast::MethodBodyKind::Abstract;
                for (const auto& sp : sm.params) {
                    ast::Param p;
                    p.name = sp.pname;
                    p.modifier = sp.mod;
                    p.type = makeTypeNode(sp.type);
                    preResolve(p.type.get());
                    rm.paramTypes.push_back(p.type.get());
                    od->params.push_back(std::move(p));
                }
                od->returnType = makeTypeNode(sm.ret);
                od->returnOwned = sm.retOwned;  // §28.1/§11.8 v0.196 (#2048)
                preResolve(od->returnType.get());
                rm.m = od.get();
                typeDecl->members.push_back(std::move(od));
            } else {
                auto md = std::make_unique<ast::MethodDecl>();
                md->visibility = ast::Visibility::None;  // implicit public
                md->modifiers.push_back("static");       // per §11.8
                md->name = sm.nameOrToken;
                md->bodyKind = ast::MethodBodyKind::Abstract;
                for (const auto& sp : sm.params) {
                    ast::Param p;
                    p.name = sp.pname;
                    p.modifier = sp.mod;
                    p.outNullPostcond = sp.postcond;  // §22.4/#1585
                    p.type = makeTypeNode(sp.type);
                    preResolve(p.type.get());
                    rm.paramTypes.push_back(p.type.get());
                    md->params.push_back(std::move(p));
                }
                md->returnType = makeTypeNode(sm.ret);
                md->returnOwned = sm.retOwned;  // §28.1/§11.8 v0.196 (#2048)
                preResolve(md->returnType.get());
                rm.m = md.get();
                typeDecl->members.push_back(std::move(md));
            }
            raws.push_back(std::move(rm));
        }
        ast::TypeDecl* tdRaw = typeDecl.get();
        builtinInterfaceAst_.push_back(std::move(typeDecl));

        auto* ts = makeSymbol<TypeSymbol>();
        ts->kind = ast::TypeDeclKind::Interface;
        ts->name = tdRaw->name;
        ts->visibility = ast::Visibility::Public;
        ts->decl = tdRaw;
        auto* tparam = makeSymbol<GenericParamSymbol>();
        tparam->name = "T";
        ts->genericParams.push_back(tparam);
        // fix #10463 (§2.8.3 rule 3, v0.361): the generic arity, as the
        // symbol's own field — every site that fills `genericParams` fills
        // this with the same count.
        ts->genericArity = ts->genericParams.size();
        for (std::size_t i = 0; i < smembers.size(); ++i) {
            const SMember& sm = smembers[i];
            const RawM& rm = raws[i];
            auto* ms = makeSymbol<MethodSymbol>();
            ms->name = sm.nameOrToken;
            ms->visibility = ast::Visibility::Public;
            ms->parent = ts;
            ms->decl = rm.m;
            if (sm.isOp) {
                ms->isOperator = true;
                ms->operatorToken = sm.nameOrToken;
            } else {
                ms->modifiers.push_back("static");
            }
            for (std::size_t p = 0; p < sm.params.size(); ++p) {
                auto* ps = makeSymbol<ParameterSymbol>();
                ps->name = sm.params[p].pname;
                ps->modifier = sm.params[p].mod;
                // §22.4/#1585 (stdlib §1): carry the out-nullability
                // postcondition onto the symbol the caller-side narrowing
                // (narrowFromOutPostcond) reads for the `T.TryParse` bridge.
                ps->outNullPostcond = sm.params[p].postcond;
                ps->declType = rm.paramTypes[p];
                ms->params.push_back(ps);
            }
            ts->members.push_back(ms);
        }
        // #3139: mark the synthesized identity, so `declaresBuiltinInterface`
        // can tell a base that names one of these from a USER type of the same
        // name without a second hand-listed copy of the name set.
        ts->isSynthesizedBuiltinInterface = true;
        // fix #3543 (§2.8.3 rule 3, v0.286): populate the owning module so
        // `mangledTypeName` renders the head descriptor `td$<I>` qualified.
        // Without this, the head `td$IComparable` is a bare weak LinkOnceODR
        // global whose name cannot distinguish two linked modules that each
        // name a same-named user type `IComparable` (LinkOnceODR ODR-merges by
        // name; the resulting ambiguity was filed for issue #3543).
        ts->moduleName = "System";
        builtinInterfaceCache_[key] = ts;
        return ts;
    }

    // Per-method contract spec. Every parameter is the generic `T` (the only
    // shape the three builtin interfaces need); paramNames give the spec-faithful
    // names. retName/retPrim must agree so the pre-resolved return node matches
    // methodFnType's lowering.
    //
    // selfSpanParams (fix #5097 follow-up, §4.16/§11.2, v0.307): stdlib §4.16's
    // `IReadOnlySpan<T>.SequenceEqual(other: IReadOnlySpan<T>)` — unlike every
    // other synthesized-interface parameter — is NOT the bare element type `T`;
    // it is the INTERFACE'S OWN instantiation. Before #5097, every synthesized
    // param's declType went unresolved (null), so `checkArgsAgainstParams`
    // skipped the §5.1 check outright and this modeling gap was silent. #5097
    // resolved the bare-`T` param node for every synthesized method so
    // `checkAbstractImplementations`'s own per-parameter check could run — which
    // is correct for `IndexOf(item: T)`/`Contains(item: T)`/`Equals`/`CompareTo`
    // (all genuinely `T`), but for `SequenceEqual` it now substitutes `T` to the
    // element type instead of `IReadOnlySpan<T>`, so a well-typed
    // `IReadOnlySpan<int>.SequenceEqual(other: IReadOnlySpan<int>)` call is
    // compared against a formal of plain `int` and wrongly rejected (§5.1). This
    // set names the params (by index within their method, 0-based) whose type
    // must be built as `IReadOnlySpan<T>` rather than bare `T`.
    struct MethodSpec {
        const char* methodName;
        const char* retName;
        PrimitiveType retPrim;
        std::vector<const char*> paramNames;  // each parameter has type `T`
        std::vector<std::size_t> selfSpanParams = {};  // indices typed `IReadOnlySpan<T>`
    };
    // PropSpec: a named property or read-only indexer on a builtin interface.
    // retPrim == PrimitiveType::None means generic T return (indexer); the
    // pre-resolution step is skipped and lowerIndexerGet recovers the concrete
    // element type from the receiver's genericArgs at use time.
    // propName == nullptr signals the indexer form; indexParamName is the index
    // parameter name (type fixed to `int`).
    struct PropSpec {
        const char* propName;       // null for the indexer form
        const char* retName;        // "int", "bool", or "T" for indexer
        PrimitiveType retPrim;      // PrimitiveType::None for generic T
        bool isIndexer;
        const char* indexParamName; // "i" for the indexer; nullptr otherwise
    };
    std::vector<MethodSpec> methods;
    std::vector<PropSpec>   props;
    const char* ifaceName = nullptr;
    if (name == "IComparable") {
        ifaceName = "IComparable";
        methods = {{"CompareTo", "int", PrimitiveType::Int, {"other"}}};
    } else if (name == "IEquatable") {
        ifaceName = "IEquatable";
        methods = {{"Equals", "bool", PrimitiveType::Bool, {"other"}}};
    } else if (name == "IEqualityComparer") {
        ifaceName = "IEqualityComparer";
        methods = {{"Equals", "bool", PrimitiveType::Bool, {"a", "b"}},
                   {"GetHashCode", "int", PrimitiveType::Int, {"value"}}};
    } else if (name == "IReadOnlySpan") {
        // §4.16 (#970): read-only span interface. Methods use generic T params
        // (erased to i32 in the itable ABI); the span box thunk ABI and the
        // needsConcrete fix in lowerCallOnInterface reconcile the i32↔ptr
        // mismatch for non-int element types at dispatch time. SequenceEqual
        // uses T as well — the caller always passes a boxed IReadOnlySpan<T>
        // (ptr), which needsConcrete adjusts from the declared i32 width.
        ifaceName = "IReadOnlySpan";
        methods = {{"IndexOf",       "int",  PrimitiveType::Int,  {"item"}},
                   {"Contains",      "bool", PrimitiveType::Bool, {"item"}},
                   {"SequenceEqual", "bool", PrimitiveType::Bool, {"other"},
                    /*selfSpanParams=*/{0}}};
        props   = {{"Length",  "int",  PrimitiveType::Int,  /*isIndexer=*/false, nullptr},
                   {"IsEmpty", "bool", PrimitiveType::Bool, /*isIndexer=*/false, nullptr},
                   {nullptr,   "T",    PrimitiveType::None, /*isIndexer=*/true,  "i"}};
    } else {
        return nullptr;
    }

    auto key = std::string(name);
    auto it = builtinInterfaceCache_.find(key);
    if (it != builtinInterfaceCache_.end()) return it->second;

    // ── AST nodes (owned, transitively, by builtinInterfaceAst_) ───────────────
    auto typeDecl = std::make_unique<ast::TypeDecl>();
    typeDecl->kind = ast::TypeDeclKind::Interface;
    typeDecl->visibility = ast::Visibility::Public;
    typeDecl->name = ifaceName;  // string-literal string_view (stable)
    typeDecl->genericParams.push_back(ast::GenericParam{/*variance=*/"", "T"});

    // Build one abstract MethodDecl per contract member, remembering the raw
    // return-type node (to pre-resolve) and each raw param-type node (to back the
    // ParameterSymbol::declType) before the decls are moved into typeDecl.
    struct RawMethod {
        ast::MethodDecl* md;
        ast::Type* ret;
        std::vector<ast::Type*> paramTypes;
        // For a `selfSpanParams` index, the inner `T` node nested inside the
        // `IReadOnlySpan<T>` param type's genericArgs (nullptr otherwise) —
        // the node `bareT`'s astNode must key off, NOT the outer param type
        // node (which names "IReadOnlySpan", not "T").
        std::vector<ast::Type*> selfSpanElemTypes;
    };
    std::vector<RawMethod> raws;
    for (const auto& spec : methods) {
        auto methodDecl = std::make_unique<ast::MethodDecl>();
        methodDecl->visibility = ast::Visibility::Public;
        methodDecl->name = spec.methodName;
        methodDecl->bodyKind = ast::MethodBodyKind::Abstract;
        auto retType = std::make_unique<ast::Type>();
        retType->kind = ast::TypeKind::Named;
        retType->name = std::make_unique<ast::QualifiedName>();
        retType->name->parts.push_back(spec.retName);
        methodDecl->returnType = std::move(retType);
        RawMethod rm;
        rm.ret = methodDecl->returnType.get();
        for (std::size_t pi = 0; pi < spec.paramNames.size(); ++pi) {
            const char* pname = spec.paramNames[pi];
            ast::Param param;
            param.name = pname;
            auto paramType = std::make_unique<ast::Type>();
            paramType->kind = ast::TypeKind::Named;
            paramType->name = std::make_unique<ast::QualifiedName>();
            // fix #5097 follow-up (§4.16/§11.2, v0.307): a `selfSpanParams`
            // index (currently only `SequenceEqual`'s `other`) is typed
            // `IReadOnlySpan<T>` — the interface's own instantiation — not
            // the bare element-type `T` every other synthesized param uses.
            bool isSelfSpan =
                std::find(spec.selfSpanParams.begin(),
                          spec.selfSpanParams.end(), pi) !=
                spec.selfSpanParams.end();
            if (isSelfSpan) {
                paramType->name->parts.push_back("IReadOnlySpan");
                auto elemArg = std::make_unique<ast::Type>();
                elemArg->kind = ast::TypeKind::Named;
                elemArg->name = std::make_unique<ast::QualifiedName>();
                elemArg->name->parts.push_back("T");
                rm.selfSpanElemTypes.push_back(elemArg.get());
                paramType->genericArgs.push_back(std::move(elemArg));
            } else {
                paramType->name->parts.push_back("T");  // generic param → substituted per use
                rm.selfSpanElemTypes.push_back(nullptr);
            }
            param.type = std::move(paramType);
            rm.paramTypes.push_back(param.type.get());
            methodDecl->params.push_back(std::move(param));
        }
        rm.md = methodDecl.get();
        raws.push_back(std::move(rm));
        typeDecl->members.push_back(std::move(methodDecl));
    }
    // Build one PropertyDecl per PropSpec (following the MethodDecls so the
    // member order matches the itable ordering: methods first, properties after).
    struct RawProp {
        ast::PropertyDecl* pd;
        ast::Type* ret;        // return-type node to pre-resolve (null = generic T)
        ast::Type* indexParam; // non-null for indexer: the `i: int` param type
    };
    std::vector<RawProp> rawProps;
    for (const auto& pspec : props) {
        auto propDecl = std::make_unique<ast::PropertyDecl>();
        propDecl->visibility = ast::Visibility::Public;
        if (pspec.propName) propDecl->name = pspec.propName;
        propDecl->bodyKind = ast::PropertyBodyKind::Auto; // placeholder; interface has no body
        propDecl->modifiers.push_back("readonly"); // per §4.16: all IReadOnlySpan props are read-only
        auto retType = std::make_unique<ast::Type>();
        retType->kind = ast::TypeKind::Named;
        retType->name = std::make_unique<ast::QualifiedName>();
        retType->name->parts.push_back(pspec.retName);  // "int"/"bool"/"T"
        propDecl->type = std::move(retType);
        propDecl->isIndexer = pspec.isIndexer;
        RawProp rp;
        rp.ret = propDecl->type.get();
        rp.indexParam = nullptr;
        if (pspec.isIndexer && pspec.indexParamName) {
            ast::Param idxPar;
            idxPar.name = pspec.indexParamName;
            auto idxTy = std::make_unique<ast::Type>();
            idxTy->kind = ast::TypeKind::Named;
            idxTy->name = std::make_unique<ast::QualifiedName>();
            idxTy->name->parts.push_back("int");
            rp.indexParam = idxTy.get();
            idxPar.type = std::move(idxTy);
            propDecl->indexerParams.push_back(std::move(idxPar));
        }
        rp.pd = propDecl.get();
        rawProps.push_back(rp);
        typeDecl->members.push_back(std::move(propDecl));
    }
    ast::TypeDecl* tdRaw = typeDecl.get();
    builtinInterfaceAst_.push_back(std::move(typeDecl));

    // ── Symbols (via makeSymbol → land in symbols_, so codegen picks them up) ──
    auto* ts = makeSymbol<TypeSymbol>();
    ts->kind = ast::TypeDeclKind::Interface;
    ts->name = ifaceName;
    ts->visibility = ast::Visibility::Public;
    ts->decl = tdRaw;
    auto* tparam = makeSymbol<GenericParamSymbol>();
    tparam->name = "T";
    ts->genericParams.push_back(tparam);
    // fix #10463 (§2.8.3 rule 3, v0.361): the generic arity, as the symbol's
    // own field — every site that fills `genericParams` fills this with the
    // same count.
    ts->genericArity = ts->genericParams.size();
    for (std::size_t i = 0; i < methods.size(); ++i) {
        const MethodSpec& spec = methods[i];
        const RawMethod& rm = raws[i];
        auto* ms = makeSymbol<MethodSymbol>();
        ms->name = spec.methodName;
        ms->visibility = ast::Visibility::Public;
        ms->parent = ts;
        ms->decl = rm.md;
        for (std::size_t p = 0; p < spec.paramNames.size(); ++p) {
            ms->params.push_back(
                buildBuiltinInterfaceParamSymbol(*this, rm.md->params[p]));
            // fix #5097 (§11.2 / §12.5, v0.307): every synthesized builtin-
            // interface parameter is the interface's own generic `T` (see the
            // comment above `MethodSpec`), but unlike the return-type node
            // below, the param-type node was never pre-resolved — only the
            // return type went through `setResolvedType`. checkAbstractImplementations'
            // §11.2 per-obligation parameter-type check reads
            // `resolvedOf(ip->declType)`, got null for every builtin-interface
            // obligation, and silently `continue`d — so a witness was matched
            // by NAME + ARITY ONLY for IEquatable<T>/IComparable<T>/
            // IEqualityComparer<T>: `Equals(other: Point)` was accepted as the
            // witness for `IEquatable<int>.Equals(int)`, and codegen dispatched
            // an `int` argument into a function expecting a `Point`. Resolve
            // the bare `T` here exactly as `Resolver::resolveNamed` resolves an
            // ordinary user-declared generic parameter reference (Named,
            // `declaration == nullptr`, `astNode` set so `headName()` reads
            // "T") so the substitution machinery in
            // `checkAbstractImplementations::substTypeRef` (which keys off
            // `!d->declaration && !d->headName().empty()`) treats it exactly
            // like a user interface's bare `T` and substitutes it per
            // obligation instead of comparing against an unresolved null.
            bool isSelfSpan =
                std::find(spec.selfSpanParams.begin(),
                          spec.selfSpanParams.end(), p) !=
                spec.selfSpanParams.end();
            if (isSelfSpan) {
                // fix #5097 follow-up (§4.16/§11.2, v0.307): `other`'s
                // resolved type is `IReadOnlySpan<T>` itself — a Named
                // TypeRef whose declaration IS this interface (so it
                // conforms/assigns exactly like an ordinary
                // `IReadOnlySpan<int>`-typed value), carrying a bare-`T`
                // TypeRef (keyed to the INNER `T` node nested inside the
                // param's `IReadOnlySpan<T>` AST, not the outer node — whose
                // headName is "IReadOnlySpan", not "T" — so substitution can
                // find it) as its sole generic argument, resolving the
                // element type per call site instead of leaving `T` bare.
                TypeRef* innerT = makeTypeRef();
                innerT->kind = TypeRef::Kind::Named;
                innerT->declaration = nullptr;
                innerT->astNode = rm.selfSpanElemTypes[p];
                innerT->nullable = rm.selfSpanElemTypes[p]->nullable;
                TypeRef* selfSpanRef = makeTypeRef();
                selfSpanRef->kind = TypeRef::Kind::Named;
                selfSpanRef->declaration = ts;
                selfSpanRef->astNode = rm.paramTypes[p];
                selfSpanRef->nullable = rm.paramTypes[p]->nullable;
                selfSpanRef->genericArgs.push_back(innerT);
                setResolvedType(rm.paramTypes[p], selfSpanRef);
            } else {
                TypeRef* bareT = makeTypeRef();
                bareT->kind = TypeRef::Kind::Named;
                bareT->declaration = nullptr;
                bareT->astNode = rm.paramTypes[p];
                bareT->nullable = rm.paramTypes[p]->nullable;
                setResolvedType(rm.paramTypes[p], bareT);
            }
        }
        ts->members.push_back(ms);

        // The return-type node must resolve to int/bool so methodFnType's
        // lowerType(returnType) yields i32/i1, matching the implementing class's
        // method signature (else the itable fnTy disagrees — risk #3).
        setResolvedType(rm.ret, primitiveTypeRef(spec.retPrim, false));
    }
    // Build one PropertySymbol per PropSpec. These land in ts->members after the
    // MethodSymbols so the itable ordering (methods, then properties) matches
    // declareVtables Pass 0 which walks members in the same order.
    for (std::size_t j = 0; j < props.size(); ++j) {
        const PropSpec& pspec = props[j];
        const RawProp&  rp    = rawProps[j];
        auto* ps = makeSymbol<PropertySymbol>();
        ps->name = pspec.propName ? std::string_view(pspec.propName)
                                  : std::string_view();
        ps->visibility = ast::Visibility::Public;
        ps->parent = ts;
        ps->decl   = rp.pd;
        ps->isIndexer = pspec.isIndexer;
        if (pspec.isIndexer && pspec.indexParamName && rp.indexParam) {
            auto* ip = makeSymbol<ParameterSymbol>();
            ip->name = pspec.indexParamName;
            ip->declType = rp.indexParam;
            ps->indexerParams.push_back(ip);
        }
        ts->members.push_back(ps);
        // Pre-resolve non-generic property return types to their concrete LLVM
        // type. PrimitiveType::None signals generic T (indexer); that stays
        // unresolved so lowerIndexerGet can recover the concrete element type
        // from the receiver's genericArgs[0] at each use site.
        if (pspec.retPrim != PrimitiveType::None)
            setResolvedType(rp.ret, primitiveTypeRef(pspec.retPrim, false));
    }

    // #3139: see the sibling assignment in the §11.8 branch above.
    ts->isSynthesizedBuiltinInterface = true;
    // fix #3543 (§2.8.3 rule 3, v0.286): populate the owning module so
    // `mangledTypeName` renders the head descriptor `td$<I>` qualified.
    // IComparable / IEquatable live in `System`; IReadOnlySpan lives in
    // `System` (auto-imported stdlib §2 / §4.16); IEqualityComparer lives in
    // `System.Collections.Generic` (stdlib §4.5). Without this, the head
    // `td$IComparable` was a bare weak LinkOnceODR global whose name could
    // not distinguish two linked modules that each name a same-named user
    // type (issue #3543). The two arms share the same fix premise — a
    // synthesized iface's `moduleName` is empty by construction, but the
    // ODR-merging linker needs the module qualifier to be a name-stable
    // unique identity.
    ts->moduleName = (name == "IEqualityComparer") ? "System.Collections.Generic"
                                                  : "System";
    builtinInterfaceCache_[key] = ts;
    return ts;
}

} // namespace bezel::sema
