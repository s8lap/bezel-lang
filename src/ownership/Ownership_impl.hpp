#pragma once

// Private implementation header for the per-method ownership analyzer
// (cf. codegen/LlvmBackend_impl.hpp).
//
// Declares the `MethodOwnership` worker class whose method definitions are
// distributed across Ownership.cpp and Ownership_Checks.cpp. This header is
// included ONLY by those implementation files; the public surface stays in
// Ownership.hpp (checkOwnership). Keeping the class out of the public header
// preserves the encapsulation the previous anonymous-namespace placement
// gave, while allowing the definitions to live in separately-compiled units.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <set>
#include <vector>

#include "ast/Node.hpp"
#include "flow/CFG.hpp"
#include "ownership/FieldPaths.hpp"
#include "ownership/OwnershipState.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"

namespace bezel::common {
struct RecordSubstEnv;  // §9.7/#2145 instantiation-site substitution env
                        // (common/OwnershipFacts.hpp); pointer-only here
}  // namespace bezel::common

namespace bezel::sema {
struct RecordedTypeInstantiation;  // sema/TypeInstantiationSites.hpp (#6767)
}  // namespace bezel::sema

namespace bezel::ownership {

// The values that a function-typed binding may hold, in source order; the null
// one is what the caller passed for a parameter.
struct FunctionValueOrder {
    bool operator()(const ast::Expr* a, const ast::Expr* b) const;
};
using FunctionValues = std::set<const ast::Expr*, FunctionValueOrder>;

// fix #6767 (§9.4, §3.6 rule 2, v0.359): one member of a GENERIC record whose
// body forms a closure over `this` at a §28.3 sink (returned, or stored in a
// field, property, indexer or collection, or written through an `out`/`ref`
// parameter) where the record's declaration holds no borrow — its components
// typed by a type parameter. §9.4: "For a generic value kind both counts are
// read at each instantiation (§3.6 rule 2)", so whether the closure's copy of
// the receiver carries a borrow is a property of each constructed type, and
// §3.6 rule 2 makes it "a requirement of the constructed type, checked at
// every site that names it whether or not the program reaches that member".
// The member bodies record these while the pass runs; checkOwnership joins
// them against the recorded instantiation sites at its end
// (MethodOwnership::checkGenericReceiverCaptureInstantiations).
struct GenericReceiverCaptureObligation {
    const sema::TypeSymbol* record = nullptr;  // the generic record
    std::string member;    // the member whose body forms the closure
    std::string what;      // the sink, worded as reportReceiverCaptureAtSink
    std::string capture;   // `this` / `base` / the implicit-`this` member
    SourceLocation loc;    // the capturing identifier
    const ast::IdentifierExpr* id = nullptr;  // dedup key (a body may be
                                              // walked more than once)
    // fix #9293 fix-forward 2 (§9.4, §3.6 rule 2, §28.14, v0.361): TRUE for
    // the §28.14 caller-side ADMISSION's obligation, not the §28.3 sink
    // rule's: a closure over the receiver of a generic record, passed to a
    // `scoped` parameter whose bounding object resolves to nothing, is
    // capture-free exactly at the instantiations whose receiver value holds
    // no borrow. Joined by checkGenericScopedAdmissionInstantiations; `what`
    // is unused.
    bool scopedAdmission = false;
    // §36.5 clause 4: the type, over `record`'s type parameters, of a plain
    // parameter that the closure captures in place of the receiver. Whether it
    // holds a borrow is counted per instantiation.
    sema::TypeRef* parameterType = nullptr;
};
// The collector checkOwnership installs for the duration of one pass (null
// outside one: a MethodOwnership run elsewhere records nothing).
std::vector<GenericReceiverCaptureObligation>*
activeGenericReceiverCaptureObligations();
void setActiveGenericReceiverCaptureObligations(
    std::vector<GenericReceiverCaptureObligation>* sink);
// §9.7, §3.6 rule 2: a static method that returns `new Rec<T>(a)` over an
// `owned a: T` returns a borrow of `a` where `T` is a class, and a copy of it
// where `T` is a value. The body and the calls are met at the end of the pass.
struct GenericOwnedLoans {
    // The parameters whose value the returned record holds.
    std::unordered_map<const ast::MethodDecl*, std::unordered_set<std::size_t>>
        held;
    struct Call {
        const ast::MethodDecl* callee;
        std::size_t parameter;
        SourceLocation loc;
    };
    std::vector<Call> classCalls;
};
extern thread_local GenericOwnedLoans* tlGenericOwnedLoans;

// fix #7483 (§15.3 *Parameter passing* / §22.3, v0.355): is this formal's
// DECLARED TYPE a MOVE-ONLY VALUE TYPE — the owning inline array
// (`[N owned]T` / `[N owned]T?`, §15.1.1) or the owning-classified choice
// (§35.4)?
//
// §15.3, verbatim: "A parameter declared `(owned x: V)` is identical to plain
// `(x: V)` for a move-only V; the modifier is admitted for documentation but
// is redundant. The redundancy reaches the **call site**: at either parameter
// spelling the argument is written **unmarked** — `Take(arr)`, not
// `Take(move arr)` … The position is [K3.12]'s marker-free store into an
// owning location, not [K3.3]'s marked `owned` argument: [§22.3]'s marker
// disambiguates borrow from transfer, and a move-only value has no borrow
// reading to disambiguate, so `move` at such an argument is rejected as at any
// marker-free position ([§28.8.1])."
//
// ⇒ AT THE CALL SITE an `owned` formal of a move-only value type is NOT an
// `owned` SINK: it is the plain by-value-move parameter §15.3 describes. The
// argument is written UNMARKED, and a `move` marker there is rejected.
//
// WHY THIS PREDICATE LIVES HERE AND NOT IN THE RESERVED CALLER. Every
// owned-sink decision in the ownership pass reads the formal's modifier
// through `CalleeFormals::modifier` — `isImplicitOwned` (the bare-statement
// call's sink test), `recordMovesInArgs` (the LocalDecl-initializer /
// assignment-RHS twin), the §22.3 marker checks and the `out owned` /
// `scoped` arms. Hiding the REDUNDANT `owned` marker AT THIS ACCESSOR makes
// every one of them answer "not an owned sink" for a move-only formal, so
// the two sites cannot disagree (§15.3's call-site rule is ONE rule).
//
// CTX-FREE BY CONSTRUCTION. `CalleeFormals` carries no `SemaContext`, so the
// classification reads the AST node (`ast::Type::arrayOwned` — §15.1.1's
// `owned` modifier, the STRUCTURAL fact §15.3 says decides move-only
// membership) and, for an IMPORTED formal, the already-resolved `TypeRef`
// (`arrayOwned` again, and the choice declaration's `owned` payload markers).
// The OWNING-CHOICE arm reads the declaration's case payloads directly
// (§35.4: a choice is owning when a case payload carries the `owned`
// marker) — the same structural fact `common::classifyChoiceType` reads, so
// the two agree on every non-generic choice.
//
// THE CHOICE ARM IS CONSERVATIVE: a generic choice (one whose owning-ness
// depends on the §28.1 per-instantiation erasure oracle) is NOT claimed here
// — the predicate answers "no", so the call site keeps the §22.3 marker rule
// for it, exactly as today. A false "no" never over-accepts; only a false
// "yes" could, and the structural facts read here are the spec's own.
// // per §15.3, §22.3, §28.8.1, §35.4, fix #7483
inline bool formalIsMoveOnlyValued(const ast::Type* declTy,
                                   const sema::TypeRef* resolvedTy) {
    // §15.1.1 / §15.3: the owning inline array — `[N owned]T` / `[N owned]T?`.
    // The AST node carries the `owned` modifier (`arrayOwned`); the resolved
    // TypeRef carries the same flag for an IMPORTED formal.
    if (declTy && declTy->kind == ast::TypeKind::InlineArray &&
        declTy->arrayOwned)
        return true;
    if (resolvedTy &&
        resolvedTy->kind == sema::TypeRef::Kind::InlineArray &&
        resolvedTy->arrayOwned)
        return true;
    // §35.4: the owning-classified choice — a case payload marked `owned`.
    if (!resolvedTy || resolvedTy->kind != sema::TypeRef::Kind::Named ||
        !resolvedTy->declaration)
        return false;
    const sema::TypeSymbol* ts = resolvedTy->declaration;
    const ast::TypeDecl* td =
        // SEAM-DEBT: #7483 the owning-choice probe reads the resolved type
        // symbol's own declaration; an IMPORTED type has none, so the probe
        // answers "not an owning choice" - the pre-#7483 answer.
        ts->decl ? dynamic_cast<const ast::TypeDecl*>(ts->decl) : nullptr;
    if (!td || td->kind != ast::TypeDeclKind::Choice) return false;
    // A GENERIC choice's owning-ness is per-instantiation (§3.6 rule 2,
    // §28.1's erasure oracle) and needs the SemaContext this view does not
    // carry — leave it to the `owned`-marker rule (the pre-#7483 answer).
    if (!td->genericParams.empty()) return false;
    for (const ast::ChoiceCase& cc : td->choiceCases)
        for (const ast::Param& p : cc.payload)
            if (p.modifier == "owned") return true;
    return false;
}

inline bool isFunctionTyped(const sema::Symbol& sym) {
    const auto* local = dynamic_cast<const sema::LocalSymbol*>(&sym);
    return local && local->declType &&
           local->declType->kind == sema::TypeRef::Kind::Function;
}

// §22.10 / §22.3 / §2.5 (#1627, #2659, #3176): a resolved CALLEE's formal list,
// abstracted over every source one can have — a local `ast::Param` vector (a
// user constructor, a method, an `operator`, a class primary constructor's
// positional fields, a choice case's payload), a `ConstructorSymbol`, or a
// `MethodSymbol`. Ownership_Checks.cpp holds the full derivation and the two
// resolvers (`resolveCtorParams` / `resolveCalleeParams`); the definition lives
// here because `MethodOwnership::markOutOwnedArgsCore` takes it.
//
// The point of the view is that NO consumer open-codes
// `dynamic_cast<const ast::MethodDecl*>(sym->decl)` — that cast is null for
// every non-generic imported member, so each open-coded copy silently answered
// "this callee has no formals" across a module boundary. #2659 measured that as
// a double free on the constructor path; #3176 measured it again on the method
// path (`AddressSanitizer: heap-use-after-free`) plus a leaked `out owned`
// recipient. Every accessor here consults the AST source first and the symbol
// source second, so a member both of them describe can never get two answers.
struct CalleeFormals {
    // Local: a user `constructor(...)`'s params, or a class PRIMARY
    // constructor's positionalFields (#1627 — those live on the TypeDecl and
    // are never a ConstructorSymbol member).
    const std::vector<ast::Param>* declParams = nullptr;
    // Imported (or local-with-decl): the resolved ConstructorSymbol. Read
    // through sema::formalParamModifier / formalParamName, which prefer the
    // ast::ConstructorDecl when it exists and fall back to ParameterSymbol.
    const sema::ConstructorSymbol* ctorSym = nullptr;
    // fix #3176: the resolved MethodSymbol — an ordinary method, a free
    // function, an extension method or an `operator`. Read through the
    // MethodSymbol overloads of the same accessors, which prefer the
    // ast::MethodDecl / ast::OperatorDecl when it exists and fall back to the
    // reconstructed ParameterSymbol list, which is all an imported method has.
    const sema::MethodSymbol* methSym = nullptr;
    // fix #3141 (family F3 of umbrella #3152): a class PRIMARY constructor's
    // parameters, as the FieldSymbols they become. This is the SAME list
    // `declParams` names for a local class — a local positional FieldSymbol's
    // `posParam` points into `td->positionalFields` — reached through the
    // symbol table so that it survives an import, where there is no
    // `ast::TypeDecl` to index at all (§2.8.3 rule 4).
    std::vector<const sema::Symbol*> posFields;
    // True when the formals came from a class PRIMARY constructor rather than a
    // declared `constructor(...)`. The distinction matters for exactly one
    // consumer: a primary-ctor parameter BECOMES A FIELD, so a plain
    // function-typed one is RETAINED by the constructed object and is therefore
    // not a §28.14 "verified call-bounded" position. Every other consumer
    // deliberately treats the two alike — that unification is what #1627 and
    // #3141 are.
    bool primaryCtor = false;

    bool valid() const {
        return declParams || ctorSym || methSym || !posFields.empty();
    }
    std::size_t size() const {
        if (declParams) return declParams->size();
        if (!posFields.empty()) return posFields.size();
        if (ctorSym) return sema::formalParamCount(*ctorSym);
        return methSym ? sema::formalParamCount(*methSym) : 0;
    }
    std::string_view modifier(std::size_t i) const {
        const std::string_view m = rawModifier(i);
        // fix #7483 (§15.3 *Parameter passing* / §22.3 / §28.8.1, v0.355):
        // the `owned` marker on a MOVE-ONLY VALUE formal is REDUNDANT — "A
        // parameter declared `(owned x: V)` is identical to plain `(x: V)` for
        // a move-only V" (§15.3) — so AT THE CALL SITE the position is the
        // plain by-value-move parameter: the argument is written UNMARKED
        // (`Take(arr)`, not `Take(move arr)`), and a `move` marker there is
        // "rejected as at any marker-free position (§28.8.1)".
        //
        // The marker is hidden HERE, at the ONE accessor every owned-sink
        // decision reads, so the bare-statement call (`isImplicitOwned`), the
        // LocalDecl-initializer / assignment-RHS twin (`recordMovesInArgs`),
        // the §22.3 marker checks and the `out owned` / `scoped` arms cannot
        // disagree about whether the position takes ownership.
        if (m == "owned" &&
            formalIsMoveOnlyValued(declType(i), resolvedType(i)))
            return {};
        return m;
    }
    // The formal's modifier AS WRITTEN — the `owned` marker included. The
    // `modifier` accessor above is the CALL-SITE view (§15.3's redundancy);
    // this is the raw syntax.
    std::string_view rawModifier(std::size_t i) const {
        if (declParams) return i < declParams->size() ? (*declParams)[i].modifier
                                                      : std::string_view{};
        if (!posFields.empty()) {
            // A positional parameter's `owned` marker lives on the `ast::Param`
            // locally; the metadata carries a positional field's MODIFIERS only
            // through `MemberSymbol::modifiers`, which SymbolCollection leaves
            // empty for a local positional field — so the marker reaches the
            // wire from neither side and an imported positional field can only
            // answer "" here (#3164, filed with the fix shape). Consult the
            // Param when it carries the syntax (#2516's synthetic import Param
            // has a null `type` and no modifier), then the symbol's own list, so
            // this reader needs no change once #3164 populates it.
            if (i >= posFields.size()) return {};
            if (auto* fs =
                    dynamic_cast<const sema::FieldSymbol*>(posFields[i])) {
                if (fs->posParam && fs->posParam->type)
                    return fs->posParam->modifier;
                for (std::string_view mod : fs->modifiers)
                    if (mod == "owned") return mod;
            }
            return {};
        }
        if (ctorSym) return sema::formalParamModifier(*ctorSym, i);
        return methSym ? sema::formalParamModifier(*methSym, i)
                       : std::string_view{};
    }
    std::string_view name(std::size_t i) const {
        if (declParams)
            return i < declParams->size() ? (*declParams)[i].name
                                          : std::string_view{};
        if (!posFields.empty())
            return i < posFields.size() ? posFields[i]->name
                                        : std::string_view{};
        if (ctorSym) return sema::formalParamName(*ctorSym, i);
        return methSym ? sema::formalParamName(*methSym, i)
                       : std::string_view{};
    }
    // fix #3176: the formal's declared type, for the §28.14 gates that ask
    // "is this formal function-typed" rather than "what modifier does it
    // carry". Returns the syntactic node when a source carries one and the
    // already-resolved TypeRef otherwise (an imported formal has no
    // `ast::Type`), so a caller resolves `declType` through SemaContext and
    // falls back to `resolvedType`. Never both non-null for one formal.
    const ast::Type* declType(std::size_t i) const {
        if (declParams) return i < declParams->size()
                                   ? (*declParams)[i].type.get() : nullptr;
        if (!posFields.empty()) {
            if (i >= posFields.size()) return nullptr;
            if (auto* fs = dynamic_cast<const sema::FieldSymbol*>(posFields[i]))
                return fs->posParam ? fs->posParam->type.get() : nullptr;
            return nullptr;
        }
        if (ctorSym) return sema::formalParamDeclType(*ctorSym, i);
        return methSym ? sema::formalParamDeclType(*methSym, i) : nullptr;
    }
    const sema::TypeRef* resolvedType(std::size_t i) const {
        if (declParams || !posFields.empty()) return nullptr;
        if (ctorSym) return sema::formalParamResolvedType(*ctorSym, i);
        return methSym ? sema::formalParamResolvedType(*methSym, i) : nullptr;
    }
    // fix #3769 (§22.5 / §2.5, v0.286): this same formal list as the ONE
    // §22.5 BINDING view `ExprTC::bindArgsToParams` runs over
    // (`sema::FormalsView`, #3178/#3173). The binding facts — how many formals
    // there are, each one's NAME, and whether each MAY BE LEFT UNBOUND — are
    // exactly what an admission test needs, and `hasDefault` in particular has
    // no reader on `CalleeFormals` at all: this view is where it already lives,
    // for a local `ast::Param` list, a §22.10 positional-field list, an
    // imported `ConstructorSymbol` and a `MethodSymbol` alike. Constructing the
    // view here rather than restating those four arms is what keeps the
    // owned-sink resolver's "which constructor does this call reach?" answer
    // from drifting away from sema's "may this call omit that argument?".
    //
    // NON-OWNING, like every `FormalsView`: the returned view borrows this
    // `CalleeFormals`' `posFields` vector (and the AST/symbol lists the other
    // arms point at), so it must not outlive the `CalleeFormals` it came from.
    // The source order is the one every accessor above uses — AST first,
    // symbol second — so a formal both sources describe cannot get two answers.
    sema::FormalsView bindingView() const {
        if (declParams) return sema::FormalsView::of(*declParams);
        if (!posFields.empty()) return sema::FormalsView::of(posFields);
        if (ctorSym) return sema::FormalsView::of(*ctorSym);
        if (methSym) return sema::FormalsView::of(*methSym);
        return {};
    }
};

// §22.5 (v0.184, #1973): the parameter index the argument at source position
// `argIdx` binds to — the SAME §22.5 binding sema itself performs
// (bindArgsToParams). The owned-sink classification below must key off the
// BOUND parameter's `owned` modifier, not the argument's source position: a
// named argument `name := value` binds the parameter NAMED `name` regardless of
// where it sits, so a call that REORDERS an owned/borrow pair by name
// (`Sink(b := r, a := new R())`) otherwise mis-maps `params[pos]`. Mapping by
// source position both OVER-REJECTS a sound borrow (a borrow at the owned slot's
// source index wrongly reported as consuming) AND MISSES a consume (an owned
// binding at a borrow slot's source index never marked moved-from → the callee
// disposes it while the caller still believes it owns it → double-free / UAF).
//
// The §22.5 binding rule (bindArgsToParams): positional arguments (empty
// `.name`) precede named ones and fill parameters left-to-right — the Nth
// positional fills parameter N; a named argument fills the parameter whose name
// matches. Returns `params.size()` when a named argument matches no parameter
// (an already-diagnosed §22.5 error) — every caller treats an out-of-range
// index exactly as it treats a positional overflow (not an owned sink).
// §22.5 (v0.184, #1973 / #2659): the parameter slot argument `argIdx` binds to.
// A named argument `name := value` binds the formal NAMED `name`, wherever it
// sits, so an owned/borrow classification keyed on the source position
// mis-reads a reordered call.
//
// fix #3176: there is now ONE overload, over `CalleeFormals`. The
// `std::vector<ast::Param>` twin this replaces was identical apart from where a
// formal's name came from, and its last caller went through the view.
inline std::size_t boundParamIndex(const std::vector<ast::CallArgument>& args,
                                   std::size_t argIdx, const CalleeFormals& params) {
    const ast::CallArgument& a = args[argIdx];
    if (a.name.empty()) {
        // Positional: its parameter slot is the count of positional arguments
        // before it (for a well-formed call — positionals precede named args —
        // this equals argIdx; counting stays correct even for an already-
        // diagnosed positional-after-named ordering).
        std::size_t slot = 0;
        for (std::size_t k = 0; k < argIdx; ++k)
            if (args[k].name.empty()) ++slot;
        return slot;
    }
    for (std::size_t j = 0; j < params.size(); ++j)
        if (params.name(j) == a.name) return j;
    return params.size();
}

// §15.6: `arr[a..b]` copies the elements into a new array.
inline bool isRangeSlice(const ast::IndexExpr& read) {
    return read.indices.size() == 1 && read.indices[0].value &&
           dynamic_cast<const ast::RangeExpr*>(read.indices[0].value.get());
}

inline bool isObject(const sema::TypeRef* type) {
    return type && type->kind == sema::TypeRef::Kind::Primitive &&
           type->primitive == sema::PrimitiveType::Object;
}

// The members of the standard library that return an element of their receiver.
inline bool isElementReadMember(std::string_view name) {
    static constexpr std::string_view kNames[] = {
        "First", "FirstOrNull", "Last", "LastOrNull", "Single", "SingleOrNull",
        "ElementAt", "ElementAtOrNull", "Min", "Max", "Peek", "Pop", "Dequeue"};
    return std::find(std::begin(kNames), std::end(kNames), name) != std::end(kNames);
}

// §28.3 K3.4 (#747 R42 / fix #3949 / fix #3971): is `e` a TOP-LEVEL consuming
// form — the shape a read-checking walker must NOT run the broad `checkRead`
// over, because a more specific move / await-consume check owns the diagnostic
// there and a read-check run first would steal it (and, for the dispose half,
// weaken the ERROR to a use-after-dispose WARNING, which turns a rejected
// program into an accepted one)?
//
// ONE spelling, THREE callers.  `handleLocalDecl` has made this exact decision
// since #747 (`var y := move x;`); `handleAssignment` since #3949 (`y := move
// x;`); `checkRead`'s own `NewExpr` argument walk since #3971 (`new T(move x)`
// — measured: without the guard the precise "cannot move from disposed local
// `x` (§28.3)" ERROR degrades to §28.2's WARNING and the program is ACCEPTED,
// the exact #3941 shape).  It was file-local to Ownership.cpp until #3971
// needed the third caller; a second, drifting copy of a decision an existing
// site already makes is this codebase's dominant defect generator, so the
// predicate moved here rather than being restated.
// // per §28.3 K3.4, v0.294, #747, #3949, #3971
inline bool isTopLevelConsumingForm(const ast::Expr& e) {
    if (const auto* ue = dynamic_cast<const ast::UnaryExpr*>(&e))
        return ue->op == "move" || ue->op == "await";
    return false;
}

// Per-method ownership analyzer.
//
// Slice O3a: the analysis runs as a forward dataflow over the method
// body's control-flow graph (`bezel::flow::CFG`) rather than the
// original syntactic statement walker. The per-statement transfer
// functions (handleLocalDecl / handleDischarge / handleAssignment /
// handleReturn and the move/dispose/read helpers in Ownership_Checks.cpp)
// are unchanged; the driver feeds each CFG basic block's straight-line
// statement sequence through them, and merges predecessor exit states at
// block entry using the §28.3 asymmetric meet (`joinInto`).
//
//   - if/elif/else joins flow through real CFG merge blocks (the merge
//     carries the originating `IfStmt` so the clash diagnostic lands at
//     the if's span);
//   - loops are iterated to a fixpoint (O3b): back-edges and the zero-trip
//     header→after skip edge participate in the meet, so the analysis is
//     sound for the never-executed loop path;
//   - try/catch/finally is expanded into the real F2 exception-edge CFG
//     (O11-real, `treatTryAsOpaque=false`). The driver applies §28.3
//     "Exception-path discharge" per edge: when state flows along an
//     exception (unwinding) edge — a `throw`, or a throwable call inside a
//     try body — every live owned local is auto-disposed by the implicit
//     try/finally, so it is not reported as leaked on that edge.
using BlockState = std::unordered_map<sema::Symbol*, LocalOwnership>;

// fix #3564 / #3565 (§28.9 / §31.1 / §27.5, v0.286): WHICH SCOPE an escape
// check is being asked about. The escape checks below (`checkClosureEscapes
// OnReturn`, `checkBorrowStoreEscape`) were written for a METHOD body, whose
// dataflow inputs (`states_`, `localDepth_`, `recordBorrowLocalSource_`, the
// method's parameter sets) all describe the method's own scope. The
// lambda-body drivers (`checkLambdaBodyEscapes`, issue 3546's traversal fix
// extended by 3564/3565) run the SAME checks over a LAMBDA body, whose scope
// is a different one — so they say so with this argument rather than growing
// a second, drifting copy of each rule. See `checkOneLambdaBodyEscapes`
// (Ownership.cpp) for what is seeded, and the two check declarations below
// for which legs each scope admits and why. // per §28.9, §31.1, v0.286
enum class EscapeScope {
    // The enclosing method's own body: every leg, method-scope inputs.
    Method,
    // One lambda body, with `states_` / `localDepth_` saved, cleared and
    // re-seeded from that body alone. Legs whose inputs this seeding does not
    // supply are skipped rather than allowed to answer about the wrong scope.
    LambdaBody,
};

// fix #3746 (§28.3 *Captured owned bindings*, v0.286): WHICH owned bindings a
// borrow-source query counts as a source whose life ends inside THIS frame.
//
// §28.3 states the two kinds as ONE category — "a captured owned binding — an
// owned local or `owned` parameter of the enclosing body" — and *Auto-drop
// (affine)* gives the parameter its scope end explicitly: "for an `owned`
// parameter, at the end of the method". `checkClosureEscapesOnReturn`'s §28.3
// leg has always answered for BOTH (it reads `states_`, which `run()` seeds
// with the `owned` parameters, and it has a `ParameterSymbol` arm), while
// `ownedLocalBorrowSource` answered for locals only. Two channels of ONE escape
// rule disagreeing on one axis is the defect #3746 measured, so the kind is an
// ARGUMENT of the one query rather than a second query beside it. See
// `ownedLocalBorrowSource` for which caller passes which, and why.
// // per §28.3, §28.9, v0.286
enum class OwnedSourceKinds {
    // Owned scope-bound LOCALs only — the pre-#3746 answer. Kept for the
    // channels whose verdict is a declaring-BLOCK depth comparison (an `owned`
    // parameter has no declaring block, and no block of this frame outlives the
    // frame, so there is nothing to compare and nothing to reject) and for the
    // §28.8 transfer-shaped positions.
    LocalOnly,
    // …and an `owned` parameter of this frame, whose value THIS method disposes
    // at its end. NOT `out owned`: that parameter's storage is the CALLER's
    // frame and the value written is transferred out, so this frame disposes
    // nothing and a borrow of it is not bounded here.
    LocalOrOwnedParam,
};

// §28.8.1 (#1125) / §28.6 bullet 2 (#2518): if `e` is a leading force-unwrap
// `x!` (PostfixBangExpr), return its operand `x`; otherwise return `e`
// unchanged. Lets the §28.6 / §28.8.1 field-read recognizers see through the
// null-forgiving `!` so the force-unwrap spellings (`return _f!`, `move _f!`)
// are classified identically to their bare forms. Defined in
// Ownership_Checks.cpp; shared by both Ownership.cpp and Ownership_Checks.cpp.
const ast::Expr* lookThroughForceUnwrap(const ast::Expr* e);

// fix #7109 (§28.3 *State match on reassignment*, v0.359): the ONE diagnostic
// text for a self-assignment `t := t;` into an owned-state class-typed local,
// shared by the method-body arm (`handleAssignment`), the lambda-body arm and
// the getter-body scan so every body kind answers with the same words.
// Defined in Ownership_Checks.cpp.
std::string selfAssignOwnedLocalMessage(const std::string& name);

// A `null` or `throw` arm carries no value to a join (K7.5).
bool isAbsorbingCoalesceArm(const ast::Expr& e);

// fix #8782 (§28.3 *State match on reassignment*, v0.359): the ONE diagnostic
// text for `u := v;` (an unmarked read of another binding stored into an
// owned-state local), shared by the method-body arm and the lambda-body arm.
// Defined in Ownership_Checks.cpp.
std::string assignBorrowToOwnedLocalMessage(const std::string& target,
                                            const std::string& rhs,
                                            bool rhsOwnedUnmarked);

// §28.8.1 (#867): the per-block dataflow lattice for the field-restoration
// check. A `move` of an owned field leaves the field moved-from; the field
// must be RESTORED (reassigned a value, incl. `null` for a nullable owned
// field) on EVERY control-flow path from the move to method exit. Earlier the
// moved-from facts lived in a flat member map mutated linearly as statements
// were visited, so a `move` restored on only SOME paths was wrongly accepted:
// the map is not part of `BlockState`, so it never participated in the CFG
// meet at joins. `FlowState` bundles the locals lattice WITH the field-moved-
// from facts so both flow through `runDataflow`/`computeEntry` together (the
// locals merged via `joinInto`, the fields via `joinFieldsInto`). The field
// facts merge with the OPPOSITE polarity to the locals:
// a field is moved-from at a join iff it is moved-from on ANY incoming path
// (equivalently RESTORED iff restored on ALL paths) — an unrestored field on
// even one path must be reported at exit. // per §28.8.1, #867
using FieldMovedFrom = std::unordered_map<std::string_view, bool>;

// §28.8.1 (#867): the full per-block dataflow state — the locals lattice plus
// the field-moved-from facts, carried together so both participate in the CFG
// meet (the locals via the §28.3 `joinInto`, the fields via the OR-over-paths
// `joinFieldsInto`).
struct FlowState {
    BlockState locals;
    FieldMovedFrom fields;
};

// §28.3 *Bare-type-parameter returns* (v0.194, #1801 S6): the generic context a
// callee needs to recognize a bare-type-parameter return POSITIONALLY and to
// classify its potential source set. A method's declared return type is a "bare
// type parameter" when its single-part head names either one of the method's own
// generic parameters (`method Sel<T>(...): T`) or one of the ENCLOSING type's
// (`class Box<T> ... method Get(...): T`) — the name-set membership test that
// distinguishes a bare parameter from a 0-arity builtin sharing the null-
// declaration Named shape. The `where T: value` exclusion (spec item 5) needs
// both levels' constraints. Threaded from checkMember, where the MethodDecl and
// its enclosing TypeDecl are in scope; every pointer is null for constructors,
// destructors, operators, and lambdas (no bare-type-parameter return rule
// applies), and a non-generic method leaves the vectors empty. // per §28.3
struct GenericReturnContext {
    const std::vector<ast::GenericParam>* methodParams = nullptr;
    const std::vector<ast::GenericParam>* enclosingParams = nullptr;
    const std::vector<ast::GenericConstraint>* methodConstraints = nullptr;
    const std::vector<ast::GenericConstraint>* enclosingConstraints = nullptr;
    // §28.3 v0.235 (#1666, #2381): for a method declared inside an EXTENSION
    // block, the block-level type parameters ride the target type's generic
    // argument list (an `ExtensionDecl` carries no `genericParams` vector), so
    // they are collected here as synthetic `GenericParam`s and `enclosingParams`
    // is pointed at this vector — letting `computeBareReturnContext` recognize a
    // bare-`T` return that names the extension-block-level parameter (the v0.235
    // iteration-variable ruling's must-reject shape is an extension method on
    // `IEnumerable<T>`). Empty for type-member and static methods. Owns the
    // `string_view` names (they point into the AST, which outlive the pass).
    std::vector<ast::GenericParam> extensionEnclosingParams;
    // §28.3 *Bare-type-parameter returns* (v0.194, #1801 S10; #1885): true when
    // this method IMPLEMENTS or OVERRIDES a generic declaration whose declared
    // return type is a bare type parameter (`class VChooser: IChooser<C> ...
    // method Pick(a: C, b: C): C`), so the classification is inherited even
    // though this method's own signature names concrete types. Callers dispatch
    // through the generic signature and re-establish the borrow against their
    // own arguments (the caller-side dual is findInheritedBareReturnDecl), so
    // the instance parameter-borrow-return prohibition (checkInstanceBorrowReturn)
    // must NOT fire on such a body. Computed in checkMember, where the enclosing
    // type's base types are reachable. // per §28.3 v0.194
    bool returnInheritsBareTypeParam = false;
    // §28.3 (v0.196; #1910): when `returnInheritsBareTypeParam` is true, the
    // positions (in this method's parameter list) that correspond to a SOURCE
    // parameter in the inherited declaration — a plain parameter whose type
    // mentions the returned type parameter. The S10 carve-out in
    // checkInstanceBorrowReturn admits parameter-sourced borrow returns ONLY
    // at these positions; a parameter at a non-source position (e.g. one
    // whose inherited counterpart is `Other` instead of `T`) carries a borrow
    // whose source is not re-established at every caller and must still be
    // rejected. Empty when `returnInheritsBareTypeParam` is false. // per §28.3
    // v0.196
    std::vector<std::size_t> inheritedBareTypeParamSourcePositions;
};

// §28.1 (v0.196, #1817/#1860): true when a bare-type-parameter `owned` slot's
// SUBSTITUTED type is a value/runtime-managed kind whose marker is erased (no
// disposal obligation) — a primitive incl. string, a record/enum/value-builtin,
// a non-owning inline array. Conservative in the leak-safe direction: a still-
// generic bare-T (Named, no declaration, non-value-builtin) is NOT erased, so
// the definition-side boundary keeps every obligation and only the concrete-
// substitution boundary erases. Defined in Ownership.cpp near producerState;
// shared here so the out-owned RECIPIENT gate in Ownership_Checks.cpp
// (markOutOwnedArgs, #1860) reuses the exact classification E1 applied to the
// owned return + owned-param seeding. // per §28.1 v0.196
bool isValueSubstitutionErased(const sema::TypeRef* rt);

// Is a value of type `rt` an object reference to a DECLARED class or interface?
// A built-in value type (`Range<T>`, `DateTime`) is not one, though the kind of
// its compiler-made symbol reads `Class` (`TypeSymbol::isValueBuiltin`); read
// the type here, not its kind (#11089). A declaration-less built-in class
// (`Mutex`, `Array<T>`) answers false.
bool isClassOrInterfaceResult(const sema::TypeRef* rt);

// Is the `owned` / `out owned` marker of parameter `ps` ERASED, so that the
// parameter carries no obligation? // per §28.1, #1817, #8118
bool ownedParamMarkerErased(const sema::ParameterSymbol& ps,
                            sema::SemaContext& ctx);

// fix #8768 (fix-forward, §28.3, §28.9, v0.359): the DIVERGENCE PREDICATE
// that decides a branch's contribution to a control-flow join.
//
// It used to live in `src/ownership/Ownership.cpp`'s anonymous namespace, where
// only the METHOD body's lambda-walk join sites could reach it. The GETTER
// body's own state walk (`MethodOwnership::scanGetterSelfAssignStmt`,
// Ownership_Checks.cpp) has the SAME join sites and the SAME question — "does
// this arm's end state reach the point after this construct?" — and it was
// answering it with a SECOND, weaker spelling (every arm contributed its end
// state to the join, whatever the arm ended with). That divergence is what
// made the getter walk reject four programs the method body admits (the
// review lane r42-rev-m98's blocking finding on #8768).
//
// §28.9 makes a getter accessor body and a method body "semantically
// indistinguishable at every read site", and the commit that introduced the
// getter walk names the METHOD body as the oracle — so the rule that decides
// an arm's contribution to a join must be ONE rule, in ONE place, REUSED by
// both walks. It now lives here, next to the `MethodOwnership` class whose
// two implementations (Ownership.cpp's method body, Ownership_Checks.cpp's
// getter body) share it.
//
// The definitions are UNCHANGED from Ownership.cpp; only their home moved.
// See the full rationale (why `return`/`throw` and NOT `break`/`continue`,
// why it is a SYNTACTIC check and not the CFG's) on `stmtNeverFallsThrough`
// below. // per §28.3, §28.9, §19, §21.7, v0.359, #8768

bool armNeverFallsThrough(const std::vector<std::unique_ptr<ast::Stmt>>& stmts);

// fix #4138 (§19/§19.6/§28.2/§28.3, v0.295): does the LAST reachable
// top-level statement of an arm provably divert control away from the
// point directly after the ENCLOSING case/if/while/for construct, so this
// arm's (or loop body's) end state must be EXCLUDED from that construct's
// own join (#4116, #4117) rather than folded into it?
//
// ONLY `return` and `throw` are recognized here — NOT `break`/`continue`,
// despite both being equally "does not fall through to this exact merge
// point" in the abstract. That asymmetry is deliberate, and was reached by
// MEASURING a regression this predicate's first draft introduced, not by
// design up front:
//
// `return`/`throw` leave the ENCLOSING CALLABLE outright. Nothing else in
// the callable can ever observe a state that only exists on a path that
// already left it, so dropping that operand from a join is always safe —
// the state has nowhere else it needs to go.
//
// `break`/`continue` do NOT leave the callable — they reach a different,
// but very much still-live, merge point (the nearest enclosing loop's own
// post-loop merge, or its header, respectively). A first draft of this fix
// excluded them too, on the theory that "doesn't reach THIS merge" was the
// right test; measured counter-example: `while cond do if flag then move x;
// break; end; end; move x;` — the `if`'s own join excluded the `break`-arm
// (correct: `break` never reaches the `if`'s merge), but excluding it
// DISCARDED the move information entirely instead of forwarding it to the
// enclosing `while`'s own join, where it very much still belongs (a
// `break` inside an `if` inside a `while` is exactly how a real program
// exits a loop early) — silently un-rejecting a genuine double-move this
// same batch's #3951/#4117 exists to catch. This walker has no general
// mechanism to forward a "diverted" operand to a DIFFERENT construct's
// join several levels up (that would need real inter-procedural plumbing,
// well beyond this narrow fix), so the safe, correct, and properly-scoped
// choice is: leave `break`/`continue` OUT of this predicate entirely, and
// accept that the over-conservative false-reject #4138 filed for
// `return`/`throw` remains UNFIXED for `break`/`continue` (filed as a
// follow-up, #4141) — a known limitation, not a silent gap: excluding
// nothing is exactly the pre-#4138 (safe-direction-only) behavior these
// two terminators already had.
//
// Deliberately NOT `sema::ExprTC::stmtAlwaysExits` (ExprTypecheck.cpp):
// that helper answers "does control leave the ENCLOSING CALLABLE" for the
// unrelated §21.7 always-returns-a-value check, which is in fact exactly
// what THIS predicate ended up needing too (once break/continue were
// dropped) — but it is a private, `ctx_`-bound member of a different
// translation unit's sema pass, unreachable from here for the same reason
// this file's CaseStmt exhaustiveness fix (#4139, a few hundred lines below)
// reads a cached AST field rather than calling `sema::ExprTC` members
// directly — `stmtAlwaysExits` is `ctx_`-bound to a different translation
// unit's pass and not itself cached — and it additionally covers
// non-terminating `while true` and exhaustive-case/try shapes this narrow
// fix does not need.
//
// A syntactic, non-CFG check only: recurses into a fully-covered nested
// `if` (every branch, including a required `else`) and a `do … end` block,
// the two shapes most likely to end an arm written with an early
// return/throw threaded through nested control flow, but does not attempt
// a `while`/`for`/`try`/`case` as the arm's OWN last statement —
// under-approximating "never falls through" is always the SAFE direction
// (it just leaves the pre-existing over-conservative join as-is for that
// shape), so an exotic shape this misses degrades to the pre-existing,
// safe-direction-only false-reject rather than ever masking a real hazard.
inline bool stmtNeverFallsThrough(const ast::Stmt& s) {
    if (dynamic_cast<const ast::ReturnStmt*>(&s)) return true;
    if (dynamic_cast<const ast::ThrowStmt*>(&s)) return true;
    // §31.2.2 (mirrors stmtAlwaysExits, ExprTypecheck.cpp ~601): an
    // expression-form rethrow (`throw;` / `throw expr` with no disambiguating
    // statement keyword — reachable as a case-arm single-statement body,
    // Parser_Stmts.cpp parseCaseStmtArm's form-3 fallthrough) parses as an
    // ExpressionStmt wrapping a ThrowExpr, not a ThrowStmt.
    if (auto* es = dynamic_cast<const ast::ExpressionStmt*>(&s))
        return es->expr &&
               dynamic_cast<const ast::ThrowExpr*>(es->expr.get()) != nullptr;
    if (auto* dob = dynamic_cast<const ast::DoEndBlock*>(&s))
        return armNeverFallsThrough(dob->body);
    if (auto* ifs = dynamic_cast<const ast::IfStmt*>(&s)) {
        if (!ifs->hasElse) return false;  // the false edge falls through
        if (!armNeverFallsThrough(ifs->ifBranch.body)) return false;
        for (const auto& el : ifs->elifBranches)
            if (!armNeverFallsThrough(el.body)) return false;
        return armNeverFallsThrough(ifs->elseBody);
    }
    return false;
}

// The arm-level predicate this fix's join sites actually call: does this
// statement list, taken as a whole, never fall through? An empty body
// falls through by definition (there is nothing to divert control). Used
// for a case/if ARM (excluded from that construct's own join) and,
// identically, for a while/for loop BODY (excluded from the loop's own
// "ran the body" ∪ "0 iterations" join, this file's While/For arms in
// `applyUsingVarBorrowPinInLambdaStmt`) — since only return/throw are
// recognized (see the header comment above), there is no longer any
// semantic difference between the two call sites that would justify a
// second, loop-specific spelling of this predicate (an earlier draft had
// one, keyed on treating `break` differently; it was removed once
// break/continue stopped being excluded at all).
inline bool armNeverFallsThrough(const std::vector<std::unique_ptr<ast::Stmt>>& stmts) {
    for (auto it = stmts.rbegin(); it != stmts.rend(); ++it) {
        if (*it) return stmtNeverFallsThrough(**it);
    }
    return false;
}

// The TypeSymbol sema registered for `td`; null for a null `td`.
sema::TypeSymbol* typeSymbolOf(const ast::TypeDecl* td, sema::SemaContext& ctx);

// Nothing can throw before a `Dispose()` that opens a `try`, and one that throws itself
// has disposed the value, so every handler of `ts` runs after it. // per §37.2, §39.3
inline std::uint32_t uncertainKillsBegin(const ast::TryStmt& ts) {
    const auto* const opening =
        ts.body.empty() ? nullptr
                        : dynamic_cast<const ast::ExpressionStmt*>(ts.body.front().get());
    const auto* const call =
        opening ? dynamic_cast<const ast::CallExpr*>(opening->expr.get()) : nullptr;
    const auto* const callee =
        call ? dynamic_cast<const ast::MemberAccessExpr*>(call->callee.get()) : nullptr;
    return callee && callee->member == "Dispose" && call->args.empty() &&
                   dynamic_cast<const ast::IdentifierExpr*>(callee->target.get())
               ? opening->span.end.offset
               : ts.span.begin.offset;
}

class MethodOwnership {
public:
    // `enclosingType` is the type whose code is analysed, static members and
    // lambdas included; null for an extension body (§26.3: an extension block
    // has no declaring class) and for a pass over the whole module. §28.6
    // decides who may dispose an `owned` field by it.
    MethodOwnership(sema::SemaContext& ctx, const ast::TypeDecl* enclosingType)
        : ctx_(ctx), enclosingType_(enclosingType) {}

    // Run the linear walk. `body` is the method/ctor/lambda body's
    // statement list. `paramSyms` (slice O10) is the matching list of
    // ParameterSymbols — `owned` params are introduced as Owned locals
    // at method entry per §28.8 and must reach a discharge point on
    // every normal-exit path (same rule as `var x := producer-of-owned;`).
    //
    // Async-readiness 3c: `isAsync` is true when the enclosing method/lambda
    // is declared `async`. It gates the additive at-await-site Pattern A / B
    // checks (§30.5) and the across-suspend SuspendLocal annotation — all of
    // which fire ONLY on async bodies, so a non-async body's diagnostics are
    // byte-for-byte unchanged. // per §30.5, §30.1
    //
    // §28.3 (v0.180, #1547): `isStatic` is true when the enclosing method is
    // declared `static`. It gates checkStaticBorrowReturn, which rejects a
    // static method returning a borrow with no receiver to source it from
    // (a static method has no `this`). False (the default) for constructors/
    // destructors/operators, where the check does not apply.
    void run(const std::vector<std::unique_ptr<ast::Stmt>>& body,
             const std::vector<sema::Symbol*>* paramSyms = nullptr,
             bool isAsync = false, bool isDestructor = false,
             const ast::Type* returnType = nullptr, bool returnOwned = false,
             bool isStatic = false,
             const GenericReturnContext* genericCtx = nullptr,
             bool isGenericBody = false);

    // fix #3751: the CONSTRUCTOR whose body is being analysed, when the body
    // is a constructor's (null for a method / destructor / operator / lambda /
    // field-initializer run). It is the only channel through which the
    // ownership pass can know which class — and which sibling constructors — a
    // `this(...)` / `base(...)` chain in this body can target; §22.10's
    // no-self-chain exclusion needs the symbol itself, not just its class.
    // Set by `checkMember`'s ConstructorDecl arm (Ownership.cpp) before `run`.
    void setEnclosingCtor(const sema::ConstructorSymbol* cs) {
        enclosingCtor_ = cs;
    }

    // fix #6630 / #6634 (§28.3 sink rule, §9.4, v0.340): the type whose
    // INSTANCE member body is being analysed (null for a static member, an
    // extension body, or any run with no receiver). A lambda in such a body
    // that captures the receiver — `this`/`base`, or an implicit-`this` member
    // reference — contributes the receiver to its source set by kind (§28.3's
    // producers table, the `this` row): a class receiver is borrowed (source:
    // caller); a copyable value receiver is captured by copy (§9.4 *The
    // receiver value is fixed at the call*) and contributes what a captured
    // local of its type does — the sources of the borrows it carries, nothing
    // for a type that holds no borrows. Set by `checkMember` before `run`. The
    // sink leg judges only a receiver that carries a borrow
    // (receiverCarriesBorrowForSink): a class or interface, or a record or
    // choice that holds borrows (§9.7, §35.4); tracker #6721.
    void setReceiverType(sema::TypeSymbol* ts) { receiverType_ = ts; }
    // fix #9293 (§9.4, §26.7, §27.6, §28.14, v0.361): the receiver type the
    // §28.14 CALLER-SIDE ADMISSION reads when it judges the receiver capture
    // — the EXTENDED type for an extension member, whose receiver is the
    // extended value (§26.7), and §9.4 reads a value-kind extension receiver
    // exactly as a value-kind member's. Unset for an ordinary member, whose
    // receiver type is the enclosing type (receiverType_).
    //
    // fix-forward 2: the RESOLVED head, type arguments included (§9.4: "For a
    // generic value kind both counts are read at each instantiation").
    void setScopedAdmissionReceiverHead(const sema::TypeRef* head) {
        scopedAdmissionReceiverHead_ = head;
    }
    // fix #9293 fix-forward 2 (§26.3, §2.8.1, v0.361): the member is an
    // EXTENSION member declared `public`, so an importing module may call it
    // at an instantiation this compilation never forms.
    void setScopedAdmissionMemberExported(bool exported) {
        scopedAdmissionMemberExported_ = exported;
    }
    // fix #10474 (§27.6, §9.4, §28.14, v0.361): the receiver of the analysed
    // body for the §27.6/§9.4 CAPTURE-FREEDOM question — does a capture of
    // `this` in this body contribute a source?
    //
    // §27.6 (v0.361): an instance method's reference captures the instance
    // "by reference for class- or interface-typed receivers, by copy for
    // value-shaped receivers — a record, an enum, a copyable choice, a
    // non-owning inline array, a primitive, the unit value, and the two
    // identity-free reference values, `string` and a function value". §9.4
    // (v0.340): the copy "contributes to the closure's source set exactly
    // what a captured local of the receiver's type contributes: nothing where
    // the type holds no borrows (§3.6), so such a closure is capture-free".
    //
    // So the RECEIVER'S KIND decides the capture, and the receiver is the
    // enclosing type for a declared member's body and the block's TARGET
    // type for an extension's body — the one receiver kind with no
    // TypeSymbol of its own (`extension int`, whose head is a primitive).
    //
    // The question is asked for a METHOD body only. A CONSTRUCTOR body is
    // not asked: §22.7's whole-value read of `this` in a value kind's
    // constructor is its own question, and no rule asks it here. A STATIC
    // member has no receiver at all, so nothing can capture it.
    void setReceiverCaptureScope(const ast::ExtensionDecl* ext) {
        receiverExtension_ = ext;
        receiverCaptureAsked_ = true;
    }
    // fix #6767: the instance member whose body is analysed, named by the
    // per-instantiation receiver-capture diagnostic.
    void setReceiverMemberName(std::string name) {
        receiverMemberName_ = std::move(name);
    }
    // §28.14 *The callee's bound* (v0.366): does a declaration this member
    // overrides or implements have an `owned` return? The bound is read there
    // as well as at the member's own declaration. // per §28.14
    void setInheritsOwnedReturn(bool v) { inheritsOwnedReturn_ = v; }
    // §37.3 (v0.376): the METHOD whose body this pass analyses — the fact
    // §37.3's one admitted this-rooted disposal needs: the chained
    // `base.DisposeAsync()` is admitted "in the body of a `DisposeAsync`
    // override itself, not in a lambda nested in it" (§37.9 step 2's chain).
    // The method is kept so the receiver's POSITION can be read against it
    // (a nested lambda is a scope of its own); the OVERRIDE fact is the flag
    // the check consults. // per §37.3, §37.9
    void setEnclosingMethod(const ast::MethodDecl* md);
    // The body is `=> E`, run as the statement it stands for (§22.2).
    void setIsArrowBody() { isArrowBody_ = true; }
    // fix #9053 (§28.3 K3.1, §28.11, §14.2, §14.4, §3.6 rule 2, v0.359): the
    // analysed body's GENERIC SCOPE — this member's own type parameters and
    // the enclosing type's, with their `where` constraints — for the
    // OWNING-COLLECTION ELEMENT-CATEGORY question (is the slot's element type
    // a class/interface at every instantiation?).
    //
    // A channel of its OWN, deliberately not `genericCtx_` (the bare-return
    // rule's context): that one is deliberately left null on the CONSTRUCTOR
    // path, and populating it there would change the §28.3 clause-4 CAPTURE
    // reduction's classification inside constructors (`captureTypeIsBorrow
    // Bearing` reads `typeParamAdmitsClassOrInterface`) — a behaviour change
    // this fix does not own and issue #9053 does not ask for. // per §28.3, §14.2
    void setGenericScope(
        const std::vector<ast::GenericParam>* methodParams,
        const std::vector<ast::GenericConstraint>* methodConstraints,
        const std::vector<ast::GenericParam>* enclosingParams,
        const std::vector<ast::GenericConstraint>* enclosingConstraints) {
        genericScopeMethodParams_ = methodParams;
        genericScopeMethodConstraints_ = methodConstraints;
        genericScopeEnclosingParams_ = enclosingParams;
        genericScopeEnclosingConstraints_ = enclosingConstraints;
    }
    // #7434 (§39.2 *Field paths*, v0.387): the questions the field-path pass
    // asks this one (FieldPaths.hpp), answered by the predicates this pass
    // itself reads: `usingPinTypeHoldsBorrow` for §3.6's holds-borrows, and the
    // owned-sink classifiers (`isImplicitOwned`, `resolveCtorParams`) for an
    // argument position. `generic` is the body's generic context as `run`
    // gets it for a method, or null; it must outlive the answer.
    FieldPathQueries fieldPathQueries(const GenericReturnContext* generic,
                                      bool allowParamRoots);
    // fix #9293 fix-forward 2 (§9.4, §3.6 rule 2, §28.14, v0.361): the
    // end-of-pass join of the §28.14 admission's per-instantiation
    // obligations (GenericReceiverCaptureObligation::scopedAdmission). A
    // site naming a concrete instantiation whose receiver value holds a
    // borrow is rejected at that site; an obligation some site cannot decide
    // (its argument names a type parameter this compilation cannot follow to
    // a concrete instantiation) is rejected at the closure.
    //
    // `extensionHeads` are the source file's extension blocks over a generic
    // record, so the block's own head site (`extension Rec<T>`, which names
    // `Rec` at the block's parameters and sits in no type body) reads as the
    // identity it is.
    struct ExtensionHeadSpan {
        std::uint32_t begin = 0, end = 0;  // the block's source offsets
        const sema::TypeSymbol* head = nullptr;
        std::vector<std::string_view> params;  // its head's argument names
    };
    void checkGenericScopedAdmissionInstantiations(
        const std::vector<GenericReceiverCaptureObligation>& obligations,
        const std::vector<sema::RecordedTypeInstantiation>& sites,
        const std::vector<ExtensionHeadSpan>& extensionHeads);
    // fix #6767: the end-of-pass join — every site naming an instantiation
    // of an obligated record (directly, or through a chain of generic types
    // whose parameter it is substituted by) whose receiver holds a borrow
    // is rejected at that site.
    void checkGenericParameterCaptureInstantiations(
        const std::vector<GenericReceiverCaptureObligation>& obligations,
        const std::vector<sema::RecordedTypeInstantiation>& sites);
    void checkGenericReceiverCaptureInstantiations(
        const std::vector<GenericReceiverCaptureObligation>& obligations,
        const std::vector<sema::RecordedTypeInstantiation>& sites);

    // fix #5252 (§23.3 / §28.3, v0.313): the implicit `value` parameter of a
    // `set(owned)` accessor whose body is being analysed (null for every
    // other body). Sema records it as a `LocalSymbol` anchored on the
    // PropertyDecl (codegen and the indexer typing paths depend on that
    // shape), but §23.3 makes it an `owned` parameter ("takes owned T"), so
    // the ownership pass seeds it Owned and classifies it exactly as an
    // `owned` ParameterSymbol: see `isOwnedParamSymbol`. Set by
    // `checkMember`'s PropertyDecl arm before `run`.
    void setOwnedAccessorValue(sema::Symbol* sym) {
        ownedAccessorValue_ = sym;
    }
    // fix #8767 (§28.3.10 *Owned local discharge requirement*, §28.9, v0.359):
    // the GETTER-BODY scope-exit mode — see `getterScopeOnly_`'s own comment
    // for what it suppresses and what it keeps. Set by `runGetterBody` before
    // the getter body's `run`.
    void setGetterScopeOnly() { getterScopeOnly_ = true; }
    // fix #8767 fix-forward (§28.3, §28.3.10, v0.359): did the getter-mode
    // run suppress a rejection the method-body pass would have raised? See
    // `getterSuppressedError_`'s comment.
    bool getterSuppressedError() const { return getterSuppressedError_; }
    // fix #8767 fix-forward: withdraw the symbol-level §28.3.10 scope-end
    // free (`LocalSymbol::autoDropAtScopeEnd`, the inline `out owned var` and
    // pre-declared out-recipient spellings) this run armed. Defined in
    // Ownership.cpp.
    void withdrawGetterSymbolAutoDrops();
    // fix #5252: does an owned borrow SOURCE (already classified owned by
    // `ownedLocalBorrowSource`) name a parameter rather than a local? True for
    // a ParameterSymbol and for the `set(owned)` accessor's `value`; selects
    // the parameter wording of the §28.3 escape diagnostics.
    bool isOwnedParamSymbol(const sema::Symbol* sym) const {
        if (!sym) return false;
        if (sym == ownedAccessorValue_) return true;
        return dynamic_cast<const sema::ParameterSymbol*>(sym) != nullptr;
    }

    // #926 / §28.6 (v0.153): a property/indexer GETTER may not return a freshly-
    // produced owned value — a getter is a borrow-producing position (properties
    // and indexers do not carry `owned`), so a fresh owned value would escape with
    // no owner and leak. checkGetterFreshOwnedReturn reports when `e` is a fresh
    // owned producer (producerState == Owned). scanGetterReturns / -Stmt walk a
    // block-form getter accessor body for `return <fresh owned>` statements (nested
    // in if/while/for/try/do). These run a NARROW check only (not the full
    // ownership pass), so accessor bodies surface no other new diagnostics.
    // The gate is the getter's declared return type, as at a method return.
    bool getterReturnIsFreshOwned(const ast::Expr& e,
                                  const sema::TypeRef* getterReturnType);
    void checkGetterFreshOwnedReturn(const ast::Expr& e,
                                     const sema::TypeRef* getterReturnType);
    // fix #6404 (§28.6, v0.338): `getterReturnType` is the GETTER'S OWN declared
    // return type — the §28.6 bullet-2 mint-announcing carve keys on it, per
    // §28.3's "The classification stays by declared return type". Threaded (not
    // a member) so a nested walk can never read a different accessor's type.
    void scanGetterReturns(
        const std::vector<std::unique_ptr<ast::Stmt>>& stmts,
        const sema::TypeRef* getterReturnType);
    void scanGetterReturnsStmt(const ast::Stmt* s,
                               const sema::TypeRef* getterReturnType);
    // fix #7109 (§28.3 *State match on reassignment*, v0.359): a getter body
    // never reaches `handleAssignment`, so its owned-state locals' §28.3
    // self-assignment `t := t;` is rejected by this narrow structural scan.
    //
    // fix #8768 (§28.3, v0.359): the scan now TRACKS each local's §28.3
    // ownership state through the body's stores (the #7109 scan decided
    // "owned-state" from the DECLARATION initializer alone, so a local that
    // becomes owned by a later store — `var t: Cell? := null; t := new Cell(1);`
    // — was missed), and it CROSSES INTO A LAMBDA BODY nested in the getter
    // (the lambda-body arm, `applyUsingVarBorrowPinInLambdaStmt`, runs only
    // from the METHOD dataflow, which a getter accessor never reaches).
    void scanGetterSelfAssignments(
        const std::vector<std::unique_ptr<ast::Stmt>>& stmts);
    // fix #8768: the state-tracked walk. `states` maps a local's DECLARATION
    // node to the ONE §28.3 ownership state the local holds at the current
    // program point. The walk joins at every control-flow construct the way
    // the METHOD body's dataflow does (K7's meet, `joinInto`), so a store
    // that happens on EVERY path REPLACES the state, and a store on only SOME
    // path MEETS it with the path that did not store.
    // per §28.3, §28.9, v0.359
    using GetterLocalStates =
        std::unordered_map<const ast::Node*, OwnershipState>;
    void scanGetterSelfAssignStmts(
        const std::vector<std::unique_ptr<ast::Stmt>>& stmts,
        GetterLocalStates& states);
    void scanGetterSelfAssignStmt(
        const ast::Stmt& s, GetterLocalStates& states);
    void scanGetterSelfAssignAssignment(
        const ast::AssignmentStmt& as, GetterLocalStates& states);

    // #1484 / #2168 / §23.1 / §28.6: declaration initializers that store a
    // freshly-produced owned value (producerState == Owned) into NON-`owned`
    // backing storage are errors — the value is left with no owner and leaks.
    // checkFieldInitializer covers explicit fields and preserves the §28.5
    // `owned`-field path. checkAutoPropertyInitializer covers an auto-property's
    // generated backing field, which has no `owned` declaration form (§23.1).
    // Both checks exempt static storage (§22.13), and are NARROW checks only.
    //
    // `enclosingKind` (issue #1251) is the kind of the type that DECLARES `fd`.
    // §9.7's storage bullet is scoped to "an instance field of a **class**", so
    // the borrow-bearing record / span / choice leg must not fire on a RECORD's
    // own component initializer — a record component of borrow-bearing type is
    // exactly what §9.7's transitivity clause contemplates as legal. Null (the
    // default) keeps the leg enabled, the conservative reading for a caller
    // that cannot name the declaring type. // per §9.7
    void checkFieldInitializer(const ast::FieldDecl& fd,
                               const ast::TypeDecl* enclosingType = nullptr);
    // A class's primary-constructor parameter read in a member body is stored in
    // a private field (§22.10), where §9.7 admits no value that holds borrows.
    void checkCapturedPrimaryParams(const ast::TypeDecl& td);
    void checkAutoPropertyInitializer(const ast::PropertyDecl& pd);

    // fix #8963 (§28.3 closure bullet, *Provenance* clause 3 / *Set-erasing
    // positions*, v0.359): the §28.3 *Set-erasing positions* rule for a
    // DECLARATION-SITE expression — a field initializer, a static field
    // initializer, an auto-property initializer, a parameter's default value
    // — and for an EXPRESSION body.
    //
    // THE GAP.  The rule is reached from ONE walker (`scopedPreScanExpr`,
    // queued into `setErasingCheckQueue_` and judged by
    // `reportSetErasingPosition`), and that walker runs only from
    // `MethodOwnership::run` — i.e. only for a BLOCK method / constructor /
    // operator body.  And a LAMBDA's own plain function-typed parameters are
    // seeded as call-bounded only there too (`callBoundedScan` →
    // `seedLambdaCallBoundedParams`), so a lambda written outside a block
    // body had its parameters read as UNTRACED instead of NON-EMPTY —
    // Provenance clause 3: "A plain function-typed parameter of the enclosing
    // body contributes itself: its signature announces no set, so the value is
    // bounded by the call, §28.14's call-bounded tier".  A function value
    // with a non-empty source set was therefore stored where no rule could
    // bound it (an `Object` parameter), and it was then invoked after its
    // capture was freed (MEASURED: heap-use-after-free).
    //
    // This entry point drives the rule at those positions: it seeds each
    // lambda's own call-bounded parameters and classifies the set-erasing
    // positions the expression meets.  It REUSES the ownership pass's own
    // structural expression / statement walk, so no second spelling of that
    // grammar is added, and it adds NO other diagnostic — the two
    // field-read recorders the shared walk also drives are suppressed while
    // it runs. // per §28.3, v0.359
    void checkSetErasingPositionsInExpr(const ast::Expr& e);
    // The member-level driver: the declaration-site and expression-body
    // positions of ONE member.
    void scanMemberForSetErasingPositions(
        const ast::Member& m, const std::vector<sema::Symbol*>* paramSyms);

    // fix #8031 (§28.3 K8, v0.353): the DECLARATION-SITE expression positions.
    // The three walkers that reach a `case` EXPRESSION inside a method body
    // (the discharge walk, the read walk, and the §35.5 arm-borrow-source
    // collector) never see a `case` expression that lives in a
    // DECLARATION-SITE expression — a field initializer, a static field
    // initializer, an auto-property initializer, or a parameter's default
    // value — because those expressions are not part of any method body.
    // This entry point marks the K8 boundary for EVERY `case` expression
    // reachable from such a declaration-site expression.
    //
    // It REUSES the §35.5 collector's expression grammar (the ONE place the
    // grammar is spelled) in a MARK-ONLY mode: the walk descends exactly as
    // the collector does, but the collector's §35.5 arm-registration and
    // escape-check work is skipped, so this changes NO diagnostic behaviour
    // — it only sets the K8 mark.
    void markCaseExprOwnedScrutineeInExpr(const ast::Expr& e);

    // fix #8031 (§28.3 K8, v0.353): the statement-list sibling of
    // `markCaseExprOwnedScrutineeInExpr` — for a declaration-site STATEMENT
    // list (a property accessor's block body). Same MARK-ONLY mode, same
    // reuse of the §35.5 collector's statement grammar.
    void markCaseExprOwnedScrutineeInStmt(const ast::Stmt& s);

    // issue #7693 (see #6233, #7541; §15.3 *Parameter passing* / *Whole-value
    // reassignment*, v0.350): the argument-position field-read checks
    // (`rejectMoveOnlyFieldReadArg` and the owned-sink field-read leg of
    // `checkOwnedArgSource`) are state-free, so one structural walk drives them
    // at EVERY call / constructor argument inside a member — an `if` / `elif` /
    // `while` condition, a `case` scrutinee or guard, a `throw` operand, an
    // expression body, a field initializer, a property accessor, a lambda
    // body — instead of only at the positions the dataflow's binding /
    // discharge walks happen to route through `recordMovesIn`. Run after the
    // dataflow, so a diagnostic it already reported is not repeated
    // (`reportOnce`). // per §15.3, §28.8.1
    void scanMemberForFieldReadArgs(const ast::Member& m);
    // The same for the arguments a primary constructor's base clause passes
    // (`class D(o: C): B(…)`, §11.1), which belong to no member.
    void scanBaseArgsForFieldReadArgs(const ast::TypeDecl& td);

    // §28.3 SB01-B (v0.190, #1919/#1926): the callee-side borrow-return
    // prohibition on a plain (non-`async`) `Task`-family return applies to
    // LAMBDA / function-value bodies wherever they appear — the spec is explicit
    // that it governs "a non-`async` method OR lambda". These pre-passes drive
    // the rejection over every lambda in a body/expression that is not otherwise
    // ownership-analysed for it. #1919 wired them into run()
    // (method, constructor and operator bodies);
    // #1926 additionally wires them into the field-initializer, property/indexer
    // accessor (get AND set), and expression-bodied-operator entry points in
    // checkMember, so they are public. The internal collectors and the single-
    // lambda classifier stay private. // per §28.3 SB01-B (v0.190)
    //
    // `expectedReturnFnType` (#1929): the enclosing DECLARED return function
    // type of `body` (a method's return type, a block getter's property type),
    // used as the effective-return fallback for a lambda returned DIRECTLY
    // (`return <lambda>;`) — its funcReturn is left un-inferred in return
    // position, so the classifier was inert on it before. // per §28.3 SB01-B
    void checkLambdaTaskFamilyBorrowReturns(
        const std::vector<std::unique_ptr<ast::Stmt>>& body,
        const sema::TypeRef* expectedReturnFnType = nullptr);
    // `topExpected` (#1926): the expected function type at `e`'s own position
    // (a field's / getter's / operator's declared type), used as the effective-
    // return fallback for the TOP-LEVEL lambda when the type-checker left its
    // funcReturn un-inferred (it is null off the typed-local #829 hint path).
    void checkLambdaTaskFamilyBorrowReturnsExpr(
        const ast::Expr& e, const sema::TypeRef* topExpected = nullptr);

    // fix #3546 (§31.1, v0.283): §31.1 states the catch-arm binding "may not
    // be ... captured by a closure that may outlive the arm", and "Exception
    // instances themselves cannot escape the arm that caught them". The RETURN
    // channel of that rejection lives in `checkClosureEscapesOnReturn`, which
    // the dataflow drives from `visitStmt`'s `ReturnStmt` arm — and ownership's
    // statement walks deliberately never enter a lambda body (a lambda body
    // lives inside a `LambdaExpr`, an *expression*). So a `return <closure
    // capturing ex>` inside a `try`/`catch` that itself sits inside a lambda
    // body was never classified: it compiled clean and segfaulted at runtime,
    // while the byte-identical method-level spelling was rejected. These
    // drivers reach exactly those returns and feed the SAME check — no second
    // spelling of the rule, and no second spelling of "is this decl a catch-arm
    // binding". Mirrors `checkLambdaTaskFamilyBorrowReturns{,Expr}`'s
    // collect-every-lambda-then-walk-its-own-returns shape. // per §31.1 v0.283
    // fix #3564 / #3565 (§28.9 / §31.1, v0.286): the traversal hole #3546
    // named was WIDER than its own §31.1 return leg, and the two survivors are
    // the same hole through two more channels:
    //   * #3565 — the §31.1 ASSIGNMENT channel (`f := lambda() => ex...;`
    //     inside a lambda body, `f` declared outside the arm). Rejected at
    //     method level by `checkBorrowStoreEscape`'s `Dest::OuterLocal` arm
    //     since fix #3520; inside a lambda body it compiled clean and
    //     heap-use-after-freed (measured rc=139 / ASan UAF on 5d052b3).
    //   * #3564 — the §28.3 owned-scope-bound-local RETURN channel (`using var
    //     r := new R(); return lambda() => r.V();` inside a lambda body).
    //     Rejected at method level by `checkClosureEscapesOnReturn`'s §28.3
    //     leg; inside a lambda body it compiled clean and leaked its 56 bytes
    //     while the returned closure read storage the lambda invocation owns.
    // Both are closed by giving this driver the lambda body's OWN scope
    // (`checkOneLambdaBodyEscapes` swaps `states_` / `localDepth_` for a seed
    // built from that body alone, exactly as `applyUsingVarBorrowPinInLambdas`
    // swaps `states_` for its pin pre-pass) and then feeding the SAME two
    // checks with `EscapeScope::LambdaBody`. No third spelling of either rule
    // and no new predicate: `isCatchBorrow`, `localIsOwnedObligation`,
    // `collectLocalDepths`, `scanReturnsIn` and `forEachNestedStmt` are all
    // pre-existing authorities. // per §28.9, §31.1, v0.286
    void checkLambdaBodyEscapes(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void checkLambdaBodyEscapesExpr(const ast::Expr& e);
    void checkOneLambdaBodyEscapes(const ast::LambdaExpr& lam);

    // fix #5621 (§28.3, v0.326): a getter returning a function value with a
    // non-empty source set (a lambda over `this` or a field) should be
    // rejected at its return. checkClosureEscapesOnReturn is called on method
    // returns but was not called on getter returns. This wrapper calls it with
    // EscapeScope::Method (the getter is a method-like position).
    void checkGetterReturnClosureEscapes(const ast::Expr& e);

    // fix #5621 (§28.3, v0.326): for block-bodied getters, scan return
    // statements and check that any returned function value does not carry a
    // non-empty source set.
    void checkGetterBlockReturnClosureEscapes(
        const std::vector<std::unique_ptr<ast::Stmt>>& stmts);

    // fix #5621 (§28.3, v0.326): a getter returning a function value that
    // captures `this` or a field is rejected. Unlike method returns where the
    // closure-return check reads `states_` for locals/params, getters have no
    // dataflow state - but a getter's `this` or instance fields are in scope
    // and a capture of them is a non-empty source set.
    void checkGetterReturnFieldCaptures(const ast::Expr& e);

    // fix #5621 (§28.3, v0.326): block-bodied getter overload.
    void checkGetterBlockReturnFieldCaptures(
        const std::vector<std::unique_ptr<ast::Stmt>>& stmts);

    // fix #9034 (§28.3 closure bullet, *Provenance* clause 3 / *Set-erasing
    // positions*, v0.359): the §28.3 *Set-erasing positions* rule at an
    // ACCESSOR BLOCK body.
    //
    // THE GAP.  The rule is reached from ONE walker (the method-body walker
    // `scopedPreScanExpr`, queued into `setErasingCheckQueue_` and judged by
    // `reportSetErasingPosition`), and that walker runs only from
    // `MethodOwnership::run` — i.e. only for a BLOCK method / constructor /
    // operator body, a `set(owned)` accessor body (`runOwnedSetterBody`) and
    // a block getter body (`runGetterBody`, and only when the body is proved
    // confined, and then in the getter-scope-only mode whose diagnostics are
    // deliberately suppressed).  A PLAIN setter's block body runs no
    // ownership pass at all (#5252 scoped the `set(owned)` fix), and an
    // UNCONFINED block getter body runs none either — so at those positions
    // the rule was never reached.
    //
    // And a LAMBDA's own plain function-typed parameters are seeded as
    // call-bounded only there too (`callBoundedScan` →
    // `seedLambdaCallBoundedParams`), so a lambda written in an accessor
    // block body had its parameters read as UNTRACED instead of NON-EMPTY —
    // Provenance clause 3: "A plain function-typed parameter of the enclosing
    // body contributes itself: its signature announces no set, so the value
    // is bounded by the call, §28.14's call-bounded tier".  A function value
    // with a non-empty source set was therefore stored where no rule could
    // bound it (an `Object` parameter) and then invoked after its capture was
    // freed (MEASURED: heap-use-after-free).
    //
    // THE DRIVER.  It REUSES the ownership pass's own COMPLETE flow walk
    // (`setErasingFlowBuild` — every statement kind, every expression kind
    // through `forEachSyncSubExpr`, lambda bodies included), so no second
    // spelling of that grammar is added.  The walk is asked, for this body
    // only, to do the two extra things the §28.3 verdict needs: seed each
    // LAMBDA's own call-bounded parameters, and queue the set-erasing
    // positions the body meets.  It adds NO other diagnostic. // per §28.3,
    // v0.359
    //
    // fix #9067 (§28.3 *Provenance* clause 3, v0.359): `paramSyms` are the
    // accessor's own formals (an indexer's index parameters); their plain
    // function-typed ones are seeded call-bounded for the walk, exactly as
    // `run` seeds a method's and the `=>` driver (#9045, #9063) seeds an
    // expression body's.
    void checkSetErasingPositionsInAccessorBody(
        const std::vector<std::unique_ptr<ast::Stmt>>& body,
        const std::vector<sema::Symbol*>* paramSyms = nullptr);

    // fix #9084 (§28.14 *The call-bounded default*, v0.359): the §28.14
    // callee-side verification at an INDEXER ACCESSOR body that no full
    // ownership pass reaches (a block getter, whose pass runs only when the
    // body is proved confined and then with its diagnostics suppressed; an
    // expression getter / the indexer's own `=> E` body; an expression
    // setter). Seeds the accessor's own plain function-typed formals
    // (`paramSyms`, the indexer's index parameters) exactly as `run` seeds a
    // method's, then runs ONLY the existing call-bounded scan
    // (`callBoundedScan` / `callBoundedWalkExpr`) over the body — no dataflow,
    // no scope-end free, no other rule. Because no `scopedPreScan` follows,
    // the scan reports the forward-into-a-`scoped`-parameter sink itself
    // (`callBoundedReportsScopedForward_`), with the admission's own
    // diagnostic. `exprBody` is the accessor's `=> E` body; `exprIsReturn`
    // marks a GETTER's, which IS the returned value (§23.3), so a call-bounded
    // source there is the return sink. `returnType` is the getter's declared
    // type (the property's), for the §28.14 frame-residence carve-out.
    // A no-op when the accessor has no plain function-typed formal.
    // // per §28.14, v0.359
    void checkAccessorCallBounded(
        const std::vector<sema::Symbol*>* paramSyms,
        const std::vector<std::unique_ptr<ast::Stmt>>* stmts,
        const ast::Expr* exprBody, bool exprIsReturn,
        const ast::Type* returnType);

    // fix #3564: seed `states_` with the owned scope-bound locals declared in
    // ONE lambda body, so `checkClosureEscapesOnReturn`'s §28.3 leg (and
    // `checkBorrowStoreEscape`'s owned-source legs) can answer about that
    // body. Resolution goes through `findLocalSymbol` (node-keyed, so it
    // matches a `LocalConstDecl` too) and `localIsOwnedObligation` — the
    // existing both-forms authority — rather than a `dynamic_cast<const
    // ast::LocalDecl*>` walk, which would have been an eighth instance of the
    // #3591 LocalDecl-only family. Called only inside
    // `checkOneLambdaBodyEscapes`'s save/clear/restore window.
    void seedLambdaBodyOwnedLocals(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);

    // fix #3565: fire `checkBorrowStoreEscape` on every `AssignmentStmt`
    // reachable in one lambda body without crossing a nested lambda — the
    // assignment-channel sibling of `scanCatchBorrowClosureReturns`. Rides
    // `forEachNestedStmt` (the #3656 single statement grammar), so a new
    // statement kind reaches it with no edit here.
    void scanLambdaBodyBorrowStores(const ast::Stmt& s);

    // fix #3799 (§28.11, v0.286): the expression-bearing walker companions
    // used by `scanLambdaBodyBorrowStores` to drive
    // `checkCollectionBorrowStoreEscape` from inside lambda bodies. Mirrors
    // `collectBodyLambdas` / `collectBodyLambdasExpr` shape-for-shape (the
    // #3565 / #1919 walkers), so every expression position those admit is
    // visited here. Never crosses into a nested lambda — a nested lambda's
    // own stores are walked when the flat lambda list in
    // `checkOneLambdaBodyEscapes` reaches it, with ITS body's seed.
    void forEachBorrowStoreCallInStmt(
        const ast::Stmt& s,
        const std::function<void(const ast::CallExpr&)>& fn) const;
    void forEachBorrowStoreCallInExpr(
        const ast::Expr& e,
        const std::function<void(const ast::CallExpr&)>& fn) const;

    // fix #4628 (§28.9 / §15.3): "Capturing a move-only local follows the
    // same rule [as capturing an owned class-typed local] — the closure
    // captures a borrow whose source is the local's enclosing scope; reads
    // of slots through the captured borrow are admitted, `move arr[i]`
    // through it is not, because the closure does not own the array."
    // (§28.9). The general move-only-array leak scan
    // (`moveOnlyArrayLeakScan`/`moveOnlyArrayLive_`, driven from the
    // METHOD's own scope) deliberately stops at the `LambdaExpr` boundary —
    // its own comment records the assumption that nothing reachable only
    // through a lambda body can slot-move an outer array, which this rule
    // shows is false. This is the dedicated lambda-body check for exactly
    // that shape, run from `checkOneLambdaBodyEscapes` alongside its
    // siblings above. Mirrors `scanLambdaBodyBorrowStores` /
    // `forEachBorrowStoreCallInStmt` / `forEachBorrowStoreCallInExpr`
    // shape-for-shape (never crosses into a nested lambda; a nested
    // lambda's own moves are walked when the flat lambda list in
    // `checkOneLambdaBodyEscapes` reaches it).
    void scanLambdaBodyMoveOnlyArraySlotMoves(const ast::LambdaExpr& lam);
    void checkMoveOnlyArraySlotMovesInStmt(const ast::Stmt& s,
                                            const ast::LambdaExpr& lam);
    void checkMoveOnlyArraySlotMovesInExpr(const ast::Expr& e,
                                            const ast::LambdaExpr& lam);
    // The check point: `move X[i]` where the IndexExpr `ix` is the operand.
    // Reports iff `X` resolves to a move-only inline-array LOCAL declared
    // OUTSIDE `lam` (a capture, by the same span-containment
    // `declaredInLambda` test `checkClosureEscapesOnReturn`'s §28.8 leg
    // uses above) — a same-lambda-declared array is an ordinary local, not
    // a capture, and stays governed by the regular §15.3 rules.
    void reportIfCapturedMoveOnlyArraySlotMove(const ast::IndexExpr& ix,
                                                const ast::LambdaExpr& lam);

    // #2166 / §28.10 (v0.220): the `using var` borrow-pin classification
    // (`handleLocalDecl`'s `usingVarSourceIsBorrow` flag — see the #2128/#2137
    // derivation above) is set by the dataflow's `visitStmt` walk for every
    // `LocalDecl` reached IN-LINE in a method body. A `LocalDecl` inside a
    // LAMBDA body is reached only by the lambda's own dataflow, which the
    // ownership pass does NOT run (lambdas carry their body as an `Expr`;
    // `checkCapturedOwnedConsumeInStmt` / `checkLambdaTaskFamilyBorrowReturns`
    // are the only lambda walks, and neither classifies the local-decl layer).
    // Codegen (`registerUsingDisposal`, `classOfLocal`) then treats the typed
    // `using var` as an adoption and registers a scope-end dispose — double-
    // freeing the borrow whose real owner also disposes it (heap-use-after-
    // free under ASan for the field-read shape; the same shape family as
    // #2128/#2137, just in lambda position).
    //
    // Run the using-var borrow classification for lambda-body LocalDecls at
    // a structural pre-pass (before the dataflow) — collect every LambdaExpr
    // in `body`, walk each lambda body with a FRESH state map (lambda bodies
    // are independent scopes), and call `handleLocalDecl` on every LocalDecl.
    // `handleLocalDecl` already sets `usingVarSourceIsBorrow` based on the
    // shared predicates (no codegen re-derivation needed); the only thing
    // missing for lambda bodies was the walk. // per §28.10 v0.220, #2166
    void applyUsingVarBorrowPinInLambdas(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);

    // fix #8970 (§28.3.10, v0.359): the CLOSURE's own `owned` parameter.
    //
    // §28.3.10: "Undischarged `owned` parameters' implicit disposals are
    // established at entry to the body, in declaration order — so, undischarged,
    // they are disposed in reverse declaration order, for a method, a
    // constructor, a LAMBDA and an uncaptured primary-constructor parameter
    // alike". The METHOD half is implemented (the end-of-method sweep sets
    // `ParameterSymbol::autoDropAtScopeEnd` for an `owned` parameter the body
    // never discharges); the LAMBDA half was missing, and the value the caller
    // transferred into the closure leaked.
    //
    // `checkLambdaOwnedParamDischargesInBody` is the body-level driver (it
    // collects every LambdaExpr in the body, nested ones included);
    // `checkLambdaOwnedParamDischarges` is the per-closure check — it flags
    // the closure's `owned` parameters the body never discharges, and only
    // those: an unclassified mention leaves the parameter alone (a bounded
    // leak, never a double free). // per §28.3.10, v0.359
    void checkLambdaOwnedParamDischargesInBody(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void checkLambdaOwnedParamDischarges(const ast::LambdaExpr& lam);

    // fix #8970: the helper of `checkLambdaOwnedParamDischarges` — collect
    // the parameter's mentions that are the RECEIVER of a member access
    // (other than `.Dispose()`) or of an index, i.e. the positions the check
    // can PROVE are borrows (§28.3 K3.13). A mention the walk never reaches
    // is not collected, which makes the caller treat it as unclassified (the
    // safe direction). // per §28.3.10, v0.359
    void collectLambdaBorrowReceiverIdents(
        const ast::LambdaExpr& lam, const sema::Symbol* psym,
        std::set<const ast::IdentifierExpr*>& out);
    void collectBorrowReceiverIdents(
        const ast::Expr& e, const sema::Symbol* psym,
        std::set<const ast::IdentifierExpr*>& out);
    void collectBorrowReceiverIdentsStmt(
        const ast::Stmt& s, const sema::Symbol* psym,
        std::set<const ast::IdentifierExpr*>& out);
    void noteBorrowReceiver(const ast::Expr* target, const sema::Symbol* psym,
                             std::set<const ast::IdentifierExpr*>& out);

    // fix #2674 / §28.3 / §28.9 (v0.282): the four OWNERSHIP-pass-set
    // end-of-statement reclaim flags — DiscardStmt::disposeOwnedValue
    // (#1009), disposeOwnedCollectionValue (#1909), disposeOwnedBuilder-
    // Value (#2655), disposeInlineOwnedArray (#1016) — are set inside
    // MethodOwnership::visitStmt's DiscardStmt arm, which the dataflow
    // drives for every METHOD-body statement. Lambda bodies are reached
    // only by narrow checks (never by visitStmt), so the four flags are
    // silently absent inside every lambda body — every `_ := new T();`
    // / `_ := owning-collection-proc;` / `_ := [N owned]T();` discard in a
    // block-bodied lambda leaks at lambda exit. This pre-pass mirrors
    // `applyUsingVarBorrowPinInLambdas`'s shape — collect every LambdaExpr
    // in `body`, walk each lambda body with a fresh state map, and for
    // each `DiscardStmt` apply the SAME four flag-setting predicates
    // visitStmt's DiscardStmt arm applies. Runs BEFORE the dataflow so
    // the flags are stamped by the time codegen reads them. `discardOut-
    // OwnedVar` (#1387/#1651) is intentionally NOT set here — it gates on
    // `lookupState` returning Owned, and the lambda body's dataflow state
    // is empty under the ownership pass, so the gate cannot fire today.
    // // per §28.3, §17.13, §28.9, #2674
    void applyLambdaBodyDiscardStmtFlags(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void applyLambdaBodyDiscardStmtFlagsBody(const ast::LambdaExpr& lam);

    // prep #4146 Stage 2-A (§28.3, v0.298): run the ownership CFG dataflow
    // over one lambda body, seeded with the outer-scope captured states. Mirrors
    // MethodOwnership::run but skips the method-body-only checks that have no
    // lambda-body analogue: checkAsyncSignatureBorrowBearing,
    // checkBorrowBearingLocalsAcrossSuspension, and the IOwningEnumerable check.
    // Expression-bodied lambdas are handled by building a single-block CFG that
    // records the exprBody; block-bodied lambdas use the same Builder path as
    // buildCFG. The capturedStates parameter is the outer scope's BlockState at
    // the point the lambda is defined — it seeds the dataflow entry state for
    // any captured locals.
    void runLambdaBody(
        const ast::LambdaExpr* lam,
        const BlockState& capturedStates);
    void applyLambdaBodyDiscardStmtFlagsStmt(const ast::Stmt& s);

    // #1066 / §9.7 (v0.153) + §28.3: a borrow-bearing record may not be
    // constructed from a TEMPORARY bound to one of its borrow-carrying fields —
    // the temporary is disposed at the end of the full expression, while a record's
    // field announces that the borrow is kept (K8.4). Reject at
    // `new Record(...)` when the record is borrow-bearing and the argument that
    // BINDS a borrow-carrying field is a temporary (not a named place). Keeps
    // long-lived-borrow construction (`var xs := […]; new Bag(xs)`) legal.
    // fix #11562 (§22.5, v0.377): the field is the one the argument BINDS
    // (§22.5), not the one at the argument's source position.
    void checkRecordFromTemporary(const ast::NewExpr& ne);
    // fix #4344 (§9.7 / §28.3, v0.298): the `with(name := value, …)` non-
    // destructive-update sibling of `checkRecordFromTemporary`. Same rule, same
    // reject, but the `WithExpr::assigns` list is name-keyed (`InitAssign{name,
    // value}`), so each override is matched to its borrow-carrying field by
    // walking the source record's `members` and matching `name` (not by
    // positional indexing as `NewExpr::args` does). The sema phase already
    // validated every `InitAssign.name` against the source record's declared
    // members (ExprTypecheck_Exprs.cpp:10843-10872), so an unresolvable name
    // is impossible here. The predicate deliberately OMITS the inline-array
    // arm of `bindsTemporaryToBorrow`: an inline-array-of-references
    // literal moves its elements into the new record at the `with(...)`
    // boundary (the record OWNS the elements), so there is no §9.7 violation
    // there — see `checkRecordWithFromTemporary`'s implementation comment
    // for the asymmetry rationale and #4330's
    // `positional_field_conforming_accepted_control` test pin.
    void checkRecordWithFromTemporary(const ast::WithExpr& we);
    // §35.3 (v0.334): the CHOICE-CASE sibling of `checkRecordFromTemporary`.
    // The rule (from §35.3): "An argument to a plain class- or interface-typed
    // payload slot is a borrow, and §9.7's no-temporary-source rule applies
    // verbatim: constructing a choice that holds borrows (§35.4's holds-borrows
    // property — borrow-bearing or owning alike) from a temporary bound to a
    // borrow-carrying payload is rejected (bind the source to a named local
    // first)." Structural twin of `checkRecordFromTemporary` with
    // `caseDecl->payload` standing in for `recordPositionalFieldSymbols`. The
    // holds-borrows gate is §35.4's property; the per-slot test, temporary
    // predicate, null carve-out, and remedy are verbatim §9.7's own wording.
    // §9.7 supplies the carrier difference: "Choices that hold borrows are
    // subject to this section's borrow-lifetime rules — with 'record' read as
    // 'record or choice' throughout" (§9.7, v0.220, #2180).
    // per §35.3, §9.7
    void checkChoiceCaseFromTemporary(const sema::ChoiceCaseSymbol& ccs,
                                     const std::vector<ast::CallArgument>& args,
                                     const sema::TypeRef* ownedInst);
    // fix #5626 (§9.7, v0.315): `handleReturn` calls checkRecordFromTemporary
    // only when the return expression IS a NewExpr/WithExpr directly. When
    // one is nested inside an ArrayLiteralExpr (e.g. `return [new Str2(new
    // Box(s))]`), the dynamic_cast returns nullptr and the check is skipped —
    // the same borrow-bearing record construction from a temporary escapes the
    // method without diagnosis. This walker recurs into ArrayLiteralExpr and
    // ConditionalExpr (the only expression forms that can appear in a return and
    // contain a NewExpr/WithExpr as a sub-expression) and calls the existing
    // checks on each found node, matching the same recursion pattern that
    // checkClosureEscapesOnReturn uses for LambdaExpr/CallExpr. // per §9.7
    void checkRecordAndWithFromTemporaryRecursive(const ast::Expr& e);
    // fix #8852 (§9.7 / §28.3.8, v0.359): a record component whose declared
    // type is a FUNCTION TYPE is a §28.3.8 "function-typed holder" — "a store
    // of a function value admits a capture-free value and rejects one whose
    // source set is non-empty (a capture-bearing closure, a plain
    // function-typed parameter, a local carrying either), judged at the site" —
    // and §9.7 states the rule for the component directly: "A component whose
    // declared type is a function type admits only a capture-free function
    // value, at construction and in `with`."
    //
    // The construction DROPS the component closure's source set: a function
    // value read back from a component carries the EMPTY set (§28.3.8
    // *Provenance* clause 5), so a capture-bearing closure stored in a
    // component loses the bound that kept its capture alive, and the closure
    // then outlives the local it captured (use-after-dispose).
    //
    // These are the two store sites §9.7 names: the construction argument
    // bound to the component (§9.1's generated primary constructor, §9.2's
    // body-record constructor) and the `with(...)` override of the component
    // (§9.5). The function-typed FIELD sink rule's missing twin: a store of a
    // capture-bearing closure into a field is rejected (the §28.3
    // borrowed-field store rule for an owned local, the §27.5/§28.3
    // plain-parameter leg, the ref/out-parameter leg, the §9.4
    // receiver-capture leg), and the record COMPONENT — the same kind of
    // holder — was not reached. // per §9.7, §28.3.8, v0.359
    void checkRecordFnComponentStore(const ast::NewExpr& ne);
    void checkRecordWithFnComponentStore(const ast::WithExpr& we);
    // fix #10681 (§28.3.8 *Function-typed holders* / *Announcement-erasing
    // positions (the sink rule)*, §28.3, v0.361): the store of a FUNCTION
    // value into a PROPERTY or INDEXER slot.
    //
    // §28.3.8: "A **function-typed holder** is a field (a `scoped` field
    // excepted), a record component, a choice case's payload field, an
    // inline-array slot, a location reached through a `ref` or `out`
    // parameter, or the enclosing method's return or `yield return` slot (a
    // property or indexer getter's included), whose declared type … is a
    // function type; **a property or indexer slot assigned a function value,
    // whatever its declared type (the store keys on the assigned value's
    // static type, nullability stripped)**; and any collection slot. At every
    // function-typed holder the closure bullet's sink rule holds: a store of a
    // function value admits a capture-free value and rejects one whose source
    // set is non-empty (a capture-bearing closure, a plain function-typed
    // parameter, a local carrying either), judged at the site, whatever form
    // the member is declared in. The stores are the assignment or initializer;
    // **a property or indexer assignment (`obj.P := f`, a bare `P := f` inside
    // the declaring type, `r[i] := f`)**, read as the assignment and not the
    // accessor form …".
    //
    // The property/indexer arm was missing: the FIELD twin of this store is
    // rejected (§28.3's borrowed-field-store rule for an owned local, the
    // §27.5 plain-parameter leg, the ref/out-parameter leg, the §9.4
    // receiver-capture leg), and the property and the indexer — the same kind
    // of holder — were not reached.
    // // per §28.3.8, §28.3, v0.361
    void checkFnValueHolderStore(const ast::AssignmentStmt& as);
    // fix #8852 fix-forward (§9.1 / §9.3 / §28.3.8, v0.359): did this `new`
    // site select the record's GENERATED PRIMARY constructor? §28.3.8's
    // *Function-typed holders* names the primary constructor's call as the ONE
    // store site for a record component, so the store rule fires only there;
    // a call that resolved to a DECLARED constructor (§9.3) binds its
    // arguments to that constructor's parameters, not to the components. The
    // selection is the compiler's own §22.6 answer, published by
    // `ExprTC::resolvePrimaryBodyCtorOverload` and read through
    // `SemaContext::newCtorSelection` — never re-derived here.
    // // per §9.1, §9.3, §28.3.8, v0.359
    bool recordNewSelectsGeneratedPrimary(const ast::NewExpr& ne,
                                          const sema::TypeSymbol* ts) const;
    // The `with(...)` / construction sites reached through a RETURNED
    // expression, including the nested forms `checkRecordAndWithFromTemporary-
    // Recursive` recurs into (a collection literal's elements, a conditional's
    // arms). // per §9.7, §28.3.8, v0.359
    void checkRecordFnComponentStoreRecursive(const ast::Expr& e);
    // The record's storage COMPONENTS, in the two views the store sites need:
    //
    //  - `positional`: the §9.1 positional components in DECLARATION order, so
    //    that constructor argument i binds to positional component i — the same
    //    index alignment `checkRecordFromTemporary` reads. It carries EVERY
    //    positional component (not only the function-typed ones), because the
    //    index of the argument is the index of the component and the function-
    //    typed test is applied to the component the argument actually binds.
    //  - `byName`: the §9.2 body components (auto-properties and fields),
    //    name-keyed, for the `with(...)` override and the named-argument
    //    spelling of a construction argument.
    //
    // The two views are read through the two sema primitives that provide
    // them: `sema::recordPositionalFieldSymbols` (the index-aligned
    // positional view) and `sema::recordStorageMembers` (the per-member
    // facts — the name and the type). The `RecordStorageMember::isPositional`
    // flag is deliberately NOT read: the sema walk fills `rsm` member by
    // member and never assigns that flag, so it keeps its initialiser and
    // reads `false` for a §9.1 positional component too — a reader of that
    // flag loses the positional index alignment entirely (measured: every
    // positional-record construction was classified as having no positional
    // component, and no argument was ever bound to one). The positional set
    // is identified by the member SYMBOL instead, which the walk yields for
    // every member it visits. // per §9.1, §9.2, §9.7, v0.359
    void recordStorageComponents(
        const sema::TypeSymbol* ts,
        std::vector<std::pair<std::string_view, const sema::TypeRef*>>& positional,
        std::vector<std::pair<std::string_view, const sema::TypeRef*>>& byName)
        const;
    // fix #8962 (§28.3 closure bullet, *Set-erasing positions*, v0.359): the
    // DECLARED type of the record component each argument of `new R(...)`
    // binds to at the record's GENERATED primary constructor (§9.1) — index-
    // aligned with `ne.args`, null where an argument binds no component (an
    // unmatched name, an overflow) or where the call is not the generated
    // primary's. `scopedPreScanExpr` reads it to place a record component at
    // a set-erasing position, as it places a resolved constructor's
    // parameter. // per §9.1, §28.3
    std::vector<const sema::TypeRef*> recordCtorArgComponentTypes(
        const ast::NewExpr& ne) const;
    // The capture that makes a function value's source set NON-EMPTY, or null
    // when the value is capture-free. `why` receives the clause naming the
    // capture, for the diagnostic.
    //
    // §28.3.8's *Provenance* clause 1 reads a lambda literal's set off the
    // borrows it captures; clause 6 reads a local's set off the forms the
    // flow analysis traces it to; clause 3 gives a plain function-typed
    // PARAMETER a set of its own ("its signature announces no set, so the
    // value is bounded by the call"); §9.4's receiver leg adds the
    // receiver's own contribution. // per §28.3.8, §9.4, v0.359
    const ast::IdentifierExpr* fnValueSourceCapture(const ast::Expr& value,
                                                    std::string& why);
    // fix #10510 (§28.3.8 *Provenance* clause 1 and 2, v0.361): the capture
    // that makes a function value's source set NON-EMPTY, read off ONE
    // identifier the value captures — a lambda literal's free variable
    // (clause 1) or a bound method reference's receiver (clause 2). ONE
    // reader, so the two spellings of the same function value cannot drift.
    //
    // `body` is the lambda the identifier was captured in, or null for a
    // method reference — a method reference has no body, so every identifier
    // it captures is declared OUTSIDE it (the §19.3 pattern-binding leg reads
    // the lambda's own span to tell the two apart).
    //
    // `why` receives the clause naming the capture, for the diagnostic.
    // // per §28.3.8, v0.361
    bool fnValueBindingCapture(const ast::IdentifierExpr& id,
                               sema::Symbol* sym, const ast::LambdaExpr* body,
                               std::string& why);
    // fix #10510 (§27.6, §28.3.8 *Provenance* clause 2, v0.361): the
    // identifier a BOUND METHOD REFERENCE captures — its receiver, read as a
    // capture of the formed function value.
    //
    // §27.6: "the instance is captured at formation — by reference for class-
    // or interface-typed receivers, by copy for value-shaped receivers".
    // §28.3.8 *Provenance* clause 2: "A method reference contributes its
    // bound receiver's source, as a capture".
    //
    // The capture is the receiver: the ROOT identifier of the receiver
    // expression (the binding whose value it reads) for the qualified
    // spelling `d.M` — and for the NULL-ASSERTED spelling `d!.M` too
    // (§7.8: "`x!` asserts non-nullness … the result is the non-nullable
    // form of the expression", so the `!` narrows the TYPE and reads the
    // same place) — the method-group identifier for the BARE spelling `M`
    // (whose receiver is the enclosing `this`).
    //
    // Returns null when the expression is not a method reference (a call, a
    // property or field read, a reference to `Dispose` / `DisposeAsync` —
    // §27.6's own formation rule owns those).
    // // per §27.6, §28.3.8, v0.361
    const ast::IdentifierExpr* methodReferenceCaptureId(
        const ast::Expr& value) const;
    // fix #10510 (§27.6, §9.4, §28.3.8, v0.361): the RECEIVER a bound method
    // reference captures, when that receiver IS the ENCLOSING receiver — the
    // leg §9.4's receiver rule judges.
    //
    // §9.4 (v0.361): "a closure formed in the body — a lambda that names
    // `this`, explicitly or through a bare member read resolving to the
    // receiver, or a bound method reference over it (§27.6) — captures the
    // fixed receiver value by copy". So a bound method reference over the
    // receiver is the SAME receiver capture a lambda over it is, and the
    // receiver leg judges it too.
    //
    // The ENCLOSING receiver is the BARE method group (`M`, whose instance is
    // the implicit `this`) and `this.M` / `base.M`. Returns null when the
    // receiver is a LOCAL or a PARAMETER (the per-identifier leg judges
    // those), when it is a MEMBER READ (`d.f`, `this.f`, `name.Shout` — §27.6's
    // by-copy rule and the place it lives judge those), when the member is a
    // STATIC one (static storage carries nothing), or when the expression is
    // not a method reference at all.
    // // per §27.6, §9.4, §28.3.8, v0.361
    const ast::IdentifierExpr* methodReferenceReceiverId(
        const ast::Expr& value) const;
    // fix #10510 (§27.6, §9.4, §28.3.8, v0.361): whether the binding a bound
    // method reference reads its receiver THROUGH is the ENCLOSING receiver —
    // `this` / `base`, or a bare instance member read (an implicit-`this`
    // access, `name.Shout`).
    //
    // A member read of the enclosing receiver is a PLACE inside it, so its
    // source is the receiver's source — the caller's object — while §27.6's
    // by-copy rule reads the member's own value.
    // // per §27.6, §9.4, §28.3.8, v0.361
    bool methodReferenceReceiverBaseIsEnclosing(const ast::Expr& value) const;
    // fix #10510 (§27.6, v0.361): the RECEIVER EXPRESSION a bound method
    // reference binds — the immediate target of the member access (`d.M` → `d`;
    // `this.name.Shout` → `this.name`). Null for the BARE method group, whose
    // receiver is the enclosing `this`.
    // // per §27.6, v0.361
    const ast::Expr* methodReferenceReceiverExpr(const ast::Expr& value) const;
    // fix #10510 (§27.6, §28.3.8 *Provenance* clauses 1 and 2, §9.4, v0.361):
    // whether a bound method reference's receiver is VALUE-SHAPED — the kind
    // §27.6 captures BY COPY ("by reference for class- or interface-typed
    // receivers, by copy for value-shaped receivers — a record, an enum, a
    // copyable choice, a non-owning inline array, a primitive, the unit value,
    // and the two identity-free reference values, `string` and a function
    // value"). A value-shaped receiver's capture is the VALUE (the borrows it
    // carries), not the binding — so its source set is not the binding's.
    // // per §27.6, §28.3.8, §9.4, v0.361
    bool methodReferenceReceiverIsValueShaped(const ast::Expr& value) const;
    // narrow #10910 (§27.6, §36.1, v0.376): refuses a reference to a BUILT-IN
    // type's method whose by-reference receiver is read through a local that
    // views a built-in class without owning it. This pass records no source
    // for such a view, so the reference would carry none. Called for every
    // member read `checkRead` walks.
    void checkBuiltinMethodReferenceReceiver(const ast::Expr& ref);
    // A local that views an object of a built-in class and has no source here.
    bool isUnfollowedBuiltinView(sema::LocalSymbol* ls);
    // narrow #10910 (§27.6, §39.1, v0.376): refuses such a reference as the
    // value of an arm of a conditional or `case` expression or as an element
    // of a collection literal (`position` names which), through which no
    // borrow source is read.
    void checkBuiltinMethodReferenceOperand(const ast::Expr* value,
                                            std::string_view position);
    // fix #10510 (§27.6, §28.3.8 *Provenance* clause 2, §9.4, v0.361): the
    // capture a bound method reference contributes, and whether it is the
    // enclosing RECEIVER (the bare method group, or a reference over `this`)
    // — which §9.4's receiver leg judges — or a BINDING, which the
    // per-identifier capture test judges.
    //
    // §27.6's capture rule decides the shape: "the instance is captured at
    // formation — by reference for class- or interface-typed receivers, by
    // copy for value-shaped receivers".
    //
    // `why` receives the clause naming the capture, for the diagnostic.
    // // per §27.6, §28.3.8, §9.4, v0.361
    const ast::IdentifierExpr* methodReferenceCapture(const ast::Expr& value,
                                                     std::string& why);
    // The no-temporary-source rule of §9.7 at one field or payload slot.
    bool bindsTemporaryToBorrow(const sema::TypeRef* slot, const ast::Expr& arg);
    // Does a call that borrows `argument` borrow a temporary, and is the record,
    // span or choice `e` the result of a call that does?
    bool lendsTemporary(const ast::Expr& argument);
    bool carriesTemporaryArgument(const ast::Expr& e);
    // The receiver of a call of a standard-library member, null for any other call.
    const ast::Expr* builtinMemberReceiver(const ast::Expr& e) const;
    // Is `e` an owned built-in collection that no name holds?
    bool isUnboundOwnedCollection(const ast::Expr& e);
    // Are the elements read from `e` borrows of what a temporary collection owns, or
    // may own (§41.1)?
    bool lendsElementsOfTemporary(const ast::Expr& e);
    bool mayBeLiteralNode(const sema::TypeRef* type);
    // How elements are read. `node`: one may be a node of a literal. `reference`: it is
    // a reference to an object. `through`: they are read out of an element of the
    // collection, which is an owning or a borrowing collection or something else.
    struct ElementRead {
        enum class Through { Nothing, Owning, Borrowing, Other };
        bool node = false;
        bool reference = false;
        Through through = Through::Nothing;
    };
    ElementRead readOfElement(const sema::TypeRef* type);
    // Where one element, of type `element`, that is read out of `collection` came from: a
    // temporary, or somewhere else (§41.1). `Undecided`: a call of the program made the
    // collection and its signature does not say what the elements borrow from, or one of
    // the suppliers cannot be named. Greater is worse.
    enum class ElementOrigin { Elsewhere, Undecided, Temporary };
    // What can have put the element there: the expressions that the walk ends at. `call`: a
    // call of the program is among the makers, and its signature decides. `copied`: the
    // standard library has copied or queried what the call returned. `built`: a constructor
    // of the standard library was given an element. `unnamed`: something that is not in
    // `values` can have put the element there.
    struct ElementSuppliers {
        std::vector<const ast::Expr*> values;
        bool call = false;
        bool copied = false;
        bool built = false;
        bool unnamed = false;
    };
    ElementOrigin elementOrigin(const ast::Expr& collection, const sema::TypeRef* element,
                                ElementSuppliers* suppliers = nullptr);
    // The same, without asking whether the suppliers can be named.
    ElementOrigin walkElementOrigin(const ast::Expr& collection, const sema::TypeRef* element,
                                    ElementSuppliers& suppliers);
    // The same for `made`, one arm, by what made it.
    ElementOrigin madeElementOrigin(const ast::Expr& made, const sema::TypeRef* element,
                                    ElementSuppliers& suppliers);
    // The same for the collection that `call`, a method of the program, returns `owned`:
    // somewhere else where each argument that can supply an element outlives the expression.
    ElementOrigin returnedElementOrigin(const ast::CallExpr& call, const sema::TypeRef* element,
                                        ElementSuppliers& suppliers);
    // The object that `call` is made on, with `.` or `?.`, or null.
    const ast::Expr* calledOn(const ast::CallExpr& call) const;
    // Is every source of what `supplier` gives a name that `supplierSources` finds, or
    // something that outlives the method? `isLocal` is set where one is bound to a scope.
    bool supplierIsNamed(const ast::Expr& supplier, const sema::TypeRef* element,
                         bool& isLocal);
    // Can `value` give an element, by its type?
    bool canSupply(const ast::Expr& value, const sema::TypeRef* element);
    // Is `e` read from names only?
    bool startsFromNames(const ast::Expr& e, const sema::TypeRef* element, bool& isLocal);
    // Is every part of a value of `type` that can supply an element an element itself?
    bool holdsElementDirectly(const sema::TypeRef* type, const sema::TypeRef* element);
    // Can a value of the declared type `type` supply an element of the class or interface
    // type `element`? `Maybe`: it can keep one where the type does not say so. `exact`: the
    // object is of that very class and of none that is derived from it.
    enum class Supplies { No, Maybe, Yes };
    Supplies suppliesElement(const sema::TypeRef* type, const sema::TypeRef* element,
                             std::vector<const sema::TypeSymbol*>& within,
                             bool exact = false);
    // What supplied the element that `read` takes out of a collection that a call of the
    // program made. False if no such call made it, if its signature does not decide, or if
    // the read is of a copy or a query of the collection and `ofCopies` is not set.
    bool elementSuppliers(const ast::Expr& read, std::vector<const ast::Expr*>& values,
                          bool ofCopies = false);
    // The locals that what these suppliers give borrows.
    std::vector<sema::Symbol*> supplierSources(const std::vector<const ast::Expr*>& suppliers);
    // Names what the elements of `supplier` borrow, as `nameHeldSources` does.
    bool nameSuppliedSources(const ast::Expr& supplier, const sema::TypeRef* element,
                             const sema::Symbol* holder,
                             std::vector<LocalOwnership::HeldBorrow>& out);
    // Is `call` of a method or a function value of a program?
    bool isProgramCall(const ast::CallExpr& call) const;
    bool readsFromTemporary(const ast::Expr& e, ElementRead read);
    bool armReadsFromTemporary(const ast::Expr& value, ElementRead read);
    bool isOwnedSourceOf(const sema::TypeRef* collection, ElementRead read);
    // Does the value of `e` outlive such a collection that it depends on: a lazy
    // query over it, or a copy of borrows from it (§39.4, §41.1)? A query holds the
    // collection that it is called on, so that one asks whether the value leaves the
    // body. The message, or null.
    const char* holdsTemporaryCollection(const ast::Expr& e, bool leavesBody);
    const char* armHoldsTemporaryCollection(const ast::Expr& e, bool leavesBody);
    // The same for an argument that an `owned` parameter takes.
    void refuseHeldTemporaryArgument(const ast::Expr& argument);
    // True when `e` is a temporary (not a named place — identifier / member
    // access / index slot — whose storage can outlive the construction).
    bool exprIsTemporary(const ast::Expr& e);
    // Is what lends `value` a temporary?
    bool lenderIsTemporary(const ast::Expr& value);
    // The object that a chain of instance calls and of field, property and element reads
    // lends from (§36.4, §36.5), or `e` itself: a call that mints or returns `owned`
    // lends nothing. `this` or `base`, or the callee name of a call without a receiver,
    // stands for the caller's object.
    const ast::Expr& lendingReceiver(const ast::Expr& e);
    // The standard-library collection or query that `e` reads an element out of, or null.
    const ast::Expr* readElementSource(const ast::Expr& e) const;
    bool rhsIsVacuousBorrowPin(const ast::Expr& e) const;
    bool rhsIsDisposableClassType(const sema::TypeRef* rt);
    // §28.9 (v0.237) trivial-dispose discharge-warning exemption (#2654):
    // is `ld` a plain `var` whose drop-site value is a trivial-dispose CLASS?
    // The key is the PRODUCED type for a `new` / call initializer and the
    // local's declared type otherwise (fix #4418, §28.9 v0.357; the name keeps
    // its `new` history). Consulted ONLY to suppress the §28.3 auto-drop WARNING — the
    // `autoDropAtScopeEnd` flag and the emitted scope-end free are unaffected.
    // fix #2666: the inline-array-field arm of the trivial-dispose predicate
    // is now tested INSIDE `common::isNonTrivialDisposeClass` itself, so the
    // `classChainHasOwningInlineArrayField` companion walk this method used
    // to consult (#2654) is removed — see `localIsTrivialDisposeNewBinding`'s
    // header comment for the rationale and the #2666 walk-through.
    bool localIsTrivialDisposeNewBinding(
        const ast::LocalDecl& ld, const sema::LocalSymbol* ls,
        const std::unordered_set<const sema::Symbol*>& reassigned);
    // fix #4418 (§28.9, §28.3.4, v0.357): the producer walk behind it -- the
    // produced type of `new`/call, peeled through `!`, every arm of a join
    // (`??`, if-expression, expression-`case`) trivial, and a `move x`
    // re-keyed on x's own producer. Unrecognised forms answer false.
    bool producedValueIsTrivialDispose(
        const ast::Expr& e, const sema::TypeRef* target,
        const std::unordered_set<const sema::Symbol*>& reassigned, int depth);
    bool movedSourceIsTrivialDispose(
        const ast::Expr& operand,
        const std::unordered_set<const sema::Symbol*>& reassigned, int depth);

    // narrow #4743: the TYPE-classification half of `localIsTrivialDisposeNewBinding`,
    // factored out so the owned-PARAMETER must-use gate reads the same
    // authority as the owned-LOCAL one instead of a second, looser spelling.
    //
    // POSITIVE predicate: true only when `t` is PROVABLY a trivial-dispose
    // class. That polarity is the whole point. `common::isNonTrivialDispose
    // Class` asks the opposite question and its `false` is NOT a
    // trivial-dispose certificate — it is also `false` for a null TypeRef, a
    // non-`Named` kind, a declaration-less builtin head (`OwningArray<T>`, an
    // iterator/async FRAME), an uninstantiated bare type parameter, and every
    // non-`Class` declaration kind (an INTERFACE above all). §28.9 names
    // those as NEVER trivial-dispose in so many words — "an interface type is
    // never trivial-dispose, its conformance set being open across modules",
    // "it is therefore not defined for a compiler-synthesized frame", and
    // "the owned-element variants of the standard collection types … are
    // **not** trivial-dispose at any instantiation" — so negating the
    // non-trivial predicate to drive an EXEMPTION suppresses obligations the
    // spec still requires be announced. A wrong answer here is a retained
    // (noisy) warning rather than a hidden obligation, the same direction
    // `localIsTrivialDisposeNewBinding`'s header commits to. // per §28.9
    bool typeIsProvablyTrivialDisposeClass(const sema::TypeRef* t);
    // fix #4418 (§28.9, v0.357): the declared-type arm at the two holder forms
    // with no producer. WARNING-suppression only.
    bool ownedParamIsTrivialDispose(const sema::ParameterSymbol& ps);
    bool iterVarIsTrivialDispose(const ast::ForStmt& fs,
                                 const sema::LocalSymbol& ls);

    // §28.8.1 / fix #3586 — test-only accessor: true when `s` was recorded
    // as lexically inside a `try` by collectStmtsInsideTry. Exposed so the
    // walker-coverage regression tests for fix #3586 can verify the CaseStmt
    // arm directly; the consumer of `stmtsInsideTry_` (§28.8.1's deferred-
    // firing path) currently skips a whole `case` on purpose, so the gap is
    // latent and otherwise untestable. Read-only — the walker is the only
    // mutator. // per §28.8.1
    bool isStmtInsideTry(const ast::Stmt* s) const {
        return stmtsInsideTry_.count(s) > 0;
    }

private:
    sema::SemaContext& ctx_;
    const ast::TypeDecl* enclosingType_;  // see the constructor
    std::unordered_map<sema::Symbol*, LocalOwnership> states_;
    // fix #4141 (§21.5/§28.3, v0.298): pending `break`/`continue` arm
    // end-states to be JOINED into the IMMEDIATELY enclosing loop's
    // post-loop join, rather than folded into the if/case's own join
    // (which would be a false-reject — see `armDivertsToEnclosingLoop`).
    // Each entry is a snapshot of `states_` at the point of an unlabeled
    // `break`/`continue` (offset 0) that terminates an if/case arm
    // inside this walker; the immediately enclosing `While`/`For`
    // handler pops and joins every entry pushed during its body's walk.
    // Labeled forms targeting an OUTER loop (offset > 0) are deferred to
    // #4146's Stage 2 ("lambda bodies through the real CFG") — this
    // walker has no mechanism to skip past intervening loop constructs
    // when joining, and the over-conservative fallback (folding the arm
    // into the immediate join) is sound-direction only.
    std::vector<BlockState> pendingDivertedStates_;
    // Async-readiness 3c: true while analysing an `async` method/lambda body.
    // Gates the at-await-site Pattern A/B checks and the SuspendLocal
    // annotation so they never affect a synchronous body. // per §30.5
    bool isAsync_ = false;
    bool isGenericBody_ = false;
    // §28.8.1 (#763): true while analysing a DESTRUCTOR body. Inside a
    // destructor the field-restoration rule does NOT require reassigning a
    // moved-from owned field — the object is being torn down and no future read
    // of the field occurs ("the field-restoration rule does not require
    // reassignment inside a destructor"). Gates the field-moved-from-at-exit
    // check so a `move this.f` whose taken value is otherwise discharged is not
    // spuriously rejected. // per §28.8.1
    bool isDestructor_ = false;
    // §37.3 (v0.376): the ENCLOSING METHOD of the body this pass analyses,
    // whether that method is a `DisposeAsync` OVERRIDE — the one body in
    // which §37.3 admits the chained `base.DisposeAsync()` (§37.9 step 2's
    // chain, and not a disposal of `this`) — and the extents of the LAMBDAS
    // nested in it (the exemption is for the override body "itself, not in a
    // lambda nested in it", so the receiver's POSITION decides). Null for
    // every body that is not a method body (a constructor, a destructor, an
    // operator, an accessor, an extension body) — and for those the chain is
    // never admitted. Set by `setEnclosingMethod`. // per §37.3, §37.9
    const ast::MethodDecl* enclosingMethod_ = nullptr;
    void noteHeldOwnedParameter(const ast::Expr& returned);
    void noteOwnedClassArguments(const ast::CallExpr& call);
    bool disposeAsyncOverrideBody_ = false;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> nestedLambdaExtents_;
    // §28.3 / §28.6 / §5.11 (#1007): the enclosing method's DECLARED return type
    // and whether it was declared `owned`. An owning-collection / owning-wrapper
    // return type (`OwningArray<T>`, `OwningTask<T>`, `Shared<T>`, …) names ELEMENT
    // ownership (§5.11); the CONTAINER-ownership axis is the separate `owned`
    // qualifier. A method declared `: OwningArray<T>` (no `owned`) that hands back
    // a BORROW (a non-owned param, a borrowed local, a plain field read) launders
    // that borrow into a value the caller tracks as owned — a double-free. The
    // return check (handleReturn) consults these to reject that case. Null/false
    // for constructors, destructors, operators, lambdas, and non-owning returns.
    // // per §28.3, §28.6, §5.11
    const ast::Type* returnType_ = nullptr;
    bool returnOwned_ = false;
    bool inheritsOwnedReturn_ = false;  // see setInheritsOwnedReturn
    // §28.3 (v0.180, #1547): true when the enclosing method is `static` (and
    // therefore has no `this` / receiver). A static method's borrow-return
    // options are strictly narrower than an instance method's: the borrow-
    // lifetime rule admits only a receiver-sourced borrow (an instance
    // method's `this`/its fields) or an extension method's receiver-parameter
    // borrow — neither of which a static method has. checkStaticBorrowReturn
    // consults this flag. Extension methods are never `static` (§26.3 rejects
    // a `static` modifier inside an extension block), so `isStatic_` unambigu-
    // ously means "no receiver at all," not merely "no `this`-keyword access."
    // False for constructors/destructors/operators (no return-borrow rule
    // applies to them here) and for instance methods. // per §28.3
    bool isStatic_ = false;
    // §28.3 *Bare-type-parameter returns* (v0.194, #1801 S6): true when this
    // method's declared return type is a bare type parameter (method- or
    // enclosing-type-level, non-`owned`) that is NOT `where T: value`-constrained.
    // Gates checkBareTypeParamReturn's callee-side admission. Computed once by
    // computeBareReturnContext. // per §28.3 v0.194
    bool returnIsBareTypeParam_ = false;
    // §28.3 (v0.194 S10; #1885): true when this method implements/overrides a
    // generic declaration whose return type is a bare type parameter, so its
    // return classification is inherited (callers dispatch through the generic
    // signature and re-establish borrows against their own arguments). Gates OFF
    // checkInstanceBorrowReturn — a parameter-sourced borrow return from such a
    // body is admitted, exactly as the bare-T rule admits it. Set from the
    // GenericReturnContext computed in checkMember. // per §28.3 v0.194
    bool returnInheritsBareTypeParam_ = false;
    // §28.3 (v0.196, #1910): when `returnInheritsBareTypeParam_` is true, the
    // positions in this method's parameter list that correspond to a SOURCE
    // parameter in the inherited declaration. checkInstanceBorrowReturn uses
    // these to admit parameter-sourced borrow returns ONLY at source
    // positions — a non-source parameter return is still rejected, because
    // its borrow's source is not re-established at every caller. Empty when
    // `returnInheritsBareTypeParam_` is false (no carve-out to gate). Set
    // from the GenericReturnContext computed in checkMember. // per §28.3
    // v0.196
    std::vector<std::size_t> inheritedBareTypeParamSourcePositions_;
    // §28.3 (v0.194, #1801 S6): true when the bare-type-parameter return's
    // POTENTIAL SOURCE SET is structurally empty — a static method with no plain
    // (non-`owned`) parameter whose declared type mentions the returned parameter.
    // With an empty set the factory regime governs the callee body (owned/fresh
    // returns admitted, static-storage rejected — checkStaticBorrowReturn and the
    // factory rule), so checkBareTypeParamReturn is a no-op. Only a NON-empty set
    // (an instance receiver or a plain source parameter) admits the receiver- /
    // parameter-sourced borrow returns. Defaults true (a no-op) so a non-bare-T
    // method is never affected. // per §28.3 v0.194
    bool bareReturnSourceSetEmpty_ = true;
    // fix #5661 (§28.3 *Argument contributions* clause 4, v0.326): the generic
    // context of the body being analysed, kept so the capture reduction
    // (deferredActivationCaptureSources) can POSITIONALLY recognize a bare type
    // parameter and apply §28.1 clause 5's `where T: value` exclusion — the
    // class-or-interface assumption that clause 4 reads a type-parameter-typed
    // argument under. Null for a non-generic body (no parameter can name a type
    // parameter then, so every capture takes the concrete classification).
    // Set by computeBareReturnContext, which runs before any statement visit.
    // // per §28.3 v0.326, §28.1 v0.326, §14.2
    const GenericReturnContext* genericCtx_ = nullptr;
    // prep #4146 Stage 2-A (§28.3, v0.298): CFG build options for lambda body
    // CFGs constructed by runLambdaBody. Initialised to the default (full CFG
    // with exception edges, same as buildCFG's default for method bodies).
    flow::CFGBuildOptions buildOpts_;
    // §28.3 v0.194 *Bare-type-parameter returns* Callee side, per-instantiation-
    // category admission (#2064): true when the returned parameter is constrained
    // `where T: class` at its own level, so every substitution is class/interface
    // and the body-side reject is decidable at the declaration. False for a
    // mixed-domain parameter (no class constraint) — value substitutions are
    // spec-vacuous and the body is admitted at the declaration; the per-call-site
    // class-substitution check is the recorded residual. Defaults false (the
    // check is a no-op) so a non-bare-T method is never affected.
    // // per §28.3 v0.194, §3.6 rule 2
    bool bareReturnAllClassInstantiations_ = false;
    // §29.3 / §29.8 (#945): true when this method's body uses `yield` (it is an
    // iterator method). A SYNC iterator (sawYield_ && !isAsync_) whose `owned`
    // parameter is never moved out gets §29.8 state-machine auto-dispose instead
    // of the §28.3 normal-exit drop reject; per #1521, the SAME auto-dispose
    // applies whenever `isAsync_` alone is true (a plain, non-iterator `async`
    // method — §30.1's frame-transfer + terminal-state dispose) — see the
    // `sawYield_ || isAsync_` gate in run(). Set at the start of run().
    bool sawYield_ = false;
    // §29.8 (#945): symbols (params or locals) discharged — moved-from or
    // disposed — on AT LEAST ONE path during the dataflow. Recorded by
    // markMovedByName / markDisposedByName. Used by the end-of-method check to
    // distinguish an iterator's owned parameter that is NEVER discharged (safe to
    // auto-dispose unconditionally) from one discharged on some path (kept as a
    // reject — the state machine cannot statically know whether the body moved it
    // out, so auto-disposing would risk a double-free). Monotone (grows only), so
    // it is fixpoint-safe across the dataflow's block re-evaluations.
    std::unordered_set<sema::Symbol*> everDischarged_;
    // fix #4314 (§28.3 / §28.6 / §28.9, v0.298): local symbols whose own
    // DECLARING scope contains a plain bare-identifier reassignment
    // (`sym := E;`) with `producerState(E) == Owned` — the "Pattern 2"
    // (§K1.7/K3.11) idiom of a local that becomes owned via reassignment
    // rather than its own initializer. Populated ONCE per `run()` by
    // `collectReassignedOwnedLocals`, called BEFORE
    // `applyUsingVarBorrowPinInLambdas` (see that call site) so the set is
    // fully populated before the lambda-body pre-pass consults it via
    // `isReassignedOwnedLocalInEnclosingFrame` — unlike `ld->
    // becomesOwnedViaReassign` (set by the MAIN dataflow, which runs AFTER
    // this pre-pass; see that predicate's declaration comment for the
    // measured ordering trap this set exists to avoid). Deliberately NOT
    // cleared/rebuilt per lambda the way `states_` is: this is a per-METHOD
    // static fact, independent of which lambda is currently being walked.
    std::unordered_set<sema::Symbol*> reassignedOwnedLocals_;
    // fix #5278 (§15.4 / §28.3 K3.13): every local assigned to (any `op`, any
    // RHS) by this method's statement scan — feeds
    // `isUnassignedHeapCollectionLiteralLocal`.
    std::unordered_set<sema::Symbol*> assignedLocals_;
    // §28.3 (#1900): locals whose slot DEFINITELY holds a fresh value at the
    // current program point — i.e. the LAST state-changing operation on the local
    // was an UNCONDITIONAL reassignment (`x := new T()` at straight-line scope,
    // not inside a conditional branch). Tracks the consume-and-restore idiom
    // (`s.Take(owned x); x := new Res();`) and the reset-a-resource idiom
    // (`x.Dispose(); x := new Res();`), where the slot is provably fresh on every
    // path reaching scope end despite everDischarged_ being set. A discharge
    // (markMovedByName / markDisposedByName) REMOVES the symbol from the set so
    // a subsequent conditional discharge cannot silently re-poison the local.
    // Used as an additional accept clause in the scope-end auto-drop gate
    // alongside `everDischarged_ == 0` — never as a REPLACEMENT, so the monotone
    // everDischarged_ still protects the conditional-discharge double-free the
    // original gate was designed to catch. NOT monotone: grows on reassign and
    // shrinks on discharge (it represents a current-point fact, not a
    // path-history).
    std::unordered_set<sema::Symbol*> definitelyRestoredLocals_;
    // §28.3 (#1257): every plain (non-`using`) `var` local that a LocalDecl
    // transfer classified as Owned at its declaration. Recorded so the end-of-
    // method auto-drop can flag a nested-scope owned local that is NOT present in
    // the function-exit `endState` — one declared in an inner block that exits
    // normally before the function reaches a throw-only exit (its scope ended, so
    // it is not live at the function exit, and when the sole exit is a throw the
    // exit state may be empty entirely). Such a local is never flagged by the
    // endState loop, and codegen's fallback unwind-only disposal cannot fire (the
    // inner scope was popped before the outer throw unwinds) → leak. Monotone
    // (grows only) like `everDischarged_`, so it is fixpoint-safe.
    std::unordered_set<sema::Symbol*> everOwnedPlainLocals_;
    // fix #5427 (§28.3 K7.4 / K1.4, §28.3 *Auto-drop (affine)*, v0.313): the
    // `owned` PARAMETERS whose discharge shapes have ALL been recorded as
    // SLOT-NULLING transfers, and those that have NOT. A bare owned parameter
    // stored into an `owned` field is K3.1's transfer; codegen nulls the
    // parameter's slot at that store (#5218 / #5274's
    // `nullTransferredOwnedLocalSlot`, gated on `isOwnedFieldStoreTarget`), and
    // an `owned` ARGUMENT transfer nulls it too (#1918's
    // `transferredOwnedArgSlots` in buildOrderedArgs). Each is therefore exactly
    // the case K7.4 admits: "owned ⊓ moved-from ... = maybe-consumed ...
    // **scope-end disposal per-path**" — the null-guarded method-end
    // `dynamicDispose` skips the moved path and disposes the un-moved one.
    //
    // DENY BY DEFAULT (the reason `ownedParamTransfersNullSlot` is a pair and
    // not a single set): any discharge shape that does NOT null the slot must
    // record the parameter in `ownedParamNonNullingTransferSyms_`, so a
    // parameter with a mixed discharge history keeps the §28.3 reject rather
    // than being admitted on the strength of one nulling store. Monotone (grows
    // only), so it is fixpoint-safe under the O3b suppress/re-diagnose passes.
    std::unordered_set<sema::Symbol*> ownedParamFieldStoreTransfers_;
    std::unordered_set<sema::Symbol*> ownedParamNonNullingTransferSyms_;
    // The gate read by the end-of-method auto-drop. True only for an `owned`
    // parameter with at least one slot-nulling transfer recorded AND none
    // recorded as non-nulling — the exact precondition under which the
    // null-guarded per-path disposal is exactly-once.
    bool ownedParamTransfersNullSlot(sema::Symbol* sym) const {
        if (ownedParamNonNullingTransferSyms_.count(sym)) return false;
        return ownedParamFieldStoreTransfers_.count(sym) != 0;
    }
    // §29.2 / §28.3 v0.157 (#1329): every owned iteration variable seeded by
    // seedOwnedIterVar for the CURRENT method. Used by the post-endState
    // break-body check: a seeded iter var absent from endState AND never
    // discharged (everDischarged_.count == 0) leaked via a break-only body —
    // the break edge is not a loopEdge so item=Owned is not propagated to the
    // after block via unionKeys=true. Monotone (grows only), fixpoint-safe.
    std::unordered_set<sema::Symbol*> seededIterVarSyms_;
    // §30.5 / §29.2 (#1888): every owned local (in particular a drained
    // `OwningTask<T>` for-loop iteration variable) that a Pattern B `await`
    // consumed — recorded by recordAwaitOperandConsume. The await IS the
    // discharge ("task discharged by the await; no further obligation", §30.5),
    // so the §29.2 owned-iter-var auto-drop must STILL flag the iter var for a
    // body-end task disposal (the frame is never freed by the await itself —
    // codegen frees a bound task via a scope/body-end fire-and-forget, exactly as
    // a plain `var t := M(); await t;` does) but WITHOUT the spurious must-use
    // warning, matching the warning-free plain-local await. Monotone, fixpoint-safe.
    std::unordered_set<sema::Symbol*> awaitDischargedIterVars_;
    // §28.3 / #1387: every `out owned var` INLINE local whose declaring call
    // appears in a WHILE-LOOP CONDITION (block.isLoopHeader == true). While-
    // condition items are potentially overwritten on each iteration (the slot is
    // shared across iterations via ensureOutVarSlots' alreadyMapped check), so
    // an intermediate value that was not disposed before the next iteration leaks.
    // Auto-drop can only dispose the FINAL slot value → incomplete. These symbols
    // are excluded from the §28.3 affine auto-drop (undischarged keeps the hard
    // error). If-condition and statement-level `out owned var` locals are NOT in
    // this set — they are written at most once, making auto-drop exactly-once-safe.
    // Monotone (grows only), fixpoint-safe.  // per §28.3, §22.4
    std::unordered_set<sema::Symbol*> loopCondOutOwnedSyms_;
    // §28.3 / §28.11 (#1466): every PRE-DECLARED nullable out-owned recipient —
    // `var item: T? := null; coll.TryX(out item);` — i.e. the reachable plain
    // `out item` call-site form at an `out owned` parameter (distinct from the
    // inline `out owned var` / `out using var` forms). markOutOwnedArgs marks
    // such a local Owned unconditionally (conservative for the false path where
    // TryX returned false and the local stays null). The end-of-scope check
    // consults this set to give an undischarged recipient a null-guarded AUTO-
    // DROP (§28.3 warning + scope-end reclaim) instead of the hard discharge
    // error — a recipient is provably null on the Try* false path, so forcing an
    // explicit discharge there would over-reject the idiomatic empty/false
    // pattern (the #1466 REDO reason). Monotone (grows only), fixpoint-safe.
    std::unordered_set<sema::Symbol*> preDeclaredOutOwnedRecipients_;
    // §28.3 (v0.180) consume-site freeze: per-local READ-use source offsets,
    // precomputed once by collectBorrowUses before the dataflow. A borrow-holder
    // is *live* at a consume site (a `move`, an `owned`-argument transfer, or a
    // drop-on-overwrite reassignment) when it has a reachable later use; the
    // freeze query looks for a use textually after the consume, plus the
    // loop-back-edge cases below. Keyed by the read identifier's resolved symbol;
    // SourceLocation::offset (0-based buffer index) is a total source order.
    std::unordered_map<const sema::Symbol*, std::vector<std::uint32_t>>
        borrowUseOffsets_;
    // The body that they were read from.
    const std::vector<std::unique_ptr<ast::Stmt>>* borrowUsesOf_ = nullptr;
    // §40.1: the arguments of the body that a call runs only while it runs: "a plain
    // parameter is call-bounded: the callback is scoped to the call". Each stands at a
    // plain function-typed parameter of a method of the program, or is given to a
    // built-in operator over a sequence; and the call gives back a primitive or
    // nothing, so no frame and no task keeps it.
    std::unordered_set<const ast::Expr*> callBoundedArgs_;
    void noteCallBoundedArguments(const std::vector<std::unique_ptr<ast::Stmt>>& body);
    // The text of an assignment that ends the borrow its target held.
    struct BorrowRebind {
        std::uint32_t begin;
        std::uint32_t end;
        bool joined = false;  // an `if` or `case` with such an assignment in every arm
    };
    // §28.3 (v0.180) consume-site freeze: one `while` / `for` loop body.
    //
    // `first`/`second` are the [lo, hi] source-offset extent of the body
    // (bounded by the identifier offsets it contains — loop-statement spans are
    // not populated by the parser). A holder use textually *before* a consume
    // but inside the SAME enclosing loop re-executes after the consume via the
    // back edge, so it keeps the borrow live — the sound closure of the textual
    // "used-after" query over loops.
    //
    // `decls` are the DECLARATION NODES of the locals declared inside the body
    // (issue #8988): a binding declared inside the loop body is re-created on
    // every iteration, so the back edge reaches a FRESH binding — not a later
    // use of the previous iteration's one. The list is the per-iteration
    // binding set the freeze query consults before it lets a back edge keep a
    // borrow live.
    struct LoopBodyScan {
        std::uint32_t first = UINT32_MAX;
        std::uint32_t second = 0;
        std::uint32_t begin = 0;  // where the loop statement starts
        std::uint32_t end = 0;    // and where it ends
        std::vector<const ast::Node*> decls;
        // issue #9678: the pre-scan met an expression / statement kind it
        // does not walk inside this body, so a read of a holder could have
        // gone unseen: the body is OPAQUE and no per-iteration holder may be
        // judged confined to its iteration. Fails closed. // per §28.3.9
        bool opaque = false;
        // §39.2: the assignments every iteration reaches (see
        // `borrowRebinds_`), and the nesting that says so.
        std::unordered_map<const sema::Symbol*, std::vector<BorrowRebind>>
            rebinds;
        unsigned baseDepth = 0;
        unsigned baseTry = 0;  // the `try` statements around the loop
    };
    std::vector<LoopBodyScan> loopBodySpans_;
    // §39.2: "some path from the site reaches a later use of it". No path leads
    // from [begin, end], the body of an `if` or `case` arm, to a use after `end`
    // and before `unreachedUntil`: the other arms, or everything after an arm
    // that returns or throws.
    struct ArmLeft {
        std::uint32_t begin = 0;
        std::uint32_t end = 0;
        std::uint32_t unreachedUntil = 0;
        // Where the innermost loop starts, if every path through the arm leaves it.
        std::uint32_t leftLoop = UINT32_MAX;
        // The assignments that every path through the arm reaches.
        std::unordered_map<const sema::Symbol*, std::vector<BorrowRebind>> rebinds;
        // The same under a `try` around the arm: an exception may skip them.
        std::unordered_set<const sema::Symbol*> reboundInTry;
        bool leaves = false;  // the arm holds a `break`, `continue` or `return`
    };
    std::vector<ArmLeft> armsLeft_;
    // Records what every one of `arms` assigns as assigned by the statement around them.
    void noteRebindsOfEveryArm(
        const std::vector<const std::vector<std::unique_ptr<ast::Stmt>>*>& arms,
        const ast::Stmt& statement);
    void noteBorrowRebindOf(const sema::Symbol* holder, BorrowRebind rebind);
    struct ArmScan {
        unsigned depth;
        std::unordered_map<const sema::Symbol*, std::vector<BorrowRebind>> rebinds;
        std::unordered_set<const sema::Symbol*> reboundInTry;
    };
    std::vector<ArmScan> borrowArms_;  // the arms being scanned, innermost last
    // The body of a `try`, with the assignments that stand directly in it: what follows
    // one of them in that body runs after it.
    struct TryBody {
        std::uint32_t begin = 0;
        std::uint32_t end = 0;
        unsigned depth = 0;
        std::unordered_map<const sema::Symbol*, std::vector<BorrowRebind>> rebinds;
        // No `catch` of the `try`, which ends at `whole`, comes to the code after it.
        bool caughtLeaves = false;
        std::uint32_t whole = 0;
        bool holds(std::uint32_t at) const { return at >= begin && at <= end; }
    };
    using TryRebinds = std::unordered_map<const sema::Symbol*, std::vector<BorrowRebind>>;
    std::vector<TryBody> tryBodies_;
    std::vector<TryBody> handlerBodies_;  // the same for each `catch` arm and `finally`
    std::vector<TryBody> borrowTries_;  // the ones being scanned, innermost last
    // Whether an exception that leaves the loop skips the code at `site`: no `try` around
    // the loop catches it and goes on there, and no loop comes back to it.
    bool throwSkips(const LoopBodyScan& loop, std::uint32_t site) const;
    std::vector<std::uint32_t> borrowJumps_;  // every `break` and `continue`
    // The `finally` blocks, by begin and end, that a `break` or `continue` of their `try`
    // runs on its way to another place than the code after them.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> finallyOfJump_;
    void noteFinallyOfJump(const ast::TryStmt& statement);
    // Every expression that may throw, `return` and `yield return`: each may leave a
    // loop for a `catch` or a `finally`.
    std::vector<std::uint32_t> borrowThrows_;
    void noteBorrowThrow(const ast::Expr& e, std::uint32_t attributeOffset);
    // Whether no iteration of the loop that starts at `loop` follows `offset`.
    bool leavesLoopAfter(std::uint32_t offset, std::uint32_t loop) const;
    unsigned borrowUseTryDepth_ = 0;
    // The body of a `for` and what its iterable borrows (§29.2, §39.2).
    struct LoopSource {
        std::uint32_t begin;
        std::uint32_t end;
        // Where the loop starts, if leaving it uses the source no more: an inline
        // array has no enumerator to dispose. UINT32_MAX for any other source.
        std::uint32_t freeAtExit;
        const sema::Symbol* variable;
        // Whether each element is the source's own, so that a local which took one
        // still borrows from the source after the loop (§36.4).
        bool lendsElements;
        std::vector<const sema::Symbol*> sources;
    };
    std::vector<LoopSource> loopSources_;
    // The recorded reads of each local that can carry its borrow somewhere else:
    // all but a read of a value with no borrow in it (`b.N` with an `int` result,
    // `b = null`), and every read inside a lambda body, a capture (#9678).
    std::unordered_map<const sema::Symbol*, std::unordered_set<std::uint32_t>>
        borrowWideUses_;
    // The locals with a read that stores the borrow in a collection, a field or
    // an element, and whether the scan is inside such a stored value.
    std::unordered_set<const sema::Symbol*> borrowStoredOut_;
    unsigned borrowStoreDepth_ = 0;
    // The same for the operands of a call that may keep them (`mayStoreOperand`).
    std::unordered_set<const sema::Symbol*> borrowGivenAway_;
    unsigned borrowGivenDepth_ = 0;
    // The locals that a lambda body reads.
    std::unordered_set<const sema::Symbol*> borrowCaptured_;
    // The locals that may take a borrow from each local, by an initializer, an
    // assignment, a pattern or a loop, and the ones that take the value that is
    // being scanned.
    std::unordered_map<
        const sema::Symbol*,
        std::unordered_map<const sema::Symbol*, std::vector<std::uint32_t>>>
        borrowFlows_;  // each with the reads that gave it
    std::vector<const sema::Symbol*> borrowTakers_;
    // Where the value of `a := v;` ends, by the offset of `a`.
    std::unordered_map<std::uint32_t, std::uint32_t> assignedValueEnds_;
    // issue #9678: > 0 while recordBorrowUseExpr is inside a lambda body.
    unsigned borrowLambdaDepth_ = 0;
    // Transient stack of the loop bodies currently being scanned by
    // collectBorrowUses (innermost last); accumulates each loop's identifier
    // extent and its per-iteration declaration set. Populated and drained
    // during the pre-pass only.
    std::vector<LoopBodyScan> loopScanStack_;
    // §28.3 (v0.186, #1726) consume-site freeze: for each local of borrow-
    // bearing-record type (a span, canonically — isBorrowBearingRecordOrSpan),
    // the source binding(s) whose borrow the record carries, computed at the
    // local's declaration as the identifier root(s) of its initializer chain
    // (`buf.AsSpan()` / `s.Slice(r)` → `buf`/`s`; a `new Rec(a, b)` record →
    // the borrow-carrying arg roots). The spec (v0.186): "A live local of
    // borrow-bearing record type ... counts as a live local borrow of every
    // carried borrow's source ... for as long as `s` is live." These record
    // locals carry NO LocalOwnership.source (they are value-typed records;
    // setting one would perturb the §9.7 escape-on-return / field-store checks,
    // which the spec assigns to §9.7's own escape bullets, not to this freeze).
    // So the freeze consults this map IN ADDITION to states_. A root may itself
    // be another record local — the query resolves transitively.
    //
    // §28.3 (#1741): each carried source records the source-offset WINDOW
    // [from, until) during which the local views it, so a straight-line
    // reassignment (`s := other.AsSpan();`) retires the old source and installs
    // the new one at the reassignment offset R — the old window closes at R (a
    // use of `s` after R no longer keeps the old source live, fixing the stale
    // over-rejection) and the new source opens [R, MAX) (a use of `s` after R
    // now keeps the NEW source live, closing the symmetric under-rejection).
    // A declaration opens [initOffset, MAX). Populated by
    // collectRecordBorrowSource / re-collected on reassignment in the same
    // pre-pass as borrowUseOffsets_. // per §28.3, §4.19, §9.7
    struct RecordBorrowSource {
        const sema::Symbol* source;
        std::uint32_t from;   // source offset at/after which the local views it
        std::uint32_t until;  // source offset before which it views it (MAX=open)
    };
    std::unordered_map<const sema::Symbol*, std::vector<RecordBorrowSource>>
        recordBorrowLocalSource_;
    // fix #6296 (§28.3 *Provenance* clause 1, v0.338): the CAPTURE-SOURCE set
    // a FUNCTION-TYPED local carries, as the spec's LEAST FIXPOINT over the
    // capture relation.
    //
    // §28.3 (v0.338) requires, for a lambda literal, "a captured function
    // value its own set, **transitively**", and — for sets that depend on one
    // another through captures — "they are the least sets that satisfy this
    // clause: a cycle adds nothing beyond the sources its assignments carry in
    // from outside it". Neither half was implemented: the capture-source walk
    // (`borrowSourceForExpr`'s Shape 3 and `checkClosureEscapesOnReturn`'s
    // capture loop) classified each captured identifier only as an owned
    // scope-bound local (`isEscapeBoundLocal`) or as a borrow-bearing
    // record/span/choice carrier, and a captured FUNCTION-typed local is
    // neither — so the walk returned nothing and the holder's set stayed
    // EMPTY. Measured on the issue's own repro: the transitive two-hop chain
    // (`var h := lambda() => do return it; end; var g := lambda() => h();
    // return g;`) compiled CLEAN over a `using var it` source, and the f↔g
    // cyclic variant did the same and then crashed codegen. The cycle is a
    // SYMPTOM of the missing transitive half, not a separate defect — see the
    // termination argument on collectCaptureSourceFixpoint.
    //
    // Keyed by the function-typed local's symbol; the value is the least set
    // of escape-bound source symbols that local carries. Populated ONCE, by the
    // pre-pass collectCaptureSourceFixpoint, which runs before the dataflow so
    // every consumer sees a complete, order-independent answer.
    std::unordered_map<const sema::Symbol*, std::vector<sema::Symbol*>>
        captureSourceFixpoint_;
    // fix #6296 (§28.3 *Provenance* clause 1, v0.338): the pre-pass. Collects
    // the capture relation over function-typed locals in the body and iterates
    // it to the LEAST FIXPOINT.
    //
    // TERMINATION (the spec's clause is a least fixpoint, so a loop is the
    // honest implementation; the argument is what makes the loop safe):
    // iterate the monotone operator "carry the union of my captured
    // function-typed locals' sets" from the empty map. The carrier is a set
    // over a FINITE universe — the escape-bound symbols of this one method
    // body — so every iteration only ADDS members to a set drawn from a finite
    // domain. A strictly-increasing sequence of subsets of a finite set is
    // bounded in length by |universe| (each non-fixed-point round adds at
    // least one member to at least one set, and no round ever removes one), so
    // the loop reaches a fixed point in finitely many rounds and cannot spin.
    // The round count is therefore a PROOF, not a cap: the loop exits only on
    // a round that adds nothing, never on a depth or iteration limit that
    // would silently stop checking. (A depth cap here is exactly the defect
    // class this repo's guards exist to prevent.) // per §28.3, v0.338
    void collectCaptureSourceFixpoint(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void collectCaptureSourceFixpointStmt(const ast::Stmt& s);
    void collectCaptureSourceFixpointInit(const ast::Node& ld);
    // fix #6296 (§28.3 *Provenance* clause 1, v0.338): the shared "value `v` is
    // assigned to `holder`" entry point, covering both the lambda-literal and
    // bare-identifier-alias spellings. Single so the two cannot drift.
    // per §28.3, v0.338
    void collectCaptureSourcesInto(sema::Symbol* holder, const ast::Expr& value);
    // fix #6296 (§28.3 *Provenance* clause 1, v0.338): the fixpoint's input
    // relation, split by contribution kind — edges are the function-typed
    // locals a holder INHERITS from, leaves the escape-bound sources it captures
    // DIRECTLY. Scratch for collectCaptureSourceFixpoint only; cleared there.
    std::unordered_map<const sema::Symbol*, std::vector<sema::Symbol*>>
        captureEdgeSets_;
    std::unordered_map<const sema::Symbol*, std::vector<sema::Symbol*>>
        captureLeafSets_;
    // The lambdas assigned to a holder.
    std::unordered_map<const sema::Symbol*, std::vector<const ast::LambdaExpr*>>
        captureLambdas_;
    // fix #6296 (§28.3 *Provenance* clause 1, v0.338): the escape-bound
    // sources `sym` — a function-typed local — carries, per the fixpoint map.
    // Empty when `sym` is not a tracked function-typed local or carries no
    // escape-bound source. // per §28.3, v0.338
    const std::vector<sema::Symbol*>& captureSourcesOf(
        const sema::Symbol* sym) const;
    // fix #6296 (§28.3 *Provenance* clause 1, v0.338): the first LIVE
    // escape-bound source in `sym`'s carried set, or null. The fixpoint map is
    // syntactic; liveness is applied HERE because only at consumption is
    // `states_` populated (the pre-pass runs before the dataflow). Single-source
    // convenience for the capture walks, which report one borrow at a time.
    // per §28.3, v0.338
    sema::Symbol* captureSourceOf(const sema::Symbol* sym);
    // The same for what reaches the read `name` (clause 6).
    sema::Symbol* captureSourceAt(const ast::IdentifierExpr& name);
    // fix #8837 (§28.3 *Provenance* clause 1, K3.13, v0.359): the live
    // escape-bound source a captured BORROWED local contributes. `var b := t;`
    // is a borrow (K3.13), and clause 1 counts "a captured borrowed local or
    // parameter [as] that binding's source", so a lambda capturing `b` carries
    // `t` exactly as one capturing `t` does. Null unless `sym` is a local
    // whose current tracked borrow source (`states_[sym].source`, the root of
    // the alias chain — Shape 1 of borrowSourceForExpr records the root) is
    // still a live escape-bound obligation here. // per §28.3, v0.359
    sema::Symbol* capturedAliasEscapeBoundSource(const sema::Symbol* sym) const;
    // §39.2: where a local is assigned a value that does not read the local
    // itself. The borrow it held ends there, so a use past that point is no use
    // of it. `borrowRebinds_` has the assignments that every path through the
    // body (or, for a lambda's own local, the lambda) reaches; a loop's record
    // has those that every iteration reaches.
    std::unordered_map<const sema::Symbol*, std::vector<BorrowRebind>>
        borrowRebinds_;
    // §28.3 (#1741): conditional-nesting depth of the freeze pre-pass walk. The
    // method body and unconditional `do…end` blocks are depth 0; each if / elif
    // / else / while / for / try-catch-finally body adds one. A reassignment's
    // precise old-source retirement (window close) is applied ONLY at the depth
    // of the local's declaration (`borrowDeclDepth_`; 0 for any other holder),
    // where the rebind runs on every path that keeps the local; a deeper one
    // might not, so the old source stays live on the not-taken paths and the
    // window is left open.
    unsigned borrowUseCondDepth_ = 0;
    std::unordered_map<const sema::Symbol*, unsigned> borrowDeclDepth_;
    // §28.3 / §28.7 (v0.180, #1465): reassigned owned locals whose drop-on-
    // overwrite codegen implements (disposeDisplacedOwnedClassLocal — plain owned
    // class/interface locals; collections/wrappers/tasks excluded). For these the
    // displaced value is disposed at each overwrite, so the FINAL value is safely
    // auto-dropped at scope end (§28.3); they are NOT excluded from affine
    // auto-drop the way other reassigned locals are. This closes the #1465
    // over-rejection (reassigning an owned local and letting it auto-drop).
    std::unordered_set<const sema::Symbol*> reassignedDropCovered_;
    // §28.3 / §28.9 (#861): block-nesting depth of each local's declaration,
    // keyed by its `LocalDecl` AST node (== `LocalSymbol::decl`). The method
    // body is depth 0; each nested do-end / if-branch / loop / try-arm body adds
    // one. Populated at the start of run(). Used by checkBorrowStoreEscape to
    // decide whether a closure assigned to a plain local escapes: the target
    // outlives the captured source iff its declaring block is strictly
    // shallower (smaller depth) — sound because both are in scope at the
    // assignment, so their blocks lie on a single nesting path.
    std::unordered_map<const ast::Node*, int> localDepth_;
    // fix #7468 (§28.11 *Borrowing collections* → *Storing a borrow*,
    // v0.357): the ESCAPE half of §28.11's exemption ("a collection that is a
    // local of the body and does not escape it"), as `collectEscapingLocals`
    // computes it once per body under the report mode. All keyed by the
    // `LocalDecl` node `localDepth_` uses.
    //   * `escapeScanFrame_` — the locals the scan ran over (this frame's);
    //   * `escapingLocalDecls_` — those with an occurrence the scan cannot
    //     positively follow as staying in the frame (an alias, a rebinding, a
    //     `move`, a return, a store, a capture by an escaping closure, …);
    //   * `escapeScanIncomplete_` — the scan met a form it does not know, so
    //     no local of the body gets the exemption;
    //   * the CLOSURE side: per lambda, its holder local (when it is bound
    //     directly as the initializer of a local of this frame), the locals
    //     of this frame it captures, and whether its value escapes directly;
    //     a fixpoint closes "a lambda escapes when it escapes directly or its
    //     holder escapes, and then its captures escape with it";
    //   * `closureStack_` — the lambdas whose body the walk is inside (a
    //     nested closure's captures are carried by the outer one too).
    std::unordered_set<const ast::Node*> escapeScanFrame_;
    std::unordered_set<const ast::Node*> escapingLocalDecls_;
    bool escapeScanIncomplete_ = false;
    std::unordered_map<const ast::LambdaExpr*, const ast::Node*>
        lambdaHolderLocal_;
    std::unordered_map<const ast::LambdaExpr*, std::vector<const ast::Node*>>
        lambdaCaptureLocals_;
    std::unordered_set<const ast::LambdaExpr*> lambdaEscapesDirectly_;
    std::vector<const ast::LambdaExpr*> closureStack_;
    // fix #3727 (§28.3 *Borrow lifetime rules* / §28.9, v0.286): the depths
    // above, SEALED as they stood the FIRST time `collectLocalDepths` ran on
    // this analyzer instance — i.e. the frame that lexically ENCLOSES every
    // lambda body this instance will later check.
    //
    // Why a second copy of the same map is not a second AUTHORITY: it is
    // written by `collectLocalDepths` itself, in one place, from the same walk;
    // nothing recomputes a depth and nothing decides "which block encloses
    // which" a second way. What it preserves is the INPUT that
    // `checkOneLambdaBodyEscapes` (Ownership.cpp) deliberately clears: that
    // driver saves, clears and re-seeds `localDepth_` from ONE lambda body so
    // the §31.1 depth comparison answers about that body — which is exactly
    // right for a source declared INSIDE it, and leaves a source (and target)
    // declared OUTSIDE it with no depth at all (issue 3727: a measured
    // heap-use-after-free).
    //
    // Sealing on the FIRST call is what makes an entry's depth meaningful:
    //   * from `run()` the first call is line ~221's `collectLocalDepths(body)`
    //     over the whole METHOD body, long before `checkLambdaBodyEscapes` runs
    //     at the bottom — so the seal is the method frame;
    //   * on the instances that never call `run()` at all (a property /
    //     operator / accessor `=> E` body: `mo.checkLambdaBodyEscapesExpr(...)`
    //     on a fresh `MethodOwnership`) the first call is the OUTERMOST lambda
    //     body `collectBodyLambdas` yields — again a frame enclosing every
    //     later one it can be consulted about.
    // A miss is always safe: both readers require a POSITIVE hit for BOTH the
    // target and the source before comparing (`enclosingFrameDepthOf` returns
    // -1 otherwise), and a decl recorded in some UNRELATED frame (a sibling
    // lambda's body) can never be named from the body being checked — it is not
    // in scope there — so a hit for both operands proves both live in the one
    // sealed frame, on a single nesting path, with comparable depths.
    // // per §28.3, §28.9, v0.286
    //
    // fix #3743 (§28.3 / §28.9 / §27.5, v0.286): the seal is a CHAIN of frames,
    // not one frame. #3727 sealed only the frame `collectLocalDepths` walked
    // first, and that walk deliberately never enters a `LambdaExpr` (the #3656
    // statement grammar), so an owned local declared in an ENCLOSING LAMBDA's
    // own body was a key of no map at all and `checkBorrowStoreEscape` returned
    // before any comparison — issue 3743, a measured SIGSEGV one frame further
    // out than 3727's. Each entry therefore carries WHICH frame declared it
    // (`frameLevel`: 0 is the frame walked first, +1 per enclosing-lambda
    // nesting step) beside its block depth WITHIN that frame, and the escape
    // comparison is lexicographic on the pair. That is the same "strictly
    // encloses" question the single-frame form asked, extended to the one axis
    // it could not express: descending into a lambda body is a scope step
    // exactly as descending into a `do ... end` is, and along the ancestor
    // chain of ANY assignment both operands are in lexical scope, so their
    // (frameLevel, blockDepth) pairs lie on one strictly-increasing path — the
    // single-nesting-path argument above, one level up.
    struct EnclosingFrameSite {
        // -1 in BOTH fields is the DECLINE answer (`enclosingFrameSiteOf`'s
        // miss), never a guess — see that declaration.
        int frameLevel = -1;
        int blockDepth = -1;
    };
    std::unordered_map<const ast::Node*, EnclosingFrameSite>
        enclosingFrameLocalDepth_;
    bool enclosingFrameDepthsSealed_ = false;
    // fix #3727: the enclosing frame's OWNED-obligation facts, seeded lazily
    // from `enclosingFrameLocalDepth_` through the same `localIsOwnedObligation`
    // authority `seedLambdaBodyOwnedLocals` uses (Ownership.cpp). Built at most
    // once per instance because both of its inputs are settled by the time a
    // lambda-body escape pass can ask: the depth map is sealed, and
    // `applyUsingVarBorrowPinInLambdas` (#2166) has already run at the top of
    // `run()`. // per §28.3, §28.9, v0.286
    std::optional<BlockState> enclosingFrameOwnedStates_;
    // Slice O8 / §28.8.1 (#867): the CURRENT block's `move this.field`
    // tracker — the field's name maps to its moved-from state. The transfer
    // functions (recordMovesIn / handleDischarge mark; handleAssignment clear)
    // mutate this map exactly as they mutate `states_` for locals. The CFG
    // driver (runDataflow) seeds it from the block's merged entry field facts
    // before each block and snapshots it into the block's `FlowState` exit
    // after, so the facts participate in the §28.8.1 join (moved-from on ANY
    // path → reported at exit). fieldMoveLoc_ stores the move-site location for
    // diagnostics (path-insensitive: last move site per field name wins; it
    // only fixes the reported error location). // per §28.8.1, #867
    FieldMovedFrom fieldMovedFrom_;
    std::unordered_map<std::string_view, SourceLocation> fieldMoveLoc_;

    // §28.8.1 "Exception paths are not exempt" (#3080): the statements lying
    // lexically inside a `try` of THIS method — its body, a catch arm body, or the
    // finally body. `checkThrowableWhileFieldMovedFrom` deliberately does NOT fire
    // on them: an exception raised inside a `try` need not leave the method, and
    // the catch arm may itself restore the field, so a throwable expression there
    // is not necessarily an unrestored *exit* and firing would reject legal
    // programs. That leaves the in-`try` case a residual hole (#3241 R1): deciding
    // it needs
    // one exception edge per throwable SITE — the precise F2 the CFG builder
    // explicitly defers ("A more precise F2 would emit one edge per throwable call
    // site; for now we over-approximate", src/flow/CFG.cpp:544) — because the one
    // edge it does emit leaves the try body's END block, a program point AFTER the
    // restoring assignment has already run. Filled by collectStmtsInsideTry before
    // the dataflow, so the answer is stable across the fixpoint passes.
    // // per §28.8.1, #3080
    std::unordered_set<const ast::Stmt*> stmtsInsideTry_;

    // §28.8.1 (#3241 R2): a parallel map from in-`try` statement to the
    // IMMEDIATE enclosing TryStmt. The set above answers "is this in any
    // try?" (used by the original R1 skip); this map answers "which try?"
    // (used by the R2 deferred-check firing to know whose catch arms to ask).
    // Populated by collectStmtsInsideTryStmt on the same recursive pass that
    // fills the set, with the IMMEDIATE enclosing try tracked as the call
    // descends. A statement lexically inside a nested try is associated
    // with the INNERMOST enclosing try (the one whose catch arms are the
    // relevant resolution set for the §28.8.1 exception edge). // per
    // §28.8.1, #3241 R2
    std::unordered_map<const ast::Stmt*, const ast::TryStmt*> stmtsInsideTryByStmt_;

    // §28.8.1 (#3241 R2): deferred in-`try` throwable checks. When a
    // throwable in a try body sees a moved-from field, we cannot decide if
    // it's a violation until we know whether the catch arms restore the
    // field — the dataflow's exitState for the catch arm's last block is
    // empty in the current build (pre-existing #3241 R1 residue: the CFG
    // throwability edge is one over-approximated end-of-body edge, not per
    // throwable site, so the at-exit OR-merge does not see the catch arm's
    // restored state for the in-`try` case). So the fire uses a SYNTACTIC
    // check on the catch arm body — does it contain a top-level
    // restoring assignment to the field? — which is conservative in the
    // safe direction (a catch arm that conditionally restores would be
    // reported as "may not restore"; an under-approximation that misses
    // rather than invents a violation, matching the R1 in-`try` skip's
    // safety posture). Each entry is the throwable's site + the moved
    // fields at that site + the IMMEDIATE enclosing try. Populated during
    // the dataflow and the final emit pass; report()'s suppressDiag_ gate
    // emits the diagnostic exactly once at the final pass. // per §28.8.1,
    // #3241 R2
    struct PendingThrowableInTryCheck {
        const ast::TryStmt* enclosingTry;
        const ast::Expr* throwable;
        std::vector<std::string_view> moved;
    };
    std::vector<PendingThrowableInTryCheck> pendingThrowableInTryChecks_;

    // §28.3 / #892: for loop-header Branch blocks, the ownership state
    // BEFORE the condition expression is evaluated. A while condition
    // `s.TryPop(out owned item)` marks `item` Owned in the post-condition
    // exit state (which flows to the body-entry on the true edge). But on
    // the false (skip) exit — when TryPop returns false and `item` was not
    // written — the local should still carry its pre-condition state (e.g.
    // null/Disposed from the prior body iteration), not the Owned state that
    // the post-condition exit has. This map stores, for each loop header,
    // the locals (and fields) state captured just before processBlock calls
    // handleDischarge on the condition so computeEntry can use it when
    // folding the header→after skip edge. Populated by processBlock; consumed
    // by computeEntry's foldPred lambda. // per §28.3, #892
    std::unordered_map<const flow::CFGBlock*, FlowState> loopSkipExitState_;

    // §28.3 / #1407: for each non-loop if/elif Branch block whose condition
    // declares `out owned var` inline locals, the set of those symbols. On the
    // FALSE edge (TryPop returned false → the local was NOT written), those
    // symbols retain their pre-condition state — null/absent, NOT the Owned
    // state handleDischarge marks unconditionally. foldPred in computeEntry
    // demotes them to PolyNull on the false edge so a discharge inside the
    // then-branch alone correctly satisfies the obligation:
    //   then-branch exit: Disposed ⊓ false-edge: PolyNull = Disposed (OK)
    // vs. the pre-fix wrong meet:
    //   then-branch exit: Disposed ⊓ false-edge: Owned = Owned (spurious).
    // Monotone (grows only), fixpoint-safe. // per §28.3, #1407
    std::unordered_map<const flow::CFGBlock*,
                       std::unordered_set<sema::Symbol*>> ifCondOutOwnedSyms_;

    // fix #9750 (§28.3, §22.4, v0.360): the TRUE-edge twin of
    // ifCondOutOwnedSyms_ — the recipients a controlling expression
    // definitely does NOT write on its TRUE edge (succs[0]), e.g. `item` in
    // `if not s.TryPop(out var item) then return; end`. Demoted to PolyNull
    // on that edge only. Applies to if/elif branches and loop headers alike
    // (a loop header's succs[0] is its body). Populated by processBlock from
    // condOutOwnedEdgeDemotions; consumed by computeEntry's foldPred.
    std::unordered_map<const flow::CFGBlock*,
                       std::unordered_set<sema::Symbol*>> condTrueEdgeOutOwnedSyms_;
    // fix #9750: loop headers whose condition MAY write an `out owned` or a
    // #9734 borrow `out` recipient on the skip edge
    // (`while not s.TryPop(out var item) do …`).
    // Their skip edge takes the post-condition state, not loopSkipExitState_'s
    // pre-condition snapshot (which would drop the written recipient).
    std::unordered_set<const flow::CFGBlock*> loopSkipWritesOutOwned_;

    // Slice O3b: the loop fixpoint re-processes loop bodies until the
    // per-block states stabilize. The transfer functions emit diagnostics
    // as a side effect; running them while iterating to the fixpoint would
    // emit each diagnostic once per pass. So the fixpoint iterations run
    // with diagnostics suppressed, and a single final pass
    // (suppressDiag_ == false) over the stabilized entry states emits each
    // diagnostic exactly once. Every transfer-function report routes
    // through `report()` so the flag is honoured in one place.
    bool suppressDiag_ = false;

    // fix #8767 (§28.3.10 *Owned local discharge requirement*, §28.9, v0.359):
    // the GETTER-BODY scope-exit mode. A property/indexer accessor body runs
    // the ownership dataflow (so its owned locals get the §28.3.10 affine
    // auto-drop and the scope-end free), but the METHOD-body-ONLY rules the
    // dataflow also carries must not start firing in a getter body: the #926
    // comment records that a getter body runs "a NARROW getter-return check,
    // not the full pass, so existing getters/setters surface no unrelated new
    // diagnostics", and the #5252 comment says the same about "bringing them
    // under the full pass" — "a separate blast". So in this mode every
    // diagnostic the pass would raise is SUPPRESSED, and the only one that
    // still fires is the §28.3.10 must-use lint at the implicit-drop site —
    // the lint is the rule's own announcement of the new drop site, and
    // §28.3.10 makes the rule "uniform across body kinds". (The carve below
    // narrows even that lint: it fires where the scope-end drop actually
    // happens.)
    //
    // The convention that implements it: a diagnostic reported DIRECTLY
    // (`ctx_.diagnostics().report`) is one this mode KEEPS (the §28.3.10
    // must-use lints at the scope-exit sweep's implicit-drop sites are all
    // reported that way), and a diagnostic reported through `report()` is one
    // this mode SUPPRESSES (the §21.1 `const`-local rejections and the §28.3
    // hard "would be dropped here without disposal" error were routed
    // through `report()` for exactly this reason). A suppressed rejection
    // does NOT by itself leave the pre-fix behaviour in place: the free this
    // mode arms is new, and the §28.3 rejections it suppresses are what make
    // that free sound. So a suppressed ERROR is recorded
    // (`getterSuppressedError_`), and `runGetterBody` withdraws every
    // scope-end free the run armed when one was — the pre-fix bounded leak,
    // the safe direction.
    //
    // The mode ALSO narrows the scope-end DISPOSAL itself: it arms the
    // §28.3.10 scope-end free only where the local's scope-end value is
    // OWNED. A local that was reassigned holds, at its scope end, whatever
    // its last store put there — and a BORROW there is not owned at all, so
    // disposing it would dispose the borrow's SOURCE (a heap-use-after-free
    // of a value the getter body does not own). See the carve in
    // `MethodOwnership::run`'s nested-scope mirror for the full argument and
    // the measurement.
    bool getterScopeOnly_ = false;

    // fix #8767 fix-forward (§28.3, §28.3.10, v0.359): the getter mode
    // SUPPRESSES a rejection, but it must not FORGET one. The §28.3
    // borrow-lifetime ("would outlive its source"), closure-sink ("captures
    // ... whose source is disposed at scope end"), borrowed-field-store and
    // consume-site-freeze rejections are what make the §28.3.10 scope-end
    // free SOUND in a method body: a program that reaches the free without
    // one of them firing has no borrow of the freed local left alive. A
    // getter body in which one of them WOULD fire has such a borrow, so its
    // scope-end frees are withdrawn (`runGetterBody`) — the pre-fix bounded
    // leak, the safe direction. Recorded only on the final, unsuppressed pass
    // (`suppressDiag_` marks a fixpoint iteration, whose reports are not
    // verdicts).
    bool getterSuppressedError_ = false;

    // fix #9098 (§28.2, v0.359): set while the lambda-body pre-pass walks a
    // loop body or a `finally` body a SECOND time (`rewalkLambdaBlock`). The
    // second visit exists for ONE family of verdicts, §28.2's use after a
    // disposal that reaches the use on every / some path, so `report` lets
    // only that family through (and the notes that belong to it) and drops a
    // report identical to one already made (severity, location, message).
    // Everything else the second visit would say -- a move across iterations
    // is the flow-insensitive pre-pass's documented, separate gap (#4117,
    // #4141) -- is not this fix's to change.
    bool dedupDiag_ = false;
    bool rewalkLastErrorPassed_ = false;

    // fix #11334 (§36.1, §37.4, v0.376): the lambda bodies the TWO lambda
    // pre-passes have already walked, so that each body is walked ONCE per
    // pass. The pre-passes walk a nested lambda from its IMMEDIATE enclosing
    // scope (#4271's contract), and the enclosing scope's walk finds the
    // nested lambda — so the flat "every lambda in the method body" list at
    // the top of each pass reaches a body the enclosing-scope walk already
    // reached, and the pre-fix code walked it AGAIN, once per ancestor
    // (2^(L-1) walks for a chain of L nested lambdas — #11334's measured
    // 1.7x per level). The set is per pass (the two passes are independent)
    // and is cleared at the start of each pass.
    std::unordered_set<const ast::LambdaExpr*> lambdaPinBodiesWalked_;
    std::unordered_set<const ast::LambdaExpr*> lambdaDiscardBodiesWalked_;

    void report(Severity sev, SourceLocation loc, std::string msg) {
        if (suppressDiag_) return;
        if (dedupDiag_) {
            if (sev == Severity::Note) {
                if (!rewalkLastErrorPassed_) return;
            } else {
                rewalkLastErrorPassed_ =
                    msg.find("after a dominating explicit Dispose()") !=
                        std::string::npos ||
                    msg.find("may have already been disposed on another "
                             "branch") != std::string::npos ||
                    msg.find("which was disposed before this invocation") !=
                        std::string::npos ||
                    msg.find("is disposed again here") != std::string::npos;
                if (!rewalkLastErrorPassed_) return;
            }
            for (const auto& d : ctx_.diagnostics().diagnostics())
                if (d.severity == sev && d.location.offset == loc.offset &&
                    d.location.line == loc.line &&
                    d.location.column == loc.column && d.message == msg)
                    return;
        }
        if (getterScopeOnly_) {
            if (sev == Severity::Error) getterSuppressedError_ = true;
            return;
        }
        ctx_.diagnostics().report(sev, loc, std::move(msg));
    }

    void visitStmt(const ast::Stmt& s);

    // Categorize the initializer expression to determine the local's
    // initial ownership state (slice O1 producer table — minimal).
    OwnershipState producerState(const ast::Expr& e);

    // §36.4: whether the value of `e` is owned or a borrow, or that the
    // compiler cannot tell. A binding named by `e`, by an arm or by the body of
    // a binding atom is an unmarked read, so a borrow. Whether a NAMED binding
    // itself owns its value is `states_`' answer, not this one's.
    ValueOwnership valueOwnership(const ast::Expr& e);
    ValueOwnership joinOwnership(const std::vector<const ast::Expr*>& arms);
    std::vector<const ast::Expr*> joinArms(const ast::Expr& value);

    // §36.3: what the binding that `id` names holds; the answer
    // `valueOwnership` leaves to the state. Owned: an Owned-state local, an
    // `owned` parameter, a payload an owning match transferred. Borrowed: a
    // binding the producers table makes a borrow (a plain parameter, `this`,
    // a `catch` or loop variable, a binding of a borrowing match, a `const`)
    // and a Borrowed-state local whose store proved the loan
    // (`LocalOwnership::holdsLoan`). Unknown: a Borrowed-state local without
    // that proof, which is what an unclassified producer leaves; a null; a
    // value. // per §36.3, §36.4, v0.376
    ValueOwnership bindingOwnership(const ast::IdentifierExpr& id);
    // `null` and `default(T?)` of a class or interface type (§36.4).
    bool startsNull(const ast::Expr& e) const;
    // Whether every arm of `e` is one of them.
    bool yieldsNullOnly(const ast::Expr& e) const;
    // Whether an arm of `e` is a `default` expression.
    bool yieldsDefault(const ast::Expr& e) const;
    // The value a store receives, for a position where a borrow is an error
    // (§37.3). A bare name there (also `x!`) is no arm: it hands over what
    // the binding owns, so `bindingOwnership` answers. Any other form is
    // `valueOwnership`'s, except that a name in an arm or in an atom's body
    // is a borrow only of a classified binding; over an unclassified one, and
    // for a value that is no class instance, the answer is Unknown.
    ValueOwnership storedValueOwnership(const ast::Expr& value);
    // True when `storedValueOwnership` proves a borrow. A join with a
    // borrowed arm counts unless an arm is owned: that join is mixed, and the
    // mixed-meet rule (K7.3) reports it.
    bool storesProvenBorrow(const ast::Expr& value);
    // §36.3 *State match on reassignment*: is `as` the store of an unmarked binding read,
    // which is a borrow, into the local `target` that owns its value? Reports it.
    bool refuseUnmarkedBindingAtOwnedState(const ast::AssignmentStmt& as,
                                           const ast::IdentifierExpr& target);
    // Does the local `sym`, named by `target`, hold a borrow with a source, so that an
    // owned value may not be stored in it (§36.3)?
    bool holdsBorrowWithSource(const ast::IdentifierExpr& target, sema::Symbol* sym,
                               const LocalOwnership& st);
    // The state match for `??=` over the local `sym`, whose kept value and the stored one meet
    // as the operands of `??` do (§7.7).
    bool refusesBindingAtCoalesce(const ast::AssignmentStmt& as,
                                  const ast::IdentifierExpr& target,
                                  sema::Symbol* sym, const LocalOwnership& st);
    // Refuse the store of a borrow by `as` into `target`, a local in an owned
    // state (§36.3). True if the store is refused.
    bool refuseBorrowAtOwnedState(const ast::AssignmentStmt& as,
                                  const ast::IdentifierExpr& target,
                                  const sema::Symbol* sym, LocalOwnership& st);
    // `value` itself, or the arms of the `??`, `if` or `case` it is, seen
    // through `!` and binding atoms: "a nested `??`, `if` or `case` arm
    // examined by its own arms" (§37.4). A block-bodied `case` arm has none.
    void forEachValueArm(const ast::Expr& value,
                         const std::function<void(const ast::Expr&)>& fn) const;
    // Gives `local` the state of the value stored in it (`producerState`)
    // and records whether that value is a borrow for certain
    // (`LocalOwnership::holdsLoan`). Every initializer and assignment of a
    // tracked local goes through here. // per §36.3, v0.376 (#11056)
    void adoptStoredValue(LocalOwnership& local, const ast::Expr& value);
    // A local bound to `value` holds a borrow for certain: `var x := y;` over
    // a classified binding ("borrowed from an unmarked binding read", §36.3),
    // or a value `storedValueOwnership` calls Borrowed or PartlyBorrowed.
    bool storeLeavesLoan(const ast::Expr& value);
    // fix #11056 (§29.2 *Iterator yield ownership*, Appendix F K3.7, v0.376):
    // the operand of `yield return` in an owning iterator is consumed
    // "exactly as for `return` under an `owned` return type". Reports a
    // proven borrow there.
    void checkOwningYieldOperand(const ast::Expr& value);

    // §21.1 (v0.201), fix #2709: THE authority for "would §21.1 reject this as
    // a `const` local's initializer?". Exactly two callers, and they are the
    // whole point of it existing:
    //   * visitStmt's `LocalConstDecl` arm, as the OUTER GATE on the whole
    //     rejection — the branches inside it only select a message;
    //   * handleLocalDecl's #2073 vacuous-`using var` lint guard, whose two
    //     messages both END in "use `const x := …;`" and so may fire only
    //     where that remedy actually compiles (#2695).
    // Routing the DECISION (not merely the disjuncts) through one function is
    // what makes them incapable of disagreeing. #2695 established that
    // property for the `producerState == Owned` arm alone, leaving §21.1's
    // other two named categories matched by SEPARATELY MAINTAINED tests on the
    // two sides — the drain-alias producer (closed only by coincidence: both
    // sides happened to spell the same predicate) and the builtin
    // `owned`-returning materializers (not matched on the const side at all,
    // which is #2709's leak).
    //
    // The `LocalConstDecl` arm's message-selecting branches are made TOTAL by
    // a trailing `else` carrying §21.1's general wording, so a disjunct added
    // here without a matching branch still REJECTS (with a less specific
    // message) instead of silently accepting — the accept-and-leak shape
    // #2709 was filed for.
    //
    // #2749 item 2 added the FOURTH disjunct, `common::
    // isBuiltinArrayRangeSliceIndex` — §28.3's "Range slice `arr[r]` on
    // `Array<T>` → Owned" row, an `ast::IndexExpr` that neither `producerState`
    // (no IndexExpr arm) nor the two CallExpr disjuncts could see. It was the
    // SAME live remedy loop #2709 fixed, reachable through the more idiomatic
    // spelling: the spec makes `arr[r]` and `arr.Slice(r)` one operation, so
    // rejecting only the second was an inconsistency #2709 introduced. Note the
    // residual it does NOT fix: `using var s := arr[r]` still leaks (#2753) —
    // that is a disposal defect, not a diagnostic one.
    //
    // It is DIAGNOSTIC-ONLY. It never feeds a disposal, a retain, or a
    // dataflow state — `producerState` remains the sole input to those, and is
    // unchanged. // per §21.1, §28.3, §28.10, §29.11, #2695, #2709, #2749
    bool constInitializerRejected(const ast::Expr& e);

    // SB01-A (§28.3 "Task-family calls produce owned frames", v0.190, SB-01,
    // #1786): the GENERIC GUARD for the caller-side task-family classification.
    // True when the callee `md`'s DECLARED (pre-substitution) return type is a
    // bare type parameter — of `md` itself OR of its enclosing type — so a
    // `Task`-family CALL classification must NOT fire (a bare-T return at
    // `T = Task<int>` is governed by *Bare-type-parameter returns*, #1801, not
    // by this rule). Mirrors the recognizer collectBareTypeParamCallBorrowSource
    // uses (method-level via the shared fact, enclosing-type via the callee
    // symbol's parent generic params).
    bool callDeclaredReturnIsBareTypeParam(const ast::CallExpr& ce,
                                           const ast::MethodDecl& md);

    // §28.3 arm-meet (v0.184, #1661): reject an if-expression / expression-
    // position `case`/`when` whose arms mix an owned value with a borrow.
    // fix #4964 (§28.3 `a ?? b` row, K7.3, v0.307): also the built-in `??`,
    // whose operands are the two arms of the same K7 meet.
    // fix #5060 (§28.3 K7.3, v0.307): the if/case driver runs from every read
    // position too (checkRead's ConditionalExpr/CaseExpr arms), as well as from
    // the binding / return / expr-body drivers, so one node can be reached
    // more than once on the emit pass — dedupe via armMeetReported_, mirroring
    // the coalesceMeetReported_ pattern below.
    void checkArmMeetMixed(const ast::Expr& e);
    std::unordered_set<const ast::Expr*> armMeetReported_;

    // fix #4964: the `??` half of checkArmMeetMixed, and the set of `??`
    // nodes already diagnosed. The `??` check runs from every read position
    // (checkRead's BinaryExpr arm) as well as from the binding / return
    // drivers, so one node can be reached more than once on the emit pass.
    void checkCoalesceMeetMixed(const ast::BinaryExpr& be);
    // The state of an arm in the meet of a conditional, a `case` or a `??`.
    OwnershipState armState(const ast::Expr& arm);
    // Whether a borrow in that arm is one of an object that somebody disposes.
    bool armCanBorrow(const ast::Expr& arm) const;

    // fix #7727 (§28.3 K7.3, §28.3.4 field-access rows, §20 *Ownership*,
    // v0.357): the K7 meet over an OWNING-CHOICE-typed `if` / expression-`case`
    // / `??` whose arms mix a read of STORAGE (a field or property read — the
    // producers table's "Borrowed (source: `obj`)" rows) with an owned arm.
    // `consumingPosition` false: only a FRESH owned arm (an owned production,
    // or a payload-free case such as `C.Empty`) makes the set mixed — true in
    // every position. `consumingPosition` true (the caller is a binding,
    // assignment, argument or `return`): a bare move-only BINDING arm is an
    // owned arm as well, because §20 has it move there ("in an
    // owned-consuming position ... the selected branch's value moves"); in a
    // borrowing position the same arm is a borrow and the set is not mixed.
    // Reports once per node (armMeetReported_). Returns true when it reported.
    bool checkMoveOnlyChoiceMeetMixed(const ast::Expr& e, bool consumingPosition,
                                      bool coalesceChecked = false);
    std::unordered_set<const ast::Expr*> coalesceMeetReported_;

    // fix #4286 (§28.3 / §28.6, v0.298): `fromLambdaBody` mirrors the
    // established `fromLambdaBody` convention (`checkCollectionBorrowStoreEscape`
    // / `checkIndexerSetBorrowStoreEscape`, fix #3799) — true ONLY when this
    // call is driven from `applyUsingVarBorrowPinInLambdaStmt` (the #2166
    // lambda-body pre-pass), never from the method-level `visitStmt` call site.
    // Gates a RETRY of the bare-identifier alias check (see the definition)
    // against the enclosing frame's owned-obligation seed, needed because a
    // lambda body's own `states_` is cleared and rebuilt from scratch per
    // lambda and so never contains a CAPTURED owned local from an enclosing
    // frame. Defaulted so every pre-existing call site is unaffected.
    void handleLocalDecl(const ast::LocalDecl& ld, bool fromLambdaBody = false);

    // §17.15 / K8.5 (v0.216, #2098): process a binding atom `(var x := E;
    // body)` in evaluation order — each clause through handleLocalDecl (the
    // clause IS a §21.1 declaration: classification, marker validation,
    // dangling-borrow checks, states_ registration), then the body through
    // handleDischarge (so K3 consuming positions inside the atom discharge
    // clause bindings), then finishBindAtom (the K8.5 boundary). Guarded by
    // bindAtomsProcessed_ so exactly ONE walker processes a given atom per
    // block visit — checkRead and handleDischarge both dispatch here, and a
    // statement's transfer functions may reach the same expression through
    // either; the guard is cleared per processBlock so the fixpoint
    // iterations re-run the transfer (states must be recomputed per visit).
    void processBindAtom(const ast::BindExpr& bx);

    // §17.15 / K8.5 / K8.4 (v0.216, #2098): the atom's boundary. For each
    // clause (reverse order is codegen's job; this is the decision):
    //   * cross-check the dataflow's end-state against the SHARED disposal
    //     predicate (common::bindClauseNeedsAtomDisposal — the one authority
    //     codegen also consults) and reject on any disagreement: a
    //     CONDITIONAL consume (discharged on some path, Owned at the atom's
    //     end — K7.4's per-path disposal is not implemented for atoms in
    //     this version), or an owned-producer form outside the shared
    //     predicate's decidable set (a Task-family mint, a `move`, a
    //     `??`-owned — decline-with-reasons rather than a silent leak);
    //   * run the K8.4 escape check (checkBindAtomBodyEscape);
    //   * erase the clause bindings from states_ / everOwnedPlainLocals_ —
    //     the atom is their boundary; the end-of-method scope machinery
    //     must never see them (no must-use warning attaches, §17.15).
    void finishBindAtom(const ast::BindExpr& bx);

    // §17.15 / K8.4 (v0.216, #2098): reject a body whose VALUE borrows an
    // owned binding of the atom — "a borrow sourced by an atom binding may
    // not escape the atom — not in the body's value, not by store, not by
    // capture in an escaping closure — rejected, never lifetime-extended"
    // (§28.3 named-temporaries, K8.4 applied at the atom boundary). Covers
    // the peeled body value's borrow roots (a bare clause read, a member/
    // index chain rooted at a clause, a borrow-returning instance call on a
    // clause receiver, if/case arms thereof — resolved TRANSITIVELY through
    // this atom's borrow clauses) and a body-value lambda capturing a
    // clause. Self-contained (classifies clauses via the shared
    // bindClauseIsOwnedProduction, not the dataflow), so the
    // expression-body path can run it too. Gated on suppressDiag_ by the
    // caller.
    void checkBindAtomBodyEscape(const ast::BindExpr& bx);


    // §17.15 (#2098): per-block-visit dedup for processBindAtom (see above).
    // Cleared at the start of every processBlock so fixpoint iterations
    // re-run the atom's transfer functions.
    std::unordered_set<const ast::Expr*> bindAtomsProcessed_;

    // §28.3 K3.4/K7.4 (v0.209, #2080): the arm-position transfer marker
    // `owned x` — consume-if-selected. processMarkedArmConstruct processes an
    // if-expression / expression-`case`/`when` that CONTAINS marked arms:
    // each value arm is walked from the construct-entry state; a marked arm
    // consumes its binding on that arm's path (handleMarkedArmTransfer —
    // named owned plain LOCAL of class/interface type in this first landing;
    // the K5.1 freeze and the moved-from machinery ride markMovedByName);
    // after the arms, the binding joins per K7.4 — MovedFrom when EVERY
    // non-absorbing value arm consumed it, else Owned + maybeConsumed — and
    // its LocalDecl is flagged dischargedByArmTransfer so codegen's
    // null-guarded scope-end disposal implements the per-path boundary
    // (the marker lowering nulls the slot on the selected path). The K8.3
    // scrutinee freeze — a `case` arm result marking the SCRUTINEE's own
    // binding — is rejected here (the scrutinee borrow is live through the
    // selected arm's completion). Constructs WITHOUT marked arms keep the
    // pre-v0.209 walk byte-identically. Deduped per block visit
    // (markedConstructsProcessed_, cleared with bindAtomsProcessed_).
    void processMarkedArmConstruct(const ast::Expr& e);
    void handleMarkedArmTransfer(const ast::MarkedTransferExpr& mt);
    // fix #4006 (§28.3 K3.4, v0.246 proposal 0090/#3056): a bare `move
    // <identifier>` used directly as an if/case arm's OWN value is the
    // spec's CURRENT canonical spelling of the K3.4 marked arm transfer
    // (§7.7/§28.3's own coalescing example, `(if a <> null then move a else
    // move b)`) — the implementation was never migrated for ARM POSITION:
    // only the legacy `owned x` marker (`MarkedTransferExpr`) routed through
    // `processMarkedArmConstruct`'s per-path-safe disposal
    // (`dischargedByArmTransfer`). `handleMarkedArmMoveTransfer` is this
    // spelling's entry point (mirrors `handleMarkedArmTransfer`, sharing its
    // validate+consume core via `consumeMarkedArmTransfer` — no second
    // spelling of that decision); `isBareMoveArmValue` is the shared
    // recognizer both `exprContainsMarkedTransfer` and
    // `processMarkedArmConstruct`'s per-arm dispatch ask, so the two
    // predicates cannot drift about what counts. A `move` NESTED inside a
    // larger arm expression (`new Holder(move a)`, #3990's own shape) does
    // NOT qualify — only the arm's own, unwrapped value.
    static bool isBareMoveArmValue(const ast::Expr& e);
    void handleMarkedArmMoveTransfer(const ast::UnaryExpr& mv);
    // The validate+consume core `handleMarkedArmTransfer` and
    // `handleMarkedArmMoveTransfer` both funnel through: `name`/`loc` are the
    // bound identifier and the diagnostic anchor, `resolvedSym` is the
    // sema-resolved symbol if the caller has one (falls back to a name scan,
    // exactly as `handleMarkedArmTransfer` always did), and `spellingKeyword`
    // ("owned" or "move") is spliced into the two diagnostics that name what
    // the user actually wrote.
    void consumeMarkedArmTransfer(std::string_view name, SourceLocation loc,
                                   sema::Symbol* resolvedSym,
                                   std::string_view spellingKeyword);
    // True when `e` contains a MarkedTransferExpr OR a bare `move <id>` arm
    // value (see `isBareMoveArmValue`) in an arm position of any nested
    // if/case construct (the gate for processMarkedArmConstruct — a
    // construct without either spelling keeps the old walk).
    static bool exprContainsMarkedTransfer(const ast::Expr& e);
    std::unordered_set<const ast::Expr*> markedConstructsProcessed_;
    // Per-ARM accumulation of the bindings consumed by marked transfers
    // while that arm was walked (nested constructs append theirs — a
    // consume-if-inner-selected is still maybe-consumed from outside).
    // Saved/cleared/collected around each arm by processMarkedArmConstruct.
    std::vector<sema::Symbol*> armTransferConsumed_;

    // Walk an expression and side-effect any `move` operations it
    // contains. Used by handleLocalDecl so `move`-in-initializer
    // properly transitions the source's state.
    void recordMovesIn(const ast::Expr& e);

    // fix #3990 (§28.3 K7.4, v0.294): fold a marker-free if/case construct's
    // per-arm exit states — each computed by the caller from an ISOLATED copy
    // of the pre-construct baseline, so a move recorded in one arm is
    // invisible to another — via the SAME meet the real CFG `if`-join uses
    // (`joinInto`, shared rather than re-spelled). `ends` holds only the
    // NON-absorbing arms' exit states (K7.5's `throw` / `null`-literal arms
    // are walked by the caller for their own diagnostics but never joined —
    // control does not resume after the construct on that path). Leaves
    // `states_` at the meet, or restores `baseline` unchanged when every arm
    // absorbed.
    void joinMarkerFreeArmEnds(std::vector<BlockState>&& ends,
                                BlockState&& baseline, SourceLocation joinLoc);

    // fix #8986 / #8993 (§28.3 K7.4 / K7.5, §7.5, §7.7, §17.2, v0.359): run
    // `walk` — the move-recording walk of ONE operand that may not be
    // evaluated at run time (the right operand of `??` / `and` / `or`, the
    // argument list of a `?(` call or of a `?.` member call) — from the
    // current state, then meet the walked exit with the state in which the
    // operand never ran, exactly as `joinMarkerFreeArmEnds` meets the two arms
    // of a marker-free `if` expression. A binding the operand moves is
    // therefore maybe-consumed afterwards (unreadable), not moved-from, and
    // a plain `var` local that becomes so is flagged for the per-path
    // scope-end disposal K7.4 demands. `absorbing` is K7.5's `throw` /
    // `null` operand: control never continues past the construct on the path
    // that evaluates it, so its exit is walked for its diagnostics and
    // dropped from the meet.
    template <class Walk>
    void recordMovesInMaybeEvaluated(Walk&& walk, bool absorbing,
                                     SourceLocation joinLoc);
    // The `?.` call `handleDischarge` is currently re-walking inside
    // recordMovesInMaybeEvaluated (fix #8502), so the re-entry walks it
    // plainly instead of forking again.
    const ast::Expr* nullCondDischargeFork_ = nullptr;

    // The move-recording walk of a binary expression's operands, short-
    // circuit aware (see recordMovesInMaybeEvaluated). `skipBareMoves`: the
    // `handleDischarge` position, where a bare `move x` operand is not
    // recorded (axiom A7's deferred bound, v0.359).
    // K7.4 per-path disposal flag for the locals a meet newly made
    // maybe-consumed (Ownership_Checks.cpp). // per §28.3 K7.4, v0.359
    bool isPerPathOwnedParam(const sema::ParameterSymbol& ps) const;
    void flagPerPathDisposal(const BlockState& before);
    // §7.7 *Ownership of `??=`*: what the store takes and what `as.value` moves is
    // consumed on the path that stores, so it is maybe-consumed after it (K7.4).
    void recordCoalesceStore(const ast::AssignmentStmt& as, bool borrowAlreadyFlagged);
    // Those moves, where the store happens. True if the store took a named owner.
    bool recordCoalesceMoves(const ast::AssignmentStmt& as);
    void recordMovesAtCoalesce(const ast::Expr& value);
    sema::ParameterSymbol* owningChoiceParameterRead(const ast::Expr& e) const;
    void noteEmptiedWhereStored(const ast::Expr& value, const BlockState& before);
    // `checkBorrowStoreEscape` with the state that those moves leave.
    bool checkCoalesceStoreEscape(const ast::AssignmentStmt& as);
    void recordMovesInBinaryOperands(const ast::BinaryExpr& be,
                                     bool skipBareMoves);
    // fix #9716 (§28.3's consume table K3.1 / K3.3 / K7.4, v0.360): the
    // move-recording walk of a DISCHARGE-position operand that `handleDischarge`
    // otherwise only read-checks — a call nested under a member access, an
    // index, a non-`move` unary, a binary operator or a marker-free
    // if-/`case`-expression arm (Ownership_Checks.cpp). `isArgument`: the
    // operand is a call/`new` ARGUMENT (a binary operand is then walked
    // here too; at the top level `handleDischarge`'s own BinaryExpr arm owns
    // it). // per §28.3 K3.1/K3.3/K7.4, v0.360
    void recordDischargeOperandMoves(const ast::Expr& e, bool isArgument);

    void recordMovesInArgs(const std::vector<ast::CallArgument>& args,
                           const ast::Expr* callee = nullptr);

    // fix #4095 (§9.7 / §22.7 / §22.8, v0.295): a record constructor's leading
    // `this(...)` chain argument that is a fresh owned producer (`new T(...)`)
    // destined for a NON-`owned` chain-target formal is rejected up front. The
    // shape produces a dangling borrow: the chain target stores the producer's
    // reference into the record's borrow-carrying field, but the producer's
    // frame ends the moment the chain call returns, so the record outlives its
    // borrow source. The narrow check rejects ONLY `ast::NewExpr*` arguments
    // whose bound formal is not `owned`; `this(42)` / `this(n)` (literal or
    // named owned binding), `this(owned x)` (the legal `owned` transfer), and
    // `this(move x)` are all unaffected. Runs at the top of the constructor
    // body's analysis, gated on the declaring type being a RECORD. See
    // Ownership_Checks.cpp for the diagnostic text and §9.7's no-temporary-
    // source rule. // per §9.7, §22.7, §22.8, v0.295
    void checkRecordChainFreshProducerArgs(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);

    // fix #3751 (§22.10 / §22.3 / §28.8, v0.286): the formals of a `this(...)`
    // / `base(...)` constructor CHAIN call's target, resolved by the SAME
    // `resolveCtorFormals` a `new T(args)` site resolves through and against
    // the target `emitChainCall` lowers to. See the definition in
    // Ownership_Checks.cpp for the measured defect this closes. Answers an
    // invalid view for anything that is not a chain call, so a caller can use
    // it as a fallback when `resolveCalleeParams` finds no symbol.
    //
    // fix #3769 (§22.5, v0.286): takes the ARGUMENT LIST, not just its size —
    // §22.5 admission needs each argument's NAME to bind it, and a call may now
    // omit a defaulted trailing parameter.
    CalleeFormals resolveChainCtorParams(
        const ast::Expr* callee,
        const std::vector<ast::CallArgument>& args) const;

    // fix #3751: `resolveCalleeParams` with the chain fallback applied — the ONE
    // answer to "what formal list does this call reach?" shared by the two
    // owned-sink classifiers (`recordMovesInArgs` and `isImplicitOwned`).
    CalleeFormals calleeOrChainFormals(
        const ast::Expr* callee,
        const std::vector<ast::CallArgument>& args) const;

    // Detect `local.Dispose()` patterns and mark the local as Disposed.
    // Also detects `local` consumed as a `return` value (handleReturn
    // path) and `move local` (UnaryExpr op=move on bare identifier).
    //
    // Slice O2: before marking, check the current state — re-disposing
    // or re-moving an already-Disposed/MovedFrom local is a diagnostic
    // (the §28.3 "read of moved-from / disposed" rules).
    // §28.8: check if argument at position `pos` in `args` is an implicit
    // owned-IN transfer based on the callee's formal parameter list — true
    // only for a plain `owned` formal (the argument is consumed). An
    // `out owned` formal is the owned-OUT direction (the argument local
    // RECEIVES ownership) and is NOT an implicit owned sink (#860).
    bool isImplicitOwned(const std::vector<ast::CallArgument>& args,
                         std::size_t pos, const ast::Expr* callee);

    void handleDischarge(const ast::Expr& e);

    // fix #8031 (§28.3 K8, v0.353): set the `case`-expression K8
    // full-expression-boundary mark (`ast::CaseExpr::disposeOwnedScrutinee`)
    // when the construct's SCRUTINEE is an unbound OWNED producer (a heap
    // class / interface value, or an owning-collection value). Codegen's
    // `lowerCaseExpr` reads the mark to capture the scrutinee into an entry
    // alloca, register a dispose-stack entry for it, and release it at the
    // construct's completion. The mark is a property of the NODE and of the
    // scrutinee's producer classification — both independent of the position
    // the construct is reached from — so it is set from EVERY expression
    // position: the discharge walk, the read walk, the syntactic pre-pass
    // over a METHOD BODY, and the DECLARATION-SITE entry point
    // (`markCaseExprOwnedScrutineeInExpr`).
    void markCaseExprOwnedScrutinee(const ast::CaseExpr& ce);

    // fix #8031 (§28.3 K8, v0.353): the MARK-ONLY walk mode (see
    // `markCaseExprOwnedScrutineeInExpr`). True while the §35.5 collector
    // runs as a pure marker — the collector then skips its arm-registration
    // and escape-check work and only sets the K8 mark.
    bool markOnlyCaseWalk_ = false;

    // Recursively descend an expression and, at each IdentifierExpr that
    // names a tracked local, verify the local's ownership state is
    // readable. `selfTarget=true` for the `x` in `x.Dispose()` — we
    // tolerate that as the discharge use site; the post-marking handles
    // it. For everything else, MovedFrom / Disposed is a diagnostic.
    void checkRead(const ast::Expr& e, bool selfTarget);

    // §28.2 (v0.355) "Use after a dominating explicit disposal" / §28.10
    // (v0.350) `using var` (v0.355), #7893: a USE THROUGH A HOLDER of a
    // borrow of a value that an explicit `Dispose()` disposed. §28.2: "The
    // same error reaches a use through a local borrow of the variable's
    // value: where a local holds a borrow of that value — an alias
    // (`var b := a;`, `const b := a;`), a `using var` pin (§28.10) — taken
    // while the variable held that value, and every value in the holder's
    // source set (K2.2) has been so disposed on every path to the use, a use
    // of the holder — a read or member access through it, passing it,
    // re-borrowing it, invoking the closure, enumerating or disposing the
    // frame — is the same compile error". §28.10 names the PIN shape
    // specifically: "a read through the pinned binding that the disposal
    // dominates is §28.2's compile error".
    //
    // The DIRECT shape (`a.Dispose(); a.Use();`) is `checkRead`'s own
    // `state == Disposed` arm — a WARNING, unchanged here (the §28.2 v0.131
    // severity ruling). This check is the MISSING static rejection for the
    // HOLDER shape, with its own diagnostic (ERROR — §28.2 and §28.10 both
    // say "compile error").
    //
    // THE HOLDER this check admits is the `using var` BORROW-PIN over a plain
    // local read (`using var p := b;` / `using var p := b!;`): §28.10's own
    // sentence. A pin over a MEMBER read or a CALL is not admitted — the
    // value it borrows is not the disposed binding, so §28.2's "on the same
    // variable" clause is not met and the runtime backstop stands behind the
    // use (the spec's own rule corpus, case `s28_10_0012`).
    //
    // #7435 / #7441 (§28.2, v0.357): the plain ALIAS holder (`var b := a;`,
    // `const b := a;`) and the borrow-bearing RECORD holder (`var p := new
    // Pair(a);`, §9.7) are admitted too, through the holder's own
    // `LocalOwnership::heldBorrows` facts (see that field's comment for why
    // they live on the holder): every entry `disposed` at the use is §28.2's
    // "every value in the holder's source set (K2.2) has been so disposed on
    // every path to the use". (#7893 left the alias to the runtime backstop
    // because the rule corpus still carried the pre-v0.346 expectation —
    // cases `s28_2_0011` / `s28_2_0012`; the §28.2 text is the authority.)
    //
    // `id` is the read identifier, `sym` the tracked local it names.
    void checkUseThroughDisposedBorrowHolder(const ast::IdentifierExpr& id,
                                             sema::Symbol* sym);

    // fix #7107 (§28.3.8, §28.2, v0.357): `sym` is a plain owned LOCAL (one
    // recorded in `everOwnedPlainLocals_`) that an explicit `Dispose()` /
    // `DisposeAsync()` / discard has killed on every path to this point
    // (state `Disposed`, or `Poisoned` after an already-reported read, with
    // `explicitlyDisposed`). §28.2: the explicit disposal is logical only and
    // "the receiver's block stays live until the holder's release point" —
    // the local's scope end — so such a local is still SCOPE-BOUND, and a
    // borrow rooted at it may no more leave the method than a borrow of a
    // still-owned local may (§28.3.8). A conditional disposal never gets
    // here: the join leaves the local `Owned` with `disposedOnSomePath`,
    // which the still-owned arm of each caller already covers.
    // // per §28.3.8, §28.2
    bool isExplicitlyDisposedPlainOwnedLocal(sema::Symbol* sym,
                                             const LocalOwnership& st) const;

    // §28.2 (v0.357) holder rule, #7435 / #7441 — the four writers of
    // `LocalOwnership::heldBorrows`.
    //
    // bindHeldBorrows: called when a declaration or a `:=` has given `holder` the
    // value `init`. Records the value's source set where the pass can name all
    // of it (`nameHeldSources`), and leaves the holder untracked where it cannot,
    // so that a use is refused only when every source is disposed. // per §39.3
    void bindHeldBorrows(sema::Symbol* holder, const ast::Expr* init);
    void rebindHeldBorrows(const ast::AssignmentStmt& as);
    // Adds what `value` borrows from to `out`. False where it may borrow from
    // something the pass cannot name. // per §36.4, §36.5
    bool nameHeldSources(const ast::Expr& value, const sema::Symbol* holder,
                         std::vector<LocalOwnership::HeldBorrow>& out);
    // As above, for an expression that a value is read through, whatever type
    // the expression itself has.
    bool nameReadSources(const ast::Expr& value, const sema::Symbol* holder,
                         std::vector<LocalOwnership::HeldBorrow>& out);
    // What the lambda's captures borrow from. A lambda that is not invoked in
    // place reads its variables later.
    bool nameCapturedSources(const ast::LambdaExpr& lambda,
                             const sema::Symbol* holder, bool invokedNow,
                             std::vector<LocalOwnership::HeldBorrow>& out);
    // The owning collection whose elements `sequence` yields: `a.Xs` for
    // `a.Xs.Where(p)` and `a.Xs.ToArray()`. Null when their owner is unknown.
    const ast::Expr* ownerOfElements(const ast::Expr& sequence) const;
    // The initializer of a binding atom's clause variable (§17.15), or null.
    static const ast::Expr* atomClauseInitializer(const sema::Symbol* sym);
    // §36.5 row 4: the declared return type makes the result a borrow from the
    // receiver, whatever the body returns.
    bool lendsFromReceiver(const ast::MethodDecl& method) const;
    // The value is a class or interface borrow, or lends move-only storage.
    bool readLends(const ast::Expr& value) const;
    // #7441 (§28.2, §27.6, §28.3.8, v0.357): the third shape `bindHeldBorrows`
    // names — a BOUND METHOD REFERENCE over a plain local read, `d.M` /
    // `d!.M` / `(d as T).M`. Returns the receiver's identifier, or null when
    // `init` is not such a reference (a call, a property or field read, a
    // reference over anything but a plain local read, or a reference to
    // `Dispose` / `DisposeAsync`, which §28.2's repeated-disposal exemption
    // and §27.6's formation rule own). // per §28.2, §27.6
    const ast::IdentifierExpr* boundMethodReferenceOverLocal(
        const ast::Expr* init);
    // #7441 (§28.2, §28.3.8, v0.357): the fourth shape `bindHeldBorrows`
    // names — a LAMBDA LITERAL whose captures are tracked holders: §28.2's
    // "a closure that captures such a holder". Appends the entries of every
    // captured holder to `out` and returns true when they are the closure's
    // WHOLE source set (§28.3.8 provenance clause 1: "A lambda literal
    // contributes the sources of the borrows it captures"). Returns false —
    // the closure is then not tracked — when any capture contributes a source
    // the pass does not hold as a holder's entry: a captured owner variable
    // (the closure-over-the-variable sentence owns that case; the capture
    // reads the variable, not a borrow taken from it), a captured parameter
    // or untracked local whose type can carry a borrow, a captured function
    // value the pass does not track, or `this`. A capture that carries no
    // borrow (a number, a `string`) contributes nothing. `holder` is the
    // local being declared (a self-reference is not tracked).
    // // per §28.2, §28.3.8
    bool collectHeldBorrowsOfClosureCaptures(
        const ast::LambdaExpr& lam, const sema::Symbol* holder,
        std::vector<LocalOwnership::HeldBorrow>& out);
    // Invoking a function-valued holder is a use of it. // per §28.2
    void checkInvokedBorrowHolder(const ast::CallExpr& call);
    // fix #9085 (§28.2, v0.359): INSIDE A LAMBDA BODY, invoking a local that
    // names a closure over a variable that an explicit disposal has killed on
    // every path is a use of that variable ("A closure that captures the
    // variable itself ... its invocation after the kill is a use of the
    // variable"). The method body's walk asks this from
    // `scanCapturedOwnedConsumeExpr`, which never runs over a lambda body's
    // own statements; the lambda-body pre-pass asks it here, from the same two
    // call-expression arms (`checkRead`, `handleDischarge`) that ask
    // `checkInvokedBorrowHolder`. No-op outside the pre-pass. // per §28.2
    void checkInvokedClosureOverDisposedCapture(const ast::CallExpr& call);
    // The entries a plain local read contributes; false when the read names
    // nothing the pass can track (the whole holder is then untracked).
    bool collectHeldBorrowsOfLocalRead(
        const ast::IdentifierExpr& id,
        std::vector<LocalOwnership::HeldBorrow>& out);
    // The variable that a member read or a call borrows from: `a` for `a.F`,
    // `a.F.G`, `a.Get()` and `a?.F` (§36.4's receiver-sourced rows). A local
    // bound from one is a holder of `a` "whether or not the field is `owned`"
    // (§39.3). Null for any other expression.
    const ast::IdentifierExpr* receiverSourcedReadRoot(
        const ast::Expr& init) const;
    // markExplicitlyDisposed: the three EXPLICIT-disposal sites — `x.Dispose()`
    // / `x!.Dispose()` / a direct `DisposeAsync()`, `x?.Dispose()`, and the
    // discard `_ := x;` (§28.2: "an explicit `Dispose()` or direct
    // `DisposeAsync()` call — or a discard of the binding"). Runs
    // `markDisposedByName` and, when that turned a still-Owned variable
    // Disposed, marks every holder's not-yet-disposed entry for the variable.
    // `markDisposedByName` itself is NOT the place: it is also the transfer
    // function of `throw x`, an owning `yield return x` and `return x`, none
    // of which is an explicit disposal. // per §28.2
    void markExplicitlyDisposed(const ast::IdentifierExpr& id);
    // dropHeldBorrowsOnSourceStore: a store into `target` (any assignment).
    // A holder with a NOT-yet-disposed entry for `target` stops being tracked
    // — the variable no longer holds the value the holder borrowed, so a later
    // disposal of the variable is not a disposal of that value. An entry
    // already `disposed` is kept: "A reassignment of the variable between the
    // kill and the use does not lift the error". // per §28.2
    void dropHeldBorrowsOnSourceStore(const ast::IdentifierExpr& target);
    // heldBorrowKillPrecedesFinally: `useOffset` is inside a `finally` body
    // and the kill `hb` stands for was written in that `try`'s body or arms.
    bool heldBorrowKillPrecedesFinally(const LocalOwnership::HeldBorrow& hb,
                                       std::uint32_t useOffset) const;

    // §36.3: is what this binding holds subject to the state match (#8342)?
    bool holdsClassifiedValue(const ast::IdentifierExpr& read);
    void handleAssignment(const ast::AssignmentStmt& as);
    // fix #8935 (§28.3.7, v0.359): the `move`-marker-on-an-owned-field-store
    // spelling error. Shared by visitStmt (method bodies) and
    // applyUsingVarBorrowPinInLambdaStmt (lambda bodies) — one verdict.
    void checkRedundantMoveOnOwnedFieldStore(const ast::AssignmentStmt& as);

    // fix #7856 (§28.3 *Producers* / §28.6, v0.353): is this expression a
    // BUILTIN owned-materializer call -- a call to a standard-library member
    // the library declares `owned`-returning? DIAGNOSTIC-ONLY by
    // construction: `producerState` keeps classifying these calls BORROWED
    // (codegen reclaims them on its own recognition), so every caller of this
    // helper asks only "is this an owned production?" for a diagnostic
    // decision.
    bool isBuiltinOwnedMaterializerCallExpr(const ast::Expr& e);

    // fix #7856 (§28.6 "Leak prevention", v0.353): THE ONE fresh-store test.
    // §28.6's fresh-store bullet states the rule with NO positional
    // restriction, and the rule has TWO store arms -- the
    // ASSIGNMENT-STATEMENT one (`handleAssignment`'s `targetIsNonOwnedField`
    // branch) and the FIELD-INITIALIZER one (`checkFieldInitializer`). They
    // are ONE rule, so they ask ONE question, and this predicate is that
    // question: "is this expression a freshly-produced owned value?" -- a
    // `new`, a `move`, an owned operator result, a call whose DECLARED return
    // is `owned T`, or a BUILTIN owned-materializer call (which
    // `producerState` cannot see, because a builtin callee resolves NO
    // symbol). DIAGNOSTIC-ONLY by construction: `producerState` keeps
    // classifying the builtin materializers BORROWED (codegen reclaims them on
    // its own recognition), so every caller of this helper asks only "is
    // this an owned production?" for a diagnostic decision.
    bool isFreshlyProducedOwnedValue(const ast::Expr& e);

    // §28.3 / §28.7 / §28.10 (v0.180, #1965): handle an assignment-position
    // `owned` transfer marker `y := owned x;` (as.valueHasOwnedMarker). The
    // assignment analog of the binding marker (#1962): the source must be a
    // named owned binding (validated + moved-from by checkAndMoveBindingOwnedMarker),
    // the target must be an owned-state or polymorphic-null local (the state-match
    // rule — a borrowed-state target is rejected), the displaced owned value is
    // dropped-on-overwrite (§28.7 — the consume-site "Overwrite while borrowed"
    // freeze applies), and the target adopts Owned. Called from handleAssignment.
    void handleMarkedOwnedAssignment(const ast::AssignmentStmt& as);

    // §15.3 (#1549): a straight-line, program-order pre-pass (mirrors codegen's
    // MoveOnlyArrayTransferWalker's borrow/transfer classification of an
    // identifier occurrence, but for diagnostic purposes rather than
    // disposal-eligibility) that tracks, per move-only inline-array LOCAL
    // name, which slots are provably moved-from at each point in the body.
    // At a whole-value reassignment `arr := newValue;` reachable while some
    // slot is not provably moved-from, emits the §15.3-mandated warning
    // naming the at-risk slots. Runs before the CFG dataflow, like the other
    // syntactic pre-passes below (collectLocalDepths etc.) — it does not
    // participate in branch-join precision (a conditionally-executed
    // `move arr[i]` is treated as if it always executes, the same
    // conservative simplification codegen's walker already makes for
    // disposal eligibility), so it may under- or over-warn on branchy code;
    // the mandate is a best-effort warning, not a soundness-critical check
    // (#1385 tracks the real fix: disposing the displaced slots so nothing
    // leaks in the first place). // per §15.3
    void moveOnlyArrayLeakScan(const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void moveOnlyArrayLeakScanStmt(const ast::Stmt* s);
    void moveOnlyArrayLeakScanExpr(const ast::Expr* e, bool borrow);
    // `move arr[CONST_I]` with a compile-time-constant index proves slot
    // CONST_I moved-from; a non-constant index proves nothing (conservative).
    void moveOnlyArrayNoteSlotMoved(const ast::IndexExpr& ix);
    // A slot store `arr[CONST_I] := RHS;`: `null` proves the slot empty (no
    // owned value to leak — same standing as a proven-moved slot); any other
    // RHS re-populates the slot with a live owned value (at risk again).
    void moveOnlyArrayNoteSlotStore(const ast::AssignmentStmt& as);
    // A bare array-local identifier read in a non-borrow (owned-consuming)
    // position transfers the WHOLE array out of `name` — nothing is left in
    // this binding to leak, so it drops out of tracking.
    void moveOnlyArrayNoteWholeTransfer(std::string_view name);
    // The check point: `arr := newValue;` where `arr` names a move-only
    // inline-array local. Warns when some slot is provably still live, then
    // resets tracking to reflect the fresh (fully-populated) RHS value.
    void moveOnlyArrayCheckReassignment(const ast::AssignmentStmt& as);
    bool isMoveOnlyInlineArrayType(const sema::TypeRef* rt,
                                   long long& sizeOut) const;
    // §15.3 (#1899) bullet 1 "Local-to-local assignment": a bare-identifier read
    // of a move-only inline-array LOCAL in a transfer (non-borrow) position —
    // e.g. the initializer of `var b := a;` — MOVES the whole array: "After the
    // move, `x` is in moved-from state and may not be read until reassigned."
    // Mark the source local moved-from in the flow state (`states_`) so a later
    // read/move/dispose of it is the use-after-move compile error §15.3 mandates.
    // A move-only value has no borrow reading, so an unmarked bare-id read at a
    // value position can only be this move (copies are forbidden). The same
    // applies to a move-only-array PARAMETER source (§15.3 "Parameter passing",
    // #1922): a plain move-only-array parameter is not seeded into `states_` at
    // method entry, so it is seeded lazily at the move site (as a live Borrowed
    // binding) before marking, giving a parameter the identical use-after-move
    // rejection a local gets. A no-op when `src` is not such an identifier or its
    // source is neither a tracked live local nor a move-only-array parameter (a
    // MovedFrom/Disposed/Poisoned source was already diagnosed by the preceding
    // checkRead). // per §15.3 bullet 1
    void noteMoveOnlyArrayWholeMoveRead(const ast::Expr& src);
    // §15.3 (#4587) bullet 1 sibling, for the OTHER move-only kind (§35.4's
    // owning-classified choice): a bare-identifier read of an owning-choice
    // LOCAL at a local-to-local transfer position (the `var y := x;`
    // initializer, or the RHS of a plain `y := x;`) MOVES the whole value —
    // mark the source moved-from in `states_` so a later read/move/dispose is
    // the use-after-move compile error §15.3 mandates. This function checks
    // only the SOURCE shape — a bare identifier naming a plain (non-`const`,
    // non-parameter) `ast::LocalDecl`-backed local of owning-classified type
    // whose current state is live. The `handleLocalDecl` caller's target is
    // always such a local by construction (a fresh binding); the
    // `handleAssignment` caller additionally gates on the TARGET being one
    // too, matching #4566's codegen counterpart
    // (`Emitter::markOwningChoiceLocalMovedFrom`) exactly — see that call
    // site for why (a field / index / discard target is deliberately left
    // out of THIS fix's scope). A no-op when `src` is not such an identifier,
    // its type is not owning-classified, or its state is not a live source (a
    // MovedFrom/Disposed/Poisoned source was already diagnosed by the
    // preceding checkRead). // per §15.3, §28.7, v0.306, #4587
    void noteOwningChoiceWholeMoveRead(const ast::Expr& src);
    struct MoveOnlyArraySlots {
        long long size = 0;
        std::unordered_set<long long> movedSlots;  // provably moved-from
    };
    std::unordered_map<std::string, MoveOnlyArraySlots> moveOnlyArrayLive_;
    // fix #3263 (§15.3 v0.260 / §28.7 v0.260): a name that has been the source
    // of a whole-value move-out — `var b := a;`, a return of `a`, a discard
    // sink of `a`, an argument passing of `a` (a move-only param/argument is
    // a move, #1922) — distinct from per-slot `move a[i]` moves. The leak
    // scan calls `moveOnlyArrayNoteWholeTransfer(name)` to populate the
    // erased set's complement; `moveOnlyArrayCheckReassignment` reads this
    // set to mark a later `a := X;` with `wholeValueLhsMovedFrom` so codegen
    // suppresses the drop-on-overwrite pass (defect 2 — the stale alloca
    // pointers now belong to the receiver, not to `a`).
    std::unordered_set<std::string> moveOnlyArrayWholeValueMovedFrom_;

    void handleReturn(const ast::Expr& e);

    // §28.3 / §28.6 / §5.11 (#1007): reject returning a BORROW through an
    // owning-collection / owning-wrapper return type (`OwningArray<T>`,
    // `OwningTask<T>`, `Shared<T>`, …) declared WITHOUT `owned`. Such a return
    // type names element ownership, not container ownership: a method that hands
    // back a borrowed value (a non-owned param, a borrowed local, a plain field
    // read) launders it into a value the caller tracks as owned — a double-free
    // (#1007). A fresh producer (`new`, `move`, a call returning owned, an owned
    // local/param being transferred out) is Owned, not a borrow, and is
    // unaffected. Fires from handleReturn; a no-op for non-owning return types.
    void checkBorrowReturnedThroughOwningType(const ast::Expr& e);
    bool iterableReturnIsBorrow(const ast::Expr& e);

    // fix #11548 (§2.7 rule 1, v0.377): does the enclosing member's DECLARED
    // return type name a TYPE PARAMETER? §2.7 rule 1: "The type parameters in
    // scope are among the types this rule finds, each of arity 0 … inside
    // `class Box<Array>`, a bare `Array` is the type parameter" — so a type
    // parameter named `Task` (or `OwningTask`, or any other built-in name)
    // SHADOWS the always-available built-in of that name, and the built-in's
    // rules do not apply to it.
    //
    // The answer is the resolver's, not the spelling's: `TypeRef::
    // isResolvedTypeParam` reads the ORIGIN record the resolver stamped on the
    // spelling (fix #6530 / #8213), which is the one test that tells a
    // built-in from a type parameter of the same name (`class Box<Guid>`).
    // False when the return type does not resolve (a null TypeRef) or the
    // resolver did not resolve the spelling (`TypeParamBinding::Unknown`),
    // in which case the caller keeps its existing behaviour.
    bool returnTypeIsTypeParameter() const;

    // §28.3 SB01-B (v0.190, #1919): the internal machinery behind the two public
    // checkLambdaTaskFamilyBorrowReturns* entry points (declared above). The two
    // collectors walk a body/expression gathering every LambdaExpr (mirroring the
    // scopedPreScan traversal); checkOneLambdaTaskFamilyBorrowReturn applies the
    // callee-side plain-`Task` borrow-return rejection to a single lambda — the
    // effective return type read from the lambda's inferred function `TypeRef`
    // (`funcReturn->headName()`), the async exemption from `lam.isAsync`. The
    // whole pass is syntactic, independent of the enclosing method's dataflow.
    // // per §28.3 SB01-B (v0.190)
    //
    // fix #11334 (§36.1, §37.4, v0.376): the `descendIntoNestedLambdas`
    // parameter — whether the collector DESCENDS into a found lambda's body.
    // The default (true) is the FLAT list every census consumer wants: "this
    // lambda and every lambda nested in it". The false form collects the
    // lambdas a body DIRECTLY holds — the lambdas whose enclosing scope IS
    // this body — which is what the using-var borrow-pin pre-pass needs (see
    // the walker's own comment for the measured cost of the flat list).
    void collectBodyLambdas(
        const ast::Stmt& s,
        std::vector<const ast::LambdaExpr*>& out,
        bool descendIntoNestedLambdas = true) const;
    void collectBodyLambdasExpr(
        const ast::Expr& e,
        std::vector<const ast::LambdaExpr*>& out,
        bool descendIntoNestedLambdas = true) const;
    // #2166 / §28.10 (v0.220): per-statement walker for the lambda-body
    // using-var borrow-pin pre-pass. Mirrors `collectBodyLambdas` shape-for-
    // shape — under-collecting merely misses a pin (conservative over-adopt,
    // detectable as an ASan trip), so completeness is the bar. Calls
    // `handleLocalDecl` on every LocalDecl reached (the predicate that sets
    // `usingVarSourceIsBorrow`); recurses into nested lambdas via
    // `applyUsingVarBorrowPinInLambdaBody`.
    void applyUsingVarBorrowPinInLambdaStmt(const ast::Stmt& s);
    // fix #9098 (§28.2, §28.3.10, v0.359): walk `body` through the pre-pass a
    // second time from the CURRENT `states_`, for a verdict only the second
    // visit can reach (a loop body at its back edge; a `finally` body at the
    // paths that skipped the first walk), then put `states_` back. Reports
    // are de-duplicated against the first visit, and the walk's `return`
    // exit states and pending `break`/`continue` states are dropped.
    void rewalkLambdaBlock(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    // #2166 / §28.10 (v0.220): per-lambda body walker — saves/restores
    // `states_` and `fieldMovedFrom_` (the lambda body is its own scope) and
    // descends into the lambda's stmts and any nested lambdas.
    void applyUsingVarBorrowPinInLambdaBody(const ast::LambdaExpr& lam);
    void applyUsingVarBorrowPinInLambdaStmts(const ast::LambdaExpr& lam);
    // fix #8939 (§28.3, v0.359): the lambda-body END-OF-BODY discharge check.
    // `lambdaExitStates_` collects the walker's `states_` at every `return`
    // of the lambda body being walked (the walkers above save / clear /
    // restore it per lambda); `checkLambdaBodyOwnedLocalsAtExit` joins them
    // with the fall-off state and rejects an owned own local that the join
    // leaves maybe-consumed — the verdict the METHOD body's end-of-method
    // check gives the same statements. `lambdaExitUncertain_` is set when the
    // body has a shape this walker does not route exits through (a `finally`),
    // which turns the check off for that body.
    void checkLambdaBodyOwnedLocalsAtExit(const ast::LambdaExpr& lam);
    std::vector<BlockState> lambdaExitStates_;
    bool lambdaExitUncertain_ = false;
    // Whether the walk of a lambda body is inside a `try` statement.
    bool lambdaInTry_ = false;
    // fix #9016 (§28.3.10 *Owned local discharge requirement*, §28.3 K3.9,
    // §17.13, §28.9, v0.359): the LAMBDA BODY's per-path scope-end
    // auto-drop decision. A lambda body has no `endState` — the METHOD
    // body's end-of-scope auto-drop is decided from the per-path dataflow's
    // `endState` (Ownership.cpp's function-exit arm: `Owned` && !
    // `maybeConsumed` ⇒ arm `autoDropAtScopeEnd`), while a lambda body's own
    // locals fall to the method-level SYNTACTIC sweep over
    // `everOwnedPlainLocals_`, whose gate is the MONOTONE, path-BLIND
    // `everDischarged_` set. A lambda-body local DISPOSED ON ONE PATH was
    // therefore treated as discharged on EVERY path: the scope-end auto-drop
    // was suppressed and the path that still owned the value LEAKED (the
    // method twin does not leak — its `endState` join keeps `Owned` with
    // `disposedOnSomePath`, and the scope-end drop is null-guarded, so it
    // disposes only the still-owned branch).
    // `lambdaBodyExitOwnedLocals_` holds the lambda-body locals whose
    // PER-PATH exit join says `Owned` && !`maybeConsumed` — the method's
    // own endState condition — so the sweep's `everDischarged_` gate can
    // stand down for exactly those and let the scope-end drop be armed.
    // The `maybeConsumed` (Owned ⊓ MovedFrom) split is NOT in the set: that
    // is #9011's shape, and the method twin REJECTS it rather than
    // auto-dropping it.
    void recordLambdaBodyExitOwnedLocals(const ast::LambdaExpr& lam);
    std::unordered_set<sema::Symbol*> lambdaBodyExitOwnedLocals_;
    // fix #3571 (§28.3 SB01-B / §31.1, v0.286): the ONE traversal reaching
    // every `return E;` statement in a body without crossing a nested lambda
    // (a pure statement walk never enters a lambda body, which lives inside a
    // LambdaExpr expression) — the 7 statement forms `ReturnStmt`, `IfStmt`
    // (`ifBranch.body` + `elifBranches` + `elseBody`), `WhileStmt`, `ForStmt`,
    // `DoEndBlock`, `TryStmt` (`body` + `catches[].body` + `finallyBody`), and
    // `CaseStmt` (`arms[].stmts`). Previously hand-copied three times —
    // `collectReturnDirectLambdas`, the local `scanReturns` inside
    // `checkOneLambdaTaskFamilyBorrowReturn`, and `scanCatchBorrowClosureReturns`
    // — differing only in the leaf action; `fn` is that leaf, invoked once per
    // `return`'s VALUE expression (never called when `rs->value` is null, i.e.
    // a bare `return;`). One place to add a statement form; one place to decide
    // a future `CaseArmBodyKind::Expression` arm (this walk, like all three
    // copies before it, reaches only `arm.stmts`, not `arm.exprBody` — #3571).
    void scanReturnsIn(
        const ast::Stmt& s,
        const std::function<void(const ast::Expr&)>& fn) const;
    // §28.3 SB01-B (#1929): collect the lambdas that are the DIRECT value of a
    // `return E;` in a block body (mirroring the return traversal), so the block
    // driver can apply the enclosing declared return type only to those.
    void collectReturnDirectLambdas(
        const ast::Stmt& s,
        std::unordered_set<const ast::LambdaExpr*>& out) const;
    // fix #4005 (§28.3, v0.294): the local-decl-DIRECT sibling of
    // collectReturnDirectLambdas immediately above — see its definition
    // (Ownership.cpp) for the full rationale.
    void collectLocalDeclDirectLambdaTargets(
        const ast::Stmt& s,
        std::unordered_map<const ast::LambdaExpr*, const sema::TypeRef*>&
            out) const;
    // fix #4035 (review follow-up on #4005): the shared leaf both the
    // LocalDecl and LocalConstDecl arms of collectLocalDeclDirectLambdaTargets
    // call, and its assignment arm — records `slotType` for `init` when
    // `init` is directly a LambdaExpr, OR recurses through a `(if ... then ... else ...)`
    // ConditionalExpr's `thenValue`/`elseValue` (which right-nests an elif
    // chain as a further ConditionalExpr in `elseValue`, §20/A.7) applying the
    // SAME declared type to whichever arm(s) are themselves directly a
    // LambdaExpr. See Ownership.cpp for the full rationale.
    void recordLocalDeclDirectLambdaTarget(
        const sema::TypeRef* slotType, const ast::Expr* init,
        std::unordered_map<const ast::LambdaExpr*, const sema::TypeRef*>&
            out) const;
    // fix #4034 (§28.3, v0.294): the CALL-ARGUMENT-direct sibling of
    // collectReturnDirectLambdas / collectLocalDeclDirectLambdaTargets. A
    // lambda literal passed DIRECTLY as a call argument to a
    // `() -> owned T`-typed parameter has its type dictated by the CALLEE's
    // FORMAL SIGNATURE — a target position neither sibling collector can see
    // (there is no ReturnStmt or LocalDecl at an argument position at all),
    // which is why #4005's review carved this out as needing "callee-
    // signature threading, a materially different mechanism" rather than a
    // third `collectLocalDeclDirectLambdaTargets`-shaped statement-only
    // walker. Unlike the other two, a call site can appear at ANY expression
    // nesting depth (`1 + Foo(lambda() => b)`, `Bar(Baz(lambda() => b))`), so
    // this pair mirrors `collectBodyLambdas`/`collectBodyLambdasExpr`'s FULL
    // statement+expression traversal (the only walker in this file that
    // already reaches a lambda at any nesting depth, including inside a
    // found lambda's own body — #4033's shape falls out of that traversal
    // for free, with no separate re-invocation needed) rather than the
    // narrower 7-statement-form walk `collectLocalDeclDirectLambdaTargets`
    // uses. See Ownership_Checks.cpp for the definitions and for why they
    // live there (the CalleeFormals / resolveCalleeParams / resolveCtorParams
    // / boundFormalIndex machinery they delegate to — CLAUDE.md §6, no
    // second argument-to-formal binding rule — is private to that TU).
    void collectCallArgDirectLambdaTargets(
        const ast::Stmt& s,
        std::unordered_map<const ast::LambdaExpr*, const sema::TypeRef*>&
            out) const;
    static void markResultTaken(const ast::Expr* value);
    void collectCallArgDirectLambdaTargetsExpr(
        const ast::Expr& e,
        std::unordered_map<const ast::LambdaExpr*, const sema::TypeRef*>&
            out) const;
    // fix #4034: the shared leaf the CallExpr / NullCondCallExpr / NewExpr
    // arms of collectCallArgDirectLambdaTargetsExpr call. `formals` is
    // already resolved by the caller (calleeOrChainFormals for a CallExpr/
    // NullCondCallExpr — so a `this(...)`/`base(...)` chain call's target is
    // reached exactly as recordMovesInArgs/markOutOwnedArgs already reach it
    // — or resolveCtorParams for a NewExpr); this leaf only maps each
    // DIRECT-LambdaExpr argument to its BOUND formal's resolved function
    // type via boundFormalIndex (the SAME §22.5 binder every other owned-
    // sink classifier in this file uses, so a named/reordered argument list
    // is not mis-mapped) and CalleeFormals::declType/resolvedType (the same
    // declType-then-resolvedType order verifiedCallBoundedFormalAt's
    // formalIsPlainFunction uses — an imported formal has no ast::Type at
    // all). A formal that does not resolve to a Function-kind type records
    // nothing.
    void recordCallArgDirectLambdaTargetsFromFormals(
        const CalleeFormals& formals,
        const std::vector<ast::CallArgument>& args,
        std::unordered_map<const ast::LambdaExpr*, const sema::TypeRef*>&
            out) const;
    // fix #4074 (§28.3, v0.294): the INVOKED-FUNCTION-VALUE sibling of
    // recordCallArgDirectLambdaTargetsFromFormals immediately above.
    // `calleeOrChainFormals` (and the `resolveCalleeParams` it wraps)
    // requires `ctx_.exprSymbol(callee)` to be a MethodSymbol /
    // ConstructorSymbol / ChoiceCaseSymbol, or a this(...)/base(...) chain
    // target — a plain parameter/field/local whose own STATIC TYPE happens
    // to be a function type resolves to none of those, so
    // `calleeOrChainFormals` answers invalid for it and #4034's mechanism
    // never sees the call. This reads the callee EXPRESSION's own resolved
    // type instead, mirroring the EXISTING authority for the identical
    // "does this function-VALUE callee's type carry information about
    // argument position N" question — checkScopedAdmission's function-value
    // arm (`ft->funcParams[argPos]`, Ownership_Checks.cpp, fix #1420/#1439)
    // — rather than inventing a second spelling of "read the callee's own
    // Function TypeRef" (CLAUDE.md §6). Deliberately does NOT go through
    // `boundFormalIndex`'s §22.5 named-argument binding, for the same
    // reason that existing arm doesn't either: that binding is anchored on
    // a DECLARED formal list with a compiler-verified name/arity
    // (`FormalsView`), whereas a function-VALUE's `TypeRef::FuncParam::name`
    // is optional call-site-facing metadata with no such verification —
    // extending named-argument binding to it is new scope this fix does not
    // open. Deliberately narrow in a second sense too: unlike
    // `CalleeFormals`, which many other owned-sink / scoped / call-bounded
    // classifiers key off (recordMovesInArgs, markOutOwnedArgsCore,
    // scopedFormalAt, verifiedCallBoundedFormalAt, borrowSourceForExpr,
    // catchBorrowAmongNonOwnedCtorArgs — see this file's CalleeFormals
    // header comment), this does not touch `CalleeFormals`,
    // `resolveCalleeParams`, or `calleeOrChainFormals` themselves — it
    // feeds ONLY the lambda-owned-target collector below, so none of those
    // other consumers' move-marking is affected (LANE_RULES §14/§15,
    // #4042's double-free lesson: a classifier change can surface in a
    // caller that keys move-marking off it).
    void recordCallArgDirectLambdaTargetsFromFuncValue(
        const ast::Expr* callee,
        const std::vector<ast::CallArgument>& args,
        std::unordered_map<const ast::LambdaExpr*, const sema::TypeRef*>&
            out) const;
    // fix #4075 (§28.3 / §23.4 *Indexers*, v0.294): the INDEXER sibling of
    // recordCallArgDirectLambdaTargetsFromFormals. An indexer access
    // (`obj[args]`) resolves through a DIFFERENT lookup than a call/`new` —
    // it has no callee EXPRESSION at all (`ast::IndexExpr` carries a
    // `target` and an index `ArgList`, not a callee), so
    // `calleeOrChainFormals`/`resolveCalleeParams` — both keyed on a callee
    // expression — can never see it, and #4034's mechanism never fires for
    // an indexer argument.  Reads the resolved indexer `PropertySymbol`
    // ExprTypecheck's own §23.4 branch already attaches to the IndexExpr
    // node (`ctx_.setExprSymbol(&e, ps)`, ExprTypecheck_Exprs.cpp fix
    // #2530) — the SAME fact `checkIndexArgNullability`'s
    // `declaredIndexParam` lambda (ExprTypecheck_Exprs.cpp, fix #2619)
    // already reads for the identical "declared type of index parameter k"
    // question — rather than re-deriving indexer overload resolution here
    // (CLAUDE.md §6). Binds POSITIONALLY, mirroring that same precedent:
    // §23.5 "Index arguments are positional-only" (fix #2758) — a named
    // argument at an index position is a compile error, so there is no
    // §22.5 bound-formal question to ask here at all, unlike a call. Feeds
    // ONLY the lambda-owned-target collector below, exactly like the
    // function-value sibling above — it does not touch `CalleeFormals` or
    // any of its other consumers.
    //
    // fix #4084 (§28.3 / §23.4 / §14.1, v0.294) NARROWS THAT MIRROR for the
    // GENERIC-INDEXER axis: `checkIndexArgNullability`'s `declaredIndexParam`
    // lambda calls `substituteMemberType` to substitute the receiver's
    // concrete generic type arguments into the declared `T` (so a
    // `Box<() -> owned Res>` indexing `property [mk: T]` reports the
    // resolved `mk`-slot type as `() -> owned Res`, not the bare parameter
    // `T`); this fix reads each slot's post-substitution TypeRef from a
    // per-IndexExpr cache the typecheck pass populates from that exact
    // `substituteMemberType` call site. Pre-fix, the resolver read the RAW
    // declared type straight off `pd->indexerParams` / `ps->indexerParams`
    // (the unresolved `T`, `kind == GenericParam`), so a generic indexer
    // with a BARE-type-parameter declared slot and a function-typed
    // concrete instantiation bypassed the `pt->kind == Function` gate and
    // #4075's defect class reopened through generics — measured 40-byte
    // LSan leak on the issue's exact repro. Mirroring the function-value
    // sibling above, which avoids the same re-derivation by reading
    // `ctx_.exprType` (an existing per-expression cache); the per-indexer-
    // parameter-slot cache here is the indexer-specific equivalent the
    // typecheck pass's existing per-IndexExpr work did not previously
    // publish. The raw-read fallback below the cache branch preserves
    // pre-fix behavior for any case the typecheck pass didn't reach (e.g.,
    // a no-`recvTy` early-out in `checkIndexArgNullability`), so this fix
    // does not regress #4075's existing non-generic surface.
    void recordCallArgDirectLambdaTargetsFromIndexer(
        const ast::IndexExpr& ix,
        std::unordered_map<const ast::LambdaExpr*, const sema::TypeRef*>&
            out) const;
    void checkOneLambdaTaskFamilyBorrowReturn(
        const ast::LambdaExpr& lam,
        const sema::TypeRef* expectedFnType = nullptr);

    // fix #4005 (§28.3 *Borrow lifetime rules* / *Concrete-slot function
    // bodies*, v0.294): the OWNED-target sibling of
    // checkOneLambdaTaskFamilyBorrowReturn immediately above. That function
    // explicitly declines a target whose `funcReturnOwned` is true ("An
    // explicit `owned` target return is a different, explicit transfer
    // contract, not this rule's plain-`Task` case") — but nothing else in
    // the lambda-body-checking machinery ever picks up the owned-target case
    // afterward, so `var mk: () -> owned Res := lambda() => b;` (`b` a
    // captured BORROW) compiled with zero diagnostics and double-freed at
    // runtime: `c := mk()`'s scope-end auto-drop disposes the object once
    // (tracked Owned off the declared `owned` slot) and `b`'s own `using
    // var` scope-end disposal disposes it again — the identical #3993 shape,
    // reached through a function value instead of a named method/operator
    // return. Resolves effRet/effOwned exactly as the sibling function does
    // (the lambda's own inferred function TypeRef first — the #829 typed-
    // local hint — falling back to `expectedFnType` for a lambda whose type
    // is dictated by its position but left un-inferred there), fires only
    // when `effOwned` is true, and applies the SAME exclusions
    // checkOwnedReturnDirectBorrow (#3993, Ownership_Checks.cpp) applies to
    // a named method's return: `move E` (an owned transfer, not a borrow),
    // a bare owned-field read (a legal receiver-sourced transfer), a bare
    // catch-bound identifier (its own unconditional rejection elsewhere),
    // and a bare force-unwrap of a named OWNED place. Reuses
    // `ownedArgSourceIsBorrow` — the single existing borrow-source
    // authority — via a FRESH `MethodOwnership`, exactly as the sibling
    // function does, so the lambda's own parameters resolve independently
    // of the enclosing dataflow. Driven from the same two entry points as
    // the sibling function (checkLambdaTaskFamilyBorrowReturns /
    // -Expr), so it reaches a lambda anywhere in a body a lambda can appear
    // — a local-decl initializer, a return, a field/property/operator
    // position — the moment those drivers are wired for that body (which
    // fix #4004 does for operators in the same commit).
    // // per §28.3 *Borrow lifetime rules*, *Concrete-slot function bodies*
    void checkOneLambdaOwnedReturnDirectBorrow(
        const ast::LambdaExpr& lam,
        const sema::TypeRef* expectedFnType = nullptr);

    // §28.3 (v0.180, #1547): reject a BORROW returned from a STATIC method
    // through a plain (non-owning) class/interface return type declared
    // WITHOUT `owned`. The borrow-lifetime rule admits only two forms of
    // borrow-returning source: a receiver-sourced borrow from an INSTANCE
    // method (`this`, a bare owned-field read, or a borrow reached through
    // the receiver's fields/indexers), or an extension method's receiver-
    // parameter borrow — a static method has neither. The spec's own
    // canonical example is `static method Pick(a: Res, b: Res): Res return
    // a;`: `a` is a borrowed parameter (source: the caller's frame) with no
    // source proven to outlive the call, so returning it must be rejected;
    // this callee-side prohibition is what makes the caller-side sourceless-
    // return owned-assumption (*Factory methods*, §28.3) sound. Scoped to
    // plain return types only: an owning-collection / owning-wrapper return
    // (`OwningArray<T>`, `Shared<T>`, …) is already rejected uniformly for
    // both static and instance methods by
    // checkBorrowReturnedThroughOwningType above, so this does not re-check
    // those (isOwningTypeNameHead heads are skipped to avoid double-
    // reporting). Gated on isStatic_ — a no-op for instance/extension
    // methods, constructors, destructors, and operators. Uses
    // ownedArgSourceIsBorrow to classify the returned expression: a fresh
    // producer (`new`, an owned-returning call, a `move`), a static property
    // read (process-lived storage, §28.3 producers table — and, resolving to a
    // property rather than a FieldSymbol, not classified a borrow at all), or
    // anything the classifier cannot positively identify as a borrow is left
    // unflagged — conservative, so a legal factory return is never
    // over-rejected. **Static-storage re-exposure is property-getter-only
    // (v0.196, #1815).** A static method returning a bare read of a `static`
    // `owned` field (`exprIsStaticMemberRead`) IS now flagged: v0.187 admitted
    // such a read returned from either a static property getter or a static
    // method, and v0.196 RETIRES the static-method arm — nothing
    // signature-visible distinguishes a storage-returning static method from a
    // factory, so every caller classifies the call as the sourceless-factory
    // case (§28.3 *Factory methods*) and would mint a second owner for the
    // borrowed-out storage. Re-exposure is the static PROPERTY getter (whose
    // `T.P` read is the sound caller-side dual); property getters never reach
    // this function (checkMember's PropertyDecl branch routes them to
    // checkGetterFreshOwnedReturn / scanGetterReturns), and a static-method
    // return of a static PROPERTY read stays admitted because
    // ownedArgSourceIsBorrow does not classify a property read as a borrow.
    // Fires from handleReturn. // per §28.3, §28.6
    void checkStaticBorrowReturn(const ast::Expr& e);

    // §28.3 (v0.196, #1885) — the INSTANCE-method sibling of
    // checkStaticBorrowReturn. Through a plain (non-`owned`) class/interface
    // return type, an instance method may return only a *receiver-sourced*
    // borrow (`this`, a bare owned-field read, or a borrow reached through the
    // receiver's fields/indexers — §26.7 accesses an extension receiver as
    // `this`, so extension methods are covered). A borrow whose root is a plain
    // parameter (`return a;` / `return h._inner;`) is rejected: every caller
    // attributes an instance non-`owned` return to the RECEIVER (§28.3 producers
    // table), which outlives it, while the borrow aliases the parameter's object
    // — an object the caller may dispose while the return still aliases it
    // (use-after-free). This callee-side prohibition is what makes the caller-
    // side receiver-attribution sound (#1499). A no-op for static methods
    // (checkStaticBorrowReturn), owning-type returns
    // (checkBorrowReturnedThroughOwningType), bare-T returns
    // (checkBareTypeParamReturn admits parameter-sourced borrows, §28.3 v0.194),
    // and receiver-sourced returns. Fires from
    // handleReturn. // per §28.3, §26.7
    void checkInstanceBorrowReturn(const ast::Expr& e);
    bool returnValueIsFreshOwned(const ast::Expr& e);

    // §28.3 *Bare-type-parameter returns* (v0.194, #1801 S6) — the CALLEE-side,
    // per-instantiation-category admission that SUPERSEDES checkStaticBorrowReturn's
    // vacuous bare-T behaviour (isBorrowableType is false for an abstract bare
    // `T`, so the static-borrow check never fired). When the declared return type
    // is a bare type parameter (method-level or enclosing-type-level, non-`owned`,
    // not `where T: value`) AND the call's potential source set is NON-EMPTY (an
    // instance receiver, or a plain — non-`owned` — parameter whose type mentions
    // the returned parameter), the return-path admission of the §3.6 rule-2 pattern
    // applies: `null`, and a borrow whose source outlives the call (the receiver,
    // a plain source parameter, or static storage — every caller re-establishes
    // these against its own receiver and arguments), are ADMITTED; a fresh owned
    // value, or a borrow of an owned local / `using var` / `owned` parameter, is
    // REJECTED at the return site (declare `owned T`). The check is VACUOUS at the
    // abstract declaration for the ADMIT patterns (a plain-parameter passthrough
    // `return a;` and every §11.8 `Sum<T>`-style `owned T` accumulator stay
    // accepted) and at value / runtime-managed substitutions (the reject's remedy,
    // `owned T`, is erased there, §28.1 v0.196); it bites the unsound owned-escape
    // patterns, which are wrong at every class / interface instantiation. With an
    // EMPTY source set the factory regime governs the body instead (checkStatic-
    // BorrowReturn / the factory rule) — this check is a no-op there. Fires from
    // handleReturn. // per §28.3 v0.194, §3.6 rule 2
    void checkBareTypeParamReturn(const ast::Expr& e);
    // §28.3 (v0.194, #1801 S6): precompute `returnIsBareTypeParam_` and
    // `bareReturnSourceSetEmpty_` from the declared return type, the static-ness,
    // the parameter symbols (for the source set), and the threaded generic context
    // (for positional recognition and the `where T: value` exclusion). Runs once
    // at the top of run(), before any return is
    // classified. // per §28.3 v0.194
    void computeBareReturnContext(
        const std::vector<sema::Symbol*>* paramSyms,
        const GenericReturnContext* genericCtx);
    // §28.3 (v0.194, #1801 S6): the shared reject diagnostic for a bare-type-
    // parameter return of a value the caller cannot own (a fresh owned value or a
    // borrow of an owned local / `using var` / `owned` parameter). // per §28.3
    void reportBareTypeParamOwnedReturn(const ast::Expr& e);
    // §28.3 v0.235 (#1666, #2381): returns the ForStmt whose iteration variable
    // `e` is, when that loop's source is statically an INTERFACE-TYPED
    // enumeration (`IEnumerable<T>` / `IAsyncEnumerable<T>`) — the v0.235 ruling's
    // must-reject shape (the element's backing is unprovable, so the variable's
    // source is conservatively the loop's implicit enumerator, a scope-bound
    // local). Returns null for a non-iteration-variable expression, an iteration
    // variable over a CONCRETE collection (Array<T> …, collection-backed, the
    // chain element slot → collection → receiver, admitted), a range/span/
    // inline-array/string source, or the owning heads (IOwningEnumerable/…, which
    // seed the iteration variable OWNED and are rejected by the owned-local arm).
    // // per §28.3, §29.1, §29.2 v0.235
    const ast::ForStmt* borrowedIterVarFromInterfaceSource(const ast::Expr& e);

    // §28.3 / §28.6 (v0.180 #1547; role changed v0.196 #1815): true when `e` is
    // a bare identifier or member access resolving to a STATIC field or property
    // member (a `modifiers` list containing "static" on the resolved
    // MemberSymbol). It once EXEMPTED a static method's read of static storage
    // from checkStaticBorrowReturn; v0.196 retires that exemption (the
    // static-method static-storage re-exposure arm), so the helper now SELECTS
    // the diagnostic instead: a flagged borrow that IS a static-member read
    // (`_instance` / `Other._instance`) gets the message naming the
    // static-property remedy and the `T.P()` -> `T.P` call-site migration; every
    // other borrow return keeps the ordinary no-receiver message. (A static
    // PROPERTY read is never a flagged borrow here — ownedArgSourceIsBorrow
    // resolves it to a property, not a FieldSymbol — so it never reaches the
    // selection.)
    bool exprIsStaticMemberRead(const ast::Expr& e) const;

    // fix #4603 (§28.11, v0.330): element-borrow use-after-removal lint B.
    // A call on the same collection binding that DISPOSES THE BORROWED ELEMENT
    // marks every local holding an element borrow of that collection as killed.
    // The three legs are NOT interchangeable — see the definition for §28.11's
    // enumeration (`Clear()` unconditional; `Remove(b)` where the argument IS the
    // borrow; `RemoveAt(i)` only at the same index expression and with no
    // intervening §29.12 structural op on the binding). Keyed removal is
    // explicitly outside the kill set in this revision. // per §28.11
    void markElementBorrowKilledByRemoval(const ast::CallExpr& call,
                                           SourceLocation killLoc);

    // fix #4603 (§28.11, v0.330): the fourth condition's predicate. A structural
    // operation of §29.12's list on the borrow's collection binding, seen after
    // the borrow and before the kill, means the index may no longer name the
    // borrowed slot — recorded on the borrow, tested by the `RemoveAt` leg.
    // // per §28.11, §29.12
    void noteElementBorrowStructuralOpOn(const ast::CallExpr& call);

    // fix #4603 (§29.12, v0.330): mutation-during-iteration lint A.
    // When a structural operation (Add/Remove/Clear/etc.) is called on the same
    // binding the enclosing for loop iterates, from which the loop's next advance
    // is reachable, emit the warning. Called from the ForStmt arm of visitStmt.
    // // per §29.12
    void checkForStmtStructuralMutation(const ast::ForStmt& fs);

    // §28.6 (#1005): reject returning an OWNED FIELD's `move`d value through a
    // method return type that is NOT declared `owned`. The leak is the `move`
    // form: `move this.f` / `move f` transfers the owned field's value out
    // (§28.8.1), nulling the field, so the moved value escapes a non-`owned`
    // (borrow) return with no owner. A BARE read (`return this.f;` / `=> f;`) is
    // NOT flagged: per §28.6's "Methods returning `this`" rule a non-`owned`
    // class return type yields a legal BORROW of the field (the field's owner —
    // the receiver's destructor — still disposes it; the owning-collection
    // `return _transactions` leak is the separate #1007 case). An `owned` return
    // type is the legal transfer and is exempt. Scoped to owned FIELD `move`s
    // only; owned-LOCAL returns (`var r := new T(); return r;`) are a separate
    // concern (#1006a) and are NOT handled here. Fires from
    // handleReturn. // per §28.6
    void checkOwnedFieldReturn(const ast::Expr& e);

    // fix #4311 (§30.5 "Result lifetime and task disposal", Pattern A result
    // slots kind 1, §28.3 *Producers*, v0.298): the ownership-pass sibling of
    // `fix #4285`'s codegen check (`detectAsyncPatternAKind`,
    // LlvmBackend_Async.cpp), which rejects a Pattern-A `Task<T>` (class T)
    // async producer's non-`await` `return` of a `MemberAccessExpr` /
    // `NullCondMemberExpr` / `IndexExpr` (an unconditional borrow) but
    // DELIBERATELY did not extend to a bare `IdentifierExpr` — that shape may
    // legitimately name a still-owned local or `owned` parameter, and telling
    // it apart from a BORROWED one needs this pass's own per-local flow
    // state (`states_`/`lookupState`), which codegen does not carry. Rejects
    // a bare identifier naming: a local currently tracked `Borrowed`
    // (`lookupState`); a plain (non-`owned`) parameter; or an implicit-`this`
    // field read (a `FieldSymbol` — the same bare-identifier spelling
    // `exprIsOwnedFieldRead` recognizes, §28.6 — is the SAME unconditional
    // borrow #4285 rejects via the explicit `this.f` / `obj.f` spelling, just
    // reached through the unqualified name). Admits: a local tracked `Owned`
    // (a plain `var` — a genuine kind-1 fresh-owned source) and an `owned` /
    // `out owned` parameter. Scoped to the PLAIN `Task` head only, never
    // `OwningTask` (Pattern B) — mirrors `checkBorrowReturnedThroughOwningType`'s
    // `plainTaskInSyncBody` gate's documented two-pattern split. Fires from
    // handleReturn. // per §30.5, §28.3, §28.6
    void checkAsyncPatternABorrowedIdentifierReturn(const ast::Expr& e);

    // True when the current body is an async `Task<Object>` producer and the
    // value of `e` is owned at this point: the task takes it over (§30.5 kind
    // 1). Published to codegen as `ast::ReturnStmt::asyncResultIsOwnedObject`.
    bool asyncObjectResultOperandIsOwned(const ast::Expr& e);

    // fix #4311: shared diagnostic for
    // `checkAsyncPatternABorrowedIdentifierReturn`, worded identically to
    // `fix #4285`'s codegen diagnostic (LlvmBackend_Async.cpp) so the two AST
    // shapes of the same §30.5 kind-1 violation read as ONE rule to the user.
    void reportAsyncPatternABorrowedIdentifierReturn(const ast::Expr& e);

    // fix #4349 (§30.5 Pattern A / §28.3 Producers, v0.298): the LAMBDA-BODY
    // sibling of `checkAsyncPatternABorrowedIdentifierReturn`. The latter is
    // wired only into `handleReturn` (the
    // entry point for a top-level METHOD's own return statements / expression
    // body) and is never invoked for a lambda's own body — lambda bodies are
    // walked by the separate `checkLambdaTaskFamilyBorrowReturns{,Expr}`
    // pre-pass (SB01-B), a DIFFERENT, narrower question (whether the lambda
    // VALUE itself is a borrow of a task-family object, not whether the
    // lambda's OWN async body borrows its produced T). Consequence: an
    // `async lambda` that is itself a Pattern-A `Task<T:class>` producer and
    // returns a bare `IdentifierExpr` naming a borrowed local compiles clean
    // and reproduces the EXACT §30.5 kind-1 heap-use-after-free #4311 exists
    // to close — just reached through a lambda instead of a method. (The
    // sibling codegen check from #4285 IS reached correctly for the same
    // lambda body — codegen's `detectAsyncPatternAKind` reaches lambda
    // bodies via the shared `lowerReturnStmt` / `emitAsyncLambda` path. Only
    // the ownership-pass bare-identifier check #4311 added fails to reach
    // lambdas.) Drive the check over each lambda's own body with the
    // LAMBDA's own `isAsync` / return type — mirroring
    // `checkOneLambdaOwnedReturnDirectBorrow`'s shape (uses a fresh
    // `MethodOwnership sub` to classify the local's own initializer
    // independently of the enclosing dataflow). Fires from
    // `checkLambdaTaskFamilyBorrowReturns` (block-body driver) and
    // `checkLambdaTaskFamilyBorrowReturnsExpr` (`=>` expression-body driver),
    // the same two entry points the sibling lambda pre-passes use. Scoped
    // identically to `checkAsyncPatternABorrowedIdentifierReturn`: PLAIN
    // `Task` head only (never `OwningTask` — Pattern B), and only when the
    // result T is a class with a real disposal obligation (§28.9 —
    // `isNonTrivialDisposeClass`). // per §30.5, §28.3, §28.6
    void checkOneLambdaAsyncPatternABorrowedIdentifierReturn(
        const ast::LambdaExpr& lam,
        const sema::TypeRef* expectedFnType = nullptr);

    // §28.3 / §5.11 (#1007): the name-head of an owning-collection / owning-
    // wrapper type (the set whose value the caller must discharge). True for
    // `OwningArray`/`OwningDictionary`/…/`Shared`/`Weak`/`OwningTask`/etc.
    static bool isOwningTypeNameHead(std::string_view head);
    // §28.6 / §5.11 (#1008 Part C): the owning COLLECTIONS only (OwningArray,
    // OwningDictionary, OwningSet, OwningStack, OwningQueue, OwningLinkedList) — the
    // Part C borrow-return / capability rules apply to these; the owning
    // wrappers keep their consumer-owns semantics.
    static bool isOwningCollectionNameHead(std::string_view head);

    // §28.6 / §28.11: the BORROWING-family collections (Array, Dictionary,
    // Set, Stack, Queue, LinkedList, and the v0.136 sorted variants
    // SortedSet/SortedDictionary — §28.11's borrowing-family list). Derived
    // from the SAME name registries codegen/ownership already use for
    // collection dispatch (BuiltinRegistry.hpp), filtered to the non-"Owning"-
    // prefixed entries, rather than a new hand-maintained list.
    static bool isBorrowingCollectionNameHead(std::string_view head);

    // §28.6 "Who may call Dispose()" (v0.213, axiom A8 retired, #2081): true
    // when `e` is an element read — a bare indexer-get `coll[i]`, a for-loop's
    // default-iteration variable, or a field read off one of those (the
    // dictionary-entry `.Key`/`.Value` shape, or any other per-iteration field
    // access) — whose STRUCTURAL SOURCE is statically a borrowing-family
    // collection (isBorrowingCollectionNameHead). Such an element is a borrow:
    // the collection is a transit point, not the element's owner. Through
    // v0.212 the keyed-transit exception (axiom A8) ADMITTED disposing these;
    // v0.213 retired A8 (the #2075 corpus sweep found no load-bearing client),
    // so checkDisposeReceiverOwnership now REJECTS every shape this recognizes.
    // Default iteration over an OWNING collection also produces element borrows
    // (§28.11) but fails the borrowing-family test here — it is rejected by the
    // owning-collection arms of checkDisposeReceiverOwnership instead — and an
    // IEnumerable<T>/enumerator/lazy-query source likewise falls through to the
    // tracked-borrow arm.
    bool disposeReceiverIsBorrowingCollectionElement(const ast::Expr& e) const;

    // §28.6 "Who may call Dispose()" (v0.213, axiom A8 retired, #2081). See the
    // .cpp definition for the full contract and the recorded-gap note. Rejects a
    // `.Dispose()` / `?.Dispose()` / `!.Dispose()` call for the GENUINE-borrow
    // receiver FORMS identifiable by symbol resolution — `this`, a non-`owned`
    // (or foreign-`owned`) field read, a non-`owned` parameter, a catch/pattern
    // binding, an IEnumerable/enumerator-sourced for-loop variable, an
    // owning-HEAP-collection element, and (v0.213, A8 retired) a borrowing-
    // family collection element (indexer-get, iteration variable, dictionary-
    // entry field — disposeReceiverIsBorrowingCollectionElement). It does NOT
    // reject a plain local, a bare call result, an inline-array slot, or anything
    // classified only by the `Borrowed` lattice state: that state conflates a
    // genuine borrow with an owned disposable (enumerator/subscription), so
    // rejecting on it over-rejects — those genuine-borrow shapes are left
    // unenforced (the recorded gap). `loc` is the diagnostic anchor (the receiver's own span —
    // the enclosing MemberAccessExpr's span is not reliably populated by the
    // parser). An owning COLLECTION is the exception (§37.3 *Borrowed owning
    // collections*): a borrowed local or a plain call result is refused there.
    //
    // `member` is the member the call names (`Dispose` or `DisposeAsync`):
    // §37.3's one admitted this-rooted disposal is the chained
    // `base.DisposeAsync()`, and the chain's spelling is part of the
    // question. // per §37.3, §37.9, v0.376
    void checkDisposeReceiverOwnership(const ast::Expr& spelled,
                                        bool nullConditional,
                                        std::string_view member);
    // The check above for a call `x.Dispose()`, `x!.Dispose()`, `x?.Dispose()`
    // or the same with `DisposeAsync`, awaited or not; a no-op for any other
    // call. Two walks ask: the dataflow, which alone knows what a local owns,
    // and the member-wide structural walk (`scanMemberForFieldReadArgs`), which
    // reaches every body form: §37.3's "check is structural and decidable".
    void checkDisposalCall(const ast::CallExpr& call);
    // §37.3 (v0.376): an UNQUALIFIED `Dispose()` / `DisposeAsync()` call in a
    // class body — the implicit `this` receiver. §37.3's borrow-receiver list
    // names `this`, and the one exemption (the chained `base.DisposeAsync()`)
    // is a SPELLING, not this one. // per §37.3, §37.9
    void checkUnqualifiedDisposalCall(const ast::IdentifierExpr& callee);
    // The step the call and the method-group formation (§27.6) share.
    void checkDisposalOf(std::string_view member, const ast::Expr* target,
                         bool nullConditional);
    // True on the object that runs the structural walk: `states_` is empty, so
    // a local's ownership is left to the dataflow.
    bool disposalWalkIsStructural_ = false;
    // Whether that walk is inside a construction that §9.7 refuses.
    bool inRefusedConstruction_ = false;
    // The collection literals that walk met as arguments of a plain parameter. They end
    // with the call's full expression, as a temporary their elements borrow from does.
    // per K8.4, #9434
    std::unordered_set<const ast::Expr*> callBoundedLiterals_;
    void noteCallBoundedLiterals(const ast::Expr& e, const std::vector<ast::CallArgument>& args);
    // Whether argument `i` of the call or construction `e` goes to a parameter without a
    // modifier.
    bool isPlainArgument(const ast::Expr& e, std::size_t i) const;
    // The expressions whose value is only read on, down to a value that borrows nothing
    // or to the end of a statement: where the expression that yields that value begins,
    // the innermost one if there are several.
    std::unordered_map<const ast::Expr*, std::uint32_t> readInPlace_;
    // Those of them that no object which outlives the read may have been given: that value
    // is no object, and no `owned` parameter lies on the way.
    std::unordered_set<const ast::Expr*> endsInPlace_;
    bool readEndsInPlace_ = false;
    // Whether the value that is marked is given to an object that may outlive the read.
    bool givenToObject_ = false;
    void noteReadInPlace(const ast::Expr& e);
    void noteStmtReadInPlace(const ast::Stmt& s);
    void noteCaseScrutineeReadInPlace(const ast::CaseStmt& s);
    std::unordered_set<const ast::CaseStmt*> notedCases_;
    void markReadIn(const ast::Expr* e, std::uint32_t root);
    void markOperandsReadIn(const ast::Expr& e, std::uint32_t root);
    // A clause that later clauses and the body only read in place is read in place too.
    void noteAtomClausesReadInPlace(const ast::BindExpr& atom);
    bool isReadInPlaceAfter(const ast::Expr& e, std::uint32_t begin) const;
    void noteGivenToObject(const ast::Expr& e);
    bool makesOwnObject(const ast::Expr& e) const;
    // Whether the value of `e` may hold a borrow, a method group or closure included.
    bool mayCarryBorrowOn(const ast::Expr& e) const;
    // Whether a call may give such a value to a `ref` or `out` location.
    bool lendsByLocation(const std::vector<ast::CallArgument>& args) const;
    // The construction that §9.7 is asked about.
    const ast::Expr* constructed_ = nullptr;
    // True while that walk is in a body no dataflow judges: an expression body,
    // an initializer or a getter, with the lambdas they contain.
    bool localsHaveNoDataflow_ = false;
    // `=> move x` and `=> (move x)!.Dispose()` are accepted, unlike the same
    // text in a block.
    bool isArrowBody_ = false;
    // Whether the engine already holds a refusal of the receiver at `loc`.
    bool disposalRefusedAt(SourceLocation loc) const;
    // Whether an error whose text has `with` was reported there.
    bool refusedAt(SourceLocation loc, std::string_view with) const;

    // §27.5, §39.1 provenance clause 1, §39.2 (v0.388): the consume sites the
    // freeze was asked about, by the offset each is reported at, and the check
    // that reads them for what a captured variable and a closure borrow
    // (Ownership_CapturedSets.cpp).
    struct ConsumeSite {
        const sema::Symbol* consumed;
        SourceLocation loc;
    };
    std::map<std::uint32_t, ConsumeSite> consumeSites_;
    void checkCapturedSetFreeze(const std::vector<std::unique_ptr<ast::Stmt>>& body);
    // What a function-typed local or parameter may hold (§39.1, *Provenance*
    // clause 6): at one read, and over every assignment in any body, which is what
    // a captured one holds at each read. Filled before the dataflow.
    std::unordered_map<const ast::IdentifierExpr*, FunctionValues> functionValuesAt_;
    std::unordered_map<const sema::Symbol*, FunctionValues> functionValuesEver_;
    void traceFunctionValues(const std::vector<std::unique_ptr<ast::Stmt>>& body);
    // Null where no walk has met the name.
    const FunctionValues* functionValuesOf(const ast::IdentifierExpr& name) const;
    bool isFunctionValue(const ast::Expr& value) const;
    // `value` without casts, `!` and `move`, none of which changes its set.
    const ast::Expr* functionOperand(const ast::Expr& value) const;
    // Visit the function values that `value` may yield, through its arms and the
    // names that hold one, each with the expression that stands for it in `value`.
    // A name that is visited itself is a parameter's own value or untraced.
    void forEachFunctionValue(
        const ast::Expr& value,
        const std::function<void(const ast::Expr&, const ast::Expr&)>& fn) const;
    friend class CapturedSets;

    // A returned value is only a *borrow* of its local root when it has
    // reference type; a value-typed projection (e.g. `r.V` where V is an
    // int, or `r.Size()` returning int) is a copy and cannot dangle.
    // Generic type parameters (Named with no declaration) are treated as
    // non-borrowable: the ownership checker runs on generic code without
    // knowing the concrete instantiation (e.g. Box<int>.Value has sema type
    // T which looks like an unresolved Named), and conservatively treating T
    // as borrowable produces false positives for value-type instantiations.
    // A missed borrow for T=class is acceptable at this stage (§14).
    static bool isBorrowableType(const sema::TypeRef* rt);

    // §28.3 row 4 (v0.350), #7825: `isBorrowableType` plus the declaration-less
    // builtin CLASSES (`StringBuilder`, `Random`, the plain/owning collections)
    // whose Named TypeRef carries no `TypeDecl`. The owned-sink classifier
    // (`ownedArgSourceIsBorrow`) gates its field / indexer / property reads on
    // this, so a borrow of such a builtin flowing into an `owned` sink (an
    // `owned` return, argument or field store) is rejected exactly as the
    // user-class twin is. Deliberately NOT folded into `isBorrowableType`
    // itself: its ~35 other callers (escape/lifetime checks) keep their
    // classification.
    static bool isBorrowableOwnedSinkType(const sema::TypeRef* rt);

    // fix #9701 (§28.3.7, §28.3 *Indexer access*, §28.8, §28.11, v0.360):
    // `init` (every `!` layer peeled, §17.8) is an ELEMENT READ `coll[i]`
    // whose slot is a class/interface-typed heap object: the value a local
    // bound from it BORROWS from the collection. Defined in Ownership.cpp.
    bool initIsElementReadBorrow(const ast::Expr& init) const;

    // fix #9722 (§28.3.7, §28.8, §28.3 *Indexer access*, v0.360): the full
    // "a local bound from `init` holds a borrow `move` is not admitted on"
    // classification `LocalOwnership::elementReadBorrow` records — an element
    // read (`initIsElementReadBorrow`), or a plain alias (`var c := b;`) of a
    // local that already carries the fact. Defined in Ownership.cpp.
    bool initIsMoveBorrowBinding(const ast::Expr& init);
    // The same, of one arm of an `if`, a `case`, a `??` or an atom.
    bool armIsMoveBorrow(const ast::Expr& init);
    // fix #9695 (§28.3.5 row 4, §28.6, stdlib §2.16 `Shared<T>.Get()`, v0.360):
    // true when `call` is a BUILTIN member call the stdlib declares a borrow
    // (the positive list `isBuiltinBorrowReturningCall`). Defined beside that
    // list in Ownership.cpp; `callResultIsAnnouncedBorrow` consults it.
    bool builtinCallResultIsStdlibBorrow(const ast::CallExpr& call) const;

    // fix #9701: a `move` marker written as a COLLECTION-LITERAL ELEMENT
    // (`[move b]`) over a borrow-state local is not admitted — the literal
    // element is a transfer position (§28.3.7), and the borrow has nothing to
    // transfer. Reports with `moveNotAdmittedOnBorrowMessage` through
    // `reportOnce`. Defined in Ownership.cpp, beside `moveMarkerBorrowOperand`.
    void checkMoveOfBorrowAsLiteralElement(const ast::Expr& element);

    // §28.3 borrow-escape gate: true when the returned expression could
    // be a borrow aliasing into its identifier root (so it must be checked
    // against `using var` scope). False when the returned value is a
    // value-typed copy (an int/bool/enum/record-by-value projection),
    // which can never outlive its source. Prefers sema's resolved expr
    // type (`isBorrowableType`); for a bare property/field access that
    // sema left untyped — most notably a built-in collection's value-
    // typed `Length`/`Count`/`IsEmpty` projection, which sema types only
    // on the call form — it falls back to recognizing the spec/stdlib
    // value-typed projection by member name (still a copy, never a borrow).
    bool returnedExprMayBorrow(const ast::Expr& e) const;

    // fix #8616 (§30.11 *Task-object ownership*, §28.3, v0.357): `e` is a
    // read of the `Task` property of a `TaskCompletionSource<T>` /
    // `OwningTaskCompletionSource<T>` / non-generic `TaskCompletionSource`
    // source, in either the `.` or the `?.` spelling. The result is a BORROW
    // of the task the source owns ("the task never outlives its source"),
    // although its builtin `Task`-family type has no declaration and so reads
    // as non-borrowable to `isBorrowableType`.
    bool isCompletionSourceTaskRead(const ast::Expr& e) const;

    // fix #7103 (§28.3 *Producers* "Local-variable read `x` where `x` is
    // owned", §28.3 K1.5, §28.7 *Overwrite while borrowed*, v0.343): the
    // borrow source of an `Object`-typed read of an OWNED local.
    //
    // Returns the root symbol when the read is a BORROW that the
    // borrow-vs-copy gate (`returnedExprMayBorrow` -> `isBorrowableType`)
    // cannot see, and nullptr otherwise.
    //
    // WHY THE GATE MISSES IT. `isBorrowableType` reads the `Object`
    // PRIMITIVE kind as a value type — the compiler's OWN comment there
    // calls `string` and `Object` "runtime-managed reference types whose
    // lifetime is not tied to any single owner" (that sentence is the
    // compiler's, not the spec's: §28.9's runtime-managed tier is `string`,
    // `Type`, boxed value types and function-typed values, and `Object` is
    // not on it) — so `returnedExprMayBorrow` answers FALSE for an
    // `Object`-typed root and `borrowSourceForExpr`'s Shape 1 never records
    // the borrow source. §28.3's *Producers* row for a local read of an OWNED
    // local has NO carve-out for the reader's static type: "In a **borrowing
    // position**, `x` retains ownership and the value is borrowed for the
    // consuming operation." The STATE decides, not the static type.
    //
    // WHAT MAKES AN `Object`-typed ROOT DISCRIMINABLE. §28.3's *Ownership
    // state of locals* makes the `unclassified` state the one that carries
    // "no obligation and no source, so a read of it is no borrow" — and it
    // applies to a local holding a RUNTIME-MANAGED value (a box, a `string`,
    // a function value). The compiler has no `unclassified` state (that is
    // issue #6609), so the OWNED state is the discriminator used here: a
    // local in the OWNED state holds a CLASSIFIED value (a class instance, or
    // an owning collection — §28.3's producers table), and per §28.3 K1.5
    // "an unmarked read of an owned binding is a borrow of the binding" — a
    // reference alias, never a copy. A local holding a box is never Owned,
    // so it never reaches this predicate.
    //
    // SCOPE. Only the BARE-IDENTIFIER root of an `Object`-typed local is
    // admitted. Per §28.3 K1.5, "Reads of named bindings lend unless the
    // position consumes (K3): an unmarked read of an owned binding is a
    // borrow of the binding", while "Reads of storage lend: a field,
    // property, indexer, or slot read is a borrow whose source is the
    // storage's holder" — so a member/index projection off an `Object`-typed
    // value reads STORAGE, whose source is the storage's holder, and not the
    // local binding this predicate is about. Only a bare identifier reads the
    // binding.
    sema::Symbol* objectTypedOwnedRootBorrowSource(const ast::Expr& rhs);

    // Walk the return value's expression and, for each path that ends
    // in a local-identifier root, verify the root isn't a `using var`.
    void checkBorrowEscapesOnReturn(const ast::Expr& e);

    // §28.3 closure-escape (issue #360, D1): a returned lambda whose
    // captured set includes an owned (`using var` or owned-producing)
    // method-scope local of reference type. Capturing such a local does
    // not transfer ownership; the capture is a borrow whose source is the
    // local's enclosing scope, and the returned closure outlives that
    // scope — a use-after-dispose. Walks the returned expression for any
    // LambdaExpr and diagnoses each offending capture.
    //
    // `scope` (issue 3546, §31.1, v0.283; widened by fix #3564, v0.286):
    // `EscapeScope::LambdaBody` says the caller is
    // `checkOneLambdaBodyEscapes`, asking about ONE LAMBDA BODY rather than
    // the enclosing method. In that scope:
    //   * the §31.1 caught-exception leg runs — `isCatchBorrow` reads a
    //     sema-set flag (`sema::LocalSymbol::isCatchBinding`, issue 3521), so
    //     it classifies the captured identifier exactly from anywhere;
    //   * the §28.3 owned-local leg runs (fix #3564) — the caller has cleared
    //     `states_` and re-seeded it from the lambda body's own owned
    //     obligations, so `isOwnedTrackedLocal` now answers about the right
    //     scope. A method-scope local resolves to nothing there, deliberately:
    //     a closure returned from a lambda leaves only that lambda, and
    //     whether the LAMBDA outlives the method local is the escape question
    //     this pre-pass cannot answer (issue 3564 names it; the SIGSEGV it
    //     still costs is measured and filed as issue 3702);
    //   * the §27.5 ref/out leg is SKIPPED — `isRefOutParam` would resolve the
    //     enclosing METHOD's parameter, and whether a closure escaping the
    //     lambda escapes the method call is exactly the open scoping question
    //     issue 3564 records as unmeasured;
    //   * the §9.7 borrow-bearing record / choice / span leg is SKIPPED —
    //     `recordBorrowLocalSource_` is method-scope provenance and is not
    //     re-seeded, so it too would answer about the wrong scope.
    //
    // ⚠ That exactness is about CLASSIFYING the identifier, NOT about escape.
    // A `return` inside a lambda leaves only THAT LAMBDA, and whether the
    // lambda itself outlives the arm needs escape analysis this pre-pass does
    // not have. The driver is therefore deliberately CONSERVATIVE: it rejects
    // a returned closure over a catch binding anywhere in a lambda body,
    // including the case where the lambda provably does not outlive the arm
    // (`var mk := lambda(): () -> int => do return lambda() => Use(ex); end;
    // var g := mk(); total := g();` — memory-safe, ASan-clean, and rejected).
    // §31.1's own wording is "captured by a closure that MAY outlive the arm",
    // so over-approximating "may" is a defensible reading, but it IS a choice
    // the spec did not make for us and it costs a legal program. Issue 3569
    // tracks narrowing it to lambdas whose own value escapes.
    void checkClosureEscapesOnReturn(
        const ast::Expr& e, EscapeScope scope = EscapeScope::Method);
    // fix #10510 (§27.5 / §28.3, v0.361): the ref/out-parameter and the
    // plain-borrowing-parameter legs of a function value stored in a FIELD or
    // written through an `out`/`ref` parameter — ONE report, shared by the
    // lambda spelling and the METHOD-REFERENCE spelling (§27.6: a bound
    // method reference captures its receiver).
    //
    // Returns true when a diagnostic was reported.
    // // per §27.5, §28.3, v0.361
    bool reportRefOutCaptureOnStore(const ast::IdentifierExpr& id,
                                    sema::Symbol* sym, bool destIsField,
                                    std::string_view destName);
    // fix #10510 (§27.6, §28.3.8 *Provenance* clause 2, v0.361): the capture
    // arms `checkClosureEscapesOnReturn` judges, split out so the METHOD-
    // REFERENCE spelling is judged by the SAME arms as the lambda spelling
    // (its receiver is its capture).
    //
    // `ids` are the identifiers the function value captures — a lambda's free
    // variables, or a bound method reference's receiver. `savedMethodStates` is
    // the method-level `states_` the #4175 arm reads. Returns true when a
    // capture was reported.
    // // per §27.6, §28.3.8, v0.361
    bool checkFnValueCapturesEscape(
        const std::vector<const ast::IdentifierExpr*>& ids, EscapeScope scope,
        const BlockState& savedMethodStates);

    // Per-statement driver for `checkOneLambdaBodyEscapes`:
    // fires `checkClosureEscapesOnReturn` on every `return E;` reachable in one
    // lambda body without crossing a nested lambda. fix #3571: a thin
    // `scanReturnsIn` wrapper — was its own copy of the traversal.
    void scanCatchBorrowClosureReturns(const ast::Stmt& s);


    // §28.3 (v0.184, #1958) "Captured owned bindings": inside a closure a
    // captured owned binding — an owned local or `owned` parameter of the
    // enclosing body — is uniformly in BORROW state; a marked transfer
    // (`M(owned x)` / `move x`), an explicit `.Dispose()`, an announced discard
    // (`_ := x`), a reassignment, and every other owned-consuming use of it are
    // compile errors ("a closure cannot consume, reassign, or dispose a
    // captured owned binding"). checkClosureEscapesOnReturn only fires on the
    // ESCAPE (return) path; this walk fires regardless of escape, so an
    // in-place-invoked closure that consumes a captured owned binding — which
    // would dispose the value once in the closure body and again at the owner's
    // scope end (double-dispose / use-after-free) — is rejected. Invoked once
    // per statement from visitStmt (final emit pass only). The `insideLambda`
    // flag is false at method top level (the ordinary consuming forms handled by
    // the main pass are untouched) and becomes true on entering any lambda body,
    // so a consuming form is diagnosed exactly when it is lexically inside at
    // least one closure (a nested closure counts — the binding is still an
    // enclosing-method owned binding there). A captured owned binding that is
    // merely READ (a field access, a non-consuming method call) is never a
    // consuming form and stays accepted.
    void checkCapturedOwnedConsumeInStmt(const ast::Stmt& s);
    void scanCapturedOwnedConsumeStmt(const ast::Stmt& s, bool insideLambda);
    void scanCapturedOwnedConsumeExpr(const ast::Expr& e, bool insideLambda);
    // True when `sym`, read in the innermost closure of the scan, is a captured
    // OWNED binding: an `owned` parameter, or a local its declaring body gives
    // an owned value anywhere (`ownedByDeclaringBody_`). // per §28.3, v0.365
    bool isCapturedOwnedSymbol(const sema::Symbol* sym) const;
    // Report the owned-consuming use `verb` of `e` when `e` names a captured
    // owned binding; true when it reported.
    bool reportCapturedOwnedUse(const ast::Expr& e, const char* verb);
    void reportCapturedOwnedConsume(const sema::Symbol* sym,
                                    std::string_view name, SourceLocation loc,
                                    const char* verb);

    // fix #10750 (§28.3 *Captured owned bindings*, v0.365): the locals
    // that their DECLARING body gives an owned value anywhere, each with the
    // first such store — a whole-body fact, filled by `scopedPreScan`. The
    // declaring body is a method's or a lambda's; `preScanLambda_` is the
    // innermost lambda whose body the pre-scan is in (null: the method body).
    std::unordered_map<const sema::Symbol*, SourceLocation>
        ownedByDeclaringBody_;
    const ast::LambdaExpr* preScanLambda_ = nullptr;
    void noteOwnedStoreInBody(const sema::Symbol* sym, SourceLocation loc);
    // Does the store give its target an owned value? `frame` is the lambda whose
    // body the store is in (null: the method body).
    bool storeGivesOwnedValue(const ast::Expr& value,
                              const sema::TypeRef* target,
                              const ast::LambdaExpr* frame);
    bool assignmentGivesOwnedValue(const ast::AssignmentStmt& as,
                                   const ast::LambdaExpr* frame);
    // An owned value stored, inside a closure, in a captured local or parameter
    // that its declaring body never makes owned. // per §28.3, v0.365, #10753
    void reportOwnedStoreInCaptured(const ast::IdentifierExpr& target);
    void reportOutOwnedStoresInCaptured(
        const std::vector<ast::CallArgument>& args, const CalleeFormals& params,
        const ast::Expr* callee);
    // fix #7920 (§28.3, §31.1, v0.359): `throw c` over a captured owned `c`.
    void reportCapturedThrowOperand(const ast::Expr& operand);
    // fix #8958 (§28.3 *Captured owned bindings*, §31.1 *The throw operand*,
    // v0.359): the COMPOSITE operand — a conditional expression's arms. The
    // bare-identifier classification above never sees an arm, so the
    // conditional spelling of the #7920 shape was admitted. The arms are asked
    // the same question the bare form asks, with the same predicates, so the
    // two spellings cannot drift apart.
    void reportCapturedThrowCompositeOperand(const ast::Expr& operand);
    // fix #8958 (§28.3, §31.1, v0.359): one ARM of a composite throw operand.
    // Returns true when it reported.
    bool reportCapturedThrowArm(const ast::Expr* arm);
    // fix #7891 (§28.3 *Captured owned bindings*, §15.3, §35.4, v0.357): the
    // MOVE-ONLY half of the in-closure consume rule. For an owning-classified
    // choice the UNMARKED read at an owned-consuming position is itself the
    // transfer (§15.3), so `e` — the expression at such a position inside a
    // closure body — is reported when it names (through `!`, an if-expression
    // branch or a `??` operand) an owning-choice binding of the ENCLOSING
    // body. `closureScanStack_` is the chain of lambda literals the scan is
    // inside, consulted to tell a closure's own parameter from a captured one.
    void reportMoveOnlyChoiceMoveInClosure(const ast::Expr& e);
    std::vector<const ast::LambdaExpr*> closureScanStack_;

    // fix #3755 (§28.3 *Captured owned bindings* / §27.5 / §28.8.1, v0.286):
    // the READ half of the §28.3 captured-owned-binding rule, the sibling of
    // the CONSUME half `checkCapturedOwnedConsumeInStmt` above.
    //
    // §28.3 *Captured owned bindings*: "Inside a closure, a captured owned
    // binding — an owned local or `owned` parameter of the enclosing body —
    // is uniformly in **borrow state**: reads borrow". A capture is therefore
    // a READ of the binding, performed where the closure is created (§27.5:
    // "Captured variables are heap-allocated in a closure object"). §28.8.1:
    // "a moved-from *binding* is simply unreadable until reassigned, with no
    // restoration obligation." Composing the two: capturing a binding that is
    // MovedFrom at the literal's position is the same error `checkRead`'s
    // IdentifierExpr arm reports for a direct `p.V()` after `move p` — but
    // `checkRead` never descends into a lambda literal's body, so the capture
    // form was unchecked and compiled into a read of freed/garbage memory
    // (#3755, measured: a garbage `int`, no diagnostic, rc=0).
    //
    // No new state table: this consults the SAME `states_` MovedFrom fact the
    // direct read consults, at the SAME program point the consume half uses
    // (statement entry — the point the closure is created), and enumerates
    // the captures with the SAME `collectLambdaIdentifiers` free-variable
    // walk every other capture check uses. Resolution is BY SYMBOL
    // (`ctx_.exprSymbol`), like `isCapturedOwnedSymbol`, so a lambda
    // parameter or lambda-body local that shadows the outer name resolves to
    // its own symbol, is absent from `states_`, and is correctly not
    // reported. Only the MovedFrom state is consulted — the Disposed /
    // maybe-consumed / Uninitialized legs of `checkRead` are deliberately NOT
    // replicated here (see the commit body's exclusion diff).
    //
    // `lamPath` is the literal's branch path — see `stmtBranchPath_` below for
    // what a branch path is and why the per-statement sets are scoped by one.
    using BranchPath = std::vector<std::pair<const void*, unsigned>>;
    // Two paths can co-execute unless they sit in DIFFERENT arms of some
    // branch node they share. Paths are built by nesting, so a shared node
    // always appears at the same depth with the same prefix, which is what
    // makes the lockstep comparison exact.
    static bool branchPathsCoExecute(const BranchPath& a, const BranchPath& b) {
        const std::size_t n = a.size() < b.size() ? a.size() : b.size();
        for (std::size_t i = 0; i < n; ++i) {
            // Different branch CONSTRUCTS at the same depth are siblings —
            // both run, so they co-execute.
            if (a[i].first != b[i].first) return true;
            // Same construct, different arm: mutually exclusive.
            if (a[i].second != b[i].second) return false;
        }
        // One path is a prefix of the other: the shorter one is unconditional
        // relative to the longer, so it runs whenever the longer does.
        return true;
    }
    void reportMovedFromCapturesIn(const ast::LambdaExpr& lam,
                                   const BranchPath& lamPath);
    // fix #3755 (review follow-up, §22.5 *Evaluation order* / §28.3, v0.286):
    // the same-STATEMENT leg. `checkCapturedOwnedConsumeInStmt` runs on the
    // states at STATEMENT ENTRY, so a consume performed by another part of the
    // SAME statement is invisible to the MovedFrom test above:
    //
    //     Go(move p, lambda(): int => p.V())   // accepted; reads freed memory
    //     Go(lambda(): int => p.V(), move p)   // accepted; reads freed memory
    //
    // BOTH orders were measured to compile rc=0 and read freed storage (plain
    // build printed garbage; `--probe --asan` reported a heap-use-after-free),
    // so the defect is NOT the argument order — it is that the statement
    // transfers the captured binding's value away at all. §22.5's *Evaluation
    // order* ("A call's supplied argument expressions are evaluated in
    // call-site textual order — left to right as written") makes the first
    // spelling a plain read-of-moved-from at the literal; the second is
    // §28.3's consume-site freeze ("A borrow is *live* at a consume site when
    // some path from the site reaches a later use of it — … through a closure
    // value that is itself still live"), whose implementation sees only
    // closures held by LOCALS and therefore misses an argument-position
    // closure temporary. One order-independent rule covers both: a lambda
    // literal may not capture a binding this statement consumes.
    //
    // `stmtConsumedBindings_` is that statement's consume set, `stmtPendingLambdas_`
    // its lambda literals; the walk fills both and the driver drains the
    // second against the first AFTER the walk, so the answer does not depend
    // on which side the walk reached first. Both are cleared per statement.
    //
    // PATH SCOPING (second review follow-up). A flat per-statement set is
    // WRONG for the two EXPRESSION-level mutually-exclusive-branch nodes:
    //
    //     var r: () -> int := (if flag then Consume(move p)
    //                                   else lambda(): int => p.V());
    //
    // is legal and safe — the arms never both run, so on the `else` path `p`
    // was never moved — yet a flat set pools the `move` from one arm with the
    // lambda from the other and falsely rejects it. Statement-level control
    // flow needs no such treatment: `scanCapturedOwnedConsumeStmt` returns
    // early for it at the top level (each nested statement gets its own
    // `visitStmt` -> `checkCapturedOwnedConsumeInStmt` call with fresh state),
    // so IfStmt/WhileStmt/ForStmt/CaseStmt/TryStmt arms are already isolated.
    // Only `ConditionalExpr` (the §20 if-atom, elif chains nesting inside its
    // `elseValue`) and `CaseExpr` are walked as one expression here.
    //
    // Enumerated from the AST: those two are the WHOLE set of expression nodes
    // with mutually exclusive alternatives. The short-circuiting BinaryExpr
    // forms (`??`, `and`, `or`) and the null-conditional accesses have a
    // conditional RIGHT side but an unconditional LEFT one, so their parts CAN
    // co-execute and flat pooling is already the exact answer for them.
    //
    // So each consume and each pending lambda carries the branch path it sits
    // on — the stack of (branch node, arm index) it is nested under — and a
    // consume is paired with a lambda only when the two paths CAN co-execute.
    // A condition / scrutinee runs on every path through its construct and so
    // carries the ENCLOSING path, not an arm's; a `case` arm's guard likewise
    // (a guard may run and its arm still not be selected), which is the
    // conservative direction — it can only add rejections, never lose one.
    BranchPath stmtBranchPath_;
    std::vector<std::pair<sema::Symbol*, BranchPath>> stmtConsumedBindings_;
    std::vector<std::pair<const ast::LambdaExpr*, BranchPath>>
        stmtPendingLambdas_;
    // Cheap gate: false when the statement contains no lambda literal at all,
    // in which case nothing is recorded and the new leg is provably inert.
    bool stmtHasLambda_ = false;
    // Records `e` (a bare identifier naming a dataflow-tracked binding) as
    // consumed by the statement being walked. Non-identifier operands and
    // untracked symbols are ignored.
    void recordStatementConsumedBinding(const ast::Expr& e);
    // The one insertion point for a resolved consumed symbol; stamps it with
    // the branch path currently being walked.
    void recordStatementConsumedSymbol(sema::Symbol* sym);
    // THE one spelling of "does this argument CONSUME its operand?" — a marked
    // `owned r`, or a bare identifier bound to a plain `owned` formal. Shared
    // by `reportArgConsumeCapturedOwned` (the #1958 in-closure consume reject)
    // and the statement-consume recorder, so the two can never drift.
    static bool argConsumesBareBinding(const ast::CallArgument& a,
                                       bool ownedSinkParam) {
        return a.modifier == "owned" || (a.modifier.empty() && ownedSinkParam);
    }
    // fix #3755: per-method de-duplication for the walk above. A nested
    // lambda's identifiers are collected by BOTH its own and its enclosing
    // lambda's `collectLambdaIdentifiers` call, and a block may be re-visited,
    // so report each offending capture SITE at most once. Keyed by AST site,
    // not by symbol, so two distinct captures of the same binding each get
    // their own diagnostic. Deliberately does NOT poison the `states_` record
    // (unlike `checkRead`'s direct-read arm): this walk runs from a pre-pass
    // driver that is invoked before the statement's own transfer functions,
    // and mutating the dataflow record from there would perturb every later
    // consumer of that binding's state.
    std::unordered_set<const ast::IdentifierExpr*> reportedMovedFromCaptures_;
    // True when the argument at source index `argIdx` of a call whose callee is
    // `callee` is a CONSUMING owned sink — a user-declared plain `owned` formal,
    // or a builtin owned-sink position (Domain.Spawn, channel Send, …). Mirrors
    // the owned-sink half of recordMovesInArgs (an `out owned` / ref / out /
    // scoped / borrow formal is NOT a consuming sink). Used to reject the
    // UNMARKED consume `Sink(r)` of a captured owned binding inside a closure —
    // §22.3's call-site `owned`-marker requirement only fires at method top
    // level, so the (more natural) unmarked spelling reaches the closure body
    // unrejected (#1958). §22.5 (#1973): `args` is threaded so the classification
    // keys off the BOUND parameter (named-arg binding), not the source position.
    bool calleeArgIsOwnedSink(const ast::Expr* callee,
                              const std::vector<ast::CallArgument>& args,
                              std::size_t argIdx);
    // Reports the §28.3 v0.184 transfer error when call argument `a` consumes a
    // captured owned binding — either the MARKED form (`owned r`) or the UNMARKED
    // bare identifier flowing into an owned parameter (`ownedSinkParam`). A bare
    // identifier passed to a borrow parameter is not a consume and is accepted.
    bool reportArgConsumeCapturedOwned(const ast::CallArgument& a,
                                       bool ownedSinkParam);

    // Free-variable walk of a lambda body. Appends to `out` every
    // IdentifierExpr in the body (and in nested lambdas) — sema has
    // already attached each identifier's resolved Symbol via exprSymbol,
    // and a captured method-scope local resolves to the same LocalSymbol
    // key the dataflow tracks in `states_`, so resolving against `states_`
    // by symbol identifies exactly the captured method-scope locals.
    void collectLambdaIdentifiers(
        const ast::LambdaExpr& lam,
        std::vector<const ast::IdentifierExpr*>& out) const;
    // The names in `lam` that a function value is only copied from, into a local of the
    // body that nothing reads.
    std::unordered_set<const ast::IdentifierExpr*> copiedOnlyIn(
        const ast::LambdaExpr& lam) const;
    // `invokeLoc` is the invocation being checked (a note under the §28.2
    // error names it; a default location names none).
    void checkTransitiveCapturesDisposed(
        const ast::LambdaExpr& lam,
        std::set<const ast::LambdaExpr*>& visited,
        SourceLocation invokeLoc = {}, bool passed = false);
    // §39.3: the same for a closure passed to a call-bounded parameter, which the
    // callee may invoke before it returns. `passesClosuresForTheCall` and
    // `bindsCallBoundedFormal` are its two conditions, which the field-path pass
    // asks as well.
    bool passesClosuresForTheCall(const ast::Expr& call, const ast::Expr* callee,
                                  bool enumerated);
    bool bindsCallBoundedFormal(const ast::Expr& call, const ast::Expr* callee,
                                const std::vector<ast::CallArgument>& args,
                                std::size_t arg);
    void checkPassedClosuresOverDisposedCaptures(
        const ast::Expr& call, const ast::Expr* callee,
        const std::vector<ast::CallArgument>& args, bool enumerated = false);
    // §39.3, §29.11: a query runs its callbacks where it is enumerated.
    void checkEnumeratedQueryOverDisposedCaptures(const ast::Expr& source);
    void checkQueriesEnumeratedByCall(const ast::Expr& call, const ast::Expr* callee,
                                      const std::vector<ast::CallArgument>& args);
    // §39.2: a consume in an argument of a call, or on the right side of a store, of a
    // value that the call's receiver or an earlier argument, or the object that holds
    // the store's target, borrows.
    void checkOperandConsumeFreeze(const ast::Expr& operation);
    void checkOperandConsumesIn(const ast::Expr& e);  // in `e` and what is in it
    void checkStoreConsumeFreeze(const ast::AssignmentStmt& store);
    bool refuseOwnedIntoIntroducedBorrow(const ast::AssignmentStmt& as);  // §36.3
    // The operands that borrow while a later one is evaluated: their holder sources,
    // and the expressions, for a consume of a field they are read through.
    struct LentOperands {
        std::vector<sema::Symbol*> sources;
        std::vector<const ast::Expr*> values;
    };
    bool isSameWrittenPlace(const ast::Expr& left, const ast::Expr& right) const;
    bool isReadThrough(const ast::Expr& e, const ast::Expr& place) const;
    static std::string writtenPlaceText(const ast::Expr& e);
    void lendOperand(const ast::Expr& operand, LentOperands& lent);
    void lendInPlace(const ast::Expr& object, LentOperands& lent);
    const ast::Expr* consumedMoveOnlyArgument(const ast::Expr* callee,
                                              const CalleeFormals& formals,
                                              const ast::CallArgument& arg) const;
    // Visit each binding or place whose value the evaluation of `value`, stored at a
    // slot of `slotType`, consumes.
    void forEachConsumedPlace(const ast::Expr& value, const sema::TypeRef* slotType,
                              const std::function<void(const ast::Expr&)>& fn);
    bool refuseConsumeOfLent(const ast::Expr& consumed, const LentOperands& lent,
                             std::string_view holder);
    sema::Symbol* disposedCaptureOf(const ast::Expr& value) const;
    // §28.2 (v0.357), #7435: the lambda literal a function-typed local names
    // when it is invoked — its own initializer (`scopedLambdaLocalInit_`), or
    // the literal a chain of plain copies (`var g := h;`, `const g := h;`)
    // leads to — or null. Every local on the chain must be one that is never
    // an assignment target (`scopedAssignedSyms_`), so the literal read off
    // the declarations is the closure the local holds at every invocation.
    const ast::LambdaExpr* lambdaLiteralOfFunctionLocal(sema::Symbol* sym) const;
    // fix #7025 (follow-up, §28.2, v0.340): the METHOD-GROUP twin of
    // checkTransitiveCapturesDisposed. A method-group reference over a class's
    // own compiler-generated `Dispose` CAPTURES its receiver (§27.6: "the
    // instance is captured at formation — by reference for class- or
    // interface-typed receivers"), and the group's INVOCATION reads that
    // captured borrow — so a receiver disposed before the invocation is the
    // §28.2 use-after-dispose case the warning regime covers ("the compiler
    // must emit a compile-time warning when a local variable is used (read,
    // borrowed from, or consumed) after an explicit `Dispose()` … on the same
    // variable that dominates the use site on every path").
    void checkGeneratedDisposeReceiverDisposed(
        const ast::MemberAccessExpr& ma);
    // fix #7025 (follow-up, §27.6 / §28.2, v0.343): stamp the BORROW fact
    // on the RECEIVER of a method-group reference — §27.6: "the instance is
    // captured at formation — by reference for class- or interface-typed
    // receivers". Called from the pre-scan, so the fact is a WHOLE-BODY fact
    // (a group formed later in the body is seen by an earlier explicit
    // `Dispose()`), and stamped on the BASE symbol so an `owned` PARAMETER
    // receiver — whose symbol is a SIBLING of `LocalSymbol`, not a subclass —
    // carries it too.
    void noteMethodGroupBorrow(const ast::Expr& e);
    // fix #7025 (follow-up, §27.6 / §28.6, v0.343): §28.6's receiver-
    // ownership rule, read at a §27.6 FORMATION of `Dispose` /
    // `DisposeAsync` (the call spelling's own check lives in
    // `handleDischarge`). See the definition's comment.
    void checkDisposeReceiverOwnershipAtFormation(const ast::MemberAccessExpr& ma);
    void checkObjectExtensionReceiver(const ast::Expr& callee);  // #7259/#8786
    void collectIdentifiersIn(
        const ast::Expr& e,
        std::vector<const ast::IdentifierExpr*>& out) const;
    void collectIdentifiersInStmt(
        const ast::Stmt& s,
        std::vector<const ast::IdentifierExpr*>& out) const;

    // fix #4271 (§28.3 / §28.6 / §28.7, v0.298): SEED `states_` with entries
    // from `outerStates` for every LocalSymbol this lambda body CAPTURES
    // (declared outside the body). The lambda-body pre-pass clears `states_`
    // on entry so the dataflow it stands in for doesn't leak lambda-local
    // bookkeeping into the enclosing scope; that clear, however, also
    // discards the outer-scope state for captured locals, so the
    // lambda-body AssignmentStmt / .Dispose() arms' `for (auto& [sym, st] :
    // states_) if (sym->name != tid->name) continue;` and `lookupState(name)`
    // lookups find NOTHING for them and the bookkeeping (producer-state
    // adoption, disposeAliasSource clear, becomesOwnedViaReassign flag,
    // disposeReclaimsReassignedBorrow stamping) silently does not run — a
    // fresh owned value reassigned to a captured local inside the lambda and
    // then explicitly `.Dispose()`'d leaks the heap block. Restored to
    // `outerStates` after the body walk so the enclosing scope's state is
    // untouched.
    void seedCapturedOuterLocals(
        const ast::LambdaExpr& lam,
        const BlockState& outerStates);
    // fix #4271: derive the declaration-time `LocalOwnership` of a captured
    // LocalSymbol from its `LocalDecl` AST and insert into `states_`. See
    // `seedCapturedOuterLocals`'s declaration for why this runs in the
    // pre-pass (BEFORE the dataflow populates `outerStates`).
    void seedCapturedLocalFromDecl(sema::LocalSymbol* ls);

    // §9.7 borrow-bearing-record escape (issue #360, D2): a returned
    // expression whose static type is a borrow-bearing record that
    // carries a borrow of a scope-bound (`using var` / owned) local.
    // Handles the direct `return new Rec(...localUsingVar...)` form.
    void checkRecordBorrowEscapesOnReturn(const ast::Expr& e);

    // §28.9 / §9.7 INDIRECT escape (issue #360, second slice): a returned
    // *bare local* whose tracked borrow-source aliases a still-owned
    // scope-bound local. This covers the tractable indirect forms where the
    // alias was bound into a local one statement earlier:
    //   var b := usingVarLocal;            return b;   // direct re-borrow
    //   var b := usingVarLocal.refField;   return b;   // field-access borrow
    //   var h := new Holder(usingVarLocal); return h;  // record holder
    //   var f := () => usingVarLocal.V;     return f;  // closure holder
    // In each case `b`/`h`/`f`'s LocalOwnership.source was populated at the
    // declaration/assignment site by borrowSourceForExpr (below), pointing at
    // the owned source local; returning the holder lets the borrow outlive
    // that source. Deeper data-flow (store-to-field of an escaping object,
    // multi-hop alias chains) is deferred. Only fires when the source local
    // is still in the Owned state at the return point.
    void checkIndirectEscapeOnReturn(const ast::Expr& e);
    // fix #4962 (§17.15 / §28.3, v0.307): a return-position binding atom
    // `return (var z := q; z);` peels to the body `z`, and
    // `checkIndirectEscapeOnReturn` then reads `states_[z].source` to
    // detect a one-hop escape. The atom-clause LocalDecl never reaches
    // handleLocalDecl until processBindAtom fires from checkRead (later),
    // so `states_[z].source` is empty when handleReturn's checks run.
    // This helper pre-populates the per-clause source for every binding-
    // atom clause reachable from the return expression so the indirect-
    // escape check sees the carried source and rejects — compile-time.
    void populateReturnAtomClauseBorrowSources(const ast::Expr& e);

    // §28.3 *Bare-type-parameter returns* (v0.194, #1801 S2): given a holder
    // local bound from a bare-type-parameter call (`var m := Pick(a, b);`),
    // return the first carried borrow source that is still a LIVE escape-bound
    // scope-bound obligation at `atOffset` — an owned scope-bound local
    // (§28.9/§9.7) or a catch binding (§31.1) — or nullptr if none. Such a
    // holder carries the UNION of the call's sources in recordBorrowLocalSource_
    // (not in states_.source), so returning it, or storing it into an owned
    // field / out-param / longer-lived local, escapes every contributing source
    // that is still a live owned obligation. A carried source that OUTLIVES the
    // return (a parameter, a returned-through source) is not escape-bound, so it
    // is never returned here — the same guard the single-source paths apply. The
    // view-window is honoured precisely for the holder's DIRECT sources (a
    // straight-line reassignment that dropped the borrow closes it); a transitive
    // hop through an intermediate bare-T / record local uses the full range
    // (sound over-approximation, matching recordBorrowConsumedWindow). // per
    // §28.3, §28.9, §9.7, v0.194
    sema::Symbol* carriedEscapeBoundSourceLiveAt(const sema::Symbol* holder,
                                                 std::uint32_t atOffset) const;
    // The walk under it: does `fn` hold of a source that `holder` carries, at any
    // number of hops, at `atOffset`, or anywhere for `kWholeBody`?
    static constexpr std::uint32_t kWholeBody = UINT32_MAX;
    bool anyCarriedSourceLiveAt(
        const sema::Symbol* holder, std::uint32_t atOffset,
        const std::function<bool(sema::Symbol*)>& fn) const;
    // The local that `sym`, never reassigned, is another name of. The scan of
    // `scoped` positions runs ahead of the dataflow and has no states to ask.
    sema::Symbol* aliasedLocal(const sema::Symbol* sym) const;
    // Visit the bindings at the end of that walk, which view no other.
    void forEachCarriedOwner(
        const sema::Symbol* holder,
        const std::function<void(sema::Symbol*)>& fn) const;

    // §9.7 / stdlib §4.14 / §4.15 (v0.307): given an expression whose STATIC
    // TYPE is a borrow-bearing record or a builtin span view, return the live
    // escape-bound binding (`isEscapeBoundLocal` — an owned scope-bound local
    // still Owned, or a §31.1 catch binding) whose scope the carried borrow is
    // rooted at, or null.
    //
    // This is the value-carried sibling of `ownedLocalBorrowSource`, which
    // DECLINES this shape on purpose ("those keep their existing type-based
    // store handling untouched"). It recognizes the same three forms
    // `checkRecordBorrowEscapesOnReturn` does at the return site:
    //   (a) construction — `new Span<T>(buf, 0, n)` / `new Rec(local)`: the
    //       first argument whose `identifierRoot` is escape-bound. Every
    //       argument is scanned, which is safe at this precision because a
    //       record may not have `owned` fields (§9.7's first paragraph), so a
    //       class-typed argument is necessarily bound to a borrow-carrying
    //       field;
    //   (b) projection — `buf.AsSpan()`, `sp.Slice(1)`, `rec.Field`: the
    //       receiver root;
    //   (c) alias — a bare span/record local whose carried provenance the
    //       §28.3 freeze pre-pass recorded in `recordBorrowLocalSource_`,
    //       resolved through `carriedEscapeBoundSourceLiveAt`.
    // Conservative throughout: an unrecognized shape returns null rather than
    // guessing a source. // per §9.7, stdlib §4.14, §4.15
    sema::Symbol* carriedBorrowSourceOfValueExpr(const ast::Expr& e);

    // §28.3 *Bare-type-parameter returns* (v0.194, #1801 S3/S10/S11/S13). The
    // unified CALLER-side classification of a call whose result is an
    // argument-source-union borrow of a bare type parameter — covering:
    //   * a user method whose declared (pre-substitution) return is a bare type
    //     parameter of the method or its enclosing type (S1);
    //   * a user method that IMPLEMENTS or OVERRIDES a generic declaration whose
    //     return type is a bare type parameter — the source set is read
    //     POSITIONALLY from the generic declaration (S10);
    //   * the intrinsic selector calls `Math.Min`/`Max`/`Clamp` (stdlib §2.2),
    //     whose result borrows all their operands (S11);
    //   * the intrinsic fold `Aggregate(seed, fold)` (stdlib §5), whose result
    //     borrows {receiver, seed} (S13).
    // `sources` is the resolved potential source set (borrowable class/interface
    // roots) — the receiver plus each T-reaching plain argument bound to a live
    // binding; `unboundOwnedTemp` names a T-reaching source position bound to an
    // UNBOUND OWNED TEMPORARY (a fresh producer / `move` result), which bounds the
    // result to the full expression and is the S3 laundering shape. `recognized`
    // is true when the call is such a borrow at a class/interface instantiation
    // (a value/runtime-managed instantiation, or the empty-set factory case, is
    // not recognized). // per §28.3 v0.194
    struct BareBorrowCallInfo {
        bool recognized = false;
        std::vector<sema::Symbol*> sources;
        const ast::Expr* unboundOwnedTemp = nullptr;
    };
    // §36.5 row 5: calls `fn` with the receiver and with each argument whose
    // parameter mentions the returned type parameter, null for one that is not
    // named. False when the call's declared return is not a bare type parameter.
    // With `handedOutOnly`, a function-typed parameter that only takes the
    // returned parameter (`predicate: (T) -> bool`) is left out, as §36.6's
    // caller-side clause 2 leaves it out.
    bool forEachBareReturnSource(
        const ast::CallExpr& call, const ast::MethodDecl& method,
        const std::function<void(const ast::Expr*, bool isReceiver)>& fn,
        bool handedOutOnly = false);
    BareBorrowCallInfo analyzeBareBorrowCall(const ast::CallExpr& ce);
    // §28.3 (v0.194, #1801 S10): the generic declaration (interface/base-class
    // method) that `implMd` implements or overrides whose declared return type is
    // a bare type parameter, or nullptr. Found by walking the callee type's base
    // types/interfaces for a same-name, same-arity method with a bare-type-
    // parameter return; the source set is then read positionally from it. // per
    // §28.3 v0.194
    const ast::MethodDecl* findInheritedBareReturnDecl(
        const ast::CallExpr& ce, const ast::MethodDecl& implMd);
    // §28.3 (v0.194, #1801 S3): reject a launder of a fresh owned value out
    // through a bare-type-parameter borrow result — an unbound owned temporary
    // argument bounds the result to the full expression, so binding / storing /
    // returning it is an escape. Fired from handleLocalDecl, handleReturn, and
    // handleAssignment on the escaping expression `e`. A no-op unless `e` is such
    // a call with a temporary source. // per §28.3 v0.194
    // `leavesBody` says that the value goes to a caller, a field or a collection
    // and not to a local of the body (§39.4 *Queries over a fresh value*).
    void checkBareBorrowTempLaunder(const ast::Expr& e, bool leavesBody);
    // #2169 / §28.3 v0.226: reject a `Drain()` call bound to a local when the
    // receiver is a non-stable-named place (a temporary). The drain view
    // aliases the receiver's array (stdlib §4.5 v0.195), so the binding's
    // lifetime extends a borrow past the temporary's K8 boundary — a
    // temporary escape per §28.3. Fired from handleLocalDecl only (a `Drain()`
    // expression-statement or argument is consumed inside its own full
    // expression, no escape). The `bindingLoc` is the LocalDecl's own span
    // begin — the parser-stamped binding site, distinct from the synthetic
    // expr nodes' default span (the receiver's span is not a useful target
    // here: a single Drain call may live across many lines and the binding
    // is what the user writes; reporting at the binding is the prevailing
    // diagnostic position). The #2146 stable-named-receiver case is the
    // §28.10 borrow-pin recognition; this is its temporary-receiver twin,
    // currently REJECTED because the codegen-side adoption (iterator-format
    // dispose slot-1 → owning-collection cascade) lives in the locked
    // iterator-emission paths. // per §28.3, stdlib §4.5 v0.195, #2169
    void checkDrainOnTemporary(
            const ast::CallExpr& ce, SourceLocation bindingLoc);
    // #2175(a) / §28.3 v0.226 (spec "Returning a deferred-activation frame"):
    // the RETURN-SITE twin of checkDrainOnTemporary. `return recv.Drain();`
    // over a scope-bound owned local / `using var` / temporary escapes the
    // receiver's scope — the drain view aliases the array (stdlib §4.5
    // v0.195) and is disposed at the callee's exit. Pre-fix the code let it
    // through (runtime benign by accident — the caller's adoption registers
    // no dispose for a declaration-less IOwningEnumerable type); the spec
    // is unambiguous ("a scope-bound local, a `using var`, a temporary —
    // is rejected at the return site"). The check is narrow: ONLY a builtin
    // `recv.Drain()` call on an owning-collection head where `recv` is a
    // tracked scope-bound owned local or `using var`. A `this`-rooted chain
    // is admitted (the receiver outlives the call); a parameter is
    // admitted; a non-Drain call is not affected. // per §28.3 v0.226,
    // stdlib §4.5 v0.195, #2175
    void checkReturnDrainFromScopeBoundReceiver(const ast::Expr& e);
    // fix #4931 (§28.3 *Returning a deferred-activation frame* / §29.11 /
    // §29.2, v0.307): reject `return xs.GetEnumerator()` (sync builtin over a
    // class-typed scope-bound local / `using var` receiver). The array
    // enumerator stores a raw pointer to the source array; the source's
    // auto-drop at scope end reclaims the backing storage, and the returned
    // enumerator's `Current` reads a dead slot. Fires from handleReturn BEFORE
    // the §28.3 borrow-escape funnel — the call's result type is the builtin
    // `IEnumerator<T>` sentinel (Named, no declaration), so the
    // `returnedExprMayBorrow` gate skips the funnel entirely. Narrow: only
    // the SYNC builtin enumerator heads (codegen's `resultIsEnumeratorSentinel`
    // gate, #2443 carve out by `declaration` being set on the named-interface
    // self-return shape). A `this`-rooted chain is admitted (outlives the
    // call); a parameter is admitted (outlives the call); a user-method
    // `GetEnumerator` (named-interface result) is admitted (the #2443 carve).
    // // per §28.3, §29.11, §29.2, #2443, #4931
    void checkReturnGetEnumeratorFromScopeBoundReceiver(const ast::Expr& e);
    // fix #4931 helper: see Ownership.cpp's isLocalHeapCollectionTyped
    // declaration for the contract. Used by
    // `checkReturnGetEnumeratorFromScopeBoundReceiver` to recognize a
    // literal-initialized heap-allocated local whose `producerState`-
    // derived state is Borrowed (literal untyped, dataflow default) but
    // whose DECLARED type is a heap-collection head — i.e. it IS heap-
    // allocated and WILL be disposed at scope end. The same predicate
    // could be reused by other "scope-bound source" reject shapes; kept
    // private here pending a recorded ruling.
    bool isLocalHeapCollectionTyped(sema::Symbol* sym);
    // §28.3 (v0.194, #1801 S5): reject a loop-carried bare-type-parameter
    // accumulation — `prev := Math.Max(prev, cur)` — where a contributing source
    // is a scope-bound owned local declared in a block the assignment target's
    // block strictly encloses (a source that does not outlive the loop back
    // edge). Reuses the localDepth_ / isEscapeBoundLocal machinery of
    // checkBorrowStoreEscape. // per §28.3 v0.194
    bool checkBareBorrowLoopCarriedEscape(const ast::AssignmentStmt& as);
    // §28.3 (v0.194, #1801 S3/S4): the LocalSymbols currently bound to a
    // bare-type-parameter argument-source-union borrow — the result is a BORROW,
    // never owned, so a `using var` over it is a §28.10 borrow-pin and an explicit
    // `.Dispose()` of it is rejected (you do not own it). Populated at the binding
    // site. // per §28.3 v0.194
    std::unordered_set<const sema::Symbol*> bareBorrowHolders_;

    // §28.3 (#386 cases 1+2) INDIRECT escape through an assignment. When the
    // assignment target is a *field of an object* (`obj.f := …`, including
    // `this.f := …`) or an *out / ref / out-owned parameter* (`p := …`), and
    // the RHS borrows an owned scope-bound LOCAL, the borrow is stored into a
    // location that outlives that local — a use-after-dispose:
    //   - A field of any object outlives a method-scope local; §28.3 forbids
    //     assigning a borrow to any field ("class-typed fields that hold a
    //     borrow are not expressible in this version").
    //   - An out / ref parameter's storage is the caller's frame, which
    //     outlives this method; writing a borrow of a local through it lets the
    //     borrow outlive its source (§28.3 borrow-lifetime rules; §22.3 `out`
    //     produces a borrow location for the caller).
    // The source is restricted to an owned *local* (not an owned parameter):
    // assigning an owned parameter into an owned field is the §28.8 ownership-
    // transfer pattern, not a borrow store, so it must not be flagged here.
    // Borrows whose source is a plain parameter are likewise not flagged — the
    // parameter's source outlives this method (the "borrow in, borrow out"
    // pattern). Called from handleAssignment before the RHS state transition.
    // Returns true when it reported a diagnostic, so the owned-field borrow
    // check (issue #402) can skip a borrow source #386 has already flagged and
    // avoid a duplicate diagnostic for the same store. // per §28.3
    // `scope` (fix #3565, §31.1, v0.286): `EscapeScope::LambdaBody` says the
    // caller is `scanLambdaBodyBorrowStores`, running this check over ONE
    // lambda body with `states_` / `localDepth_` re-seeded from that body
    // alone. Every SOURCE-based leg then answers about the lambda body: a
    // method-scope local is absent from both maps, so the `td >= 0 && sd >= 0`
    // depth guard and `isOwnedTrackedLocal` both decline it. The one leg that
    // consults NO source — §9.7's type-based "a borrow-bearing record / span /
    // choice may not be stored in an instance field of a class" — is therefore
    // skipped in that scope: it is a different rule with a different input,
    // and reaching it inside a lambda body is its own (still open) gap, filed
    // as issue 3701 rather than smuggled in here. // per §31.1, §9.7, v0.286
    bool checkBorrowStoreEscape(const ast::AssignmentStmt& as,
                                EscapeScope scope = EscapeScope::Method);

    // §9.7 (issue #1251): true when an assignment TARGET classified as a field
    // write names storage owned by a CLASS or INTERFACE instance, as opposed to
    // a component of a RECORD value. §9.7's storage bullet is scoped to "an
    // instance field of a **class**" — a class instance's lifetime is not
    // bounded by any borrow source's scope, which is the whole premise of the
    // rejection. A record is a VALUE: its components are reached only through
    // the record value itself, which is subject to §9.7's rules at its own use
    // sites, and §9.7's transitivity clause explicitly contemplates a record
    // whose field is borrow-carrying (that is what MAKES it borrow-bearing).
    // Rejecting a record's own component store would make a borrow-bearing body
    // record unconstructible — `record SpanBox public v: ArraySpan<int>;
    // constructor(x: ArraySpan<int>) v := x; end constructor;` — which the
    // equivalent positional form (§9.1's synthesized primary constructor) is
    // free to do. Resolves the target's member symbol (sema attaches it to both
    // `obj.f` and the bare implicit-`this` form) and reads its declaring type's
    // kind; an unresolvable target keeps the rejection, the conservative
    // reading. // per §9.7, §9.1
    bool storeTargetIsClassField(const ast::Expr& target) const;

    // §28.11 "Storing a borrow" (v0.180, #1539) — the borrowing-collection
    // store rule. Storing a class-typed borrow into a BORROWING collection
    // (`Array<T>`, `Dictionary<K, V>`, `SortedDictionary<K, V>`, `Set<T>`,
    // `Stack<T>`, `Queue<T>`, `LinkedList<T>`) "follows the same shape as
    // §28.3's borrowed-field rule": parameter-, receiver-, and field-SOURCED
    // borrows are admitted; a borrow of a scope-bound LOCAL stored into a
    // collection that provably outlives that scope — the collection is a
    // field, is reachable from one, escapes the method (the receiver or a
    // parameter), or is a local of strictly wider scope — is rejected at the
    // store site. Owning collections (`OwningArray<T>`, …) take an `owned`
    // argument and are governed by the ownership-transfer rules (§28.8)
    // elsewhere, not this rule, so they are excluded. Called from
    // handleDischarge for every CallExpr; scans a builtin storing method
    // (Add/Insert/TryAdd/AddFirst/AddLast/AddBefore/AddAfter/Push/Enqueue)
    // whose receiver is a borrowing collection.
    //
    // fix #3799 (§28.11, v0.286): `fromLambdaBody` is the signal from the
    // lambda-body pre-pass (`scanLambdaBodyBorrowStores`, the #3565 driver).
    // When true, the function additionally retries the borrow-source query
    // against the ENCLOSING frame (mirroring `checkBorrowStoreEscape`'s #3727
    // / #3744 retry leg) so a borrow of a captured owned local — declared in
    // the enclosing method, not in this lambda body — is correctly identified
    // as a scope-bound source, exactly as the assignment-channel sibling does.
    // Default false preserves every existing call site (visitExpr and the
    // method-level dataflow). // per §28.11
    void checkCollectionBorrowStoreEscape(const ast::CallExpr& call,
                                          bool fromLambdaBody = false);

    // fix #5145 (§28.3 *A `ref` or plain `out` location outlives the call*,
    // v0.330; derives K2.3 + K2.4 with K2.2's union; issue #4819's call-site
    // leg): a `ref` or plain `out` argument location whose type can carry a
    // borrow is CALLER storage the callee may fill with any borrow the call
    // carries, so the caller must apply to each such location the admission
    // the DIRECT assignment into it would apply. Without this the program
    // `Put(ref keep, t)` compiled clean and heap-use-after-freed `keep`'s
    // Widget after `t`'s block disposed it: the callee's `slot := x` store is
    // rejected INSIDE the callee (§28.3 callee-side, already enforced), but
    // nothing in the CALLER noticed that its own `keep` was about to receive a
    // borrow of `t`.
    //
    // The rule reads only the callee's SIGNATURE ("a callee that stores
    // nothing is checked as one that stores everything"), so this scans every
    // CallExpr — no callee-body interprocedural analysis. The pooled sources
    // are the receiver and every plain (non-`owned`, non-`scoped`) argument;
    // a `ref` argument's current value is a source too, and `out _` names no
    // location. A function-typed location is EXEMPT (v0.327: the callee can
    // store only a capture-free value there, so on the call's normal return an
    // `out` carries the empty set and a `ref` the set it carried before).
    //
    // `fromLambdaBody` mirrors `checkCollectionBorrowStoreEscape`: the lambda
    // -body pre-pass (`scanLambdaBodyBorrowStores`) passes true so a borrow of
    // a captured owned local declared in the ENCLOSING method resolves as a
    // source on the enclosing-frame retry. // per §28.3, v0.330
    void checkRefOutLocationOutlivesCall(const ast::CallExpr& call,
                                         bool fromLambdaBody = false);
    // Whether `sym`, the one `ref` or `out` location of `call`, is a plain parameter
    // of a lambda below `src` that is otherwise only read in place: `sym.M` that
    // yields no borrow. Its scope ends before that of `src`, so it may take a borrow
    // of `src` (§39.1). Any other use could carry the borrow on, and the parameter's
    // source set does not record it. #5145
    bool lambdaReadsParameterInPlace(const ast::CallExpr& call,
                                     const sema::Symbol* sym,
                                     const sema::Symbol* src);

    // fix #5145 (§28.3, v0.330): the `ref` / plain-`out` LOCATION side of
    // checkRefOutLocationOutlivesCall — one argument's recipient. Returns a
    // `None` kind when the argument is not such a location, and otherwise
    // answers through `sym` how the location's lifetime compares to a borrow
    // source in this frame. `Kind` is the mirror of `checkBorrowStoreEscape`'s
    // `Dest` enum: a plain local defers to the declaring-block depth
    // comparison, while a field or a parameter of this method provably
    // outlives every local declared in it.
    struct RefOutLocation {
        enum class Kind { None, Local, Escapes };
        Kind kind = Kind::None;
        sema::Symbol* sym = nullptr;
        const ast::CallArgument* argument = nullptr;
    };
    RefOutLocation refOutLocationFor(const ast::CallArgument& arg);
    // #9776 (§39.1, *A `ref` or plain `out` location outlives the call*): after
    // the call, such a location holds what the receiver, the plain arguments and
    // the other `ref` arguments lend. The local that `arg` names, when it can
    // hold a borrow, with the expressions that lend to it; else null.
    sema::LocalSymbol* borrowingRefOutLocal(
        const ast::CallExpr& call, const ast::CallArgument& arg,
        std::vector<const ast::Expr*>& lent);
    // For the values that carry borrows, in the pre-scan.
    void collectRefOutLocationSources(const ast::CallExpr& call);
    // For the locals of a class type, in the dataflow.
    void lendToRefOutLocations(const ast::CallExpr& call);
    // §39.1: "on an exception exit an `out` recipient keeps its prior value", and
    // so does a local whose assignment the exception precedes. The sources that a
    // local gave up, with the offset of the expression that replaced them, go back
    // to it on the way into a handler of a `try` whose body has that expression.
    void noteOverwrittenSources(sema::Symbol& local, const LocalOwnership& held,
                                const ast::Expr& by);
    void addOverwrittenSources(BlockState& state, const ast::TryStmt& stmt) const;
    std::unordered_map<sema::Symbol*,
                       std::vector<std::pair<sema::Symbol*, std::uint32_t>>>
        overwrittenSources_;

    // §28.11 "Storing a borrow" (hole closed #1884) — the indexer-set sibling of
    // checkCollectionBorrowStoreEscape. §28.11 lists "Add, Insert, indexer-set"
    // as the store operations of a borrowing collection, so `coll[i] := value`
    // is a borrow store exactly like `.Add(value)`: a borrow of a scope-bound
    // owned local stored through it into a collection that provably outlives
    // that scope (a field, reachable from one, escaping the method, or an outer
    // local) is rejected. The IndexExpr assignment target was classified by
    // neither checkBorrowStoreEscape (member/field/out-param/outer-local
    // targets) nor checkCollectionBorrowStoreEscape (storing-method calls).
    // Owning-collection / inline-array indexer sets TAKE owned (a §28.8 transfer)
    // and are excluded. Called from handleAssignment; returns true when it
    // reported a diagnostic.
    //
    // It is also the indexer half of §15.4's fresh-store error (v0.346), for BOTH of
    // that section's store positions — "the indexer-set, key and value positions
    // alike" (#3395): the value always, and the index when the head is a
    // dictionary, whose `:=` upsert retains an absent key.
    //
    // fix #3799 (§28.11, v0.286): `fromLambdaBody` mirrors the same retry as
    // `checkCollectionBorrowStoreEscape` above — see that function's comment
    // for the rationale. Default false preserves every existing call site
    // (handleAssignment / the method-level dataflow). // per §28.11, §15.4
    bool checkIndexerSetBorrowStoreEscape(const ast::AssignmentStmt& as,
                                          bool fromLambdaBody = false);

    // §15.4 fresh-store error (v0.346; the v0.243 warning, the taken #1813 follow-on) — THE one
    // authority for it, and the reason it is a function rather than two inline
    // arms: §15.4 states the rule once for "`Add`/`Insert` and the indexer-set,
    // key and value positions alike", so the two store sinks the compiler has
    // (`checkCollectionBorrowStoreEscape`'s storing-method CALLS and
    // `checkIndexerSetBorrowStoreEscape`'s `coll[i] := value`) must answer it
    // with ONE predicate and ONE message. #3364's whole cost was a second
    // predicate derived for one arm of a classification that already had an
    // authority.
    //
    // §15.4 (v0.346, proposal 0207 promoted the v0.243 lint to an error): "a
    // fresh unbound owned temporary of class type (§28.3.11) — a `new`
    // expression, a collection literal, an `owned`-returning call result, a
    // `move` result, or a **`Task`-family call result** … — in a single-element
    // store position of a borrowing-family collection is a compile error at the
    // store site." §28.11's store-site check clause 4 and K8.4's last sentence
    // state the same rejection; a plain parameter of a USER-declared member
    // keeps the unbound-temporary admission (neither sink below reaches one).
    //
    // FRESHNESS IS `producerState`, NOT A NEW SHAPE LIST. producerState is the
    // §28.3 producers-table authority already used for exactly this question at
    // checkDisposeReceiverOwnership ("a fresh owned producer … or a `move`
    // result — producerState already classifies a class-typed `move` operand as
    // Owned (§28.8.1), so this single check covers both the spec's 'unbound
    // owned temporary' and 'a `move` result' admissions"), and it carries the
    // `new`/owned-call/marked-transfer/arm-meet/Task-family arms too. The one
    // §15.4 form it has no arm for is the collection literal, which is added
    // here as an explicit shape (a literal has no producerState arm because it
    // is not a general expression, §15.4).
    //
    // `isDictionaryKeyPosition` selects the Dictionary-KEY message variant,
    // which omits the owning-family remedy: `OwningDictionary`'s key position is
    // borrowing exactly like `Dictionary`'s, so naming it there would send the
    // reader to a remedy that does not work (the asymmetry
    // checkBorrowingFamilyLiteralElements already prints for a rejected literal
    // key). // per §15.4, §28.11, §28.3
    // §15.4 (v0.355) / §28.11 clause 4: the storing-method-CALL half of the
    // fresh-store rule, for one call. Reached from the statement walk
    // (`checkCollectionBorrowStoreEscape`) AND from `checkRead`'s CallExpr arm,
    // because §15.4's positions are the members the call resolves to,
    // wherever the call sits — `var b := s.TryAdd(new Item())` and
    // `var v := d.GetOrAdd(new K(), f)` are value-returning stores whose call
    // is a local-decl initializer, which only the read walk visits. Each call
    // node reports at most once (`sec154FreshStoreCallsSeen_`); a call seen
    // while diagnostics are suppressed is not marked, so the reporting walk
    // still reports it. // per §15.4, §28.11
    void checkSec154FreshStoreCall(const ast::CallExpr& call);
    std::unordered_set<const ast::CallExpr*> sec154FreshStoreCallsSeen_;

    void rejectSec154FreshStore(const ast::Expr& arg, std::string_view storeSpelling,
                                std::string_view recvName, std::string_view collHead,
                                bool isDictionaryKeyPosition);

    // §28.3 / §28.5 / §28.8 (issue #402): true when `target` resolves to an
    // `owned` field — an owned storage location. Reuses the owned-field
    // recognizer `exprIsOwnedFieldRead` (a real FieldSymbol carrying the
    // `owned` modifier; a property setter is not a FieldSymbol, so a property
    // target is correctly excluded). Used by handleAssignment to (a) require
    // an OWNED value on the RHS of an owned-field assignment and (b) record the
    // ownership transfer INTO the field (move-out of an owned local, discharge
    // of a consumed owned parameter). // per §28.3, §28.5, §28.8
    bool targetIsOwnedField(const ast::Expr& target) const;

    // fix #8160 (stdlib §6.10, v0.355; #5657): is the argument at `pos` an
    // `owned` CHOICE PAYLOAD slot — the position §6.10 names ("a choice
    // payload")? The slot's DECLARED marker is what the rule reads; the §28.1
    // per-instantiation erasure (which vacates the marker's obligation at a
    // value-like / runtime-managed instantiation) answers a different question
    // and must not switch the §6.10 rule off. One reader for both call paths
    // (recordMovesInArgs and handleDischarge).
    // // per stdlib §6.10, spec §28.1, v0.355
    bool argIsOwnedChoicePayload(const std::vector<ast::CallArgument>& args,
                                 std::size_t pos,
                                 const ast::Expr* callee) const;

    // fix #8160 (stdlib §6.10, v0.355; #5657): true when `target` is an
    // `out owned` PARAMETER — the owned-OUT direction (§22.4 / §28.8), where
    // the callee produces the value and the caller becomes responsible for
    // discharging it. §6.10 names "a parameter (`out` and lambda parameters
    // included)" among the positions it rejects a TaskScope in. Used by
    // handleAssignment to report a TaskScope stored into such a slot.
    // // per stdlib §6.10, spec §22.4, §28.8, v0.355
    bool targetIsOutOwnedParameter(const ast::Expr& target) const;

    // §28.11 (issue #780): true when `target` is an owning inline-array slot
    // `a[i]` — an index into a `[N owned]T?` / `[N owned]T` value. Such a slot
    // is an owned storage location with the SAME discipline as an `owned` field:
    // its indexer-set "takes owned" (§28.11 element slot policy), so a borrow
    // RHS is the double-free hazard and a bare owned-local read is a move INTO
    // the slot. Used by handleAssignment to route the slot write through
    // handleOwnedFieldAssignment (with the owning-array-slot diagnostic
    // wording). // per §28.11, §28.3
    bool targetIsOwningInlineArraySlot(const ast::Expr& target) const;

    // #1020 / §28.6 (v0.153): true when `target` resolves to a NON-`owned` field
    // (a FieldSymbol without the `owned` modifier) — a BORROW field that does not
    // own its referent. Used by handleAssignment to reject a freshly-produced
    // owned value (producerState == Owned) stored into it: the field is not an
    // owner, so the fresh value would leak. A bare borrow read of a parameter or
    // local (producerState == Borrowed) is the legitimate back-reference store and
    // is not flagged. The `owned`-field case is handled by targetIsOwnedField.
    bool targetIsNonOwnedField(const ast::Expr& target) const;

    // Does `as` store a value that can carry a borrow through an instance property
    // whose setter is not `set(owned)`? Such a store is judged as one into a
    // non-`owned` field, whatever form the property has (§39.1, *Property stores
    // of a borrow-carrying value*).
    bool targetIsLendingProperty(const ast::AssignmentStmt& as) const;

    // Refuse `as` when it stores a freshly-produced owned value into a non-`owned`
    // field or through a property that lends: nothing would own the value (§37.3).
    void refuseFreshStoreThatLends(const ast::AssignmentStmt& as);

    // Both refusals of a temporary, that one and a record's (§9.7), for a store
    // that the dataflow does not reach or that is conditional: in a lambda body,
    // and `??=`.
    void refuseStoreFromTemporary(const ast::AssignmentStmt& as,
                                  bool borrowAlreadyFlagged);

    // fix-forward #3575 (§28.5 / §35.4 / §15.3, v0.334): true when `target`
    // resolves to a field whose DECLARED type is a MOVE-ONLY VALUE TYPE — an
    // owning-classified choice, or an owning inline array
    // (common::isMoveOnlyValueType). Such a field is an OWNED-BEARING field
    // even without the `owned` modifier: §28.5 names them in so many words
    // ("A class with only owned-bearing fields (`owned` class/interface fields,
    // owning-inline-array fields and/or owning-choice fields — the fields of
    // move-only value type, §15.3) … needs no destructor"), and §35.4 states
    // the rule directly ("a move-only value carrying no borrows may be a class
    // field (the class's destructor disposes it)"). §28.5 admits `owned` ONLY
    // on class- and interface-typed fields, so the modifier is not merely
    // redundant here — it is not available. Exempting these from
    // targetIsNonOwnedField's freshly-produced-owned rejection is what keeps
    // `h._o := Bundle.Ready(r);` admitted; codegen's
    // disposeDisplacedOwningChoiceLocal (LlvmBackend_Disposal.cpp) already
    // disposes the displaced value there.
    bool targetIsMoveOnlyValueField(const ast::Expr& target) const;

    // §28.3 / §28.5 / §28.8 (issue #402): handle an assignment whose LHS is an
    // `owned` field. An owned field may only receive an OWNED value (§28.3
    // producers: `new`, `move`, an owned-returning call, a consumed `owned`
    // parameter). A BORROW RHS — a bare borrow parameter, a borrowed local, a
    // bare (un-`move`d) owned-field read, or `this` — would give the field's
    // owner disposal responsibility for an object whose real owner also
    // disposes it: a double-free. This reports that hazard (the field-write
    // analogue of #395 / #398). When the RHS is a legal owned value, it instead
    // records the transfer IN: a bare owned-LOCAL read moves out of the local
    // (move-on-read into an owned slot, §28.3); a bare owned-PARAMETER read
    // discharges the parameter (the §28.8 `_resource := resource;` pattern).
    // `move` / `new` / call RHS side-effects are already recorded by the
    // preceding recordMovesIn, so this records only the bare-identifier case.
    // `borrowAlreadyFlagged` is the #386 result, so a borrow source already
    // diagnosed there is not re-reported. `intoOwningArraySlot` (issue #780)
    // selects the owning inline-array-slot diagnostic wording (§28.11) instead
    // of the owned-field wording; the ownership semantics are identical, so the
    // borrow-reject and the move-/discharge-recording paths are shared.
    // // per §28.3, §28.5, §28.8, §28.11
    void handleOwnedFieldAssignment(const ast::AssignmentStmt& as,
                                    bool borrowAlreadyFlagged,
                                    bool intoOwningArraySlot = false);

    // Like the owned-source half of borrowSourceForExpr but restricted to an
    // owned binding whose life ends inside this frame. `kinds` selects WHICH
    // (see OwnedSourceKinds above): the default `LocalOnly` is an owned
    // scope-bound *local* (a `using var` or `var x := <owned producer>`) and
    // nothing else, which is what leaves the §28.8 owned-parameter-into-owned-
    // field transfer alone; `LocalOrOwnedParam` (fix #3746) adds an `owned`
    // parameter, which §28.3 *Captured owned bindings* names in the same breath
    // as the local and *Auto-drop (affine)* disposes "at the end of the method".
    // Returns that binding's symbol, or null. Used by checkBorrowStoreEscape /
    // checkCollectionBorrowStoreEscape / checkIndexerSetBorrowStoreEscape to
    // flag exactly the use-after-dispose hazard — a borrow of a value that dies
    // before the destination does. // per §28.3, §28.8, §28.9
    sema::Symbol* ownedLocalBorrowSource(
        const ast::Expr& rhs,
        OwnedSourceKinds kinds = OwnedSourceKinds::LocalOnly);
    // fix #7975 (§28.3, §28.5, v0.350): the borrow source of a sync-
    // enumerator-headed field read that is being stored into a field — see
    // the definition.
    sema::Symbol* ownedEnumeratorFieldReadStoreSource(const ast::Expr& rhs,
                                                      OwnedSourceKinds kinds);

    // fix #3706 (§28.3 clause 1 / §28.9 / §28.11 / §29.2 "Iterator yield
    // ownership", v0.294): a TYPE/SHAPE-based recognizer, independent of
    // `states_`, for "is `e` a bare read of a `var` / `using var` / §21.1
    // `const` local bound directly to a fresh, non-dict `[...]` collection
    // literal of the builtin `Array<T>` head?" K1.5 classifies a reference-
    // typed collection literal as an OWNED atom, so per §28.3 clause 1 an
    // unmarked read of such a local stored into ANY field is the same
    // borrow-escape this file rejects for every other owned scope-bound
    // local — but `isBorrowableType` (this file) classifies EVERY
    // `Array<T>`-typed identifier non-borrowable (a declaration-less Named
    // TypeRef, not the recognized builtin-exception carve-out), so
    // `ownedLocalBorrowSource` / `borrowSourceForExpr` above structurally
    // cannot see one as a live borrow source regardless of the local's
    // `states_` state — true of a plain `var`, a `using var`, AND a `const`
    // alike (measured: all three compile clean with no diagnostic before
    // this fix). This recognizer is the narrow, independent leg
    // `checkBorrowStoreEscape` needs so the store is rejected anyway. See
    // the .cpp for the full derivation and why it is sound in both
    // `EscapeScope::Method` and `EscapeScope::LambdaBody` (it consults no
    // `states_` / `localDepth_` entry, mirroring the §9.7 record/span/choice
    // leg). Returns the local's symbol, or null.
    //
    // fix #7209 (§28.11 *Borrowing collections* → *Storing a borrow*,
    // clause 2; v0.343): the SAME recognizer now also serves the §28.11
    // COLLECTION-store sink (`checkCollectionBorrowStoreEscape`), where the
    // same shape escaped the same way — the element store of a
    // collection-literal local into a longer-lived collection was accepted,
    // and the `using var` spelling then read freed memory (ASan
    // heap-use-after-free) while the plain-`var` spelling leaked. The
    // recognizer is deliberately SHARED so the two sinks cannot drift: the
    // field store and the collection store decide the same question ("is
    // this a bare read of a local whose backing is reclaimed at its own
    // scope end?") and must answer it identically. Its name keeps the
    // #3706 origin for the history; the .cpp carries the current contract.
    // per §28.3, §28.9, §28.11
    sema::LocalSymbol* borrowingArrayLiteralLocalFieldStoreSource(
        const ast::Expr& e) const;

    // fix #9182 (§28.11 *Borrowing collections* → *Storing a borrow*,
    // clause 2; §28.3 *Producers* K1.5; §28.9 *Trivial-dispose classes*,
    // v0.359): a TYPE/SHAPE-based recognizer, in the #3706 / #7209 lineage,
    // for "is `e` a bare read of a scope-bound local bound (directly, or
    // through an alias chain) to a FRESH `new` production of a
    // declaration-less builtin CLASS?" — `var inner := new
    // Dictionary<string, int>();`.
    //
    // The gap it closes: `isBorrowableType` (this file) classifies EVERY
    // declaration-less builtin CLASS as a VALUE type — it reads
    // `declaration->kind` and a builtin has no user `TypeDecl` (#7825 records
    // the same mis-classification and adds `isBorrowableOwnedSinkType` for
    // it) — so `borrowSourceForExpr` above structurally cannot name such a
    // local as a live borrow source. §28.3's *Producers* table (K1.5) makes
    // the local an OWNED atom and §28.9 gives a trivial-dispose instance a
    // compiler-inserted free at its holder's release point ("scope end for
    // locals and `using var`"), so the local's value dies at its own scope
    // end: storing it where a longer-lived collection outlives that scope is
    // §28.11 clause 2's rejected store. MEASURED (#9182, r30-c1 @
    // d3f56e723): the store compiled clean with no diagnostic and the slot
    // then read freed memory (ASan heap-use-after-free). The user-class twin
    // was already rejected.
    //
    // Wired into the §28.11 COLLECTION store sinks only
    // (`checkCollectionBorrowStoreEscape`, `checkIndexerSetBorrowStoreEscape`)
    // — the rule this issue cites — and consulted LAST, after the general
    // `ownedLocalBorrowSource` machinery and after #7209's
    // collection-literal arm, so every shape that machinery already decides
    // keeps its verdict (the §28.3 borrowed-FIELD store is deliberately NOT
    // reached: #8813's lambda-body owned-field store is a §28.8 move, and
    // that rule's own skip list governs it).
    //
    // Shape-based like #3706's recognizer above (it reads the local's
    // DECLARATION, not `states_`), with the ONE flow fact that a `move`d
    // source is a §28.8 TRANSFER and not a borrow store. The heads are the
    // compiler's own declaration-less borrow-bearing builtin class set
    // (`common::isBorrowBearingBuiltinClassHead`). Returns the local whose
    // declaration binds the fresh production — the scope-bound source the
    // diagnostic names — or null.
    // per §28.3, §28.9, §28.11
    sema::LocalSymbol* freshBuiltinClassLocalStoreSource(
        const ast::Expr& e) const;

    // Compute the owned scope-bound source local that the initializer/RHS
    // expression `rhs` borrows from, or null if it borrows nothing owned.
    // Used to populate LocalOwnership.source so an aliasing local can be
    // recognized as an escape when it is later returned. Recognizes exactly
    // the three borrow-binding shapes the indirect check above relies on:
    //   - a re-borrow rooted at an Owned local (`r` or `r.f` / `r[i]`),
    //   - a borrow-bearing-record construction whose arg aliases an Owned
    //     local (`new Holder(r)`),
    //   - a closure capturing an Owned local (`() => r.V`).
    // Returns the FIRST owned source found. A value-typed result (e.g. an
    // `int` re-borrow `var n := r.V;`) is never reported because the source
    // is only taken when the alias carries a reference/record/closure borrow
    // — the per-shape gating below ensures a value-typed local is never
    // flagged. Conservative: returns null when it cannot prove an owned
    // source, so it never manufactures a false escape.
    // The shortest-lived local that a value held in `holder` borrows at `at`.
    sema::Symbol* carriedSource(const sema::Symbol& holder, std::uint32_t at);
    sema::Symbol* borrowSourceForExpr(const ast::Expr& rhs);
    // What a match binding borrows from: its scrutinee, or the scrutinee's own
    // source (§19.3). Null for a symbol that is no such binding.
    sema::Symbol* matchBindingSource(const sema::Symbol* sym);
    // K7.2 carries the union of the sources over a join, and `borrowSourceForExpr`
    // reports one: the one whose scope ends first bounds the value.
    sema::Symbol* shorterLivedSource(sema::Symbol* a, sema::Symbol* b);
    // The value built in place that a chain of reads `e` starts from: `Wrap(c)` for
    // `Wrap(c).V`. Null for a chain that starts from a name.
    const ast::Expr* builtValueReadFrom(const ast::Expr& e) const;
    // Does `call` invoke a function value, not a method?
    bool isFunctionValueCall(const ast::CallExpr& call) const;
    // Visit the plain arguments of a static call or a declared operator whose result
    // borrows what each of them contributes: no `ref`, `out`, `scoped` or `owned`
    // one. False for any other expression, and for a declared return of a bare type
    // parameter, which counts fewer arguments (announcement table, row 5).
    bool forEachLentArgument(
        const ast::Expr& value,
        const std::function<void(const ast::Expr&)>& fn) const;
    // Every source the value of `rhs` can borrow from (K7.2): the answer of
    // `borrowSourceForExpr`, and the other ones.
    struct BorrowSources {
        sema::Symbol* nearest = nullptr;
        std::vector<sema::Symbol*> all;
    };
    BorrowSources borrowSourcesForExpr(const ast::Expr& rhs);
    // Give `st` the borrow sources of the value stored in `self`.
    static void setBorrowSources(LocalOwnership& st, const BorrowSources& from,
                                 const sema::Symbol* self);
    // The source of the borrow that `st` holds, noted with its other ones.
    sema::Symbol* heldSource(const LocalOwnership& st);
    std::vector<sema::Symbol*> sourcesSeen_;
    // Whether `sym` is a `using var` that pins a borrow. It owns nothing, so a
    // copy of its value borrows from what the pin borrows from (§37.4).
    bool isBorrowPin(const sema::Symbol* sym) const;

    // §28.3 (v0.180) consume-site freeze pre-pass. Walk the method body once,
    // recording every READ-use of a local into borrowUseOffsets_ and the extent
    // of every loop body into loopBodySpans_, so the freeze query can answer
    // "is this borrow-holder still live at the consume site?" without a second
    // dataflow. Called once at the start of run(). // per §28.3
    void collectBorrowUses(const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void collectBorrowUsesStmt(const ast::Stmt& s);
    // The body of one arm of an `if` or a `case` whose arms end at `armsEnd`.
    void collectBorrowUsesOfArm(
        const std::vector<std::unique_ptr<ast::Stmt>>& body,
        std::uint32_t armsEnd);
    // Records that every path through the body of the loop being scanned leaves it.
    void noteBodyLeavesLoop(const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void recordBorrowUseCaseParts(const ast::Expr* scrutinee,
                                  const std::vector<ast::CaseArm>& arms,
                                  std::uint32_t attributeOffset);
    // §28.3 (v0.186, #1726): if `ld` declares a local whose initializer produces
    // a borrow-bearing record / builtin span view (isBorrowBearingRecordOrSpan),
    // record the source binding(s) it carries into recordBorrowLocalSource_ (the
    // identifier root of the initializer chain, or the borrow-carrying arg roots
    // of a `new Rec(...)` construction). Called from the freeze pre-pass at each
    // LocalDecl / LocalConstDecl. // per §28.3
    // fix #3689 (§21.1, v0.286): widened from `const ast::LocalDecl&` to
    // `const ast::Node&` — §21.1 explicitly admits a `const` binding a
    // borrow-bearing record/span value (a record constructor call, `AsSpan()`,
    // …), and the body only ever reads `ld`'s initializer expression and passes
    // `ld` on to `findLocalSymbol` (already `const ast::Node&`), so this is a
    // pure widening. See the header comment at the LocalConstDecl call sites in
    // collectBorrowUsesStmt for the measured false-ACCEPT this closes.
    void collectRecordBorrowSource(const ast::Node& ld);
    // §28.3 *Bare-type-parameter returns* (v0.194, #1801): a DISJOINT sibling of
    // collectRecordBorrowSource. When `ld`'s initializer is a call whose callee's
    // declared (pre-substitution) return type is a bare type parameter (of the
    // method or its enclosing type) and the call's potential source set is
    // NON-empty (receiver + T-reaching plain borrowable args), record each source
    // root into recordBorrowLocalSource_ with window [initOffset, MAX). The
    // result is a borrow carrying the UNION of its sources' liveness, so the
    // existing checkConsumeFreeze scan freezes consumption (move / owned-arg
    // transfer / drop-on-overwrite) of any contributing source while the result
    // has a reachable later use. Keyed on the bare-T-call recognizer, never on
    // the record predicate, so span/record freeze is untouched. // per §28.3
    // fix #3689 (§21.1 / §28.3 v0.194, v0.286): widened from
    // `const ast::LocalDecl&` to `const ast::Node&`, the same rationale as
    // collectRecordBorrowSource above — a `const m := Pick(a, b);` binding a
    // bare-type-parameter call result is §21.1-admissible and carries the same
    // union borrow a `var` does.
    void collectBareTypeParamCallBorrowSource(const ast::Node& ld);
    // fix #5847 (§9.7, v0.334): the §9.7 "one source set per named location"
    // model, applied to a BORROWING-COLLECTION holder — the sibling of
    // collectRecordBorrowSource for the case where the borrow-bearing value is
    // stored INTO the location rather than bound to it as the location's own
    // value. A statement `spans.Add(buf.AsSpan());` (§28.11's storing-call
    // sink) or `spans[0] := buf.AsSpan();` (§28.11's indexer-set sink) adds
    // the sources the stored expression carries to `spans`'s one source set,
    // never removing one (§9.7's member-store clause, which the collection
    // store is the element-wise analogue of). Called from the same freeze
    // pre-pass, so the set is populated before any return-site check reads it.
    // Records only into a LOCAL borrowing-family collection; an escaping
    // receiver (field / parameter) is rejected at the store site outright by
    // checkCollectionBorrowStoreEscape, so it needs no provenance entry.
    void collectCollectionBorrowStoreSource(const ast::Node& stmt);
    // §28.3 (#1741): re-collect the carried source of a borrow-bearing-record /
    // span local `s` when it is REASSIGNED (`s := <producer>;`) at source offset
    // `reassignOffset`. The old source windows are closed at that offset and the
    // new producer's source windows opened from it, so a later use of `s` keeps
    // the NEW source live, not the stale one. A rebind that reads `s` itself adds
    // the new windows and closes none. // per §9.5, v0.387
    void recollectRecordBorrowSourceOnReassign(const sema::Symbol* lsym,
                                               const ast::Expr& producer,
                                               std::uint32_t reassignOffset);
    // Record `as` in `borrowRebinds_`, or in the innermost loop being scanned.
    // `c := d;` on a plain parameter, which then lends what the value lends. The
    // stores of each parameter, with the offsets between which each one counts.
    void noteParameterStore(const ast::IdentifierExpr& target,
                            const ast::Expr& value, bool onEveryPath = true);
    std::unordered_map<const sema::Symbol*, std::vector<RecordBorrowSource>>
        parameterStoreSources_;
    void noteBorrowRebind(const ast::AssignmentStmt& as);
    void noteBorrowRebind(const ast::IdentifierExpr& target,
                          const ast::Expr& value);
    // An enumerator, an enumerable or a lazy query (§39.4).
    bool isFrameValue(const ast::Expr& value) const;
    // Calls `fn` on each part whose borrows such a value, made by a call or moved
    // from a local, carries.
    bool forEachFramePart(const ast::Expr& value,
                          const std::function<void(const ast::Expr&)>& fn) const;
    // A function value read out of a field, a property, an element or a method's
    // result: runtime-managed, and no borrow of what it was read from.
    bool isStoredFunctionRead(const ast::Expr& value) const;
    // §28.3: collect the identifier-root source symbols the borrow-bearing
    // producer `e` carries (the initializer chain root, or every arg root of a
    // `new Rec(...)`) into `srcs`, excluding the local `self` itself (a
    // self-derivation `s := s.Slice(r)` yields no new root — the local keeps the
    // source it already held). // per §28.3
    void collectRecordBorrowRoots(const ast::Expr& e, const sema::Symbol* self,
                                  std::vector<const sema::Symbol*>& srcs);
    // fix #9764 (§28.3.9, §3.6, v0.360): true iff the argument's static type is
    // PROVEN to be a value holding no borrow, so it carries no source.
    bool argHoldsNoBorrow(const ast::Expr& arg) const;
    // §35.5 / §9.7 (v0.220, #2180): a case-arm payload BINDING of a borrow-
    // bearing carrier (a borrow-bearing record / span / choice payload) is "a
    // borrow whose source is the scrutinee's source" (§35.5 / §19.3). Such a
    // binding is a pattern `BindingPattern`, NOT a `LocalDecl`, so
    // collectRecordBorrowSource never records its provenance and the escape leg
    // could not resolve its carried source. This pre-pass walks every case
    // statement / expression (including control-flow-nested and arm-nested
    // ones) and records `armBinding -> scrutineeRoot` into recordBorrowLocalSource_,
    // so carriedEscapeBoundSourceLiveAt resolves the binding's source through the
    // scrutinee's OWN carried provenance (the choice local's roots, collected by
    // collectRecordBorrowSource). Runs after collectBorrowUses so the scrutinee
    // provenance is already in place. // per §35.5, §9.7 (v0.220)
    void collectCaseArmBorrowSources(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void collectCaseArmBorrowSourcesStmt(const ast::Stmt& s);
    void collectCaseArmBorrowSourcesExpr(const ast::Expr& e);
    void registerCaseArmBorrowSources(const std::vector<ast::CaseArm>& arms,
                                      const ast::Expr* scrutinee);

    // fix #4635 (§28.3 K8.3/K8.4 + §35.5 *The owning match*, v0.307): true
    // when `scrutinee` is one of §35.5's two ANNOUNCING scrutinee forms over
    // an OWNING-classified choice — "an unbound owned temporary of
    // owning-choice classification" (a call: §35.3's case construction and an
    // owning-choice-returning call both mint) or "a named owned binding under
    // an explicit scrutinee transfer marker" (`case move o of …`). The sema-
    // side twin of codegen's `unboundOwningChoiceTemp` /
    // `markedOwningChoiceScrutineeSlot` pair, which gate the SAME two forms
    // for the construct-completion reclaim. // per §35.5, v0.307
    bool owningMatchScrutineeForm(const ast::Expr* scrutinee);

    // fix #4635 (§28.3 K8.4, v0.307): reject an EXPRESSION-position owning
    // match whose arm result is a borrow of a payload the arm's own pattern
    // bound. §35.5 makes such a binding "an owned local of the arm body's
    // scope", and §28.3's arm-meet row makes an UNMARKED named owned binding
    // written as an arm a BORROW arm — so the construct's value is a borrow
    // of a value whose owner (the arm scope, or the consumed scrutinee's
    // construct-completion reclaim, K8.3) is gone when the construct
    // completes. K8.4: "a borrow or frame that would escape it is rejected,
    // never lifetime-extended". Syntactic and flow-insensitive, so it runs in
    // the once-only pre-pass beside registerCaseArmBorrowSources rather than
    // in the fixpoint. // per §28.3 K8.4, §35.5, v0.307
    void checkOwningMatchArmEscape(const ast::CaseExpr& ce);

    // fix #4663 (§28.3 K8.3/K8.4 + §35.5, v0.307): the STATEMENT-position twin
    // of #4635's `checkOwningMatchArmEscape` — #4635 closed the construct's
    // own VALUE (an expression-position arm's result); this closes a STORE
    // written out of a BLOCK-form arm's body (`do outer := w; end`), which is
    // the identical K8.4 escape by a different spelling: `outer` (or any
    // pre-existing local/field/slot, or a `return`) outlives the construct,
    // so writing a borrow of the payload into it hands out exactly the
    // dangling reference K8.4 forbids. Syntactic and flow-insensitive, one
    // hop (the store's own value, `identifierRoot`-peeled) — matching #4635's
    // shape rather than a second, drifting escape analysis. A store whose
    // TARGET is itself a local declared WITHIN this same arm does not escape
    // (it dies with the arm's own block, inside the construct's boundary) —
    // `var tmp := w; ... ` reading `tmp` inside the arm stays admitted.
    void checkOwningMatchArmStmtEscape(const ast::CaseStmt& cs);

    // fix #4663 (§28.3 K8.4, §35.5, v0.307): a CLOSURE literal reachable from
    // `e` (an arm's own result value, or a statement-position store's value)
    // that CAPTURES one of `transferred`'s bindings is the SAME K8.4 escape
    // by a THIRD route, on top of #4635/#4663's own direct `identifierRoot`
    // shape: `lambda(): int => w.Ping()` assigned out of the arm, or
    // returned as the arm's own value, hands the captured borrow to
    // whatever the closure escapes into. #4664's own investigation
    // established that `collectCaseArmBorrowSourcesExpr`'s walker never
    // descends into a `LambdaExpr` body at all (deliberately, for an
    // unrelated reason — a `case` NESTED INSIDE a closure has its own,
    // closure-scoped obligations, not this method's) — so neither
    // `checkOwningMatchArmEscape` nor `checkOwningMatchArmStmtEscape` had
    // ever looked inside a lambda literal that is ITSELF the escaping
    // value. Reuses `collectLambdaIdentifiers` — the SAME free-variable
    // walk `checkClosureEscapesOnReturn`'s own capture-rejection arms
    // already consult for the catch-borrow / ref-out-param / borrow-bearing-
    // record cases — rather than a second, hand-rolled lambda-body walk.
    // Returns the first captured transferring-binding identifier found, or
    // null. // per §28.3 K8.4, §35.5, v0.307
    // fix #4715 extends this with `aliases` — the same same-arm alias map
    // `owningMatchEscapeRoot` traces, so an ALIASED capture (`const c := w;
    // f := lambda(): int => c.Ping();`) is caught exactly as the direct one
    // is, rather than the two routes disagreeing about what roots at a
    // transferred binding.
    // fix #4720 (§28.3 K8.3/K8.4, §35.5, v0.307): the per-arm MAY-TAINT
    // set. Keys are the DECL NODES of arm-declared locals (the identity
    // `sema::LocalSymbol::decl` carries, the same one `aliases` and
    // `localDeclsInArm` are keyed by); the value is the transferred-binding
    // identifier that tainted the local, kept so the diagnostic can name the
    // BINDING (`w`) and its `move w` remedy rather than the intermediate.
    // An UNORDERED map is deliberate and safe here: the set is only ever
    // looked up by key and merged wholesale, never iterated on a decision
    // path (#2116), so its iteration order cannot reach a diagnostic.
    using OwningMatchArmTaint =
        std::unordered_map<const ast::Node*, const ast::IdentifierExpr*>;

    // fix #4720: the state the ordered arm walk threads. The three pointers
    // are per-arm constants computed once by `checkOwningMatchArmStmtEscape`;
    // `tainted` is the only field that flows, and `silent` is set during a
    // loop body's fixpoint passes so they cannot double-report.
    struct OwningMatchArmEscapeCtx {
        const std::vector<const sema::Symbol*>* transferred = nullptr;
        std::unordered_map<const ast::Node*, const ast::Expr*>* aliases =
            nullptr;
        const std::set<const ast::Node*>* localDeclsInArm = nullptr;
        // fix #9723: the owning-match `case` statement itself, whose source
        // range tells a collection receiver declared outside the construct
        // (it outlives the arm) from one declared inside it (it does not).
        const ast::Node* construct = nullptr;
        OwningMatchArmTaint tainted;
        bool silent = false;
        // fix #9749 (§28.3.8 sink rule, §28.11, §35.5, v0.360): the per-arm
        // MAY-ALIAS-OUTER set, the receiver-side twin of `tainted`. Keys are
        // the decl nodes of arm-declared locals that may hold, HERE, a
        // collection (or an object reaching one) that outlives the arm; the
        // value names that outer location for the diagnostic, or is null when
        // the source could not be resolved (fail closed: may outlive). It is
        // updated at every declaration and every assignment to an arm-local,
        // so a REASSIGNED alias (`var h := loc; h := fs;`) is followed where
        // #4715's single-assignment `aliases` map cannot be, and it is merged
        // and fixpointed exactly as `tainted` is. `aliasTracked` holds every
        // decl whose declaration the walk has passed: for those, absence from
        // `outerAlias` is a proof of "arm-local", not an unknown.
        OwningMatchArmTaint outerAlias;
        std::set<const ast::Node*> aliasTracked;
        // The owning arm's own pattern-binding anchors (they die with the arm).
        const std::set<const ast::Node*>* armAnchors = nullptr;
        // fix #9749 (§28.3.8, §28.11, §35.5, v0.360): every arm-local decl
        // that is an assignment target anywhere in the arm, lambda bodies
        // included: such a decl's initializer is not its only value.
        const std::set<const ast::Node*>* assignedAnywhere = nullptr;
        // fix #9752 (§28.3.8, §28.11, §35.5, v0.360): the innermost lambda
        // whose body the walk is in. A local it captures that is assigned
        // anywhere may hold any of its values when the closure runs, so it is
        // not resolved (fail closed).
        const ast::LambdaExpr* lambda = nullptr;
    };
    // fix #9749 (§28.3.5 row 1 / row 4, §28.3.8 sink rule, §28.11, §35.5,
    // v0.360): does the value `e` (a store receiver's root, or the value
    // given to an arm-local) reach a location that outlives the owning-match
    // arm? `std::nullopt`: no, it is arm-local or fresh. A value: yes — the
    // identifier naming the outer location, or null when it could not be
    // resolved. FAIL CLOSED: an expression form, call or local the walk
    // cannot classify answers "may outlive", never "arm-local". A CALL is
    // classified by the callee's declared return (the announcement table):
    // an `owned` return (row 1) or a builtin owned materializer / factory is
    // fresh; an instance or extension callee's unmarked return is a borrow of
    // the RECEIVER (row 4), so the receiver is followed; a function-value
    // invocation's sources are not tracked here, so it may outlive.
    std::optional<const ast::IdentifierExpr*> owningMatchOuterCollectionRoot(
        const ast::Expr* e, const OwningMatchArmEscapeCtx& cx, int hops);
    // fix #9752 (§28.3.8, §28.11, §35.5, v0.360): a lambda literal written in
    // the arm runs, if at all, while the arm is live (a closure capturing the
    // payload binding cannot leave the arm, by the sink rule), so a store its
    // body performs is the arm's own store. The body is walked like a nested
    // branch (its kills stay inside it; it may run any number of times), with
    // `cx.lambda` set so a `return` in it is not read as leaving the method.
    void walkOwningMatchArmLambdaBody(const ast::LambdaExpr& lam,
                                      OwningMatchArmEscapeCtx& cx);
    // fix #9767 (§22.3, §28.3.8, §28.11, §35.5, v0.360): a `ref`, plain
    // `out` or `out var` argument in `e` (lambda bodies not entered) that
    // names a local declared in the construct is an assignment of that local
    // (§22.3), whose new value may be any borrow the call carries or static
    // storage (§28.3.8, *A `ref` or plain `out` location outlives the call*).
    // Marks each such local MAY-ALIAS-OUTER in `cx.outerAlias`.
    void noteOwningMatchArmRefOutArgs(const ast::Expr& e,
                                      OwningMatchArmEscapeCtx& cx);
    // fix #9723 (§28.11, §28.3.8 sink rule, §35.5, K8.4, v0.360): a
    // borrowing-family element store `recv.Add(v)` (and its siblings) as an
    // expression statement of an owning-match arm is a STORE shape of the
    // walk below, as an assignment is. Reports when an argument roots at, or
    // is a closure capturing, a transferred binding and the receiver
    // outlives the arm. Returns true when it reported.
    bool checkOwningMatchArmCollectionStore(const ast::CallExpr& call,
                                            const OwningMatchArmEscapeCtx& cx);

    const ast::IdentifierExpr* findOwningMatchCaptureInLambdas(
        const ast::Expr& e,
        const std::vector<const sema::Symbol*>& transferred,
        std::unordered_map<const ast::Node*, const ast::Expr*>& aliases,
        const OwningMatchArmTaint* tainted = nullptr);

    // fix #4715 (§28.3 K8.4, §35.5, v0.307): the SAME-ARM local aliases a K8.4
    // escape candidate may be routed THROUGH. #4635's and #4663's checks both
    // resolved a candidate with `identifierRoot`, which is a ONE-HOP peel: for
    // a bare identifier it returns that identifier. So `const c := w; outer :=
    // c;` rooted at `c` — never in the arm's `transferred` set, only `w` is —
    // and the store passed. Maps each such alias's DECL NODE (the identity
    // `sema::LocalSymbol::decl` carries) to the initializer the trace must
    // continue into.
    //
    // Collected from the arm's own statements, both `ast::LocalDecl` and
    // `ast::LocalConstDecl` — unlike the assignment-TARGET exemption set in
    // `checkOwningMatchArmStmtEscape`, which is LocalDecl-only for a
    // structural reason (§21.1: a `const` is not an assignable location).
    // Both spellings alias identically on the VALUE side, measured.
    //
    // An arm-local that is ASSIGNED anywhere in the arm is deliberately NOT
    // recorded: its value at the escaping store is not its initializer's, so
    // tracing it would reject `var c := w; c := alt; outer := c;` — a program
    // that stores `alt` and is sound (measured accepted, and it must stay
    // accepted). The converse shape (`var c := alt; c := w; outer := c;`) is
    // therefore still admitted; that is an assignment-sourced residual this
    // fix does not close, recorded rather than silently absorbed, because
    // closing it needs a real per-arm dataflow rather than a syntactic trace.
    // // per §28.3 K8.4, §35.5, v0.307
    void collectOwningMatchArmAliasInits(
        const ast::CaseArm& arm,
        std::unordered_map<const ast::Node*, const ast::Expr*>& out);

    // fix #4715: peel `e` to its root identifier EXACTLY as `identifierRoot`
    // does (#4715 delegated to it; since #4818 the chain arms are mirrored
    // instead, see below) while registering every §17.15 binding-atom clause met on the
    // peel path into `aliases`. The binding atom `(var c := w; c)` is the
    // EXPRESSION-position spelling of the same indirection an arm-body
    // `const`/`var` is in statement position, and `identifierRoot` peels a
    // `BindExpr` straight to its body, so without this the trace stops dead
    // at `c`. // per §17.15, §28.3 K8.4, v0.307
    //
    // fix #4818 (§28.3 K7.2/K2.2, K8.4, §35.5, v0.307): renamed from
    // `owningMatchAliasPeel` and widened from ONE root to a SET. The peel was
    // `identifierRoot`, which stops dead at a value-selecting form, so
    // `(if p then w else other)`, `(case k of 1 => w, _ => other)`,
    // `(… ) ?? other` and a derived `(if p then w.In() else other)` rooted at
    // nothing and escaped the arm unchecked — measured accepted, and a
    // heap-use-after-free under #4634's arm-end drop. K7.2 gives such a
    // value "the union of the arms' source sets (K2.2)", so this now FANS
    // OUT at a `ConditionalExpr` (both values), an expression-position
    // `CaseExpr` (every arm's result) and a `??` (both operands) — never
    // into a condition, scrutinee or guard, which are only read — and
    // appends every root identifier reached to `out`. Its chain arms mirror
    // `identifierRoot`'s one for one, so a value with no selecting form in
    // it roots exactly where it did before. // per §28.3 K7.2, K8.4, v0.307
    //
    // fix #4942 (§28.3 producer table, §17.4, §17.8, v0.307): the chain arms
    // are now a SUPERSET of `identifierRoot`'s — this also peels `x as T`
    // and `x!`, which carry `x`'s source unchanged, so `(w as Widget)!` and
    // `(w as Widget) ?? other` root at `w` instead of at nothing.
    // `identifierRoot` itself is left alone: widening it moves every one of
    // its callers at once, which is its own §18 blast radius.
    void collectOwningMatchSourceRoots(
        const ast::Expr& e,
        std::unordered_map<const ast::Node*, const ast::Expr*>& aliases,
        std::vector<const ast::IdentifierExpr*>& out);
    // fix #9751 (§28.3.8 provenance clause 1, §28.3 *The sources an argument
    // contributes*, §3.6, §35.5, v0.360): a VALUE built by a record
    // construction (`new R(b)`), a choice case construction (`CB.Has(b)`),
    // a `with` or an inline-array literal (`[b]`) holds the borrows its
    // arguments carry, so an arm-local
    // initialized by one is a borrow of the payload binding — captured
    // (`fs.Add(lambda() => x.I.v)`) or stored, it escapes as `b` itself
    // does. The trace followed copy chains only (`var x := b`, `b.f`), so
    // every such shape was accepted and its stored value read the disposed
    // payload. Appends the roots of every argument that can carry a borrow
    // (items 1-3); an `owned`/`move` argument, an owned choice payload slot
    // and an argument whose type carries no borrow contribute nothing
    // (item 5). Nothing is followed unless the constructed type is a record
    // or choice that may hold a borrow (§3.6): a class construction is a
    // fresh owned object. `choiceCaseCallee` is the case callee, or null.
    void collectOwningMatchValueCtorArgRoots(
        const ast::Expr& construction,
        const std::vector<ast::CallArgument>& args,
        const ast::Expr* choiceCaseCallee,
        std::unordered_map<const ast::Node*, const ast::Expr*>& aliases,
        std::vector<const ast::IdentifierExpr*>& out);

    // fix #4943 (§19.3, §28.3 K2.2/K8.4, §35.5, v0.307): a pattern binding
    // "is a borrow whose source is the scrutinee's source" (§19.3). So inside
    // an owning-match arm, the `q` of a nested borrowing
    // `(case w of var q: Widget => q, _ => other)` carries `w`. #4818's
    // fan-out reached `q`, but `q` is neither a transferred binding nor an
    // arm-local alias, so the trace stopped there and the payload escaped.
    // This registers every binding anchor of `cx`'s arms (the `decl` its
    // LocalSymbol carries, via `collectArmBindingAnchors`) into `aliases`
    // with the SCRUTINEE as its initializer, so the ordinary alias hop in
    // `owningMatchEscapeRoot` follows it. An expression arm holds no
    // statement, so the binding is single-assignment there, which is the
    // map's contract. The statement-position `case` is covered by the ordered
    // walk's taint instead (see `walkOwningMatchArmEscapeStmt`), because its
    // block arms can reassign the binding.
    void registerOwningMatchCasePatternAliases(
        const ast::CaseExpr& cx,
        std::unordered_map<const ast::Node*, const ast::Expr*>& aliases);

    // fix #4715: `identifierRoot`'s one-hop resolution, extended into a
    // BOUNDED trace through same-arm local aliases. Returns the identifier
    // naming a member of `transferred` that `value` ultimately roots at —
    // directly, or through any chain of arm-local aliases — or null.
    //
    // THE BOUND, which #4715 asks for explicitly, is two-layered:
    //   * `seen` — each symbol is traced through AT MOST ONCE, so a cycle is
    //     structurally impossible even on a malformed AST. A straight-line arm
    //     body cannot cycle (an initializer may only name locals declared
    //     earlier), but sema mis-resolving a shadowing `var c := c;` to the
    //     inner symbol would otherwise spin, and one set insert removes the
    //     question rather than arguing it.
    //   * `kMaxOwningMatchAliasHops` — a hard cap on top, because `seen` bounds
    //     the walk by the arm's local COUNT, which machine-generated code can
    //     make large. 32 is far past any real chain (the deepest shape
    //     measured for #4715 is 2) while keeping the walk constant-time.
    // // per §28.3 K8.4, §35.5, v0.307
    // fix #4720 extends it with `tainted` — the ORDERED per-arm taint the
    // statement-position walk carries. `aliases` answers "this local's value
    // is its initializer's at EVERY point in the arm", which is why an
    // assigned local is excluded from it; `tainted` answers the
    // program-point question "this local MAY hold the payload HERE", which is
    // the only way to see `var c := alt; c := w; outer := c;`. A hit returns
    // the identifier naming the TRANSFERRED BINDING that tainted the local
    // (not the local), so the diagnostic names `w` and its `move w` remedy
    // exactly as the direct and initializer-aliased routes already do.
    // fix #4818: the trace is a WORKLIST, fed by
    // `collectOwningMatchSourceRoots`' root SET, so every selected branch is
    // followed (and each branch's aliases in turn); the hop cap now bounds
    // total worklist pops rather than one chain's length.
    const ast::IdentifierExpr* owningMatchEscapeRoot(
        const ast::Expr& value,
        const std::vector<const sema::Symbol*>& transferred,
        std::unordered_map<const ast::Node*, const ast::Expr*>& aliases,
        const OwningMatchArmTaint* tainted = nullptr);

    // fix #4720 (§28.3 K8.3/K8.4, §35.5, v0.307): the ORDERED,
    // taint-carrying replacement for #4663's flat `forEachNestedStmt` sweep
    // over an owning-match arm's statements.
    //
    // #4715 closed the INITIALIZER-sourced indirect escape and recorded the
    // residual it deliberately left open: an arm-local that reaches the
    // payload by ASSIGNMENT is excluded from the alias map, because including
    // it would falsely reject `var c := w; c := alt; outer := c;` — a program
    // that stores `alt` and is sound. Both facts are program-POINT facts, and
    // a flat unordered sweep cannot hold one. This walk is ordered and keeps
    // a may-taint set instead.
    //
    // THE TWO ERROR DIRECTIONS ARE NOT SYMMETRIC HERE EITHER, and the shape
    // follows from that: under-rejecting leaves today's leak (the status quo),
    // while over-rejecting breaks a working program. So a KILL (`c := alt;`
    // clears `c`) applies only along a straight-line statement sequence, and
    // a nested CONDITIONAL contributes its taint by UNION while its kills stay
    // inside it — `var c := w; if p then c := alt; end; outer := c;` is then
    // still rejected, correctly, because the `!p` path really does escape. A
    // `do â¦ end` block is unconditional, so its kills do propagate. A loop
    // body is walked to a taint fixpoint SILENTLY first, so a loop-carried
    // taint (`while p do outer := c; c := w; end`) is seen on the reporting
    // pass without the fixpoint passes double-reporting.
    void walkOwningMatchArmEscapeStmts(
        const std::vector<std::unique_ptr<ast::Stmt>>& list,
        OwningMatchArmEscapeCtx& cx);
    void walkOwningMatchArmEscapeStmt(const ast::Stmt& cur,
                                      OwningMatchArmEscapeCtx& cx);
    // The loop-body arm of the walk above: silent fixpoint passes, then one
    // reporting pass from the fixpoint taint.
    void owningMatchArmEscapeLoopBody(
        const std::vector<std::unique_ptr<ast::Stmt>>& list,
        OwningMatchArmEscapeCtx& cx);

    // fix #4635: the symbols `arm`'s pattern binds to a TRANSFERRING slot of
    // `chDecl`'s named case — a whole-slot binding (`W(var w, _)`, or the
    // naked `W(w, _)` spelling) of an `owned`-marked or move-only payload,
    // which §35.5 transfers into the binding at arm selection. A discard, a
    // constant, a nested pattern, and a plain (borrowing) payload slot are
    // NOT transferring and are excluded. // per §35.5, v0.307
    // `classPayloadsOnly` narrows the result to CLASS/INTERFACE-typed payload
    // slots. #4635's escape check wants the full set (over-collecting there
    // only rejects more, the safe direction); #4633's transfer ADMISSION wants
    // the narrow one, because admitting more is the unsafe direction and the
    // class/interface bound is exactly `consumeMarkedArmTransfer`'s own
    // first-landing operand bound.
    void collectOwningMatchTransferBindings(
        const ast::CaseArm& arm, const sema::TypeRef* scrutRef,
        std::vector<const sema::Symbol*>& out,
        bool classPayloadsOnly = false);

    // fix #4633 (§35.5 *The owning match* + §28.3 K3.4, v0.307): is `sym` a
    // TRANSFERRING payload binding of `arm`'s pattern, in an owning match over
    // `scrutinee`? §35.5 makes such a binding "an **owned local of the arm
    // body's scope**", so §35.5's transfer out of the arm (`move w` /
    // `owned w`) names a named owned binding exactly as K3.4 requires — which
    // `consumeMarkedArmTransfer` could not see, because the ownership dataflow
    // tracks no `states_` entry for a pattern binding and its LOCALDECL-ONLY
    // operand bound excludes one besides. // per §35.5, §28.3 K3.4, v0.307
    bool isOwningMatchTransferBinding(const ast::CaseArm& arm,
                                      const ast::Expr* scrutinee,
                                      sema::Symbol* sym);

    // fix #5134 (§35.5, §28.3 K3.4, v0.308): seed a fresh `states_` entry
    // (Owned) for every one of `arm`'s pattern bindings already recorded in
    // `owningMatchTransferBindings_` (populated earlier by
    // `registerBorrowOnlyArmBindings`, which runs before any statement of
    // the arm is checked — see its own doc comment). Called from
    // `processBlock` at the arm's entry block (`CFGBlock::caseArmNode`),
    // mirroring `seedOwnedIterVar`'s per-visit fresh-Owned seed: a payload
    // binding is freshly transferred in at EVERY visit of this block, so
    // re-seeding on each fixpoint pass is correct, not a clobber. Before
    // this fix the binding had no `states_` entry at all, so a second
    // `move w` / a use of `w` after `move w` went through completely
    // untracked (MEASURED SEGV, #5134); with a real entry the EXISTING
    // K3.4 double-consume / use-after-move / K7.4 maybe-consumed-join
    // machinery — already correct for an ordinary owned local — covers the
    // binding too, with no parallel state machine invented for it. The
    // symmetric endState exemption (a transferred binding must never be
    // reported "undischarged": its physical reclaim is codegen's own
    // per-slot mark, #4617) lives in `run()`. // per §35.5, §28.3 K3.4, v0.308
    //
    // fix #9237 (§35.5, §28.3 K1.3/K3.3, v0.359): `seeded`, when non-null,
    // receives the symbols this call seeded. The EXPRESSION-position arm
    // walks (the marker-free `CaseExpr` arms of `recordMovesIn` /
    // `handleDischarge`) use it to take the arm-local binding back out of
    // the arm's END state before the construct's post-state join: §35.5
    // makes the binding "an owned local of the ARM BODY's scope", so it must
    // not survive the construct as an enclosing-scope binding — the same
    // shape `processMarkedArmConstruct` gets by restoring `states_`
    // wholesale. // per §35.5, §28.3, v0.359
    void seedOwningMatchArmBindings(const ast::CaseArm& arm,
                                    std::vector<sema::Symbol*>* seeded = nullptr);

    // fix #4664 (§35.5 *The borrowing match* + §28.3 K8.3/K3.1, §19.3,
    // v0.307): the class/interface-typed arm pattern bindings that the `case`
    // construct does NOT transfer ownership into — every binding of a
    // BORROWING match ("the construct never moves from the scrutinee",
    // §35.5), and the non-transferring slots of an owning one. §19.3 makes
    // each one "a borrow whose source is the scrutinee's source", so `move`
    // on it is K3.1's forbidden move of a borrow: the scrutinee's owner
    // still disposes the payload and the transfer's new holder disposes it a
    // second time (MEASURED heap-use-after-free, issue #4664).
    //
    // The map is keyed by SYMBOL, so a same-named local in another scope is
    // untouched, and it is populated by `registerBorrowOnlyArmBindings` from
    // the same once-only pre-pass (`collectCaseArmBorrowSources`) that
    // registers the arm borrow sources — which visits a `case` construct
    // BEFORE descending into its arm bodies, so every binding is registered
    // before any `move` inside its own arm is read.
    // // per §35.5, §19.3, §28.3 K8.3/K3.1, v0.307
    struct BorrowOnlyArmBinding {
        std::string_view name;
        // True when the SCRUTINEE announced a consume (§35.5's owning match)
        // but THIS slot is not one the match transfers — a nested pattern, an
        // unmarked named slot, a non-`owned` payload, or a non-destructuring
        // arm. The two cases differ only in the diagnostic's explanation.
        bool owningMatch = false;
        // fix #11477 (§15.3, v0.377): not a `case` binding but a local bound
        // to a storage read, the other borrow of a move-only value.
        bool storageRead = false;
        // §19.3 "Named-slot bindings and ownership" (v0.334): THIS binding
        // came from an UNMARKED NAMED slot (`Fetched(response = var r)`). It
        // gets its own explanation because the generic one is self-contradictory
        // here: that text reads "only a whole-slot binding of an `owned` or
        // move-only value payload receives the transfer", and a named slot's
        // `var r` IS a whole-slot binding of an `owned` payload — the reason it
        // does not transfer is the slot's SPELLING, not its shape (#4763).
        bool namedSlot = false;
    };
    std::unordered_map<const sema::Symbol*, BorrowOnlyArmBinding>
        borrowOnlyArmBindings_;
    // Every pattern binding that is no payload of an owning match, whatever its type.
    std::unordered_set<const sema::Symbol*> borrowedPatternBindings_;
    void registerBorrowOnlyArmBindings(const std::vector<ast::CaseArm>& arms,
                                       const ast::Expr* scrutinee);

    // fix #4734 (§35.5 *The owning match*, §28.6 "Who may call Dispose()",
    // §17.13, §28.8, v0.307): the COMPLEMENT of `borrowOnlyArmBindings_` —
    // the class/interface-typed arm bindings an OWNING match genuinely
    // transfers a payload into. §35.5 makes each one "an **owned local of
    // the arm body's scope**", to which "§28.3's standard rules apply … on
    // every arm-exit edge", and names four warning-free discharges:
    //
    //   `using var u := move r;`  an owned-consuming call  `r.Dispose()`  `_ := r;`
    //
    // Only the first worked. The other three each asked a predicate that
    // keys on the binding's DECL kind — `decl` is a `BindingPattern` — and
    // answered with §19.3's BORROWING-match rule, which §35.5 scopes to the
    // borrowing match alone:
    //
    //   * `r.Dispose()`   — Ownership.cpp's dispose-receiver gate rejected
    //     "a pattern binding is a non-destructive borrow" (§28.6's borrow-
    //     receiver list names "a pattern binding (§19.3)", i.e. the §19.3
    //     borrowing-match binding; the owner disposing its own value is the
    //     very remedy §35.5 names).
    //   * an owned-consuming call — `ownedArgSourceIsBorrow`'s #1280
    //     record-destructuring branch flagged EVERY `BindingPattern`-decl
    //     local as a borrow, so `Take(move r)` drew §28.8's borrow-into-an-
    //     `owned`-sink error. This is the statement-position, call-argument
    //     sibling of #4633, which fixed only the expression-position arm
    //     RESULT spelling.
    //   * `_ := r;`       — the §17.13 announced-consume path is gated on
    //     `lookupState(name)->state == Owned`, and the dataflow keeps no
    //     `states_` entry for a pattern binding, so `discardOutOwnedVar` was
    //     never set and the discard emitted NOTHING. MEASURED: a silent
    //     24-byte LeakSanitizer leak on an accepted program.
    //
    // Keyed by SYMBOL and populated by the same once-per-method pre-pass
    // that fills `borrowOnlyArmBindings_`, which visits a `case` construct
    // before descending into its arm bodies — so the set is complete before
    // any statement of the arm is checked. Narrowed to CLASS/INTERFACE
    // payloads, #4633's own admission bound: a move-only value payload
    // transfers too (§35.5), but its per-path discharge machinery is
    // separate and unmeasured here, and admitting more is the unsafe
    // direction. // per §35.5, §28.6, §17.13, §28.8, v0.307
    std::unordered_set<const sema::Symbol*> owningMatchTransferBindings_;
    bool isOwningMatchTransferredArmBinding(const sema::Symbol* sym) const {
        return sym != nullptr && owningMatchTransferBindings_.count(sym) != 0;
    }
    // fix #4664: every binding `p` introduces, at every nesting level, as the
    // dynamic_cast-safe anchor Node the arm binding's LocalSymbol carries as
    // its `decl` (the `var x` BindingPattern, or #1271's synthesized anchor
    // for the naked `W(w, _)` spelling). // per §19.3, v0.307
    static void collectArmBindingAnchors(const ast::Pattern* p,
                                         std::vector<const ast::Node*>& out);
    // §19.3 "Named-slot bindings and ownership" (v0.334): the whole-slot
    // anchors of `p`'s UNMARKED NAMED slots — the exact set
    // `collectOwningMatchTransferBindings` skips, so the two agree on which
    // bindings the owning match does not transfer into. Diagnostic wording
    // only; see the definition. // per §19.3, §35.5, v0.334
    static void collectNamedSlotAnchors(const ast::Pattern* p,
                                        std::vector<const ast::Node*>& out);
    // fix #4664: the check point — one `move` the pre-pass walk reached.
    // Reports iff its operand is a bare identifier resolving to a
    // `borrowOnlyArmBindings_` entry. // per §35.5, §28.3 K3.1, v0.307
    void reportIfBorrowOnlyArmBindingMove(const ast::UnaryExpr& mv);

    // fix #4803 (§15.3 *Pattern binding* / *Local-to-local assignment* /
    // *Parameter passing*, §19.3, §35.5, §28.3 K3.12, v0.307): the UNMARKED
    // twin of the `move` check above, for a borrow-only arm binding of
    // MOVE-ONLY VALUE type (an owning-classified choice or an owning inline
    // array). §15.3 makes such a binding "a **borrow** of the value;
    // consuming operations through the binding … are rejected", and §35.5
    // repeats it for a move-only payload binding ("the binding does not
    // own"). A move-only value has no borrow reading at a store: "the plain
    // binding can only move" (§15.3's scope note) — `var z := y;`, `z := y;`,
    // `_ := y;`, `return y;`, a plain or `owned` argument `Take(y)` (K3.12,
    // marker-free) are each a whole-value MOVE of `y`, i.e. a consume of a
    // borrow. Accepted, the new holder disposed the payloads and the
    // scrutinee's owner disposed them again: MEASURED heap-use-after-free
    // (#4803) at every one of those positions, over a choice scrutinee, a
    // nested move-only choice payload, an owning inline array scrutinee, and
    // a borrowed parameter scrutinee. An owning match's NON-DESTRUCTURING arm
    // binding (`case move o of var y => do var z := y; end`) is EXEMPT and
    // was measured ASan-clean: codegen's #4609 whole-value moved-from mark
    // makes the consume dispose exactly once. Whether §35.5 rejects that
    // consume is the open ruling #4821.
    //
    // Keyed by SYMBOL; filled by `registerBorrowOnlyArmBindings` with every
    // non-transferred arm binding whose type is move-only (both kinds —
    // the class-scoped `borrowOnlyArmBindings_` skips inline arrays), except
    // the owning-match non-destructuring binding above.
    // // per §15.3, §19.3, §35.5, §28.3 K3.12, v0.307
    std::unordered_map<const sema::Symbol*, BorrowOnlyArmBinding>
        borrowOnlyMoveOnlyArmBindings_;
    // The check point: `e` is an expression in a consuming (move) position —
    // a local initializer, an assignment / discard RHS, a `return` operand,
    // or a plain / `owned` call argument. Reports iff `e` (looking through
    // the value arms of an if-expression or expression-`case`, whose selected
    // arm IS the value moved) is a bare identifier naming a
    // `borrowOnlyMoveOnlyArmBindings_` entry. `position` names the site for
    // the diagnostic. // per §15.3, §35.5, §28.3 K3.12, v0.307
    void reportIfBorrowOnlyMoveOnlyArmBindingConsume(const ast::Expr& e,
                                                     const char* position);

    // fix #11477 (§15.3 *Local-to-local assignment*, *Local lifetime*,
    // §36.3, §36.4, v0.377): a storage read of a MOVE-ONLY value lends. The
    // two questions are the class path's: does this read lend
    // (`lendsStorage`, over the recognizers `using var` already asks), and is
    // this operand consumed (the check points above, which a local bound to
    // such a read joins through `borrowOnlyMoveOnlyArmBindings_`).
    bool lendsStorage(const ast::Expr& e) const;
    bool holderNeverDisposes(const sema::Symbol* sym) const;
    void noteStorageReadLocal(const ast::LocalDecl& ld);
    void noteStorageReadStore(const ast::AssignmentStmt& as);
    // A `return` or lambda result that reads the storage itself: the receiver would own what the holder still owns.
    void reportStorageReadConsume(const ast::Expr& e, const char* position);
    // `move q`, `move q[i]` over a local bound to a storage read.
    void reportIfStorageReadLocalMove(const ast::UnaryExpr& mv);
    // The entry of `e`'s local, when it is bound to a storage read.
    const BorrowOnlyArmBinding* storageReadLocal(const ast::Expr& e) const;
    // Move-only locals a store has given an owned value, in source order.
    std::unordered_set<const sema::Symbol*> ownedStoredMoveOnlyLocals_;

    // §28.3 (v0.186, #1726): true when the borrow-bearing-record local `recLocal`
    // transitively carries a borrow of `consumed` — a DFS over
    // recordBorrowLocalSource_ following record-local roots to a binding root.
    // Used by checkConsumeFreeze to reject a consume of `consumed` while a live
    // span over it survives. // per §28.3
    // `untilRaised`: whether a local that has the source only if an assignment raised
    // (K5.5) counts.
    bool recordBorrowAliasesConsumed(const sema::Symbol* recLocal,
                                     const sema::Symbol* consumed,
                                     bool untilRaised = true) const;
    // §28.3 (#1741): the source-offset window [from, until) during which
    // `recLocal` (directly or transitively) views `consumed`, or nullopt if it
    // never does. A DIRECT source match yields that entry's precise view-window;
    // a match reached TRANSITIVELY through an intermediate record local yields
    // the coarse full range [0, MAX) (over-approximation — reassignment of an
    // intermediate span is rare and over-freezing there is the safe direction).
    // Multiple contributions are unioned to [min from, max until). // per §28.3
    std::optional<std::pair<std::uint32_t, std::uint32_t>>
    recordBorrowConsumedWindow(const sema::Symbol* recLocal,
                               const sema::Symbol* consumed) const;
    // §28.3 (#1741): like borrowHolderUsedAfter, but the surviving use must also
    // fall inside the source-view window [winFrom, winUntil) — a use of a
    // reassigned span after its old source's window has closed no longer keeps
    // that (now-retired) source live. // per §28.3
    //
    // issue #8988: `consumed` is the binding the freeze is about (null when the
    // caller does not know it). It is what the loop-back-edge leg consults: a
    // back edge reaches a FRESH binding when the holder AND the consumed
    // binding are both declared inside the loop body, so it reaches a
    // different borrow and must not keep this one live. // per §28.3.9
    //
    // `untilRaised`: the holder has the source only if an assignment raised (K5.5). Then
    // a path must be seen to come to the use, wherever the consume stands.
    bool borrowHolderUsedAfterInWindow(const sema::Symbol* holder,
                                       std::uint32_t consumeOffset,
                                       std::uint32_t winFrom,
                                       std::uint32_t winUntil,
                                       const sema::Symbol* consumed,
                                       bool untilRaised = false) const;
    // Record each identifier read inside `e` into borrowUseOffsets_ (and into any
    // enclosing loop's identifier extent). `attributeOffset` != 0 forces every
    // recorded use to that source offset instead of the identifier's own — used
    // for interpolated-string holes, whose sub-parsed identifiers carry offset 0
    // (their real location is the enclosing `$"..."` node). // per §28.3
    void recordBorrowUseExpr(const ast::Expr& e,
                             std::uint32_t attributeOffset = 0);
    // The same for an expression that its statement always evaluates. The call it
    // makes last is `borrowUseStatementCall_`: its `out` arguments are assigned
    // whenever the statement completes.
    // `taker` is the local that takes the value, if one does.
    void recordBorrowUseStatementExpr(const ast::Expr& e,
                                      const sema::Symbol* taker = nullptr);
    void recordBorrowUseTaken(const ast::Expr& value, const sema::Symbol* taker,
                              std::uint32_t attributeOffset = 0);
    // The local that `declaration` binds, looked up only inside a loop.
    const sema::Symbol* borrowTakerOf(const ast::Node& declaration);
    // Note where a read of `s` that may carry its borrow puts it.
    void noteBorrowFlow(sema::Symbol* s, std::uint32_t at);
    // Whether the borrow of `holder`, a local of the loop body `lr`, is still there
    // when the next iteration binds `holder` afresh: it was stored, or a local from
    // outside the loop took it and is read later. // per §39.2
    bool borrowOutlivesIteration(const sema::Symbol* holder, const LoopBodyScan& lr,
                                 std::uint32_t consumeOffset,
                                 const sema::Symbol* consumed) const;
    // Whether `holder` was given another value on every way from where it took one,
    // at `taken`, to `site`.
    bool reboundBefore(const sema::Symbol* holder, std::uint32_t taken,
                       std::uint32_t site) const;
    // Whether `holder`, or a value that took its borrow, is read after the consume.
    bool borrowReadAfter(const sema::Symbol* holder, std::uint32_t consumeOffset,
                         const sema::Symbol* consumed,
                         bool byLocalsOnly = false) const;
    const ast::CallExpr* borrowUseStatementCall_ = nullptr;
    const ast::CallExpr* borrowUseExprStmtCall_ = nullptr;
    // Extend every loop currently on loopScanStack_ to include `off`. // per §28.3
    void noteLoopScanOffset(std::uint32_t off);
    // Start and finish the scan of one loop. // per §39.2
    void openLoopScan(const ast::Stmt& loop);
    void closeLoopScan();
    // issue #8988: record `decl` — the declaration node of a local declared
    // inside the loop body currently being scanned — as a PER-ITERATION
    // binding of every loop on loopScanStack_ (a nested loop's declarations
    // are re-created by the enclosing loop's back edge too). // per §28.3.9
    void noteLoopDecl(const ast::Node* decl);
    // issue #9678: mark every loop body being scanned opaque. // per §28.3.9
    void noteLoopScanOpaque();
    // issue #9678: record one identifier read; `narrow` is true only for the
    // base of a primitive-typed field projection. // per §28.3.9
    void recordBorrowUseIdent(const ast::IdentifierExpr& id,
                              std::uint32_t attributeOffset, bool narrow);
    // issue #8988: true when `sym`'s binding is DECLARED inside the loop body
    // `lr` — i.e. it is re-created on every iteration, so a back edge of that
    // loop reaches a fresh binding of it rather than the one the question is
    // about. // per §28.3.9
    bool declaredInLoopBody(const sema::Symbol* sym,
                            const LoopBodyScan& lr) const;
    // True when the borrow-holder `holder` has a reachable use after the consume
    // at `consumeOffset` — a use textually after it, or (loop back edge) a use
    // inside a loop body that also contains the consume. // per §28.3
    bool borrowHolderUsedAfter(const sema::Symbol* holder,
                               std::uint32_t consumeOffset,
                               const sema::Symbol* consumed) const;
    // §28.3 (v0.180) consume-site freeze: reject consuming the owned binding
    // named `consumedName` at `consumeLoc` while a LIVE local borrow of its
    // current value exists (a plain alias, a `using var` pin, or a closure that
    // captured it). The diagnostic names the consumed binding, the borrow, and
    // the borrow's surviving use. No-op when no live borrow exists (the
    // unborrowed transfer / drop-on-overwrite stays legal). // per §28.3, §28.7, §30.14
    void checkConsumeFreeze(std::string_view consumedName,
                            SourceLocation consumeLoc,
                            const sema::Symbol* consumedSym = nullptr);
    // §28.3 / §28.7 (v0.180, #1465): true when the reassigned owned local `sym`
    // is a plain owned class/interface local whose drop-on-overwrite codegen
    // implements — so its FINAL value is safely auto-droppable at scope end.
    bool localDropOnOverwriteCovered(const sema::Symbol* sym);
    // fix #8498 (§28.3.3 / §28.3.4 / §15.4, v0.359): true when `sym` is a
    // `var` local whose collection-literal initializer is recorded as an Owned
    // producer — the ONE predicate behind the binding's state, the scope-exit
    // obligation arms and the drop-on-overwrite coverage above. Definition
    // and rationale: Ownership.cpp.
    bool isOwnedStateCollectionLiteralLocal(const sema::Symbol* sym);
    // fix #8498 (§15.4 / §28.3.4 / §8.6, v0.359): true when the literal
    // element `x` in slot `slot` is a fresh node of the literal's aggregate —
    // a nested literal, a fresh producer (§28.3.4's Owned classification) or
    // a §8.6 box. Definition and rationale: Ownership.cpp.
    bool literalElementIsAggregateMember(const ast::Expr* x,
                                          const sema::TypeRef* slot);
    // fix #8498 (§28.3.4 / §28.11 / §15.4 resolution 3, v0.359): true when an
    // OWNING-family slot CONSUMES the literal element `x` — `null`, an
    // Owned producer (§28.3.4's producers table), or the UNMARKED named owned
    // binding the slot consumed (fix #9460). A borrow is not consumed, and the
    // owning collection's cascade would free it twice. Definition and
    // rationale: Ownership.cpp.
    bool owningSlotConsumes(const ast::Expr* x);
    // fix #9460 (§28.3's consume table K3.1 / §28.3.4's owned-local-read row
    // / §15.4 / §28.11, v0.360): record the CONSUME an OWNING-family literal's
    // element slot performs on an UNMARKED read of a named owned binding — the
    // binding is marked moved-from, and the collection's cascade disposes the
    // element exactly once. Definition and rationale: Ownership.cpp.
    void recordOwningLiteralElementConsumes(
        const ast::CollectionLiteralExpr& cl, const sema::TypeRef* targetTy);
    // fix #9460 / fix #9687 (§28.3's consume table K3.1 / §15.4 / §28.11,
    // v0.360): the WALK over a literal TREE's owning-family element slots —
    // each element with its literal and index, and for a bare-identifier
    // element its node and resolved symbol (both null for any other element,
    // fix #11263). Shared by the consume record above and the same-statement
    // capture scan, so the two cannot disagree. Definition: Ownership.cpp.
    void forEachOwningLiteralSlotBinding(
        const ast::CollectionLiteralExpr& cl, const sema::TypeRef* targetTy,
        const std::function<void(const ast::CollectionLiteralExpr&,
                                 std::size_t, const ast::IdentifierExpr*,
                                 sema::Symbol*)>& fn,
        bool nameInlineElements = false);
    // fix #9460 / fix #9687 (§28.3's consume table K3.1, v0.360): the
    // ELIGIBILITY half — an `owned` parameter or a plain-`var` tracked owned
    // local, which an owning slot consumes when read unmarked.
    bool owningLiteralSlotConsumesBinding(sema::Symbol* sym);
    // fix #9687 (§28.3 *Captured owned bindings*, §22.5, K3.1, v0.360):
    // record, into the same-statement consumed set `reportMovedFromCapturesIn`
    // drains, every binding an OWNING-family literal at target type `targetTy`
    // consumes. Non-mutating otherwise. Definition and rationale: Ownership.cpp.
    void recordStatementOwningLiteralConsumes(const ast::Expr* value,
                                              const sema::TypeRef* targetTy);
    // fix #9460 (§28.3, v0.360): the literal ELEMENTS an owning slot consumed
    // — the recorded verdicts `owningSlotConsumes` reads back (the binding's
    // own state is already MovedFrom when that predicate is asked at the end
    // of the method) and CODEGEN reads to null the transferred slot.
    std::unordered_set<const ast::Expr*> owningLiteralConsumedElements_;
    // fix #9579 (§28.3's consume table K3.1 / §28.3.4's owned-local-read row
    // / §15.4 / §28.11, v0.360): record the CONSUME an OWNING-family literal's
    // element slot performs at a literal position OTHER than the local
    // declaration — the CALL-ARGUMENT position, the RETURN position, the
    // FIELD-STORE position. The literal's TARGET TYPE at that position is the
    // slot's declared type (the formal's type, the method's declared return
    // type, the field's declared type), and an OWNING-family target is what
    // makes the element slot a marker-free owned-consuming position (§28.3's
    // consume table, row K3.1). Definition and rationale: Ownership.cpp.
    void recordOwningLiteralConsumesAt(const ast::Expr* value,
                                        const sema::TypeRef* targetTy);
    // fix #9579 (§28.3's consume table K3.1 / §15.4, v0.360): the SAME
    // record, applied to every argument of a CALL that binds to a formal — the
    // call-argument position. The formal's resolved type is the literal's
    // target type there (§15.4: a collection literal is context-typed by the
    // position it is written in), so a BORROWING-family formal
    // (`Show(x: Array<T>)`) consumes nothing, while an OWNING-family one
    // (`Take(x: owned OwningArray<T>)`) owns its element slots. Definition
    // and rationale: Ownership.cpp.
    // `onlyPos` (default: every argument) restricts the record to ONE argument,
    // so a caller that read-checks argument by argument can record each
    // argument's consume AFTER its own read-check (handleDischarge).
    void recordOwningLiteralConsumesInCallArgs(
        const std::vector<ast::CallArgument>& args,
        const CalleeFormals& formals,
        std::size_t onlyPos = static_cast<std::size_t>(-1));
    // fix #9687 (§28.3 *Captured owned bindings*, §22.5, K3.1, v0.360): the
    // same-statement capture scan's twin — feeds each argument literal's
    // owning-slot consumes into `stmtConsumedBindings_`. Ownership_Checks.cpp.
    void recordStatementOwningLiteralConsumesInCallArgs(
        const std::vector<ast::CallArgument>& args,
        const CalleeFormals& formals);
    // fix #9715 (§28.3 *Captured owned bindings*, §22.5, K3.1, v0.360): the
    // in-closure twin — an unmarked owning-literal element naming a captured
    // owned binding is a closure transfer. Ownership_Checks.cpp.
    void reportCapturedOwnedConsumeInLiteralArgs(
        const std::vector<ast::CallArgument>& args,
        const CalleeFormals& formals);
    // fix #9724: the initializer / assignment-RHS position of the same report.
    void reportCapturedOwnedConsumeInLiteralAt(const ast::Expr* value,
                                               const sema::TypeRef* targetTy);
    // fix #9649 (§28.3's consume table K3.1 / §22.5, v0.360): the READ-AFTER-
    // CONSUME error INSIDE one call's argument list, at the INITIALIZER /
    // ASSIGNMENT-RHS positions (`recordMovesInArgs`, `recordMovesIn`'s
    // `new T(...)` arm) — where the whole initializer was read-checked BEFORE
    // the literal's consume was recorded. Definition and rationale:
    // Ownership_Checks.cpp.
    void reportLaterArgReadsOfLiteralConsumed(
        const std::vector<ast::CallArgument>& args);
    // fix #9579 (§28.3, v0.360): the literal ELEMENTS whose consumed state has
    // already been marked in THIS block visit — the per-visit dedupe that
    // keeps a literal reached through more than one position's walker from
    // marking the same binding moved-from twice (the second marking would
    // report the read-after-consume error for the SAME consume). Re-armed per
    // block visit, exactly as `bindAtomsProcessed_` and
    // `markedConstructsProcessed_` are: the fixpoint re-runs a block's
    // transfer functions, and each visit must recompute the consume's state
    // transition (the pass rebuilds `states_` for every block on every pass,
    // so the moved-from fact has to be re-recorded on each visit).
    std::unordered_set<const ast::Expr*> owningLiteralStateMarked_;

    // True when `sym` is a tracked local currently in the Owned state — the
    // scope-bound discharge obligation that a borrow may not outlive. Used by
    // borrowSourceForExpr to decide whether a re-borrow / capture aliases an
    // owned source. (A parameter without `owned` enters Borrowed, never Owned,
    // so plain-parameter borrows are correctly not treated as escapes — see
    // the §9.7 param-borrow control.)
    bool isOwnedTrackedLocal(sema::Symbol* sym) const;

    // fix #4156 (§28.2 / §28.9, v0.294): true when `sym` is a tracked local
    // currently in the Disposed state — an explicit `.Dispose()` call has
    // already run and dominates this program point (the same fact
    // `checkRead`'s IdentifierExpr arm consults for its own §28.2
    // dominating-Dispose warning). Sibling of `isOwnedTrackedLocal` above.
    // Currently called ONLY from `checkIndirectEscapeOnReturn` (the
    // `return f;` bare-holder-of-a-closure escape check), to recognize that
    // a closure capturing `sym` by reference and escaping the method will
    // read the ALREADY-disposed cell on every future invocation — the gap
    // #4156 filed: capturing an owned local that is STILL Owned at the
    // return already errors (the arm just below), but a local the
    // enclosing scope explicitly disposed BEFORE the return fell through
    // silently, because it is no longer Owned and `isEscapeBoundLocal` never
    // considered Disposed a live hazard. A same-shaped extension of
    // `checkClosureEscapesOnReturn` (the direct-lambda-literal sibling) was
    // written and reverted — every probe found it pre-empted by
    // `reportMovedFromCapturesIn`'s existing #3771 Disposed leg, so that
    // function does NOT call this helper; see the investigation note beside
    // its `st.state != OwnershipState::Owned` gate. Deliberately NOT folded
    // into `isEscapeBoundLocal` itself: that predicate is shared by the
    // §9.7 span/record-borrow escape checks and the bare-type-param-call
    // escape check, whose "already disposed/moved ⇒ no live borrow to
    // dangle" reasoning (see `checkIndirectEscapeOnReturn`'s header comment)
    // is correct for THOSE shapes — a stale reference alias is a different,
    // already-diagnosed hazard (`checkRead`'s own Disposed-arm fires on the
    // re-borrowing read itself). Only a closure's capture is a standing
    // ALIAS to a SHARED, MUTATED cell whose read is deferred to an
    // unknowable future call outside this function's dominance analysis, so
    // the call site gates this check on a function-typed holder
    // specifically. // per §28.2, §28.9
    bool isDisposedTrackedLocal(sema::Symbol* sym) const;

    // Issue #392 / §31.1: true when `sym` is a catch-bound exception variable
    // (`var ex: T` in a catch arm pattern). Per §31.1 "Exception ownership" the
    // binding is a BORROW of the in-flight exception whose lifetime is the arm
    // body: it may be passed to other methods (a borrow for the call's duration)
    // and read, but may NOT be assigned to an `owned` field, returned as
    // `owned`, or "captured by a closure that may outlive the arm" — the
    // exception instance cannot escape the arm that caught it (the bare re-raise
    // `throw;` is the one allowed exception). The binding is never declared via
    // a `LocalDecl`, so it is not in `states_`; it carries no discharge
    // obligation (the runtime owns and disposes the exception), so seeding it
    // into `states_` as Owned would mis-fire the end-of-method undischarged
    // check. The escape machinery consults this predicate via `isCatchBorrow` /
    // `isEscapeBoundLocal` to treat an escape of the binding (or of a local that
    // re-borrows it) exactly as it treats an escape of an owned scope-bound
    // local.
    //
    // fix #3521 (§31.1 / §31.2.1, v0.283): reads `LocalSymbol::isCatchBinding`,
    // which sema sets where it already anchors the binding. This REPLACES a
    // per-method `catchBorrows_` set populated by a syntactic AST pre-pass
    // (`collectCatchBorrows`), the second of #3419's three spellings of this
    // classification. The pre-pass recursed only into if/while/for/do-end/try,
    // so a catch arm nested in a `case` arm body or inside a lambda body was
    // INVISIBLE to it and every §31.1 escape check silently did not fire there
    // (measured on b43196a). Reading sema's flag makes the answer independent of
    // the walker's statement-form coverage.
    bool isCatchBorrow(sema::Symbol* sym) const;

    // True when `sym` is a scope-bound local whose borrow may NOT escape this
    // method body: either an owned scope-bound local (`isOwnedTrackedLocal`)
    // or a catch-bound exception variable (`isCatchBorrow`). The escape checks
    // use this in place of `isOwnedTrackedLocal` so the catch binding's borrow
    // is rejected on every channel that already rejects an owned local's
    // borrow (store-to-field, out/ref param, multi-hop alias, closure
    // capture). // per §28.3, §31.1
    bool isEscapeBoundLocal(sema::Symbol* sym) const;

    // A live local or parameter that disposes the move-only value it holds
    // (§15.3), which a binding to a storage read or a match binding does not.
    bool ownsMoveOnlyValue(const sema::Symbol* sym) const;

    // fix #7891 (§28.9, §15.3, §35.4, v0.357): is `sym` a LIVE local of an
    // owning-classified choice type — the move-only local §28.9's capture
    // rule speaks of ("Capturing a *move-only* local ... the closure captures
    // a borrow whose source is the local's enclosing scope, and may not
    // outlive it")? Such a local is tracked `Borrowed` when a plain `var`
    // (its obligation is codegen's scope-end active-case pass, not a
    // dataflow `Owned`), so `isOwnedTrackedLocal` misses it. Consulted ONLY
    // by the closure-capture legs (the holder's source and the returned
    // closure), never by the general escape predicate above: a bare read of
    // such a local at an owned-consuming position is a MOVE, not an escaping
    // borrow.
    bool isLiveMoveOnlyChoiceLocal(sema::Symbol* sym) const;
    // The type half of the above (no dataflow state consulted), for the
    // capture pre-pass that runs before `states_` is populated.
    bool isMoveOnlyChoiceLocalSymbol(sema::Symbol* sym) const;
    // fix #7891 (§28.9, v0.357): appends to `ids` every identifier a DEEP
    // walk of `lam` (the #6630 `deepCaptureWalk_` arms: `case`, `$"…"`,
    // `with`, collection literals, ranges, `bind`) reaches that the plain
    // walk missed AND that names a move-only choice local. The one read an
    // owning choice supports without a move is `case o of …`, which the
    // plain walk does not descend into (#6653), so without this the capture
    // legs never saw the canonical move-only capture at all. Restricted to
    // that symbol kind so every other consumer's behaviour — #6653's wider
    // gap included — is exactly what it was.
    void appendDeepMoveOnlyChoiceCaptures(
        const ast::LambdaExpr& lam,
        std::vector<const ast::IdentifierExpr*>& ids) const;

    // fix #8165 (§28.3 *Producers*, §28.3.8, §28.3.9, stdlib §9.6, v0.355): is
    // `e` a FRESH OWNED builtin `Array<T>` PRODUCTION — the stdlib's
    // `owned`-returning materializer (`t.Split(",")`, `s.ToCharArray()`,
    // `xs.ToArray()`, `xs.Sorted()`, `xs.Reversed()`), in the `.` and `?.`
    // spellings, or the `??` form whose BOTH arms are such calls (so exactly
    // one arm runs and the binding owns ONE fresh array)?
    //
    // The call form is `common::isFreshOwnedArrayMaterializerCall` — the ONE
    // authority, shared with codegen's scope-end reclaim
    // (`isFreshBorrowingArrayMaterializerLocal` /
    // `isFreshOwnerlessArrayMaterializerExpr`), so "this production is a
    // fresh `Array<T>` the binding solely owns" and "codegen frees it at the
    // end of the binding's scope" cannot drift apart.
    bool isFreshOwnedArrayMaterializerExpr(const ast::Expr& e) const;

    // fix #8165 (§28.3 *Producers*, §28.3.8, §28.3.9, stdlib §9.6, v0.355): is
    // `sym` a LOCAL whose DECLARED production is such a fresh owned `Array<T>`?
    //
    // WHY THIS EXISTS. The ownership pass classifies such a local **Borrowed**,
    // because `producerState` reads a builtin callee's `owned` marker from an
    // `ast::MethodDecl` and a builtin member resolves none — the gap
    // `common::isBuiltinOwnedMaterializerCall`'s header records. But the
    // production IS owned (stdlib §9.6 declares `Split` / `ToCharArray` as
    // `owned Array<T>`; §5 declares `ToArray`), the binding SOLELY owns the
    // array, and codegen reclaims it at the END OF THE BINDING'S SCOPE. So for
    // §28.3's BORROW-LIFETIME rules the binding is an OWNED local: its value
    // dies at the end of its scope, so a borrow of it may not outlive it
    // (§28.3.8's closure bullet and the "borrow assigned to a local whose
    // scope strictly encloses the source's" bullet) and the owner may not be
    // overwritten while a borrow of it is live (§28.3.9's consume-site
    // freeze). The class-instance twin (`var a := new Item(1);`) is rejected
    // on both channels; this predicate makes the Array-materializer twin
    // agree.
    //
    // IT IS NOT A DISPOSAL CHANGE. `producerState` still classifies the
    // production Borrowed, and no state changes: reclassifying it Owned would
    // arm §28.3's auto-drop and register a SECOND free on top of codegen's
    // scope-end reclaim — the double-free direction
    // `common::isBuiltinOwnedMaterializerCall`'s header declines. This
    // predicate is consulted ONLY by the two borrow-lifetime channels.
    //
    // The DECLARED production is what it reads (the binding's initializer),
    // because the production is what the scope-end reclaim frees.
    bool isFreshOwnedArrayMaterializerLocal(sema::Symbol* sym) const;
    // fix #6296 (§28.3 *Provenance* clause 1, v0.338): is `sym` a binding of
    // FUNCTION type — a closure value, the one binding kind that carries a
    // capture-source set ("a captured function value its own set,
    // transitively"). Plain and NULLABLE function types both qualify: the
    // issue's own shape is `var f: (() -> Item)? := null;`, and the nullability
    // is a property of the VALUE, not of the binding's ability to carry a set.
    // Restricted to local / parameter symbols. // per §28.3, v0.338
    bool isFunctionTypedLocal(sema::Symbol* sym) const;

    // §28.3 / §28.9 (#861): populate `localDepth_` with each LocalDecl's
    // block-nesting depth, and (fix #3520) each catch arm's BINDING depth.
    // Called once at the start of run().
    void collectLocalDepths(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void collectLocalDepthsStmt(const ast::Stmt& s, int depth);

    // fix #3727 (§28.3 *Borrow lifetime rules* / §28.9, v0.286): the
    // `enclosingFrameLocalDepth_` reader. Returns the sealed enclosing frame's
    // block-nesting depth of the declaration node `declNode`, or -1 when that
    // frame does not declare it. -1 is the DECLINE answer, never a guess: a
    // for-loop induction variable (`LocalSymbol::decl` is the `ForStmt`), a
    // pattern binding (a `BindingPattern`) and an inline `out var` are not
    // `localDepth_` keys in any frame, so they read -1 here exactly as a decl
    // belonging to some other frame does — the #3707 review's lesson
    // ("`td < 0` is not proof of *declared outside*") applied to this map by
    // deciding membership POSITIVELY. // per §28.3, §28.9, v0.286
    EnclosingFrameSite enclosingFrameSiteOf(const ast::Node* declNode) const;

    // fix #3743 (§28.3 *Borrow lifetime rules*, v0.286): "does the block that
    // declares `outer` strictly enclose the block that declares `inner`?",
    // asked of two sealed frame-chain sites. A shallower FRAME wins outright (a
    // lambda body is scoped inside the block that declares the lambda, so every
    // binding of an enclosing frame outlives every binding of an inner one);
    // within ONE frame the pre-existing block-depth comparison decides. Both
    // sites must be positive hits — a miss on either declines, exactly as the
    // single-frame form did. // per §28.3, §28.9, v0.286
    static bool frameSiteStrictlyEncloses(const EnclosingFrameSite& outer,
                                          const EnclosingFrameSite& inner);

    // fix #3743: seal the frame CHAIN. Called once, from `collectLocalDepths`,
    // right after that function has sealed the frame it was handed (level 0):
    // walks the lambda bodies nested inside `body` and seals each one's own
    // `LocalDecl` depths under its lambda-nesting level. Frame membership and
    // depth are recorded by the ONE authority that already records them
    // (`collectLocalDepthsStmt`, run over each frame's statements with
    // `localDepth_` swapped aside), and the set of lambda bodies is the ONE
    // authority that already enumerates them for the escape driver
    // (`collectBodyLambdas` / `collectBodyLambdasExpr`) — so a lambda this seal
    // covers is exactly a lambda body `checkOneLambdaBodyEscapes` will check,
    // and neither the depth rule nor the lambda grammar is respelled here.
    // // per §28.3, §28.9, v0.286
    void sealEnclosingFrameChain(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void sealOneEnclosingFrame(
        const std::vector<std::unique_ptr<ast::Stmt>>& stmts, int frameLevel);

    // fix #3727 (§28.3 *Borrow lifetime rules* / §28.9 / §27.5, v0.286): ask
    // `ownedLocalBorrowSource` — the SAME authority, not a second spelling of
    // it — about the ENCLOSING frame rather than the lambda body currently
    // being checked, by installing that frame's owned-obligation facts in
    // `states_` for the duration of the one query and restoring them after.
    //
    // Needed because `isOwnedTrackedLocal` (the leaf `borrowSourceForExpr`'s
    // owned legs bottom out in) is a `states_` lookup, and `states_` inside
    // `EscapeScope::LambdaBody` holds ONLY the checked body's own seeded
    // obligations — so an owned local declared in the enclosing method (or an
    // enclosing lambda) resolves to NO borrow source at all and
    // `checkBorrowStoreEscape` returns before any depth comparison. Called
    // only after the ordinary, body-scoped query has already come back empty.
    // // per §28.3, §28.9, §27.5, v0.286
    //
    // fix #3744 (§28.3 *Captured owned bindings* / *Auto-drop (affine)*,
    // v0.286): `kinds` is passed straight through to `ownedLocalBorrowSource`,
    // so the retry admits exactly the source kinds its CALLING CHANNEL admits —
    // one axis, decided once, by #3746's argument rather than a second one
    // here. `LocalOrOwnedParam` additionally installs the frame's `owned`
    // PARAMETERS in the swapped-in `states_`: `enclosingFrameLocalDepth_`'s
    // keys are declaration NODES and a `ParameterSymbol::decl` is null, so a
    // frame seeded from that map alone holds no parameter and the widened
    // channel would still resolve nothing for `owned p` (measured — the
    // parameter twin of issue 3744's repro compiles rc=0 and SIGSEGVs both
    // before and after fix #3746). The `owned`-ness question is asked of
    // `symbolIsOwnedObligation`, the predicate #3746 added for exactly it.
    // // per §28.3, §28.9, §27.5, v0.286
    sema::Symbol* enclosingFrameOwnedLocalBorrowSource(const ast::Expr& rhs,
                                                       OwnedSourceKinds kinds);

    // fix #4286 (§28.3 "Ownership state of locals" / §28.6 "Who may call
    // Dispose()", v0.298): answers "is `sym` a LOCAL whose OWN declaration is
    // a fresh owned production" — a purely DECLARATION-SITE fact, usable from
    // the EARLY lambda-body pre-pass this fix's call sites run in.
    //
    // Deliberately NOT built on `enclosingFrameOwnedLocalBorrowSource` above,
    // and NOT the `enclosingFrameOwnedStates_`/`localIsOwnedObligation` seed
    // that helper uses — TWO independent, both-measured reasons:
    //  1. `localIsOwnedObligation` answers "will this declaration need a
    //     SYNTHESIZED end-of-scope auto-drop" (`ld->autoDropAtScopeEnd` /
    //     `ld->becomesOwnedViaReassign`) — both flags are set by
    //     Ownership.cpp's OWN dataflow, `autoDropAtScopeEnd` only by the
    //     end-of-method auto-drop sweep (Ownership.cpp ~line 921) that runs
    //     at the very END of `run()`. This fix's call site
    //     (`applyUsingVarBorrowPinInLambdas`, #2166) runs at the TOP of
    //     `run()` — well before that sweep, and `autoDropAtScopeEnd` is
    //     FALSE outright for a local (this issue's own repro `a`) that is
    //     later explicitly `.Dispose()`d, since an explicitly-discharged
    //     local needs no synthesized auto-drop.
    //  2. Even queried at the right TIME, `enclosingFrameOwnedLocalBorrowSource`
    //     bottoms out in `ownedLocalBorrowSource` -> `borrowSourceForExpr`,
    //     whose Shape 1 gates on `returnedExprMayBorrow` (`isBorrowableType`),
    //     which — per `disposeAliasSource`'s OWN header comment
    //     (OwnershipState.hpp) — answers FALSE for every compiler-builtin
    //     collection (Array/Dictionary/Set/LinkedList/...; a Named TypeRef
    //     with a null `declaration`, the same shape an unresolved generic
    //     parameter has). That gate is EXACTLY why `disposeAliasSource`
    //     exists as a separate field rather than a reuse of `.source` in the
    //     first place (fix #4236's own header comment).
    // MEASURED: reusing `enclosingFrameOwnedLocalBorrowSource` for this fix
    // left every one of this issue's own repro programs (`var a := new
    // Array<int>(2); ... var b := a; b.Dispose();` inside a lambda, and the
    // `using var`/`const` twins) compiling clean — the fix appeared to do
    // nothing, for reason 1 above (the `Array<int>` repro type ALSO trips
    // reason 2, independently).
    //
    // `producerState` has neither dependency — it classifies an EXPRESSION
    // (`new T(...)`, an owned-returning call, `move`, …) as Owned/Borrowed
    // purely from its AST shape and static type, available at any point.
    // It is the SAME classifier `handleLocalDecl` itself uses for its FIRST-
    // CUT classification of a local's own declaration (`lo.state =
    // producerState(*ld.initializer);`) — this helper asks that identical
    // question about the CAPTURED symbol's declaration instead. Restricted
    // to a `LocalSymbol` (an `owned` PARAMETER capture is a deliberately-
    // unclosed sibling gap — see the commit body). // per §28.3, §28.6, v0.298
    bool isOwnedTrackedLocalInEnclosingFrame(sema::Symbol* sym);

    // fix #4314 (§28.3 / §28.6 / §28.9, v0.298): sibling of
    // `isOwnedTrackedLocalInEnclosingFrame` above, for the "Pattern 2" idiom
    // the spec itself names (§K1.7/K3.11 worked example — "the same
    // declaration `var x: Stream;` leaves `x` borrowed in Pattern 1 and owned
    // in Pattern 2 — the ASSIGNMENTS decide, not the declaration"): a captured
    // local that becomes owned via a later plain REASSIGNMENT rather than its
    // own declaration initializer (`var a: Array<int>; a := new
    // Array<int>(2);`). `isOwnedTrackedLocalInEnclosingFrame` is blind to
    // this — it only ever inspects `ld->initializer`, which is null here.
    //
    // Answers via `reassignedOwnedLocals_` — a STATIC AST scan of this
    // method's own top-level `body`, computed ONCE by
    // `collectReassignedOwnedLocals` and populated BEFORE
    // `applyUsingVarBorrowPinInLambdas` runs (see the call site in `run()`).
    // Deliberately NOT `ld->becomesOwnedViaReassign` — measured (issue
    // #4314) that flag is stamped by `handleAssignment` as part of the MAIN
    // per-statement dataflow walk over the method body, which runs strictly
    // AFTER this fix's early lambda-body pre-pass; at the point this
    // predicate is consulted the flag is exactly as unset as
    // `ld->autoDropAtScopeEnd` was measured to be for #4286's own rejected
    // `enclosingFrameOwnedLocalBorrowSource` reuse — the identical
    // dataflow-timing trap, one level over. `collectReassignedOwnedLocals`
    // has no such dependency: it is a pure AST walk using `producerState`
    // (the same classifier `isOwnedTrackedLocalInEnclosingFrame` uses),
    // available at any point regardless of when it runs.
    //
    // Restricted to a `LocalSymbol` (an `owned` PARAMETER has no bare-
    // identifier reassignment shape of this kind reachable the same way —
    // out of scope here exactly as it is for #4286/#4304).
    bool isReassignedOwnedLocalInEnclosingFrame(sema::Symbol* sym);

    // fix #4314: populates `reassignedOwnedLocals_` — see that member's
    // declaration and `isReassignedOwnedLocalInEnclosingFrame` above for the
    // full rationale. A BOUNDED forward scan of `stmts` (this method's own
    // top-level body): recurses into every nested CONTROL-FLOW statement
    // list (if/elif/else, while, for, do…end, try/catch/finally, case arms —
    // the same statement-kind coverage `collectBodyLambdas` already
    // establishes as the completeness bar for this file), but deliberately
    // does NOT descend into any `LambdaExpr`'s own body: `AssignmentStmt` is
    // never embedded inside an expression in this grammar (only inside a
    // statement list), so the only way a lambda-interior reassignment could
    // reach this scan is by explicitly walking into `LambdaExpr::stmts` —
    // which this function does not do. A reassignment happening inside a
    // DIFFERENT lambda's own frame reassigning the SAME captured-by-
    // reference local is a separate, materially harder case (that lambda's
    // own frame is the one #4272's fenced reassignment arm, ~line 9518,
    // already governs) left to a follow-up issue rather than folded in here.
    void collectReassignedOwnedLocals(
        const std::vector<std::unique_ptr<ast::Stmt>>& stmts);
    // fix #4314: single-statement primitive `collectReassignedOwnedLocals`
    // above loops over — see that function's definition (Ownership.cpp) for
    // why this split mirrors `collectBodyLambdas`'s own base-case/loop shape.
    void collectReassignedOwnedLocalsStmt(const ast::Stmt& s);

    // fix #4321 (§28.3 / §28.6 / §28.9, v0.298): closes the sibling gap
    // #4314 itself documented as deferred — a captured local's DECLARATION
    // and REASSIGNMENT both live inside a DIFFERENT (outer) lambda's own
    // body, not this method's top-level statement tree, and only a lambda
    // nested inside THAT outer lambda aliases+disposes it:
    //
    //   var f := lambda() => do
    //     var a: Array<int>; a := new Array<int>(2);
    //     var inner := lambda() => do var b := a; b.Dispose(); end;
    //   end;
    //
    // `collectReassignedOwnedLocals(body)` is bounded to the METHOD's own
    // top-level `body` by design (see its declaration above) — `a`'s
    // reassignment lives inside `f`'s own `stmts`, one frame deeper, so it
    // is never found and `inner`'s alias-check retry sees an empty set.
    //
    // Called ONCE from `run()`, immediately after `collectReassignedOwnedLocals
    // (body)`, ADDITIONALLY reuses `collectBodyLambdas` (the SAME flattening
    // authority `applyUsingVarBorrowPinInLambdas` itself uses) to enumerate
    // every `LambdaExpr` reachable from `body` AT EVERY NESTING DEPTH —
    // `collectBodyLambdasExpr`'s own `LambdaExpr` case recurses into a found
    // lambda's body to collect further-nested lambdas too, so the flat list
    // already includes `inner` as well as `f`. For each lambda in that list,
    // scans ITS OWN top-level `stmts` with the UNCHANGED
    // `collectReassignedOwnedLocals` — so `f`'s own reassignment of `a` is
    // found by scanning `f->stmts` directly, and both scans feed the SAME
    // `reassignedOwnedLocals_` set `isReassignedOwnedLocalInEnclosingFrame`
    // already consults.
    //
    // SOUNDNESS OF ONE FLAT SET ACROSS FRAMES (deliberately NOT keyed per
    // lambda-frame): `reassignedOwnedLocals_` is keyed by `sema::Symbol*`,
    // one per DECLARATION, never by name. `isReassignedOwnedLocalInEnclosingFrame`
    // is only ever consulted with `rsym = ctx_.exprSymbol(*rid)` for an
    // identifier occurrence that SEMA has already resolved according to real
    // lexical scoping — so `rsym`'s own declaring scope is necessarily an
    // ANCESTOR of (or equal to) the frame the identifier occurs in; sema
    // cannot have resolved it to a symbol declared in a sibling or unrelated
    // lambda (that would be a name-resolution error, a different diagnostic
    // entirely, reported long before ownership analysis runs). So a lambda's
    // OWN locally-declared symbol can only ever be looked up from a scope
    // nested inside that lambda (itself or a lambda nested within it) —
    // membership in one flat set answers "was `rsym` reassigned to an owned
    // value anywhere within its own accessible lexical extent", which is
    // exactly the question this predicate needs answered, regardless of
    // which physical frame recorded it. No frame-keyed map is needed for
    // correctness; this mirrors #4314's own choice not to key
    // `everDischarged_` (Ownership_impl.hpp) per frame for the same reason.
    //
    // Deliberately does NOT touch `applyUsingVarBorrowPinInLambdaStmt`'s own
    // fenced `AssignmentStmt` arm (~line 9518, the #4272 mechanism) — that
    // arm updates `states_` DYNAMICALLY, scoped to the lambda currently being
    // walked, to answer a DIFFERENT, narrower question (is THIS identifier,
    // read from THIS SAME frame, currently Owned in `states_`); this function
    // is a parallel, independent STATIC fact-gathering pass that only ever
    // feeds `isReassignedOwnedLocalInEnclosingFrame`, so the two cannot
    // observe or corrupt each other's state.
    void collectReassignedOwnedLocalsInLambdaFrames(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);

    // fix #4304 (§28.3 "Captured owned bindings" / §28.6, v0.298): sibling of
    // `isOwnedTrackedLocalInEnclosingFrame` above, for an `owned` PARAMETER
    // captured by a lambda body rather than a local:
    //
    //   public static method Run(owned p: Array<int>): int
    //     var f := lambda() => do var b := p; b.Dispose(); end;
    //
    // `isOwnedTrackedLocalInEnclosingFrame`'s `dynamic_cast<sema::LocalSymbol*>`
    // returns null for a `ParameterSymbol` root and answers false outright —
    // an `owned` parameter has no `LocalDecl`/initializer to classify via
    // `producerState` in the first place.
    //
    // Answers via `symbolIsOwnedObligation` (Ownership_Checks.cpp; #3746) —
    // restricted HERE to its `ParameterSymbol` arm only
    // (`dynamic_cast<sema::ParameterSymbol*>` first; never falls through to
    // its `LocalSymbol` arm). That restriction is deliberate, not
    // incidental: `symbolIsOwnedObligation`'s `LocalSymbol` arm bottoms out
    // in `localIsOwnedObligation`, which is exactly the seed #4286 measured
    // and rejected for the identical reason `isOwnedTrackedLocalInEnclosingFrame`'s
    // own declaration comment documents above (`ld->autoDropAtScopeEnd` is
    // set only at the very END of `run()`'s main dataflow, well after this
    // fix's early lambda-body pre-pass runs, and reads false regardless for
    // an explicitly-`.Dispose()`d local) — calling `symbolIsOwnedObligation`
    // unrestricted would silently reintroduce that exact dataflow-timing
    // trap for a captured LOCAL while only fixing the PARAMETER axis.
    //
    // `symbolIsOwnedObligation`'s OWN `ParameterSymbol` arm
    // (`ps->modifier == "owned"`) has no such dependency: `modifier` is a
    // plain AST/symbol-table field set during parsing/sema, available
    // unconditionally from before `run()` even begins — so restricting to
    // that one arm carries none of the timing risk the unrestricted call
    // would. `out owned` is excluded by that same arm (§28.3/§22.3: the
    // caller's frame disposes an `out owned` value, not this one), matching
    // `isOwnedTrackedLocalInEnclosingFrame`'s own `LocalSymbol`-only
    // restriction for the sibling axis. // per §28.3, §28.6, §22.3, v0.298
    bool isOwnedParameterInEnclosingFrame(sema::Symbol* sym);

    // Issue #392 / §31.1: a returned bare catch-binding identifier
    // (`return ex;`) lets the in-flight exception instance escape the arm
    // whose body the runtime disposes it after — a use-after-free. Diagnoses
    // that direct form. Indirect returns through a holder local
    // (`var b := ex; return b;`) and returned closures capturing `ex` are
    // handled by the existing escape machinery, which `isCatchBorrow` /
    // `isEscapeBoundLocal` extend to recognize the catch binding as a source.
    void checkCatchBorrowEscapesOnReturn(const ast::Expr& e);

    // §31.1 / §17.12 (issue #1569, v0.182): the `throw` operand is consumed as
    // an OWNED value transferred to the runtime's exception machinery — so a
    // BORROWED class reference is not a valid operand: a catch-arm binding
    // re-thrown (`throw ex;`), a non-`owned` parameter, a field read, or `this`
    // each still has a live owner, and letting the runtime dispose it after the
    // arm is a use-after-free / double-dispose. `ownedArgSourceIsBorrow`
    // classifies the operand exactly as for an `owned` sink; when it is a
    // borrow, this diagnoses and directs to the bare re-raise `throw;`
    // (§31.2.4) or a fresh cause-chained instance (§31.4). A `new`/call, an
    // owned local/param transferred out, and a `move`d owned value are owned
    // producers and are not flagged. Called from the ThrowStmt handler
    // (`visitStmt`) and the ThrowExpr handler (`handleDischarge`), BEFORE the
    // operand's own discharge walk. // per §31.1, §17.12
    void checkThrowOperandNotBorrowed(const ast::Expr& operand);

    // fix #8802 (§31.1 *The throw operand*, v0.359): the LAMBDA-BODY LOCAL
    // half of the same rule. §31.1: "The operand is consumed as an owned
    // value under the ownership rules below, so a *borrowed* class reference
    // is not a valid operand." The rule names no scope; the METHOD body
    // rejects a borrowed operand through checkThrowOperandNotBorrowed, and a
    // closure body never reaches that arm (ownership's statement walks do
    // not enter a lambda body), so `throw b` of a closure's own borrowed
    // local compiled and core-dumped. The captured-borrow case is #8781's
    // and the captured-owned case is #7920's; this is the LOCAL one.
    //
    // The operand must be a bare read (peeling `!` per §17.8 and `move` per
    // §28.8.1) of a local DECLARED IN THE CURRENT LAMBDA BODY whose value at
    // the throw is a borrow on every path. The verdict is handed to
    // checkThrowOperandNotBorrowed itself (with the local's borrow state
    // installed in `states_` for that one call), so the closure body draws
    // the METHOD arm's diagnostic, at the method arm's position. Called from
    // the closure scan's ThrowStmt and ThrowExpr arms.
    // // per §31.1, v0.359
    void checkLambdaBodyThrowOperandNotBorrowed(const ast::Expr& operand);

    // fix #8802 (§31.1, v0.359): does the lambda-body local `ls` hold a
    // BORROW at the source offset `atOffset`? Every binding of the local
    // that precedes the offset (its `var` declaration and each plain
    // reassignment) is classified by `producerState` of the bound
    // expression -- the same first-cut classification the method body's own
    // `handleLocalDecl` seeds `states_` from -- and the local holds a borrow
    // only when EVERY such binding is a borrow. One-sided on purpose: an
    // owned binding makes the state ambiguous (the binding may be on a path
    // that does not reach the throw), and an ambiguous state is not a
    // borrow, so the check under-approximates and never rejects a program
    // the method body's dataflow would admit. The bindings are collected
    // with `forEachNestedStmt` (the one statement grammar) over the
    // lambda's own statements, which never crosses into a nested lambda.
    // // per §31.1, §28.3, v0.359
    bool lambdaBodyLocalHoldsBorrow(sema::LocalSymbol* ls,
                                    const ast::LambdaExpr& lam,
                                    std::uint32_t atOffset);

    // fix #8987 (§28.3, §28.9, §15.3, v0.359): an owned-consuming use of a
    // MOVE-ONLY local (an owning inline array or an owning-classified
    // choice, §15.3) that an ENCLOSING LAMBDA declares, written in a NESTED
    // lambda; true when it reported. The LAMBDA-BODY sibling of the METHOD
    // twin `reportMoveOnlyChoiceMoveInClosure` draws -- §28.3's "enclosing
    // body" of a nested closure IS the enclosing lambda's body. Same owner
    // resolution (`lambdaOwnerOfDeclaringLambda`), and the METHOD twin's own
    // diagnostic (`reportCapturedOwnedConsume(..., "transfer")`), so the two
    // scopes cannot drift apart in wording.
    bool reportEnclosingLambdaMoveOnlyConsume(const ast::IdentifierExpr& id,
                                               sema::Symbol* sym);

    // fix #8895 (§31.1, v0.359): the innermost ENCLOSING lambda whose own
    // source range declares `sym` (null when none does -- the symbol then
    // belongs to the method body, whose bindings live in `states_`).
    const ast::LambdaExpr* lambdaOwnerOfDeclaringLambda(sema::Symbol* sym);
    // Is `sym` a parameter of `lam`, or a local declared inside its source
    // range? False for a local without a known declaration position.
    bool lambdaDeclares(const ast::LambdaExpr& lam,
                        const sema::Symbol& sym) const;
    // Does a lambda in `value`, a nested one included, declare `sym`? Such a
    // binding is no capture of `value` (§39.1, *Provenance* clause 1).
    bool lambdaInDeclares(const ast::Expr& value, const sema::Symbol& sym) const;
    static std::optional<std::uint32_t> localDeclOffset(
        const sema::Symbol& sym);

    // fix #8895 (§31.1, v0.359): a COMPOSITE throw operand of a closure body
    // (a conditional expression's arm-meet). Every arm that names a
    // lambda-body local holding a borrow is installed as a borrow and the
    // METHOD arm's own predicate decides the shape.
    void checkLambdaBodyCompositeThrowOperandNotBorrowed(
        const ast::Expr& operand);

    // fix #8895 (§31.1, v0.359): the arms of a composite throw operand that
    // name a lambda-body local holding a BORROW at the throw.
    void collectLambdaBodyBorrowArms(const ast::Expr& e,
                                      std::uint32_t atOffset,
                                      std::vector<sema::LocalSymbol*>& out);

    // fix #8901 (§28.3 K3.13 marker economy / K3.8 throw operand, §31.1,
    // v0.359): `throw move x;` of a LOCAL or PARAMETER source is a redundant
    // marker -- the `throw` keyword already announces the ownership transfer.
    // SHARED by the method body (its `ThrowStmt` arm) and the closure body
    // (the closure scan), so the two cannot drift apart.
    void reportRedundantMoveOnThrowOperand(const ast::Expr& value);

    // §31.1 / §28.3.7 (axiom A5, v0.350; issue #7412, owner ruling "reading
    // 1"): the `throw` operand is consumed as an owned value passed to the
    // runtime's exception machinery -- a move OUT of the binding's scope -- and
    // "a `using var` ... cannot be moved out of, only borrowed from". So
    // `throw c;` (and `throw c!;`) over a `using var` binding is a compile
    // error whose remedy is to declare the exception with a plain `var`.
    // Returns true when it reported (the caller then skips the operand's
    // discharge, which would mark the pin disposed). `Dispose()` on a `using
    // var` is unaffected (it disposes in place, moves nothing, §28.6). Called
    // beside checkThrowOperandNotBorrowed from the ThrowStmt handler and the
    // ThrowExpr handler. // per §31.1, §28.3.7, A5
    bool checkThrowOperandNotUsingVar(const ast::Expr& operand);

    // §31.1 (issue #430): scan the constructor arguments of `ne` for a catch
    // borrow in a NON-OWNED parameter position. Returns the first catch-borrow
    // symbol found, or null. Only BARE identifier arguments are examined (value
    // projections like `ex.Message` are MemberAccessExprs and are skipped).
    // Owned-parameter positions are excluded to avoid double-reporting with the
    // existing #404 `checkOwnedArgSource` check. // per §31.1, §28.3
    sema::Symbol* catchBorrowAmongNonOwnedCtorArgs(const ast::NewExpr& ne) const;

    // §31.1 (issue #430): emit a §31.1 diagnostic when the NewExpr `ne` is in
    // an ESCAPING position (throw or return from a catch arm) and
    // `catchBorrowAmongNonOwnedCtorArgs` finds a catch borrow in a non-owned-
    // param argument. The escaping constructed object may store the borrow in
    // a field, leaving a dangling reference after the arm completes. Called
    // from the throw handler (`visitStmt`) and `handleReturn`. // per §31.1
    void checkCatchBorrowEscapesViaNewExpr(const ast::NewExpr& ne,
                                           SourceLocation loc);

    // §27.5 / §28.6 (#1217): true when `sym` is a plain `ref` or `out`
    // parameter (ParameterSymbol with modifier "ref" or "out", excluding
    // "out owned" — that is an ownership-transfer parameter and is already
    // handled by the owned-parameter escape machinery). A ref/out param is
    // stored as a pointer to the CALLER's stack frame; capturing it in a
    // closure that escapes the method produces a dangling pointer. // per §27.5
    bool isRefOutParam(sema::Symbol* sym) const;

    // fix #4709 (§27.5 / §28.3, v0.298/v0.307): true when `sym` is a PLAIN
    // (no `owned`/`ref`/`out`/`out owned`/`scoped` modifier — an EMPTY
    // ParameterSymbol::modifier) class/interface-typed PARAMETER of the
    // enclosing method. §28.3's closure-source-set rule: "a captured
    // borrowed local or parameter contributes that binding's source" — a
    // plain parameter's own source is "this call" (§22.3: "a plain
    // [function-typed] parameter ... is call-bounded"; the same call-bound
    // premise, applied here to a class/interface-typed borrow parameter
    // rather than a function-typed one), which a returned or field-stored
    // closure necessarily outlives. `scoped` is excluded because it is the
    // ONE route §28.14 admits for a captured borrow to outlive a call (a
    // `scoped` field store, under §28.14's own storage-bounded admission);
    // `owned`/`out`/`out owned` are excluded because they name a different
    // obligation, handled by the owned-capture leg
    // (`checkClosureEscapesOnReturn`'s §28.3 Owned leg) and `isRefOutParam`
    // respectively. Distinct from `isRefOutParam`: a ref/out param is a
    // dangling STACK pointer once the call returns; a plain borrow param's
    // hazard is that the closure may read the referent after the CALLER's
    // own borrow ends — no stack frame is at risk, but the source's
    // lifetime is equally bounded by the call.
    //
    // fix #4757 (§28.3, v0.307): restricted to a parameter of the BODY BEING
    // ANALYSED (`methodParamSet_`). A lambda's OWN parameter is a
    // `ParameterSymbol` with an empty modifier and (often) a class-typed
    // declared type, so without that gate `oa.Where(lambda(p) => p.Tag > 4)`
    // — `p` bound BY the lambda, nothing captured at all — was rejected as
    // an escaping capture. §28.3's closure bullet counts only "the free
    // bindings of every lambda nested in its body THAT RESOLVE OUTSIDE THAT
    // BODY"; a self-bound parameter resolves inside it and is re-bound per
    // invocation. `collectLambdaIdentifiers` is a raw identifier walk (its
    // own declaration says consumers disambiguate by resolving against
    // `states_`), so this predicate must do its own filtering — as
    // #2342/#2527 already settled for the §28.14 capture walk.
    bool isPlainBorrowParam(sema::Symbol* sym);
    // The same question about a parameter of a lambda. The caller has ruled out
    // the parameters of the closure it judges.
    bool isPlainBorrowParamOfALambda(const sema::Symbol& sym) const;

    // fix #8849 (§28.3 *Provenance* clause 1, v0.359): the PLAIN (borrowing)
    // PARAMETER of the analysed body that the captured binding `sym` is an
    // ALIAS of — nullptr when it is not one.
    //
    // §28.3 counts a captured binding by "that binding's source" (provenance
    // clause 1: "a captured borrowed local or parameter that binding's
    // source"), and §28.3's producers make an ALIAS a BORROW of its
    // initializer's root (§28.3.4: "Local-variable read `x` where `x` is
    // borrowed | Borrowed (source: same as `x`'s source)"; K3.13: "`var y :=
    // x;` … is a borrow"): `var b := w;` binds `b` to a BORROW of `w`, so a
    // captured `b` contributes `w`'s source. A plain (borrowing) parameter's
    // own source is "this call" — the premise `isPlainBorrowParam` reads —
    // and a returned closure necessarily outlives the call, so the alias
    // carries exactly the hazard the DIRECT capture has. The escape check
    // must see it: the direct leg answers about a captured PARAMETER, and an
    // alias resolves to a LOCAL, so the leg above never fires for it and the
    // alias's provenance was dropped on the way in.
    //
    // The declaration's value is read through a name, a member, an element, the
    // arms of a join, and a call, which lends from its receiver or its arguments
    // (§36.5, §36.6). A value-typed projection is a copy (§36.4).
    //
    // The alias must be a LOCAL of this body: a PARAMETER is the direct case
    // (`isPlainBorrowParam`), and a LAMBDA's own parameter resolves inside
    // the lambda and contributes no source (§28.3, v0.307, #4757).
    sema::Symbol* plainBorrowParamAliasSource(sema::Symbol* sym);
    // The plain parameter of this body whose borrow the captured binding `sym`
    // holds, itself included, or null (§39.1, provenance clause 1). A record, span,
    // choice or token local counts for every value it is assigned.
    sema::Symbol* capturedParameterBorrow(sema::Symbol* sym);
    // Whether a value of `type` holds a borrow at every instantiation of the body,
    // and whether it holds one at some (§3.6 rule 2).
    bool holdsBorrowAtEveryInstantiation(sema::TypeRef* type) const;
    bool holdsBorrowAtSomeInstantiation(const sema::TypeRef* type) const;
    // Visit each binding that a function value `value` yields captures, with the
    // identifier that names it at the sink: in a lambda, as the receiver of a
    // method reference, or through a function-typed local.
    void forEachSinkCapture(
        const ast::Expr& value,
        const std::function<void(const ast::IdentifierExpr&, sema::Symbol*)>& fn);
    // Visit the function values whose sets `value` carries: those it may yield, the
    // ones that an invocation of a function value yields, and the captured ones.
    // The second argument is the function-typed name at the sink that holds the
    // visited value, null for one written there.
    void forEachCarriedFunction(
        const ast::Expr& value,
        const std::function<void(const ast::Expr&, const ast::IdentifierExpr*)>& fn);
    // Every name that the body of `lambda` mentions.
    std::vector<const ast::IdentifierExpr*> namesInLambda(
        const ast::LambdaExpr& lambda) const;
    static std::string parameterCaptureText(const ast::IdentifierExpr& id,
                                            const sema::Symbol* captured,
                                            const sema::Symbol* parameter);
    bool reportParameterCaptureInCollection(const ast::IdentifierExpr& id,
                                            sema::Symbol* captured,
                                            const std::string& what);

    // §28.3 *Diagnostics* "The trust-admission report" (v0.307, #4605).
    // `trustFieldStoreCarrier` — is this borrow carrier one the report mode
    // names (the receiver, or a plain reference-typed parameter of this body)?
    // `reportTrustAdmission` — the single emission point for the mode; a no-op
    // unless `--report-trust-admissions` is set, which is what leaves the
    // default build's diagnostics unchanged.
    bool trustFieldStoreCarrier(const ast::Expr& e);
    // fix #7468 (§28.3 *Diagnostics* "The trust-admission report", v0.357):
    // the member-access arm of `trustFieldStoreCarrier` — does this member
    // read a class-typed BORROW (and not a method reference, an enum
    // constant, a value-typed read or a `static` member's always-live read)?
    bool trustMemberReadIsBorrowCarrier(const ast::MemberAccessExpr& ma);
    // fix #7468 (§28.3 *Diagnostics* "The trust-admission report", v0.357):
    // is this store's TARGET static storage (a static field or a static
    // property)? [K4.3] records no clause for a static-held borrow, so such a
    // store rests on no trust clause and the mode does not name it.
    bool trustStoreTargetIsStatic(const ast::Expr& target);
    // fix #7468 (§28.3 *Diagnostics* "The trust-admission report"; §28.11
    // *Borrowing collections* → *Storing a borrow*, v0.357): is this
    // collection element the source binding ITSELF (a plain parameter of this
    // body, or `this`/`base`) rather than a value read through one? A store
    // of such an element into a purely local collection is not reported; a
    // field-path-sourced element stays reported.
    bool trustCollectionElementIsSourceBinding(const ast::Expr& e);
    // fix #7468 (§28.3 *Diagnostics* "The trust-admission report"; §28.11
    // *Storing a borrow*, v0.357): does this read's TYPE carry a borrow? The
    // default is YES; only a type that is positively a value (a primitive, a
    // function type, a record or choice holding no borrow, an enum, a
    // declaration-less builtin on the closed value list) answers NO.
    bool trustReadTypeCarriesBorrow(const sema::TypeRef* rt);
    // fix #7468 (§28.11 *Storing a borrow*, v0.357): the positive escape
    // scan behind §28.11's local-collection exemption (see
    // `collectEscapingLocals` in Ownership_Checks.cpp). `EscapePos` is the
    // position an expression's value sits in: `Read` (read in place),
    // `Callee` (called), `Arg` (a plain or `scoped` argument of a call that
    // is not a collection store) or `Escape` (anything else).
    enum class EscapePos { Read, Callee, Arg, Escape };
    void collectEscapingLocals(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void collectEscapingLocalsStmt(const ast::Stmt& s);
    void collectEscapingLocalsExpr(const ast::Expr* e, EscapePos pos);
    void collectEscapingLocalsLambda(const ast::LambdaExpr& lam, EscapePos pos,
                                     const ast::Node* holder);
    void noteEscapeScanOccurrence(const ast::IdentifierExpr& id, EscapePos pos);
    const ast::Node* localOfThisFrameDecl(const ast::IdentifierExpr& id) const;
    bool escapeScanLocalHoldsClosure(const ast::IdentifierExpr& id,
                                     const ast::Node* decl) const;
    void reportTrustAdmission(Severity sev, SourceLocation loc,
                              const char* clause, const std::string& carrier);

    // §27.5 / §28.6 (#1217): reject a lambda stored to a FIELD or OUT-PARAM
    // (both escaping locations that outlive the method call) when the lambda
    // captures a ref/out parameter. The captured pointer is to the caller's
    // stack frame and is valid only for the duration of the call; storing
    // the closure in a field or through an out-param lets it outlive that
    // frame — a use-after-free. Called from handleAssignment AFTER the
    // existing checkBorrowStoreEscape, so it fires ONLY when the target is a
    // field or out-param (field = any MemberAccessExpr or bare FieldSymbol
    // identifier; out-param = the "p := …" assignment through an out/ref
    // parameter that is itself the destination). // per §27.5, §28.6
    void checkRefOutLambdaCaptureOnStore(const ast::AssignmentStmt& as);

    // fix #6630 / #6634 (§28.3 *Announcement-erasing positions (the sink
    // rule)*, §9.4, v0.340): the receiver-capture leg of the sink rule. A
    // lambda literal (directly, or as an arm of a conditional) that captures
    // the receiver of this instance body has a non-empty source set, so it
    // may not be stored in a field, a property or indexer, any collection, or
    // through an `out`/`ref` parameter, nor returned from the method. Returns
    // the capturing identifier (`this`, `base`, or the implicit-`this` member
    // name) of the first such lambda in `e`, or null.
    const ast::IdentifierExpr* receiverCaptureIn(const ast::Expr& e) const;
    // fix #6767: the same search without the receiverCarriesBorrowForSink
    // gate (a generic record's per-instantiation leg).
    const ast::IdentifierExpr* findReceiverCapture(const ast::Expr& e) const;
    // fix #6767 (§9.4, §3.6 rule 2, v0.359): the receiver-capture leg at one
    // sink `e` (`what` names it). A receiver that carries a borrow at its
    // declaration is rejected here; a GENERIC record's is recorded as a
    // GenericReceiverCaptureObligation, decided at each instantiation.
    // fix #9710: also rejects a lambda that captures a borrowed pattern
    // binding (findBorrowedPatternBindingCapture), receiver or not. Returns
    // true when it reported.
    bool checkReceiverCaptureAtSink(const ast::Expr& e,
                                    const std::string& what);
    // The same for one function value, which `holder` names at the sink.
    bool checkReceiverCaptureOf(const ast::Expr& e,
                                const ast::IdentifierExpr* holder,
                                const std::string& what);
    // fix #9710 (§19.3, §35.5, §28.3.8 provenance clause 1, v0.360): true
    // when `sym` is a `case` pattern binding that is a BORROW — every binding
    // the construct does not transfer into (isOwningMatchTransferredArmBinding
    // is the complement) whose type carries a borrow: a class or interface
    // reference (a declaration-less builtin class included), or a move-only
    // value payload the match does not transfer
    // (`borrowOnlyMoveOnlyArmBindings_`). §35.5: "for borrow-bearing and
    // owning choices, class-typed payload bindings are borrows". A bare
    // type-parameter binding is not judged here, nor a borrow-bearing record,
    // span or choice binding, whose carried sources the §9.7 legs judge.
    bool isBorrowedPatternBinding(const sema::Symbol* sym) const;
    // fix #9710: the pattern-binding twin of findReceiverCapture — the first
    // identifier, in a lambda literal standing at `e` (directly, as an arm of
    // a conditional, or as an expression arm of a `case`), that reads a
    // borrowed pattern binding declared OUTSIDE that lambda; or null.
    const ast::IdentifierExpr* findBorrowedPatternBindingCapture(
        const ast::Expr& e) const;
    // fix #6767: does the constructed record type `inst` (a Named TypeRef
    // whose genericArgs are the instantiation's) hold a borrow — the
    // receiverCarriesBorrowForSink walk, under the instantiation's
    // substitution.
    bool recordInstantiationCarriesBorrow(const sema::TypeRef* inst) const;
    // True when the receiver's `this` carries a borrow the sink rule judges:
    // a class or interface receiver, or a borrow-bearing record or choice
    // (§9.7, §35.4). A borrow-free value receiver's copy contributes nothing
    // (§9.4, v0.340).
    bool receiverCarriesBorrowForSink() const;
    // The same walk, for an ARBITRARY receiver type — the §28.14 admission
    // reads the receiver of an EXTENSION member, whose receiver is the
    // extended value (§26.7) and is not the sink rule's receiver.
    bool receiverCarriesBorrowForSink(sema::TypeSymbol* rt) const;
    bool receiverIsMoveOnlyChoice() const;
    // The move-only (owning-classified, §35.4) reading of an arbitrary
    // receiver type.
    bool choiceIsMoveOnly(sema::TypeSymbol* rt) const;
    // fix #9293 (§9.4 *The receiver value is fixed at the call*, §27.6,
    // §28.14, v0.361): true when the capture of the receiver contributes
    // NOTHING to a closure's source set — a VALUE-KIND receiver whose type
    // holds no borrows. §27.6: the instance is captured "by copy for
    // value-shaped receivers"; §9.4: "The capture contributes to the closure's
    // source set exactly what a captured local of the receiver's type
    // contributes: nothing where the type holds no borrows … so such a closure
    // is capture-free". A class- or interface-typed receiver is captured BY
    // REFERENCE — a borrow of the caller's object — and contributes its
    // source, so the closure stays capture-bearing.
    //
    // fix #9293 fix-forward 2 (§9.4 "For a generic value kind both counts are
    // read at each instantiation (§3.6 rule 2)", §9.7, v0.361): the verdict
    // is THREE-valued. A generic record receiver whose type-parameter-typed
    // storage would hold a borrow at a reference substitution is neither
    // capture-free nor capture-bearing at its declaration: its verdict is
    // each instantiation's. It is PerInstantiation when every instantiation
    // that can reach the closure is named in this compilation — a member of
    // a local record that is not `public` (§2.8.1: `internal` "is closed by
    // compilation"), or a non-`public` extension member over such a record —
    // and capture-bearing otherwise: an instantiation formed in an importing
    // module, or one an imported generic forms without this compilation
    // naming it, is never judged here (the #6767 cross-module residual).
    enum class ScopedReceiverCapture { Free, Bearing, PerInstantiation };
    // fix #10474 (§27.6, §9.4, §28.14, v0.361): not const — the extension
    // arm asks receiverCaptureContributesSource, which is not const.
    ScopedReceiverCapture scopedReceiverCaptureReading();
    // fix #9293 fix-forward 3 (§9.7, §35.4, §28.9, §28.14, v0.361): does a
    // value of type `t` hold a borrow — the reading every §28.14
    // receiver-capture judgement uses (the declaration's, each
    // instantiation's, the flag an exporting module ships, the importer's).
    // FAIL-CLOSED: true unless `t` is positively a type that holds none, so
    // every class-kind type counts — a built-in collection, `StringBuilder`,
    // `Object`, an interface, a user class — at any depth of a record's
    // storage, a choice's payloads or an inline array's element. It also
    // answers true wherever fix-forward 2's two §9.7 walks did.
    bool scopedCaptureTypeHoldsBorrow(const sema::TypeRef* t) const;
    // Its recursive worker: `path` holds the record and choice refs on the
    // current descent, `env` substitutes the bare parameters `ft` mentions.
    bool scopedCaptureTypeHoldsBorrowImpl(
        const sema::TypeRef* ft,
        std::unordered_set<const sema::TypeRef*>& path,
        const common::RecordSubstEnv* env, int depth) const;
    const sema::TypeRef* scopedAdmissionReceiverHead_ = nullptr;
    bool scopedAdmissionMemberExported_ = false;
    // Records the PerInstantiation verdict's obligation for the closure whose
    // receiver capture is `cap` (the `this`/`base` identifier, or the bare
    // method group).
    void recordScopedAdmissionObligation(const ast::IdentifierExpr& cap);
    // Reports the sink-rule rejection for a receiver capture at `site`
    // (`what` names the position, e.g. "returned from the method").
    void reportReceiverCaptureAtSink(const ast::IdentifierExpr& id,
                                     const ast::IdentifierExpr* holder,
                                     const std::string& what);
    // §39.1, *Function-typed holders*: "any collection slot" and an inline-array
    // slot admit "a capture-free value" only. Judges the function values that `e`
    // itself stores in such slots: the elements of a literal, the arguments of a
    // storing method and the `fill` argument of an `Array`.
    void checkFunctionValueSlots(const ast::Expr& e, bool fromLambdaBody = false);
    // The same for `a[i] := f`.
    void checkFunctionValueSlotStore(const ast::AssignmentStmt& as,
                                     bool fromLambdaBody);
    // Reports `value` when it is a function value whose source set is not empty
    // (§39.1, *Provenance*). `what` names the slot.
    bool refuseFunctionValueInSlot(const ast::Expr& value, const std::string& what,
                                   bool fromLambdaBody);
    // The method `callee` names when it stores its arguments in the slots of a
    // built-in collection, else empty.
    std::string_view functionSlotStoreMember(const ast::Expr* callee) const;
    bool isCollectionSlot(const ast::Expr& target) const;
    std::unordered_set<const ast::Expr*> slotValuesRefused_;
    // The assignment channel: a field / property / indexer / collection-slot
    // store, or a write through an `out`/`ref` parameter.
    void checkReceiverCaptureOnStore(const ast::AssignmentStmt& as);

    // §9.7: true when `rt` is a record type that holds at least one
    // borrow-carrying field of a non-runtime-managed type (a class/
    // interface reference field, an inline array of reference elements,
    // or another borrow-bearing record). String/function/boxed and
    // value-typed fields do not make a record borrow-bearing. STATIC
    // fields are excluded (§9.2's "static members are ignored" exemption,
    // reused here). // per §9.7, #1611
    bool isBorrowBearingRecord(const sema::TypeRef* rt) const;

    // §9.7, the static-field bullet: is `e` the null-source form of a record or
    // choice value (`null`, `CancellationToken.None`, a payload-free case, or a
    // construction)? "A null-source value holds no reference of any kind", at
    // any depth. A value read back from a local, a parameter or a field is not
    // recognised.
    bool isNullSourceExpr(const ast::Expr& e);
    bool typeHoldsReference(
        const sema::TypeRef* t, const common::RecordSubstEnv* env,
        std::unordered_set<const sema::TypeSymbol*>& path) const;

    // §30.1 / §9.7 (v0.179, #1438/#1448): true when `rt` is borrow-bearing for
    // the async-signature and across-suspension rules — a user borrow-bearing
    // record (isBorrowBearingRecord, above) OR a builtin span *view* over an
    // Array / OwningBuffer (`ArraySpan` / `ReadOnlyArraySpan`, stdlib §4.15;
    // `Span` / `ReadOnlySpan`, stdlib §4.14 — each carries a borrow of its
    // backing reference-typed store, but has no user Record TypeDecl so the
    // predicate above misses it). The stdlib-certified `CancellationToken`
    // (§30.8, the single enumerated exception) is a value builtin with no
    // Record decl and is not in the span list, so it is correctly NOT flagged;
    // likewise the string-backed span `ReadOnlyStringSpan` (string is
    // runtime-managed, §9.7). // per §30.1
    // §15.1.2: an inline array without `owned` over a class, an interface or a
    // value that holds borrows.
    bool isBorrowBearingInlineArray(const sema::TypeRef* rt) const;
    // An inline array that holds borrows counts as such a record.
    bool isBorrowBearingRecordOrSpan(const sema::TypeRef* rt) const;

    // §35.4 / §9.7 (v0.220, #2180): true when `rt` is a BORROW-BEARING choice
    // (its §35.4 classification — any case has a plain borrow-carrying payload
    // field). §9.7 (v0.220): "Borrow-bearing choices are subject to every rule
    // of this section, with 'record' read as 'record or choice' throughout" —
    // including the closure-capture escape bullet. isBorrowBearingRecordOrSpan
    // is false for a choice (a choice is not a record or a span view), so the
    // capture-escape legs OR this in to cover the choice CARRIER axis. Wraps the
    // shared classifier common::classifyChoiceType (the same §35.4 authority the
    // sendability, disposal-codegen, and lint paths consult), so a value-like or
    // owning choice is correctly NOT flagged here. // per §35.4, §9.7 (v0.220)
    bool isBorrowBearingChoice(const sema::TypeRef* rt) const;
    // The same with a payload of an unbound type parameter not counted: §9.7 reads
    // no bullet at the declaration, only at each instantiation.
    bool isBorrowBearingChoiceHere(const sema::TypeRef* rt) const;

    // §9.7's COLLECTION bullet / §28.11 *Value-copy members* (fix #6468,
    // v0.338) — the CONSTRUCTION channel of the same store rule that
    // checkCollectionBorrowStoreEscape enforces at `.Add`/`Insert`/
    // indexer-set and checkBorrowStoreEscape at a direct assignment.
    //
    // The two existing checks read the RHS/argument's own TYPE. A shape
    // (i) COPY has no borrow-bearing type of its own — its result is an
    // `Array<T>` / `Dictionary<K,V>` — so neither reaches it, and every
    // construction form slipped past: the collection literal (§15.4,
    // judged "element by element"), the inline array's `ToArray` (§15.1),
    // range slicing (§15.6) and the other §28.11 shape-(i) materializers
    // (`Sorted`, `Reversed`, `Slice`, `Split`, `ToSet`, `ToDictionary`, …).
    // §28.11 states a copy's destination is "the field, collection or
    // return slot it is placed in" and judges it "as a store of each
    // placed value into the destination", so the check belongs where the
    // destination is already classified.
    //
    // `dest` is the CALLER's already-computed destination class, reused
    // verbatim so this channel and checkBorrowStoreEscape cannot drift:
    // the field and out/ref-param cases are the positions that provably
    // outlive every local of this frame, and the `targetLocal` case defers
    // to the same `localDepth_` declaring-block comparison every sibling
    // uses. Each diagnostic is located at the PLACED VALUE that carries the
    // borrow, not at the whole RHS, so the caret names the offending element.
    // `dest` is the assignment TARGET, consulted for the destination's own
    // type: a collection literal "has no standalone type" (§15.4) so its
    // `exprType` is null and the family's gate must read the annotation that
    // supplies the target type instead.
    //
    // §9.7's collection bullet admits NO trust residual for a value type
    // that holds borrows — "the store admits no trust residual for a
    // record-carried borrow" — so a borrow-bearing RECORD / CHOICE / SPAN
    // element is rejected on the destination ALONE (mirroring the
    // `kind == RecvKind::Escapes` record leg of
    // checkCollectionBorrowStoreEscape, likewise source-independent). A
    // CLASS / INTERFACE element type is §28.11's own store rule with its
    // residual: parameter-, receiver- and field-sourced elements are
    // ADMITTED, and only an element whose borrow source is a scope-bound
    // binding of this frame is rejected. isNullSourceExpr
    // exempts the §9.7 null-source form in both
    // regimes. // per §9.7, §28.11, v0.338
    bool checkCollectionCopyStoreEscape(
        const ast::Expr& rhs, const ast::Expr& dest, bool destOutlivesFrame,
        sema::LocalSymbol* targetLocal, EscapeScope scope);

    // The construction forms §28.11 *Value-copy members* names as copies
    // into the destination — its closing sentence: "An inline array's
    // `ToArray` (§15.1), range slicing (§15.6) and a direct
    // `FromCollectionLiteral` call are shape (i)'s copies; a collection
    // literal is judged element by element (§15.4)." Returns the element
    // expressions a construction places into its destination, or an empty
    // vector when `e` is not one of those forms.
    //
    // A collection literal yields its own elements (§15.4's element-by-
    // element judgement, for both the sequence form and the dictionary
    // literal's key AND value positions — §15.4 makes the key position of
    // a borrowing `Dictionary<K,V>` a borrowing position). A shape-(i) copy
    // yields the elements it copies, which §28.11 sources from "its
    // receiver, from each argument that is a collection, span or
    // `IEnumerable`": the copy's placed values are judged by the SOURCE
    // collection's own element borrows rather than re-derived from the
    // result.
    //
    // Every shape is keyed on a NAME — `isBuiltinOwnedMaterializerCall`
    // for the §28.11 materializers, which itself requires that sema
    // resolved NOTHING (the premise that makes the member a builtin) — so
    // no user member can be misread as a construction. Returns an empty
    // vector — never a guess — for a shape it does not recognize. // per
    // §15.4, §28.11
    std::vector<const ast::Expr*> collectionCopyPlacedValues(
        const ast::Expr& e) const;

    // §41.1 *Storing a borrow*, clause 2: a borrow of a binding of this body may
    // not be stored in a collection that escapes the method. The sources of the
    // elements that a collection value holds, read where the value is built or
    // copied, or from the local that holds the collection.
    void collectStoredSources(const ast::Expr& value,
                              std::vector<sema::Symbol*>& out, bool copied);
    // What the variable of `loop` borrows, by the default-iteration row of §41.1:
    // an owning collection, or what a borrowing one holds.
    BorrowSources loopElementSources(const ast::ForStmt& loop);
    // A call of an iterator with a `yield return` of a fresh owned value, which
    // the enumerator disposes on its next advance (§29.2).
    bool enumeratorOwnsElements(const ast::Expr& iterable) const;
    bool isEnumeratorOwnedLoopVariable(const sema::Symbol* sym) const;
    void collectElementSources(const ast::Expr& element,
                               std::vector<sema::Symbol*>& out);
    bool mayCarryBorrowInSlot(const sema::TypeRef* type) const;
    void noteStoredValues(sema::LocalSymbol* local, const ast::Expr& value);
    void noteStoredValues(const ast::AssignmentStmt& as);
    void noteStoredValues(const ast::CallExpr& call);
    // Whether `e` is a call, a construction, an operator or an indexer read that may
    // store one of its operands: it is also given an object to keep it in.
    bool mayStoreOperand(const ast::Expr& e) const;
    // `copied`: `element` is a sequence whose elements are stored, one by one.
    void addStoredValue(const ast::Expr& collection, const ast::Expr& element,
                        bool copied = false);
    // `destination` is the type of the slot that `value` leaves to.
    bool checkStoredValuesLeave(const ast::Expr& value, std::string_view how,
                                const sema::TypeRef* destination);

    // §30.1 (v0.179, #1438): an `async` method / async iterator may not declare
    // a parameter, result, or (for an async iterator) element type that is a
    // borrow-bearing record (isBorrowBearingRecordOrSpan). An async method
    // captures its parameters into a heap state-machine frame that outlives the
    // synchronous call and lives until the task settles, so a captured borrow
    // has no stack frame whose unwinding bounds it. Runs once per body at the
    // top of run(), gated on `isAsync_`. `CancellationToken` is exempt (handled
    // by the predicate). // per §30.1
    void checkAsyncSignatureBorrowBearing(
        const std::vector<sema::Symbol*>* paramSyms,
        const ast::Type* returnType);

    // §30.1 / §29.4 (v0.179, #1448): a local of borrow-bearing-record type
    // whose live range crosses a suspension point (`await`, `await using`,
    // `await for`, or `yield return` in an iterator) is rejected unless every
    // borrow it carries has a frame-resident source — an owned local, a
    // `using var`/`await using var`, or an `owned` parameter of the same body
    // (locations the state-machine frame itself owns, which therefore survive
    // every suspension). A caller-side source (a plain parameter, `this`, a
    // field through `this`, or an enclosing capture) does not qualify: its
    // owner may dispose it while the frame is suspended. Runs a source-order
    // walk over the body; gated on `isAsync_ || sawYield_`. // per §30.1, §29.4
    void checkBorrowBearingLocalsAcrossSuspension(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);

    // Info recorded at a borrow-bearing-record local's declaration for the
    // across-suspension check. `frameResident` is computed once from the
    // initializer's borrow source (an owned/using/owned-param source survives
    // suspension). // per §30.1
    struct SuspCandidate {
        std::string_view name;
        bool frameResident = false;
    };
    // Helpers for checkBorrowBearingLocalsAcrossSuspension. `walkSuspStmts`
    // takes raw statement pointers so a nested body, a `do…end` block, or a
    // single catch-arm body can all be walked through the one function.
    void walkSuspStmts(
        const std::vector<const ast::Stmt*>& stmts,
        std::unordered_map<const sema::Symbol*, const ast::Node*>& crossed);
    void reportSuspCross(const sema::Symbol* sym, const ast::Node* suspNode);
    // §30.7 (v0.184, #1677): report an `await using var` binding held live
    // across a `yield return` whose static type has no synchronous disposal
    // fallback (a no-destructor IAsyncDisposable class such as `TaskScope`, or
    // an interface type). Emitted at the yield, naming the binding. // per §30.7
    void reportAwaitUsingYield(std::string_view name,
                               const ast::Node* yieldNode);
    // True when `init`'s borrow source is a frame-resident owner (per §30.1).
    bool suspSourceIsFrameResident(const ast::Expr& init);
    // Collect the identifiers read anywhere in `e` (no descent into lambdas).
    void collectReadIdentifiers(
        const ast::Expr* e,
        std::vector<const ast::IdentifierExpr*>& out) const;
    // True when `e` (recursively, no lambda descent) contains an `await`.
    bool exprContainsAwait(const ast::Expr* e) const;
    // True when any statement in `stmts` (recursively, incl. nested blocks) is
    // a suspension point: an `await` expr, an `await using` decl, an `await
    // for` loop, or a `yield return`. // per §30.1, §29.4
    bool blockContainsSuspension(
        const std::vector<std::unique_ptr<ast::Stmt>>& stmts) const;
    // The per-body candidate map + de-dup set for the across-suspension walk.
    std::unordered_map<const sema::Symbol*, SuspCandidate> suspCands_;
    std::unordered_set<const sema::Symbol*> suspInScope_;
    std::unordered_set<const sema::Symbol*> suspReported_;
    // §30.7 (v0.184, #1677): `await using var` bindings currently in scope whose
    // static type has no synchronous disposal fallback (symbol → binding name),
    // and the per-binding de-dup set for the across-`yield return` reject. // per §30.7
    std::unordered_map<const sema::Symbol*, std::string_view>
        awaitUsingYieldInScope_;
    std::unordered_set<const sema::Symbol*> awaitUsingYieldReported_;

    // Find the identifier at the root of a chain like `x.f.g[i].M(...)`.
    // Returns null if the root isn't a bare identifier.
    const ast::IdentifierExpr* identifierRoot(const ast::Expr& e);

    // fix #4948 (§17.4, §17.8, §28.3 producer table, v0.307): `identifierRoot`
    // that ALSO peels the two source-preserving operators, `x as T` and the
    // postfix `x!`, at any depth of the chain — so `(x as W)!.Self()` roots at
    // `x`. Neither operator is a new source (§28.3: `x as T` is "Borrowed
    // (source: same as `x`'s source …; `x` itself if `x` is owned)"; §17.8: `x!`
    // carries `x`'s ownership state and source). Deliberately a SEPARATE entry
    // point rather than a change to `identifierRoot`: its 24 callers include
    // three that treat "no root" as the conservative answer (§30.1 frame
    // residence, §28.14 scoped admission, §28.14 reachability), where a peel
    // would ADMIT programs, so it is used only at the escape checks #4948
    // measured as heap-use-after-frees. Caller beware: `x!` over an OWNED bare
    // identifier is the owned value itself (a move-out at a return), not a
    // borrow of it — see `isBangOverBareIdentifier`.
    const ast::IdentifierExpr* identifierRootThroughCastBang(
        const ast::Expr& e);
    // fix #4948: strip `x!` and `x as T` layers off the TOP of `e` only.
    // Returns `e` itself when there is none.
    static const ast::Expr* peelTopCastBang(const ast::Expr* e);
    // fix #4948 (§17.8): true iff `e` is one or more postfix `!` directly over
    // a bare identifier (`x!`, `x!!`). Such a value has `x`'s own ownership
    // state — an owned `x!` is `x` — so return-site borrow checks leave it to
    // the bare-identifier path exactly as they leave `x`.
    static bool isBangOverBareIdentifier(const ast::Expr& e);
    // fix #4948 (§28.3 K7.2/K2.2, §17.4, §17.8, v0.307): the return-borrow
    // root set. Walks `identifierRoot`'s chain arms plus `x as T` and `x!`,
    // and FANS OUT at `??` (both operands can be the returned value), so
    // `((x as W) ?? g).Self()` yields `x` and `g`. Each root carries HOW it
    // was reached: kRootTop (only `!` / binding atoms — the pre-#4948 single
    // root, whose verdict is unchanged), kRootCoalesceOperand (a `??` operand
    // reached without a deriving step — for an owned plain local a borrow
    // ARM of the `??`, fix #4959, §28.3 `a ?? b` row), or kRootDerived
    // (through member / call / index / `as`).
    static constexpr int kRootTop = 0;
    static constexpr int kRootCoalesceOperand = 1;
    static constexpr int kRootDerived = 2;
    void collectReturnBorrowRoots(
        const ast::Expr& e, int how,
        std::vector<std::pair<const ast::IdentifierExpr*, int>>& out);

    // §28.3 join. Per the spec the join is asymmetric: matching states
    // carry forward (with their auxiliary data, e.g. Owned's discharge
    // obligation), but mismatched owned-vs-borrowed is rejected (the
    // spec's "silently demoting an owned obligation to a borrowed state
    // at the join would leak the resource"). Mutates `into` in place.
    //
    // `emitClash` controls whether the owned-vs-borrowed mismatch reports
    // a diagnostic. It is true for the CFG merge-block meet (reproducing
    // the old branch-join diagnostic) and false for the synthetic meet at
    // the function exit used only to derive the end-of-method
    // undischarged-owned state (the old walker never met at exit, so
    // emitting there would introduce a new diagnostic — O3a forbids that).
    //
    // Slice O3b: `unionKeys` controls the domain. When false (the if/elif/
    // else merge), only locals present in `into` are met — a local declared
    // inside one branch is out of scope after the merge and is dropped.
    // When true (the loop back-edge and zero-trip skip merges), locals
    // present in only one operand are carried into the result, preserving a
    // §28.3 discharge obligation that exists on one incoming path but not
    // the other (the zero-trip leak case). The carried-in state is the
    // operand's state met against "absent" — Owned/Uninitialized survive so
    // the end-of-method / read checks still see the hazard.
    void joinInto(std::unordered_map<sema::Symbol*, LocalOwnership>& into,
                  const std::unordered_map<sema::Symbol*,
                                           LocalOwnership>& other,
                  SourceLocation joinLoc, bool emitClash = true,
                  bool unionKeys = false);

    // Slice O3a/O3b CFG driver: run the forward dataflow over `cfg`,
    // seeding the entry block with `entry`. Loops are iterated to a
    // fixpoint (O3b): the back-edge and the zero-trip header→after skip
    // edge participate in the meet, so the analysis is sound for the
    // never-executed loop path (§28). Returns the meet of all states
    // reaching the CFG exit (used as the end-of-method undischarged-owned
    // check). Diagnostics for reads/moves/disposals and branch-join
    // clashes are emitted on the single final (non-suppressed) pass.
    //
    // §28.8.1 (#867): the returned FlowState also carries the field-moved-from
    // facts merged over every path reaching exit (OR-over-paths), which run()
    // reads for the field-restoration check.
    FlowState runDataflow(const flow::CFG& cfg, const FlowState& entry);

    // §28.8.1 (#867): merge `other`'s field-moved-from facts into `into` with
    // OR-over-predecessors — a field moved-from on ANY incoming path is
    // moved-from at the join (restored only when restored on ALL paths). A
    // field absent from one operand is treated as RESTORED (false) on that
    // path: a field that was never moved on a path is not moved-from there.
    void joinFieldsInto(FieldMovedFrom& into, const FieldMovedFrom& other);

    // Process one CFG block's straight-line statements, mutating
    // `states_` (which the caller has set to the block's entry state).
    void processBlock(const flow::CFGBlock& block);

    // fix #3591 (§21.1, v0.286): widened from `const ast::LocalDecl&` to
    // `const ast::Node&` — the body only ever compares `ls->decl == &ld` by
    // pointer identity, never reads a LocalDecl-specific field, so admitting
    // a `LocalConstDecl` (or any other decl-anchor node, e.g. a `BindClause`)
    // is safe by construction; every existing call site passes a
    // `LocalDecl&`, which upcasts implicitly, so this is source-compatible.
    sema::LocalSymbol* findLocalSymbol(const ast::Node& ld) const;

    // §29.2 (#834): seed the iteration variable of `fs` as Owned at the loop
    // body entry when its iterable resolves to an owning enumerable, so the
    // §28.3 discharge check rejects an undischarged iteration variable.
    void seedOwnedIterVar(const ast::ForStmt& fs);

    // §29.2 (#834): true when `fs`'s iterable has static type
    // `IOwningEnumerable<T>` / `IOwningAsyncEnumerable<T>` (owning iteration).
    bool iterableIsOwningEnumerable(const ast::ForStmt& fs);

    // §29.2 (#834): the LocalSymbol ExprTypecheck created for `fs`'s iteration
    // variable (its `decl` is `&fs`); null when none exists.
    sema::LocalSymbol* findForLoopVarSymbol(const ast::ForStmt& fs);

    LocalOwnership* lookupState(std::string_view name);

    // fix #5267 (§28.3, v0.313): true when the tracked symbol `sym` is the
    // binding the identifier `id` resolves to (sema's exprSymbol). Falls back
    // to a name match only for an UNRESOLVED reference, so a shadowing local
    // is never confused with an enclosing owned parameter of the same name.
    bool refersTo(const sema::Symbol* sym, const ast::IdentifierExpr& id) const;

    // fix #5252 (§28.3, v0.313): the state of the binding `id` actually
    // resolves to (sema's exprSymbol), falling back to the by-name
    // `lookupState` only when that symbol is untracked. `lookupState` scans
    // the unordered `states_` for the FIRST symbol with a matching name, so
    // once an inner block declares a same-named local (`do var value := 5;
    // end;`) it can answer with the shadowing local's state instead of the
    // outer binding's.
    LocalOwnership* lookupStateFor(const ast::IdentifierExpr& id,
                                   sema::Symbol** keyOut = nullptr);
    // An owned local or parameter, read without `move`. // per §36.3
    bool namesOwnedBinding(const ast::IdentifierExpr& id);

    void markDisposedByName(std::string_view name, SourceLocation loc,
                            const ast::IdentifierExpr* id = nullptr);

    // fix #4246 (§28.3 / §28.6, v0.298): stamp `id` (an explicit
    // `.Dispose()`/`?.Dispose()` receiver) with `disposeReclaimsReassigned-
    // Borrow` when the dataflow's OWN current state for this local is
    // Owned — MUST be called before the caller transitions that state via
    // `markDisposedByName` (this reads `states_` as it stands at the call
    // site, not after). See IdentifierExpr's field comment for why this is
    // a per-occurrence fact rather than a per-declaration one.
    void markExplicitDisposeReclaimIfReassignedBorrow(
        const ast::IdentifierExpr& id);

    // `nullsSourceSlot` (fix #5427, §28.3 K7.4, v0.313) is the caller-side
    // promise that codegen NULLS the source's slot at this transfer, which is
    // what makes the null-guarded §28.3 method-end auto-drop per-path (K7.4:
    // "scope-end disposal per-path") instead of a double-free. Only two shapes
    // may pass true — the owned-FIELD store
    // (handleOwnedFieldAssignment, #5218 / #5274's
    // `nullTransferredOwnedLocalSlot` under `isOwnedFieldStoreTarget`) and the
    // `owned`-ARGUMENT transfer (#1918's `transferredOwnedArgSlots` in
    // buildOrderedArgs). It only matters for a PARAMETER source; a local's
    // K7.4 treatment is unchanged. DENY BY DEFAULT: every other call site leaves
    // it false, so a parameter with any non-nulling discharge keeps the §28.3
    // reject rather than being admitted on the strength of one nulling store.
    void markMovedByName(std::string_view name, SourceLocation loc,
                         const ast::IdentifierExpr* id = nullptr,
                         bool nullsSourceSlot = false);

    // §22.3 (v0.169, #1348): true when `e` is a NAMED OWNED BINDING — a bare
    // identifier (other than `this`/`base`) resolving to a tracked owned local
    // or `owned` parameter currently in the Owned state, so passing it into an
    // `owned` sink leaves the binding moved-from. This is the SOLE argument
    // form on which the call-site `owned` marker (`M(owned x)`) is REQUIRED;
    // every other owned-value form (a `new` expression, a call returning
    // `owned T`, an operator result, a `move obj.f`) is a *fresh producer* that
    // invalidates no live binding and stays unmarked. Reuses the existing
    // moved-from state tracking rather than re-classifying the expression.
    // fix #3751: see setEnclosingCtor above.
    const sema::ConstructorSymbol* enclosingCtor_ = nullptr;
    // fix #6630 / #6634: see setReceiverType above.
    sema::TypeSymbol* receiverType_ = nullptr;
    // fix #10474 (§27.6, §9.4, §28.14, v0.361): see setReceiverCaptureScope
    // above. The analysed body's EXTENSION block (null for a declared
    // member's body) — its TARGET type is the receiver's type; and whether
    // the §27.6/§9.4 capture-freedom question is asked for this body at all.
    const ast::ExtensionDecl* receiverExtension_ = nullptr;
    bool receiverCaptureAsked_ = false;
    // fix #6767: see setReceiverMemberName above.
    std::string receiverMemberName_;
    // fix #9053: see setGenericScope above — the owning-collection
    // element-category question's own generic scope.
    const std::vector<ast::GenericParam>* genericScopeMethodParams_ = nullptr;
    const std::vector<ast::GenericConstraint>* genericScopeMethodConstraints_ =
        nullptr;
    const std::vector<ast::GenericParam>* genericScopeEnclosingParams_ =
        nullptr;
    const std::vector<ast::GenericConstraint>*
        genericScopeEnclosingConstraints_ = nullptr;
    // fix #6630 / #6634: widens collectIdentifiersIn to every Expr-bearing
    // kind for the receiver-capture leg only (see collectIdentifiersIn).
    mutable bool deepCaptureWalk_ = false;
    // fix #9751 (§15.1, §3.6, v0.360): the declared type of a local whose
    // initializer is an inline-array literal sema leaves untyped, recorded by
    // `owningMatchEscapeRoot` when it traces into that initializer and read
    // by `collectOwningMatchSourceRoots`'s literal arm.
    std::unordered_map<const ast::Expr*, const sema::TypeRef*>
        owningMatchLiteralTypeHints_;
    // fix #5252: see setOwnedAccessorValue above.
    sema::Symbol* ownedAccessorValue_ = nullptr;

    bool isNamedOwnedBinding(const ast::Expr& e);

    // §22.3 (v0.169, #1348): report the "missing marker" error — a named owned
    // binding `name` is being transferred into an `owned` sink without the
    // required call-site `owned` marker. Emits the spec-stated fix-it.
    // fix #5144 / §17.8 (v0.309): `withBang` says the user wrote `name!` at
    // the call site (a postfix-null-forgiving over the binding); the
    // diagnostic then steers them to `M(move name!)` instead of `M(move name)`
    // so the null-check the `!` asks for is preserved.
    void reportMissingOwnedMarker(std::string_view name, SourceLocation loc,
                                  bool withBang = false);

    // §22.3 (v0.169, #1348): report a "spurious marker" error — an `owned`
    // call-site marker written where it is rejected. `onFreshProducer` selects
    // the fresh-producer wording (`new`/owned-returning call/operator/`move
    // obj.f`); otherwise the non-`owned`-parameter-position wording.
    void reportSpuriousOwnedMarker(SourceLocation loc, bool onFreshProducer);

    // §28.3 / §28.10 (v0.180, #1962): validate and record the binding-position
    // `owned` transfer marker — `var y := owned x;` / `using var y := owned x;`.
    // The marked initializer must be a NAMED OWNED BINDING (an owned local or
    // `owned` parameter currently Owned); when it is, the source is marked
    // moved-from (the binding takes over the disposal obligation). The marker on a
    // borrow, a fresh producer, or any other right-hand side is rejected with a
    // spec-stated diagnostic — mirroring the call-site marker's rules (§22.3).
    // Called from handleLocalDecl for either `var` or `using var`.
    void checkAndMoveBindingOwnedMarker(const ast::Expr& init);

    // §28.3 / §28.10 (v0.180, #1962): report a rejected binding-position `owned`
    // marker. `onFreshProducer` selects the fresh-producer wording (`new`,
    // owned-returning call, operator, `move obj.f`); otherwise the borrow /
    // not-a-named-owned-binding wording.
    void reportBindingOwnedMarkerRejected(SourceLocation loc, bool onFreshProducer);

    // §28.8.1 (#897 #898): record a `move this.field` / `move _field` (qualified
    // OR bare owned-field move). This is the field analogue of markMovedByName
    // for locals: BEFORE marking the field moved-from, it CHECKS the current
    // (path-sensitive, #867) `fieldMovedFrom_` fact — if the field is already
    // moved-from on the path reaching this move site, the move has no ownership
    // to transfer and is a use-after-move; report a §28.8.1 error. Otherwise
    // mark the field moved-from and record the move-site location. The check
    // routes through `report()` so the loop-fixpoint suppression (#867) emits
    // each diagnostic exactly once on the converged final pass — so a loop whose
    // body moves the field but restores it only conditionally is rejected at the
    // move site on the moved-from back-edge path (#898), while a move-restore-
    // move sequence and a loop with unconditional restore are accepted.
    void recordFieldMove(std::string_view name, SourceLocation loc);

    // §28.8.1 / §28.8 (issue #1999, extended #2005): in the bare-statement
    // discharge walk (handleDischarge), reject `M(move recv.f!)` / `new
    // T(move recv.f)` where the move source is an owned field `f` of a NON-`this`
    // receiver `recv`. Two receiver shapes are covered, each with its own tailored
    // diagnostic: (a) a STABLE IDENTIFIER receiver — an owned local / `using var` /
    // owned parameter, or a borrow of a class instance (#1999); (b) a TEMPORARY
    // receiver — a call result / fresh value not bound to a stable identifier
    // (`getBox().f`, #2005). `ma` is the peeled owned-field read `recv.f`; `loc`
    // is the move site. Returns true (arg now handled — the caller sets `consumed`)
    // if a diagnostic fired, false if the shape is not a non-`this` owned-field
    // move (the caller falls through to its normal handling).
    //
    // Why reject rather than consume: the SOLE runtime null-after-move of the
    // field slot (LlvmBackend lowerUnary) and the field-restoration tracking
    // (`fieldMovedFrom_`, keyed by field name) are BOTH `this`-only. For a
    // non-`this` IDENTIFIER receiver the field is left populated at runtime and
    // never tracked, so after the move the sink adopts and disposes the value AND
    // `recv`'s own disposal (scope-end for a `using var`/owned local, the
    // constructed owner for a moved-out owned local, the true owner for a borrow)
    // disposes it again — a double-free / heap-use-after-free. This mirrors the
    // `this` arm's net effect through a different mechanism: `move this.f!` in
    // this same argument position is ALSO rejected — `recordFieldMove` marks the
    // field moved-from and the method-exit field-restoration check (§28.8.1)
    // rejects, because an argument-position move cannot restore the field before
    // the (throwable) call returns (§28.8.1 "WrongOrder"). The sound form is the
    // spec's "build then take then restore": `var t := move recv.f!; recv.f := …;
    // M(owned t)`, which routes through recordMovesIn, not this walk.
    //
    // For a TEMPORARY receiver (#2005) rejection is the ONLY sound outcome: the
    // §28.8.1 field-restoration rule cannot be satisfied (no stable place to
    // restore into — a second `getBox()` call would mint a fresh Box), AND the
    // temporary's own disposal path does not account for the field-move (codegen
    // emits no cleanup for the temporary after extracting its field), so the
    // temporary itself leaks — the 24-byte LSan hit on base (issue #2005). The
    // sound remedy is to bind the producer to a stable place first and use a
    // take-method (§28.6 / §23). // per §28.8.1, §28.8, §28.6
    bool rejectNonThisOwnedFieldMoveDischarge(const ast::MemberAccessExpr& ma,
                                              SourceLocation loc);

    // §28.3 / §28.11 (issue #860): mark a tracked local Owned because it
    // received ownership through an `out owned` argument. `origin` is the
    // AST node the dropped-without-disposal diagnostic points at. // per §28.3
    void markOwnedByName(std::string_view name, SourceLocation loc,
                         const ast::Node* origin);

    // §28.8 owned-sink check (issue #395): true when `argValue` — an
    // argument destined for an `owned` parameter, or the RHS of an
    // owning-collection `set(owned)` indexer assignment — denotes a *borrow*
    // rather than an owned value. Passing a borrow into an `owned` sink lets
    // the sink dispose a value it does not own (a double-dispose with the
    // value's real owner), so it must be rejected.
    //
    // The borrow forms flagged are: a tracked local currently in the Borrowed
    // state; a bare identifier resolving to a non-`owned` parameter (a borrowed
    // parameter, whose source is the caller's frame); and a *bare* read of an
    // `owned` field — `obj.f` / a bare `f` resolving to an owned field — which
    // §28.3 classifies as Borrowed (source: `obj`), the only owned-field read
    // that yields an owned value being `move obj.f` (§28.8.1). A leading `move`
    // is unwrapped first — `move b` of a borrow is no more an owned value than
    // the bare `b`, while `move obj.f` IS the legal owned producer (§28.3 /
    // §28.8.1) and so is NOT flagged: the owned-field branch only fires when no
    // enclosing `move` wrapped the read (issue #398). Every owned-value form
    // (`new T(...)`, a call returning `owned T`, a `move` of an owned local /
    // owned field / owned slot, a bare owned local) is NOT flagged, so legal
    // §28.8 transfers are never over-rejected. Anything the analysis cannot
    // classify (e.g. `this`, an unresolved symbol, a non-`owned` field) is
    // conservatively treated as NOT a borrow, so it is never falsely rejected.
    // // per §28.8, §28.3, §28.8.1
    bool ownedArgSourceIsBorrow(const ast::Expr& argValue);

    // fix #9550 (§28.3.4 *Producers*, the "Any **call**" row; §28.3.5 *The
    // announcement table* row 4; §28.6; v0.360): true when `e` is a CALL whose
    // result is a BORROW by the announcement table's row 4 — the callee's
    // declared, pre-substitution return type is a plain concrete class or
    // interface type ("Instance callee: Borrow, source = the receiver";
    // extension: the receiver parameter; function-value invocation: Borrow,
    // "The result is never owned") — optionally `!`-peeled, or a conditional
    // whose every value-carrying arm is such a borrow (or another borrow, at
    // least one arm being such a call). The ownership verdict is read from
    // `producerState`, the authority the dataflow already applies to
    // `var x := m.Get();`, so a local alias of the call and the direct call
    // cannot be classified two ways. Only a user-method callee (a
    // MethodDecl) or a function value is classified: a builtin stdlib call
    // and an imported callee without a MethodDecl answer false. A
    // bare-type-parameter declared return is row 5 (fix #9684): a borrow at a
    // class or interface substitution, read off the call's result type. Kept
    // OUT of `ownedArgSourceIsBorrow`
    // on purpose: that classifier also feeds the `owned` RETURN and `throw`
    // sinks, whose call-result faces are tracked separately (#4009, #7147 and
    // the issues they name) — this predicate is consulted at the owned-LOCATION
    // stores (`ownedLocationSourceIsBorrow`) and, since fix #9683, at the
    // `owned`-PARAMETER sinks (`checkOwnedArgOtherBorrow`).
    bool callResultIsAnnouncedBorrow(const ast::Expr& e);
    // §28.6 (v0.360): "A **borrow** stored into an owned location — an
    // `owned` field, an owning-collection slot … — is an **error**". The
    // classifier for a store into an `owned` field (declaration initializer
    // or assignment) or an owning inline-array slot: `ownedArgSourceIsBorrow`
    // plus the call face above (#9550). // per §28.6, §28.3.4
    bool ownedLocationSourceIsBorrow(const ast::Expr& value);

    // fix #4042 / #4057 (§21.1 / §28.3 / §28.5 / §28.11, stdlib §5/§4.4/§9.6):
    // true iff `name` is a tracked local currently Borrowed whose LocalDecl
    // initializer is DIRECTLY one of the nine builtin owned-materializer
    // calls — the ONE fact `ownedArgSourceIsBorrow`'s #4042 carve-out and
    // `handleOwnedFieldAssignment`'s #4057 consume-fix both need, kept as a
    // single shared predicate so they cannot drift on the shape (the #6
    // dominant-defect-generator discipline). `ownedArgSourceIsBorrow` uses it
    // to answer "not a borrow" for the classification question;
    // `handleOwnedFieldAssignment` uses it to ALSO mark the source consumed
    // when it accepts such a local, exactly as it already does for a
    // genuinely-Owned source — closing #4057 (measured double-free: two
    // `owned` fields, or an owned field and an owning-array-slot store,
    // could each independently accept the SAME materializer-bound local
    // because nothing marked it moved-from after the first accept, since
    // `producerState`/`states_` deliberately still say Borrowed — see
    // `ownedArgSourceIsBorrow`'s own header comment for why that must stay
    // true).
    //
    // fix #5284 (§28.8, stdlib §6.1/§7.3/§7.4/§8.1/§4.19): widened from
    // `isBuiltinOwnedMaterializerCall` ALONE to ALSO include
    // `common::isBuiltinOwnedStaticFactoryCall` — the builtin
    // `owned`-returning STATIC-factory family (`Stopwatch.StartNew`,
    // `CancellationTokenSource.WithCancelAfter`/`CreateLinked`/`CreateLinked
    // All`, `File.ReadAllBytes`/`ReadAllLines`, `Directory.GetFiles`/
    // `GetDirectories`, `FrozenArray<T>.From`). The name is deliberately KEPT
    // (one fact, one predicate) rather than renamed, so the two #4042/#4057
    // consumers and any future one continue to share a single decision.
    //
    // The #4042 safety premise — "codegen already reclaims these, so
    // reclassifying would double-free" — is MEASURED FALSE for the static
    // factory family: amplified 300-iteration LSan loops before this change
    // leaked 299/299 (Stopwatch.StartNew), 299/299
    // (CancellationTokenSource.WithCancelAfter), 1499 (File.ReadAllLines) and
    // 18300 (Directory.GetFiles) allocations, so codegen registers NO reclaim
    // for these locals at all. On the transfer path the value consequently has
    // exactly ONE disposer (the `owned` sink) and admitting the transfer
    // cannot double-free. // per §21.1, §28.3, §28.5, §28.11, stdlib §5/§4.4/§9.6, #4042, #4057, #5284
    bool isMaterializerCarveOutBorrow(const ast::IdentifierExpr& id);
    // The three families of calls named above.
    bool isBuiltinOwnedCallValue(const ast::Expr* value);
    // `value` is such a call, seen through `!`, or an `if`, `case` or `??`
    // expression whose arms all are (`joinArms`), a `null` or `throw` arm
    // aside.
    bool yieldsBuiltinOwnedCall(const ast::Expr* value);
    // #7075 (§36.3, v0.390): the same question about the value that the last
    // store left in a local on every path: its initializer, or the value of
    // an assignment (`LocalOwnership::storedBuiltinOwnedCall`). Such a local
    // holds no loan, whatever its Borrowed state suggests.
    bool holdsBuiltinOwnedCallResult(const LocalOwnership& st);

    // fix #5278 (§15.4, §28.3 Producers table, K3.13): true when `e` (after
    // peeling a leading `move` / bare `!`) is a bare read of a LOCAL declared
    // `var x: <heap collection> := [ ... ]` and never assigned afterwards. A
    // reference-typed collection literal is "a fresh owned production"
    // (§15.4) — the local is an owned local — but `producerState` cannot see
    // that (the literal is untyped, its type comes from the declaration), so
    // the local stays Borrowed-classified. The `owned`-return checks consult
    // this to admit the marker-free transfer (K3.13) of such a local.
    bool isUnassignedHeapCollectionLiteralLocal(const ast::Expr& e);

    // §28.3 (issue #398): true when `e` is a read of an `owned` field — either
    // an explicit member access `obj.f` whose member resolves to an owned
    // FieldSymbol, or a bare identifier resolving to an owned field of the
    // declaring class (implicit `this`). A bare such read is Borrowed per the
    // §28.3 producers table ("Field access `obj.f` where `f` is `owned` |
    // Borrowed (source: `obj`)"); only `move obj.f` reads it as an owned value
    // (§28.8.1). Used by `ownedArgSourceIsBorrow` to reject a bare owned-field
    // read flowing into an owned sink. // per §28.3, §28.8.1
    bool exprIsOwnedFieldRead(const ast::Expr& e) const;

    // §28.6 / §28.8.1 (issue #2011): does the RECEIVER of an owned-field read
    // `recv.f` (given an `e` that `exprIsOwnedFieldRead` already accepted) denote
    // a BORROW rather than an owned place? `move recv.f` reads an owned field as
    // an owned value ONLY when `recv` is an owned place — the class instance
    // itself (`this`, which owns its fields) or an owned local / using-var /
    // `owned` parameter this scope owns (§28.8.1). A BORROW receiver (a non-
    // `owned` parameter, a catch-bound exception §31.1, a Borrowed-state local, a
    // record-binding local, or another field read — field reads are borrows §28.3)
    // does NOT own the object, so it cannot transfer the object's owned fields
    // out: the field's real owner disposes the value and the owned sink would
    // dispose it a second time — a double-free (§28.6 "a borrow does not own the
    // object"; §28.8.1 owned-field move). Positive-rejection only (the discipline
    // of `ownedArgSourceIsBorrow`): returns true ONLY when the receiver is
    // provably a borrow — `this`, an owned place, or an unclassifiable receiver
    // (a temporary — a separate deferred case) returns false so a legal `move
    // this.f` / `move _f` / `move ownedBox.f!` is never over-rejected.
    // // per §28.6, §28.8.1
    bool ownedFieldMoveReceiverIsBorrow(const ast::Expr& fieldRead);

    // §28.6 / §5.11 (#1493): true when `e` is an `owned`-field read AND the
    // receiver is `this` — a bare identifier (implicit `this.f`) or an
    // explicit `this.f`, never another object's field. This is the exact
    // shape `checkBorrowReturnedThroughOwningType`'s owning-WRAPPER branch
    // admits as a borrow (mirroring the owning-collection branch's identical
    // receiver restriction, inlined there); factored out here so the caller-
    // side classifier below (`methodReturnsOnlyWrapperReceiverBorrow`) can
    // reuse the exact same test. // per §28.6, §28.3, §5.11
    bool exprIsReceiverOwnedFieldBorrow(const ast::Expr& e) const;

    // §28.6 *Who may call `Dispose()`* (v0.368): is `e` a read (`f`, `obj.f`,
    // `obj?.f`) of an `owned` field that the analysed code may dispose? "The
    // field admission ... is by declaring type, matching §13.1's class-level
    // privacy: code of class C may dispose an `owned` field of any C instance
    // it can reach". So the object does not matter, §11.6's nesting grant
    // applies, and a derived class may not dispose a field it inherits. A
    // `static owned` field is a borrow for everyone (§22.13).
    bool exprIsFieldDisposableHere(const ast::Expr& e) const;

    // §37.3 (v0.376): the DECLARING-TYPE test that §37.3's field admission
    // and its owning-inline-array slot admission share: "code of class C may
    // dispose an `owned` field of any C instance it can reach — the same
    // access symmetry as any private-member touch" (§13.1's class-level
    // privacy, §11.6's nesting grant). The OBJECT does not matter; the CODE's
    // type does. // per §37.3, §13.1, §11.6
    bool codeIsOfDeclaringType(const sema::TypeSymbol* parent) const;

    // §37.3 (v0.376): the receiver of an explicit disposal, when it is a SLOT
    // of an OWNING inline array (§15.1.1). The slots are owned by the object
    // that HOLDS the array, so §37.3 admits a disposal of such a slot only
    // "by code of the owning object's declaring type" when the array is held
    // by a FIELD; a slot of an array held by an owned local or `owned`
    // parameter of the body is the other shape §37.3 names. // per §37.3,
    // §15.1.1
    enum class InlineArraySlotAccess {
        NotAnInlineArraySlot,  // the receiver is not an inline-array slot
        DisposableHere,         // §37.3 admits a disposal of this slot here
        RefusedHere             // §37.3 admits it nowhere here
    };
    InlineArraySlotAccess owningInlineArraySlotAccess(const ast::Expr& e) const;

    // §37.3 (v0.376): the ONE this-rooted disposal §37.3 admits — the chained
    // `base.DisposeAsync()`, which is §37.9 step 2's chain and not a disposal
    // of `this`. It is admitted "in the body of a `DisposeAsync` override
    // itself, not in a lambda nested in it", so the answer needs the analysed
    // body (the override) AND the receiver's position (a nested lambda is a
    // scope of its own). // per §37.3, §37.9
    bool disposeAsyncChainIsAdmittedHere(const ast::Expr& receiver) const;

    // §37.3 (v0.376): the this-rooted refusal, shared by the three spellings
    // the rule names — the `this` spelling, the `base` spelling, and the
    // IMPLICIT receiver of an unqualified `Dispose()` / `DisposeAsync()`
    // call — so they cannot disagree about the rule. // per §37.3
    void reportThisRootedDisposal(SourceLocation loc, std::string_view receiver,
                                  std::string_view remedy);

    // §28.6 / §5.11 (#1493): does every reachable `return` under `s` return
    // the wrapper-receiver-field-borrow shape above? Sets `sawReturn` when at
    // least one `return <expr>;` was visited, and clears `allBorrow` on the
    // first one that is `return;` (no value) or returns anything else. Does
    // NOT descend into nested closures — a lambda's `return` belongs to the
    // lambda, not the enclosing method. Statement coverage mirrors
    // `moveOnlyArrayLeakScanStmt`'s control-flow walk (§17 statement forms
    // that can carry a nested `return`). // per §28.6, §28.3, §5.11
    void scanReturnsForWrapperReceiverBorrow(const ast::Stmt* s,
                                              bool& sawReturn,
                                              bool& allBorrow) const;

    // §28.6 / §5.11 (#1493): true when EVERY return path of `md`'s body is the
    // wrapper-receiver-field-borrow shape (an expression body counts as its
    // single implicit return). `checkBorrowReturnedThroughOwningType`
    // guarantees this is the ONLY borrow shape it admits for a non-`owned`
    // owning-WRAPPER return type (Shared, Weak, ChannelSender, OwningTask,
    // IOwningEnumerable, CancellationTokenSource) — every other admitted
    // return there (`new`, `move`, an owned-returning call, a transferred
    // owned local/param) is a genuine owned producer the caller must still
    // discharge. So "every return matches" is a sound, purely structural test
    // for classifying a CALL to `md` as Borrowed rather than the wrapper's
    // default Owned (consumer-owns) classification in `producerState` below —
    // without it, a legitimate borrow-return (the shape #1493 fixed at the
    // definition site) was still tracked Owned at every call site, triggering
    // a spurious §28.3 auto-drop warning (memory-safe only by Dispose()'s
    // idempotency, §28.2 — not a double-free, but a wrong classification). A
    // body with no return in the walk is conservatively NOT classified
    // Borrowed (returns false). // per §28.6, §28.3, §5.11
    bool methodReturnsOnlyWrapperReceiverBorrow(const ast::MethodDecl& md) const;

    // §28.10 / §28.6 / §26.7 (#2137): true when `e` is a RECEIVER-SOURCED
    // borrow return shape — a bare `this` (§28.6 "Methods returning `this`";
    // in an extension body `this` IS the receiver-parameter borrow, §26.7), a
    // bare-identifier FIELD read (implicit `this.f`, or a static getter's bare
    // `static owned` field read — §28.3 v0.196 static-storage-sourced borrow),
    // or a `this`-rooted field-read chain (each hop a FieldSymbol). The
    // superset of exprIsReceiverOwnedFieldBorrow: NON-owned field reads are
    // borrows of their storage too (§28.3 producers), so they pin the same
    // way. // per §28.10, §28.6, §26.7, §28.3, #2137
    bool exprIsReceiverSourcedBorrowReturn(const ast::Expr& e) const;

    // #2137: the receiver-sourced twin of scanReturnsForWrapperReceiverBorrow —
    // same statement walk, `exprIsReceiverSourcedBorrowReturn` as the per-
    // return accept test. // per §28.10, §28.6, #2137
    void scanReturnsForReceiverSourcedBorrow(const ast::Stmt* s,
                                             bool& sawReturn,
                                             bool& allBorrow) const;

    // §28.10 / §28.6 / §26.7 (#2137): true when EVERY return path of `md`'s
    // body is a receiver-sourced borrow (bare `this`, or a receiver-rooted
    // field-read chain — exprIsReceiverSourcedBorrowReturn). The WIDER,
    // call-site-pin-only sibling of methodReturnsOnlyWrapperReceiverBorrow
    // (which stays the narrower test producerState's owning-type-head and
    // task-borrow classifications rely on): every accepted shape is a borrow
    // whose source is the call's receiver, exactly the §28.3 producers-row
    // classification for a non-`owned` instance/extension call. A body with no
    // scanned return is conservatively NOT recognized. // per §28.10, §28.6,
    // §26.7, #2137
    bool methodReturnsOnlyReceiverSourcedBorrows(const ast::MethodDecl& md)
        const;

    // §28.10 / §28.3 / §28.6 (#2137): true when a USER property declaration's
    // GETTER provably produces a receiver-/static-storage-sourced borrow:
    //   - expression-bodied (`=> _w`) — the body expr passes
    //     exprIsReceiverSourcedBorrowReturn;
    //   - block form — the `get` accessor's expression body passes the same
    //     test, or its `do … end` body's every return does (the scanner);
    //   - an initializer-LESS auto-property — the generated getter is a
    //     backing-field read, a borrow of storage per §28.3's producers row.
    //     An auto-property WITH an initializer is NOT recognized (who owns an
    //     initializer-minted class value is its own open defect — #2168 —
    //     so its read keeps today's adoption).
    // Abstract accessors (interface properties) have no scannable body and are
    // not recognized (adoption, as before). // per
    // §28.10, §28.3, §28.6, #2137
    bool propertyGetterIsRecognizedBorrow(const ast::PropertyDecl& pd) const;
    // §28.6 / §28.3 / §28.10 (v0.343): true when `read` is a PROPERTY (getter)
    // read whose RESULT is a BORROW — §28.3's producers table ("Property
    // access `obj.P` (instance getter) | Borrowed (source: `obj`)", "Static
    // property access `T.P` (class-typed result) | Borrowed (source: the
    // declaring type's static storage)") and §28.6's borrow-receiver list
    // ("a getter or other non-`owned` call result"). The borrow-ness is read
    // by the SAME predicate §28.10's borrow-pin uses
    // (`propertyGetterIsRecognizedBorrow`), so the two rules cannot disagree
    // about what a getter hands back:
    //   - a resolved USER getter whose own declared type is not
    //     mint-announcing ALWAYS lends (§28.6's A4 bullet: "properties and
    //     indexers do not carry `owned` ... so its return is always a
    //     borrow");
    //   - a getter declared at a mint-announcing type (Task-family /
    //     iterable-family) is body-scanned (#6404): a mint-source body hands
    //     the caller an owned frame, a borrow-source body lends;
    //   - a read with no resolved body lends when it is interface- or
    //     virtual-dispatched (#2174's signature-level guarantee);
    //   - a property the standard library declares ALWAYS lends (#7146): the
    //     producers table draws no line between the two, and stdlib §6.7 says
    //     so for the one Task-family case ("Stored tasks are exposed as
    //     properties ..., whose reads are borrows of the source's storage").
    bool propertyReadIsRecognizedBorrow(const ast::Expr& read) const;
    // §28.10 (#2137, #7146, v0.366): true when a `using var` over the property
    // read `read` is a borrow-pin, which releases nothing. Every recognized
    // borrow is, except a read codegen still answers with a new object per
    // read (`BuiltinPropertyDecl::readBuildsCopy`, #9295): the pin would leak
    // the copy, so the scope keeps releasing it.
    bool usingVarPinsPropertyRead(const ast::Expr& read) const;
    // fix #7146 / #10901 (§28.3 *Producers*, §23.5, axiom A4, v0.366): true
    // when `e` reads a property, whoever declares it — the program (a
    // `PropertySymbol`; an indexer is an IndexExpr and is not one) or the
    // standard library (`sema::readsBuiltinProperty`). A `!` is not looked
    // through.
    bool isPropertyRead(const ast::Expr& e) const;
    // fix #5236 / #10901 (§28.8, v0.366): for a property read, true when the
    // value it lends is one an `owned` sink would dispose, so the read may not
    // reach one: a class or interface value (a copy of a value type has no
    // owner to conflict with), or a task the property lends rather than mints
    // (§30.11 — `propertyReadIsRecognizedBorrow` separates the two).
    bool propertyReadLendsClassValue(const ast::Expr& read) const;
    // fix #4683 / #10902 (§28.8.1, §23.5, axiom A4, v0.366): `move` transfers
    // a named place, and a property read is not one. Reports and returns true
    // when `moveExpr`'s operand (looked through `!`) is a property read. The
    // walks over initializers, stores, arguments and `owned` returns ask this
    // first, to skip their own handling of the operand, and so does the
    // `Dispose()` receiver check (#11055); the structural walk over the member
    // (`scanFieldReadArgsInExpr`) asks it at every other position (#11054).
    bool rejectMoveOfPropertyRead(const ast::UnaryExpr& moveExpr);
    // §37.3, §38.4 (#11226): the callee's slot of an `out owned` parameter is
    // among neither the receivers of a disposal nor the operands of `move`:
    // the caller receives its value. Reports and returns true when `e` (looked
    // through `!`) names one; `refused` starts the message.
    bool rejectOutOwnedSlot(const ast::Expr& e, const char* refused);
    // §28.10 / §28.3 / §28.6 / #2137-residual: body-level predicate called
    // from propertyGetterIsRecognizedBorrow ONLY for the Task-family return
    // carve. A Task-family getter's body determines whether it MINTS a fresh
    // owned frame (a Task.Run(...) etc. — §28.3 owned-mint; the call's using
    // var adopts and disposes the task) or BORROWS an external task frame (a
    // receiver-sourced field read of a Task-typed field, a Drain alias, a
    // block whose every return is receiver-sourced). For the borrow-pin
    // decision we admit the borrow-source bodies only; mint-source bodies
    // keep adoption. // per §28.10, §28.3, §28.6, #2137
    bool propertyGetterBodyScan(const ast::PropertyDecl& pd) const;
    // §28.3 / #2137-residual: true when the property's declared return type
    // is a Task-family head (`Task` / `OwningTask`). Mirrors
    // callResultIsAsyncTask's narrowing for the AST type node form, applied
    // to the property's return type. // per §28.3, #2137
    bool propertyReturnTypeIsTaskFamily(const ast::PropertyDecl& pd) const;
    // #2175(b) / stdlib §4.5 v0.195: true when `e` is the BUILTIN `recv.Drain()`
    // (no user MethodSymbol) over a receiver whose chain terminates at
    // `this` (or a field of `this`). Used by propertyGetterIsRecognizedBorrow
    // to admit `property Q: IOwningEnumerable<R> => _items.Drain();` as a
    // borrow-pin: the view aliases the receiver's array (§4.5 v0.195), the
    // receiver is the getter's `this` (outlives the call), and the caller's
    // `using var q := h.Q;` correctly becomes a §28.10 borrow-pin. A user
    // `Drain` method, or a non-owning-collection receiver, is not the
    // alias and falls through. // per §28.10, §28.3, stdlib §4.5 v0.195, #2175
    bool getterBodyIsDrainAliasOverReceiverSourced(
        const ast::Expr& e) const;

    // §28.10 "using var initialized from a borrow" (#2128, extended #2137/
    // #2146): true when a `using var` initializer is one of the borrow shapes
    // the spec lists there beyond the bare-id / arm-meet / bind-atom /
    // bare-T-call shapes handled inline in handleLocalDecl — "a method call
    // without an `owned` return, an indexer access, or a field read." Such a
    // using var is a BORROW-PIN (no disposal obligation; its real owner
    // disposes it), so codegen must skip the scope-end dispose
    // (registerUsingDisposal honors usingVarSourceIsBorrow). Absent this, a
    // TYPED binding over one of these reaches classOfLocal (declared class →
    // unconditional dispose) and DOUBLE-FREES the borrow. Recognized
    // POSITIVELY (never off producerState's unreliable `Borrowed` verdict, which
    // also covers fresh-owned producers — collection literals, `RawBytes.From`,
    // iterator/subscription returns — that MUST keep adoption):
    //   - a FIELD read (obj.f / bare implicit-this f resolving to a FieldSymbol)
    //     — a lend (#2128);
    //   - a USER borrow-returning PROPERTY getter read — getter-body-scanned;
    //     §28.6 guarantees user getters are borrow-producing positions (#2137);
    //   - an INDEXER access (a bare IndexExpr) — a borrow out, source the
    //     collection (§28.11 element-slot table); `move coll[i]` / Pop are a
    //     UnaryExpr / call, not a bare IndexExpr, and keep adoption (#2128);
    //   - a concrete borrow-returning CALL — a directly-resolved user method
    //     whose declared return is not `owned` and whose EVERY return is a
    //     receiver-sourced borrow (`this`, or a receiver-rooted field read —
    //     methodReturnsOnlyReceiverSourcedBorrows) (#2128, widened #2137);
    //   - the builtin owning-collection Drain() ALIAS over a stable named
    //     receiver — stdlib §4.5 v0.195: the view IS the receiver; its owner
    //     keeps the one container obligation (#2146). // per §28.10, #2128,
    //     #2137, #2146
    //   - the `!` (§17.8) and `?.` (§7.5) spellings of the field and property
    //     reads — `h.G!`, `h?.F` — which read the same storage (#7688).
    bool usingVarInitIsRecognizedBorrow(const ast::Expr& init) const;
    struct CalledLambdas {
        std::vector<const ast::LambdaExpr*> found;
        std::set<const ast::MethodDecl*> entered;
        std::set<const ast::CallExpr*> calls;   // of a function value, entered
        std::set<const ast::CallExpr*> around;  // those whose maker is looked for
    };
    // Adds the lambdas that a call of `callee` may run; false if it may run another.
    // `assigned` holds the locals that the method around `callee` assigns, or is null
    // for the method being checked.
    bool lambdasCalled(const ast::Expr* callee, CalledLambdas& called,
                       const std::set<const ast::Node*>* assigned) const;
    // Whether that lambda returns a value type at a reference slot: each call makes a
    // new box (§8.6), which is no borrow.
    bool functionValueBoxesItsResult(const ast::Expr& callee) const;
    // Whether a use of `local` in `lam`, other than a `return` of it, may leave a borrow
    // of it somewhere after the call.
    bool mayKeepLocal(const sema::Symbol& local, const ast::LambdaExpr& lam) const;

    // §37.4: whether an unmarked `using var` is known to view a value that is
    // not its own. (One over a named OWNED binding is rejected on its own
    // ground, #7568.)
    bool usingVarViewsBorrow(const ast::LocalDecl& ld);

    // Whether `e` may be a box made for this read (§8.6). A box is
    // runtime-managed (§37.8), but the generated code frees such a one only at
    // the scope end of the `using var` that takes it. False only for what
    // cannot be one: a value of a class type, and a field or an element, whose
    // box has an owner.
    bool mayBeNewBox(const ast::Expr& e);

    // fix #7688 (§28.10 / §17.8 / §7.5, v0.350): the STORAGE-READ core of a
    // `using var` initializer — `init` with its postfix `!` layers peeled,
    // when what remains is a member read (`recv.m` / `recv?.m`) or a bare
    // identifier; nullptr for any other shape (a call, an indexer, a meet).
    // Whether the core is a field or a borrow property read is the caller's
    // question (the node's symbol).
    static const ast::Expr* usingVarStorageReadCore(const ast::Expr& init);

    // fix #7688 (§28.10, v0.350): true when `init` is a meet — an
    // if-expression, an expression-position `case`, or a `??` — whose every
    // value arm is a field or borrow-property read (any spelling
    // usingVarStorageReadCore peels), `null` / `throw` arms absorbing (K7.5)
    // and nested meets examined by their own arms, with at least one such
    // arm. §28.10: "A meet with any **other** borrow arm — a call without an
    // owned return, a field, an indexer, a borrow-state binding — … the
    // `using var` is a borrow-pin of the union of sources". The flag the
    // arm-meet branch otherwise derives from producerState is not set for a
    // move-only field meet, and the `??` spelling has no branch at all.
    bool usingVarMeetArmsAreStorageReads(const ast::Expr& init) const;

    // fix #7687 (K8.4 / §28.10, v0.350): when `init` — a `using var`
    // initializer — is a field or borrow-property read (any spelling
    // usingVarStorageReadCore peels, through a chain of such reads) of a
    // BORROW-CARRYING type (a class or interface, or a move-only value) whose
    // ROOT receiver is an unbound owned temporary (a `new` expression or a
    // call producing an owned value), or a meet with such an arm, returns
    // that outermost read; nullptr otherwise. K8.4: "A temporary is an
    // admissible borrow source only within its boundary; a borrow or frame
    // that would escape it is **rejected, never lifetime-extended** … among
    // them a binding" — the `using var` pin is such a binding, and the
    // temporary is disposed at the declaration's statement end.
    const ast::Expr* usingVarTemporaryRootedBorrowRead(const ast::Expr& init);

    // What a field or property is read off, null for any other expression.
    const ast::Expr* memberReadOf(const ast::Expr& e) const;
    // fix #8033 (K8.4, §28.3 *Producers* / announcement table rows 4-5,
    // v0.355): when `init` — a local declaration's initializer — is an
    // instance call (or an indexer get) whose result is a BORROW of a
    // borrow-carrying type, and whose RECEIVER is an unbound owned temporary
    // (a `new` expression or a call producing an owned value), or a meet with
    // such an arm, returns that call / index expression; nullptr otherwise.
    // The announcement table gives a plain class-typed instance return (row 4)
    // and a bare-type-parameter instance return at a class substitution
    // (row 5) a borrow whose source set holds the receiver — stdlib §4.11:
    // `Stack<T>.Pop()`'s borrow has "compile-time source … the collection" —
    // and the indexer row bounds a borrowing collection's element by the
    // collection. K8.4 rejects the binding: "a borrow or frame that would
    // escape it is **rejected, never lifetime-extended** … among them a
    // binding". `var x := Mk().Pop();` (#8033) and `var t := new
    // Shelf().Top();` (the K8 example) are the canonical shapes.
    const ast::Expr* temporaryReceiverBorrowResult(const ast::Expr& init);

    // §28.10 *Adopting a named owned binding* (v0.350, derives K3.4): an
    // UNMARKED `using var y := x;` (and the anonymous `using var _ := x;`, and
    // `await using var y := x;`, §28.12) whose right-hand side is a named
    // owned binding of class or interface type is a COMPILE ERROR: the
    // spelling does not say whether `y` adopts `x` or views it, and the
    // compiler does not choose. `x!` and `(x)` are the bare `x`; an if / `??` /
    // expression-`case` whose every arm (null and `throw` arms set aside) is
    // such a read is rejected on the same ground. Returns the first covered
    // read when the right-hand side is rejected, else null. A MIXED meet (any
    // arm that is not a covered named owned binding) is not covered here: it
    // stays the §28.10 borrow-pin of the union of sources.
    const ast::IdentifierExpr* usingVarUnmarkedNamedOwnedRead(
        const ast::Expr& init, bool fromLambdaBody) const;
    // True when `id` names a NAMED OWNED BINDING of class or interface type
    // (nullability stripped) at this program point: a local whose state is
    // Owned (a `var` / `using var` local, an owned iteration variable, an
    // `out owned` recipient, an owning-match arm binding) or an `owned`
    // parameter. A field read, a captured binding in a closure and a
    // borrow-state binding are not. // per §28.10, v0.350
    // `fromLambdaBody`: the read is inside a lambda body, where a captured
    // binding is in borrow state (§28.3 *Captured owned bindings*) and so is
    // not covered; the pre-pass seeds captured locals into `states_` as their
    // declaring frame saw them, recorded in `lambdaCapturedSyms_` so they can
    // be told from the body's own locals. A lambda body's PARAMETERS are not
    // considered (a miss, never an over-reject).
    bool isNamedOwnedClassOrInterfaceBinding(const ast::IdentifierExpr& id,
                                             bool fromLambdaBody) const;
    std::unordered_set<const sema::Symbol*> lambdaCapturedSyms_;

    // fix #10123 (§28.3 / §28.9, v0.363): EVERY local captured by ANY lambda
    // in this method — the accumulation of `lambdaCapturedSyms_` across the
    // per-lambda pre-pass windows (`applyUsingVarBorrowPinInLambdas`).
    //
    // WHY A SEPARATE SET. `lambdaCapturedSyms_` is saved/restored per lambda
    // (it names the CURRENT lambda's captures), so it is empty again by the
    // time the method body's dataflow runs. This set is never restored: it
    // accumulates, so the method-level classification can ask "is this local
    // captured by a closure?" — the question the §4.9 `DrainedEntry`'s
    // capture shape needs (see `handleLocalDecl`'s `move`-of-entry gate).
    //
    // CONSERVATIVE BY CONSTRUCTION: a capture by a NON-escaping closure also
    // lands here. That is deliberate — the gate's purpose is to DECLINE a
    // classification, never to grant one, so a missed escape can only cost
    // the base behaviour (a leak the base already had), never a double
    // discharge.
    std::unordered_set<const sema::Symbol*> capturedByAnyLambda_;

    // §28.8: report the owned-sink violation for `argValue` (at `loc`) when
    // `ownedArgSourceIsBorrow` holds. Returns true when it reported (the
    // caller then skips the bogus `markMovedByName` that would silently treat
    // the borrow as consumed). // per §28.8
    bool checkOwnedArgSource(const ast::Expr& argValue, SourceLocation loc);
    // §28.8: the owned-sink diagnostic itself ("a borrow cannot be passed where
    // an `owned` value is required"), shared by `checkOwnedArgSource` and the
    // call face of `checkOwnedArgOtherBorrow` (fix #9683). // per §28.8
    void reportBorrowAtOwnedSink(SourceLocation loc);

    // issue #6233, see #7541 (§15.3 *Parameter passing* / *Whole-value reassignment*,
    // v0.350): report a plain read of a move-only FIELD (`h.f`, `h?.f`,
    // `this.f`, an implicit-`this` `f`, `a.b.f`, each optionally `!`-peeled)
    // passed as a call argument the callee consumes — a by-value-move
    // parameter at either spelling, or a move-only choice-case payload slot.
    // "a move-only field is never moved-from … so at a field the plain read
    // `_arr` lends (K1.5): … `_arr := f(_arr);` is rejected at the argument, a
    // by-value-move parameter requiring the spelled transfer
    // `f(move _arr with fresh)`." Returns true when it reported. `callee` is
    // null for a `new` argument. // per §15.3, §28.8.1
    bool rejectMoveOnlyFieldReadArg(const ast::CallArgument& a,
                                    const ast::Expr* callee,
                                    bool formalIsOwned);

    // issue #7693: the structural-walk half (see `scanMemberForFieldReadArgs`).
    // `scanFieldReadArgsInCall` classifies one call's arguments against the
    // callee's formals (a resolved method / constructor / choice case, or the
    // parameter list of a FUNCTION-TYPED value callee) and drives the two
    // field-read recorders; the Stmt / Expr walkers reach every sub-expression,
    // lambda bodies included. // per §15.3, §28.8.1
    void scanFieldReadArgsInStmt(const ast::Stmt& s);
    void scanFieldReadArgsInStmts(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void scanFieldReadArgsInExpr(const ast::Expr& e);
    void scanFieldReadArgsInArgs(const std::vector<ast::CallArgument>& args);
    void scanFieldReadArgsInCall(const ast::Expr* callee,
                                 const std::vector<ast::CallArgument>& args,
                                 const ast::NewExpr* ctor);
    // `report`, but a no-op when the engine already holds the same diagnostic
    // at the same place (the dataflow and the structural walk both reach many
    // arguments).
    void reportOnce(Severity sev, SourceLocation loc, const std::string& msg);

    // §28.6 / §28.8 / §28.8.1 (issue #1995): reject `return move b` / `return
    // move b!` (and the `=>` expression-body form) of a BORROW returned through
    // an `owned` return type. The return position never ran the §28.8 owned-
    // source classifier — only the borrow-of-scope-local lifetime checks lived
    // there — so a `move`d borrow (a borrowed local/parameter, a catch-bound
    // exception §31.1, a Borrowed-state local, a non-`owned` field) was returned
    // as if owned: the caller disposes it while the borrow's real owner disposes
    // it too (a double-free). Reuses the exact ARGUMENT-sink predicate
    // (checkOwnedArgSource / ownedArgSourceIsBorrow, #1993). A no-op unless the
    // enclosing method's return type is `owned` (returnOwned_) and `e` is `move
    // <place>` — a plain/borrow return type is not the double-dispose hazard (the
    // caller does not dispose a returned borrow), and a non-`move` owned return (a
    // fresh producer, a bare-identifier discharge) is untouched. A `move`d owned-
    // FIELD read (`move this.f` / `move _f` / `move recv.f!`) is the legal owned-
    // field transfer (§28.8.1) and is excluded (its field-restoration obligation
    // is enforced separately). Returns true when it reported. // per §28.6, §28.8, §28.8.1
    bool checkOwnedReturnBorrowSource(const ast::Expr& e);

    // §28.3 *Borrow lifetime rules* / §28.6 *Methods returning `this`* (issue
    // #3993): the DIRECT-READ sibling of checkOwnedReturnBorrowSource. §28.3's
    // first borrow-lifetime bullet is unconditional — "A borrowed local may not
    // be returned from a method whose return type is `owned`" — but the only
    // callee-side enforcement of it is scoped to a `move E` operand
    // (checkOwnedReturnBorrowSource) or a bare OWNED-field read
    // (checkOwnedFieldReturn, §28.6 bullet 2); neither covers a bare non-move
    // read whose source is a plain BORROW — a borrowed parameter (`return b;`,
    // the spec's own `static method Pick(a: Res, b: Res): Res return a;`
    // example with `owned` added to the return type instead of left off), a bare
    // `this` (§28.6 *Methods returning `this`*: "may not be ... returned as
    // `owned` — it is the receiver under a different name"), a non-owned field
    // read, a catch-bound exception, or an indexer-get. handleReturn's bare-
    // identifier discharge fast-path (§28.3, Slice O1) unconditionally marks
    // such a return discharged with no regard to the declared return type, so
    // `static method Pick(a: Res, b: Res): owned Res return b;` compiled with
    // zero diagnostics and double-freed at runtime — `b`'s real owner (the
    // caller's `using var`) disposes it, and the caller-side `owned` contract
    // disposes the same object again. Reuses the exact §28.8 owned-source
    // classifier (`ownedArgSourceIsBorrow`) the sibling checks already use — the
    // single existing authority for "is this expression a borrow" — rather than
    // a second spelling. Excludes `move E` (checkOwnedReturnBorrowSource's job,
    // with tailored field-vs-general-borrow messaging) and a bare owned-field
    // read (checkOwnedFieldReturn's job, with the §28.6-bullet-2 "use `return
    // move <field>;`" remedy) so each borrow shape is diagnosed exactly once.
    // Fires from handleReturn (BEFORE the bare-identifier fast
    // path swallows the return).
    // // per §28.3 *Borrow lifetime rules*, §28.6 *Methods returning `this`*, §28.8
    void checkOwnedReturnDirectBorrow(const ast::Expr& e);

    // §28.8 / §28.8.1 / §28.6 (issues #2010, #2016): the owned-sink borrow-source
    // guard for a `move <place>` ARGUMENT to a ctor/call `owned` formal in the
    // LOCAL-DECL-initializer / assignment-RHS arg-move path (recordMovesIn /
    // recordMovesInArgs). This is the last owned-sink position that never ran the
    // §28.8 owned-source classifier: handleDischarge (the bare-statement discharge
    // walk, #1993/#1999) and checkOwnedReturnBorrowSource (the return position,
    // #1995/#2011) both guard it, but `var h := new Holder(move b)` / `var r :=
    // C.Sink(move recv.f!)` routed only through recordMovesIn, which marked the
    // source moved-from with no borrow check — so a `move` of a borrow flowed
    // silently into the owned sink and the value was disposed twice.
    //
    // Returns true — and reports (the §28.8 "borrow cannot be passed" diagnostic)
    // — when the moved place is NOT an owned value:
    //   * a BORROW source (`move b` / `move b!` of a borrowed local/parameter, a
    //     catch binding, or a Borrowed-state local — #2010), or
    //   * an owned field of a BORROW RECEIVER (`move recv.f` / `move recv.f!`
    //     where `recv` is a borrow — a borrower does not own the object and cannot
    //     move its owned fields out; the field's real owner disposes the value and
    //     the owned sink disposes it a second time, §28.6 — #2016).
    // Returns false — the caller records the move — for every legal owned source:
    // an owned local, an owned producer, or a `move` of an owned field whose
    // RECEIVER is an owned place (`move this.f` / `move _f` / `move ownedBox.f!`).
    // The owned-field-of-owned-receiver acceptance is checked directly via
    // `ownedFieldMoveReceiverIsBorrow` (peeling a single `!`) so BOTH the `!` and
    // non-`!` member-access spellings are classified — `ownedArgSourceIsBorrow`'s
    // owned-field branch is `move`-gated and reaches the receiver test only through
    // the `!` postfix form. // per §28.8, §28.8.1, §28.6
    bool checkOwnedArgMoveSource(const ast::UnaryExpr& moveExpr,
                                 SourceLocation loc);

    // §28.3 / §28.8 (issue #407): an owned-sink argument that is NOT a bare
    // identifier and NOT a bare owned-field read — those two forms have
    // dedicated handling at each call site that also records the move when the
    // source is a legal owned value. This catch-all covers the remaining class-
    // typed borrow forms a non-`move`d argument can take: an indexer-get
    // `coll[i]` (§28.3 / §28.11), a non-`owned` field read `obj.f` (§28.3), and
    // `this` (§28.3 / #403). None is ever a legal owned producer in bare form,
    // so there is nothing to mark moved-from; reports via `checkOwnedArgSource`
    // and returns true when it reported (the caller then treats the arg as
    // consumed). A `move`-wrapped argument is a legal owned producer and is NOT
    // reported (`ownedArgSourceIsBorrow` unwraps the `move` and returns false).
    // fix #9683: a CALL whose result is an announced borrow
    // (`callResultIsAnnouncedBorrow`, §28.3.5 row 4) is reported here too.
    // // per §28.3, §28.8, §28.11, §28.3.5
    bool checkOwnedArgOtherBorrow(const ast::Expr& argValue);

    // §28.11 indexer-set (issue #395): true when `target` is `coll[i]` on an
    // owning collection whose `set(owned)` indexer requires an owned RHS. Per
    // §28.11 "Indexer set `coll[i] := value` requires `value` to be owned."
    // Recognizes a user indexer `PropertyDecl` whose set accessor is declared
    // `set(owned)`, and the built-in owning collections `OwningArray<T>` /
    // `OwningDictionary<K, V>` (stdlib §4.5 / §4.9), whose indexer setter takes
    // owned by definition. // per §28.11
    bool indexerSetterTakesOwned(const ast::Expr& target);

    // fix #5236 (§23.3, §28.3 K3.1, §28.8, v0.313): true when `target` is a
    // property store (`b.Val` / `this.Val` / bare `Val`) whose setter is
    // declared `set(owned)` — an owned sink, so a borrow RHS is rejected and a
    // bare owned-local RHS is consumed. Property twin of the above.
    bool propertySetterTakesOwned(const ast::Expr& target);

    // §22.3 "ref and out argument locations" (v0.184, #1682): the DATAFLOW
    // half of the ref/out operand-category rule — no location of OWNED
    // state may be passed by `ref`/`out`, because a ref/out write is an
    // assignment through an alias, invisible to the drop-on-overwrite
    // (§28.7) / consume-site-freeze (§28.3) machinery owned state relies
    // on. Checked for a bare `ref`/`out` argument (a no-op for every other
    // modifier) at the point it is encountered in the live ownership
    // dataflow, so `lookupState` reflects this exact program point:
    //   - an owned LOCAL — `lookupState(name)->state == Owned` (a `using
    //     var` local is skipped here: sema's checkRefOutOperandCategory
    //     already reports the more specific "using var" diagnostic for it,
    //     and it is ALSO Owned in this lattice, so skipping avoids a
    //     duplicate report for the same argument);
    //   - an `owned`/`out owned` PARAMETER — the declared modifier
    //     (ParameterSymbol::modifier), not dataflow, since a parameter's
    //     ownedness is a declared fact, unlike a plain local's;
    //   - an owned FIELD — exprIsOwnedFieldRead (existing helper, covers
    //     both the bare-identifier implicit-`this.f` and explicit
    //     `obj.f`/`this.f` shapes);
    //   - an owning-collection or owning-inline-array indexer slot —
    //     indexerSetterTakesOwned / targetIsOwningInlineArraySlot (existing
    //     helpers).
    // The declaration-based categories (structural shape, `using var`,
    // readonly-outside-context, mutable-static rule 2, property-setter
    // existence) are sema's job (ExprTC::checkRefOutOperandCategory) —
    // this function does not repeat them.
    void checkRefOutOwnedOperand(const ast::CallArgument& a);

    // §28.8 built-in owned-sink methods (issue #395): true when `callee` is a
    // member access `coll.M` whose receiver `coll` has a *built-in* owning-
    // collection type (which sema resolves to a Named TypeRef with a null
    // declaration, so the user-declaration path in recordMovesInArgs /
    // handleDischarge cannot see the `owned` formal) AND `M` is one of that
    // family's owned-taking methods at argument index `argPos` (stdlib §4.5 /
    // §4.7 / §4.9: `Add` / `Insert` / `AddRange` / `AddFirst` / `AddLast` /
    // `AddBefore` / `AddAfter` / `Push` / `Enqueue`). Gating on the built-in
    // receiver type means it never mis-fires on a user method of the same name
    // (those go through the precise declaration-based path). // per §28.8
    bool builtinOwnedSinkArg(const ast::Expr* callee, std::size_t argPos);

    // §28.3 / §28.11 (issue #860): true when `callee` is a member access
    // `recv.M` whose receiver `recv` has a *built-in* type carrying an
    // `out owned` parameter at argument index `argPos` — the caller-side
    // out-owned transfer that moves an element OUT of an owning collection
    // (or a Channel<T>/Weak<T> handle) into the caller's local. The owned-OUT
    // direction is the mirror of `builtinOwnedSinkArg` (which models owned-IN
    // sinks): there the argument local LOSES ownership, here it RECEIVES it.
    // Recognised: `OwningStack<T>.TryPop`, `OwningQueue<T>.TryDequeue`,
    // `OwningLinkedList<T>.TryPopFirst/TryPopLast`, `OwningSet<T>.TryTake`
    // (argPos 1), `OwningDictionary<K,V>.TryPopValue` (argPos 1),
    // `Channel<T>.TryReceive` (class T only — §6.9 value-T drops the
    // modifiers), and `Weak<T>.TryUpgrade` (stdlib §4.5/§4.7/§4.9/§6.9/§2.16).
    // The borrow forms `TryPop(out item)` / `TryPeek(out item)` carry no
    // `owned` and are NOT recognised. // per §28.3, §28.11
    bool builtinOutOwnedArg(const ast::Expr* callee, std::size_t argPos);

    // fix #9734 (§28.3.7, §28.3.4, §28.8, v0.360): the BORROW twin of
    // `builtinOutOwnedArg`. Is argument `argPos` of the builtin member call
    // whose callee is `callee` an `out` slot the stdlib declares a BORROW
    // (a plain, non-`owned` `out` of a collection `TryGetValue` / `TryPeek` /
    // borrowing `TryPop` / `TryDequeue`)? A POSITIVE list; a USER method's
    // plain `out` is deliberately not read (a plain `out` accepts an owned
    // store, so its recipient may be an owner). Defined in
    // Ownership_Checks.cpp.
    bool builtinOutBorrowArg(const ast::Expr* callee, std::size_t argPos);

    // fix #9734: after a call, a LOCAL recipient of a borrow `out` argument
    // (`builtinOutBorrowArg`) whose type can carry a borrow is tracked as an
    // element borrow (Borrowed, `elementReadBorrow`), so `move` of it - or of
    // an alias of it - is rejected exactly as for a direct borrow-returning
    // call. A recipient currently tracked as an owner is left untouched.
    //
    // fix #9795 (§27.5, §28.3.7, §28.8, v0.360): `capturedBy`, when set, limits
    // the marking to recipients declared OUTSIDE that lambda (a capture, not
    // the lambda's own local); the caller is
    // `markBorrowOutWritesOfLambda`.
    void markBorrowOutArgs(const std::vector<ast::CallArgument>& args,
                           const ast::Expr* callee,
                           const ast::LambdaExpr* capturedBy = nullptr);

    // fix #9795 (§27.5, §28.3.7, §28.3.8's closure bullet, §28.8, v0.360): a
    // lambda body that writes a captured local through a builtin borrow `out`
    // argument (`var f := lambda() => d.TryGetValue("k", out b);`) is an
    // assignment to the enclosing method's `b`: §27.5 gives a captured
    // variable "one source set at every read, inside or outside the lambda: the
    // union over every assignment to it in any of those bodies". The write's
    // source is the receiver's element, so `b` is a borrow wherever it is read
    // after the lambda is formed, whether or not the lambda is ever called
    // (the union is static). Applies `markBorrowOutArgs` to every such call in
    // `lam` and in the lambdas nested in it, at the lambda's formation.
    void markBorrowOutWritesOfLambda(const ast::LambdaExpr& lam);

    // fix #9865 (§27.5, §28.3.8 provenance clause 1, §28.3.3 *State match on
    // reassignment*, §28.3.7, v0.360): the captured locals a lambda body
    // writes a BORROW into (`markBorrowOutWritesOfLambda`), with the borrow
    // facts that write carries. Clause 1 gives a captured binding "every value
    // it is ever assigned ... whatever the assignment's position relative to
    // the capture or to the read", and "the analysis follows no invocation,
    // so no assignment to a captured binding is ordered against a closure's
    // reads of it": the lambda's borrow is in the binding's set at EVERY point
    // of the enclosing flow, not only until the next enclosing assignment.
    // So this record is NOT flow state (`states_` is overwritten by every
    // assignment; this map is never cleared for the body), and two readers
    // keep the borrow visible: `handleAssignment` rejects an OWNED value
    // assigned to such a binding in the enclosing body (§28.3.3 rule 1, the
    // borrowed-state half; the store would hand the lambda's later borrow
    // write an owned slot whose value it drops, and the binding's scope end
    // would dispose the borrow), and `reimposeLambdaBorrowCapture` restores
    // the borrow after any other enclosing assignment (`b := null;`), so a
    // later `move b` is still §28.3.7's "`b` is a borrow" rejection.
    struct LambdaBorrowCapture {
        sema::Symbol* aliasSource = nullptr;  // `disposeAliasSource` to carry
        bool elementRead = false;             // `elementReadBorrow` to carry
    };
    std::unordered_map<const sema::LocalSymbol*, LambdaBorrowCapture>
        lambdaBorrowCaptures_;
    // fix #9865: the record above for `sym`, or null.
    const LambdaBorrowCapture* lambdaBorrowCaptureOf(sema::Symbol* sym) const;
    // fix #9865: after an enclosing-body assignment to a recorded captured
    // local that left it NOT owned, restore the lambda's borrow (Borrowed,
    // with the recorded facts). An owned result is left alone: the owned
    // store was rejected above unless it reached the binding by a path this
    // arm does not see, and an owner must not silently lose its obligation.
    void reimposeLambdaBorrowCapture(const ast::AssignmentStmt& as);
    // fix #9859 (§27.5, §28.3.8 provenance clause 1, §28.3.7, v0.360): an
    // assignment `b := o` inside the body of `lam` (or of a lambda nested in
    // it) to a local declared OUTSIDE `lam`, whose RHS is a borrow the
    // enclosing analysis classifies the way `handleAssignment` does for the
    // same store in the enclosing body (an unmarked read of an owned local,
    // an alias of one, an owned-field read, an element-read borrow), marks
    // that local a borrow in the enclosing flow and records it in
    // `lambdaBorrowCaptures_`, exactly as a borrow `out` write does. Called
    // by `markBorrowOutWritesOfLambda`. Defined in Ownership.cpp.
    void markBorrowAssignOfLambda(const ast::AssignmentStmt& as,
                                  const ast::LambdaExpr& lam);

    // §28.3 / §28.11 (issue #860): after a call, mark each argument that is an
    // `out owned` transfer (a call-site `out owned` modifier on a method whose
    // formal is genuinely `out owned`, a user `out owned` parameter, or a
    // built-in out-owned method per `builtinOutOwnedArg`) and is a bare LOCAL
    // identifier as Owned — the local received ownership of the moved-out value
    // and now carries the §28.3 discharge obligation. Marked unconditionally
    // (conservative for the Try* false-return path, where the local is unchanged
    // / null); the canonical null-safe consumer `item?.Dispose()` discharges it.
    // // per §28.3, §28.11
    void markOutOwnedArgs(const std::vector<ast::CallArgument>& args,
                          const ast::Expr* callee);

    // §28.3 / §22.4 (issue #2429): the constructor-call overload. A `new
    // T(...)` call has no "callee" Expr in the CallExpr sense — its
    // parameter list is resolved via resolveCtorParams (recordMovesIn's
    // NewExpr branch already does this into `ctorParams`) rather than via
    // `ctx_.exprSymbol(*callee)` + MethodSymbol. This overload takes the
    // resolved parameter list directly and shares markOutOwnedArgsCore with
    // the callee-based overload above, so a constructor's `out owned`
    // recipient is marked Owned by the SAME logic a method call's is —
    // fixing #2429's root cause (recordMovesIn's NewExpr branch never
    // called any out-owned-marking equivalent, so a constructor's `out
    // owned var` recipient never entered the ownership dataflow's `states_`
    // and was invisible to the §28.3 affine auto-drop / must-use-warning
    // end-of-scope check — a silent leak, no diagnostic at all).
    // // per §28.3, §22.4
    void markOutOwnedArgs(const std::vector<ast::CallArgument>& args,
                          const CalleeFormals& params);

    // Shared implementation for both markOutOwnedArgs overloads above.
    // `callee` is threaded through only for builtinOutOwnedArg's dispatch
    // (which requires a MemberAccessExpr callee); the constructor overload
    // passes nullptr, so builtinOutOwnedArg(nullptr, pos) correctly returns
    // false for every arg — no builtin type is constructed via `new` with an
    // out-owned recipient. // per §28.3, §28.11, §22.4, issue #2429
    const ast::IdentifierExpr* outOwnedRecipient(
        const std::vector<ast::CallArgument>& args, std::size_t pos,
        const CalleeFormals& params, const ast::Expr* callee);
    void markOutOwnedArgsCore(const std::vector<ast::CallArgument>& args,
                              const CalleeFormals& params,
                              const ast::Expr* callee);

    // §28.3 / §28.11 (#1466, #1407): scan an if/elif CONDITION expression for
    // PRE-DECLARED out-owned recipients (`if coll.TryX(out item) then …`) — a
    // bare `out item` argument at an `out owned` position (userOutOwned /
    // builtinOutOwnedArg) that resolves to an existing local — and insert each
    // recipient symbol into `out`. Consulted by processBlock to extend
    // ifCondOutOwnedSyms_ so foldPred demotes the recipient to PolyNull on the
    // FALSE edge (TryX returned false → the local was NOT written and is null),
    // exactly as it already does for the inline `out owned var` form. Without
    // this a discharge inside the then-branch alone (`item?.Dispose()`) meets a
    // spurious Owned on the false edge and the recipient is falsely reported
    // dropped. The inline forms are handled by collectOutOwnedVarSyms; this is
    // the pre-declared counterpart, which needs the callee param / builtin
    // dispatch (a member) to tell an owned-out `out` from a borrowing `out`.
    void collectCondOutOwnedRecipients(const ast::Expr& cond,
                                       std::unordered_set<sema::Symbol*>& out);

    // fix #3842 (§22.3 / §22.4, v0.289): `out owned var` is RETIRED.
    // The sole inline owned form is now `out var x`, which adopts the
    // classification the callee's declaration announces. This function (called
    // from the while-loop / if-condition processing in run()) populates
    // loopCondOutOwnedSyms_ and ifCondOutOwnedSyms_ with inline locals from
    // `out owned var` call arguments — extended here to also collect `out var`
    // at `out owned` formal positions, so the hard-error carve-out (§28.3
    // auto-drop exclusion) applies to both forms.
    void collectOutOwnedVarSyms(const ast::Expr& e,
                                std::unordered_set<sema::Symbol*>& out);

    // fix #9750 (§28.3.7, §28.3, §22.4, v0.360): the POLARITY-aware form of
    // the two collectors above for a whole controlling expression. Walks the
    // `not` / `and` / `or` structure of `cond` down to its call leaves, takes
    // each leaf's `out owned` recipients (inline and pre-declared), and for
    // each recipient decides on which branch edge it is DEFINITELY NOT
    // written — a Try* leaf writes its recipient only when it returns true,
    // and a short-circuited leaf does not run at all. A recipient that is
    // definitely not written on the TRUE edge goes into `onTrue`, on the
    // FALSE edge into `onFalse`; a maybe-written edge keeps the conservative
    // Owned mark. A plain `Try(out x)` condition yields exactly the
    // pre-#9750 set (`onFalse` only); `not Try(out x)` swaps it.
    // `borrowOuts` selects the #9734 BORROW `out` recipients
    // (`builtinOutBorrowArg`) instead; `all` receives every recipient found.
    void condOutOwnedEdgeDemotions(const ast::Expr& cond, bool borrowOuts,
                                   std::unordered_set<sema::Symbol*>& all,
                                   std::unordered_set<sema::Symbol*>& onTrue,
                                   std::unordered_set<sema::Symbol*>& onFalse);

    // -- Async-readiness 3c: at-await-site Pattern A / B enforcement -----------
    //
    // §30.5 "Consumer-side rules". For `await <task>` the obligations are fixed
    // by the task's STATIC return type, which 3b's await typing makes readable:
    // the await UnaryExpr's operand carries the resolved `Task`/`Task<T>`/
    // `OwningTask<T>` TypeRef. These checks run as a single syntactic walk over
    // the async body (driven from `run()`), independent of the CFG dataflow, so
    // each await is examined once and no diagnostic is duplicated. They are
    // gated on `isAsync_`, so a synchronous body never reaches them. // per §30.5

    enum class AwaitTaskKind {
        NotTask,    // operand not a Task-family type (e.g. async-iterator await,
                    //   or an untyped operand) — no site rule applies here
        UnitTask,   // `await Task` — no result value, no ownership obligation
        PatternA,   // `await Task<T>` for CLASS T — borrow; needs owning location
        PatternB,   // `await OwningTask<T>` for class T — ownership transfers;
                    //   needs an owned-consuming context
        ValueResult,// `await Task<T>` for non-class T — no obligation crosses
    };

    // Classify the await by its operand's resolved task type (§30.3 / §30.5).
    AwaitTaskKind awaitTaskKind(const ast::UnaryExpr& await) const;

    // §30.5 Pattern A: true when `taskExpr` (the await's operand) occupies a
    // syntactically-visible OWNING location whose lifetime bounds the borrowed
    // result — a reference to a `using var`/`await using var`-bound local of
    // `Task<T>`, an `owned` parameter, an `owned` field of `this`, an
    // owning-collection indexer slot, or a borrowing-iteration variable — or (a
    // plain borrowed local/parameter of `Task<T>`, v0.193) a reference to any
    // admitted operand ABOVE via a borrowed ALIAS: `var t2 := t; await t2;`
    // where `t` is admitted (§30.5 rule (a), #1800). `depth` bounds the alias
    // walk against a pathological error-recovery cycle. The list mirrors §30.5's
    // admitted positions; anything else (a bare producer call, an arbitrary
    // expression) is NOT an owning location. // per §30.5
    bool awaitOperandIsOwningLocation(const ast::Expr& taskExpr, int depth = 0);

    // §30.5/§28.3 (v0.182, #1570): true when `e` is a syntactically fresh,
    // UNNAMED producer expression — a bare call (`Producer()`) or `new`
    // expression — as opposed to a reference to existing named storage (an
    // identifier, a member-access field read, or an indexer read). This is
    // the "unbound owned temporary" shape §28.3 defines: not bound to any
    // name, so its lifetime is the full expression that produces it. Used to
    // admit `Process(await Producer())` / `Producer().Result` WITHOUT
    // admitting a reference to a plain (non-`using`) owned local — `var t :=
    // Producer(); Process(await t);` — which is a NAMED value whose lifetime
    // is its declaring scope, not the statement that reads it, and stays
    // governed by `awaitOperandIsOwningLocation` alone. // per §28.3, §30.5
    static bool isUnboundProducerExpr(const ast::Expr& e);

    // Drive the at-await-site checks over the body. For each statement, decide
    // which awaits sit in an owned-consuming context (Pattern B) — passed via
    // `consumingAwaits` collected by `collectOwnedConsumingAwaits` — then walk
    // every await in the statement and diagnose: a Pattern A await whose
    // operand is not an owning location, and a Pattern B await not in an
    // owned-consuming context. Each expression walk also threads
    // `bindingValue` — true exactly when the walked expression's value would
    // flow directly into a `var`/`using var` binding or a store (a LocalDecl
    // initializer or an assignment RHS), propagated through pass-through
    // forms (`?:` branches, postfix `!`) and false everywhere the value is
    // merely consumed within the statement (a call argument, operator
    // operand, receiver, …). A Pattern A await whose operand is an unbound
    // producer expression (`isUnboundProducerExpr`) is admitted when
    // `bindingValue` is false — the v0.182 expression-confinement admission
    // (§30.5, #1570) — and rejected when true, since the borrow would then
    // escape the full expression that sources it (the classic `var x := await
    // Producer();` rejection). // per §30.5, §28.3
    // fix #3074 (§30.5 / §30.3 "`.Result` in lockstep", v0.249): the ONE
    // statement traversal both the await-site check and its `.Result` sibling
    // run on. `visit(e, bindingValue)` is called once per expression POSITION a
    // statement holds; nested statements are recursed into here, so neither
    // caller enumerates statement kinds itself.
    //
    // ⚠ THIS FUNCTION IS THE LIST. It exists because the two walks it replaces
    // each carried their own hand-maintained twelve-arm dispatch, and both were
    // missing the same three entries — `LocalConstDecl` (so `const cfg := await
    // Producer();` was silently accepted and dangled, #3074), `CaseStmt` (so no
    // await in a `case` arm was ever classified) and `IncrementStmt`. Two
    // independent routes finding two different holes is the signature of a list
    // that was accumulated rather than derived, so it is derived here, once,
    // from `ast::Node.hpp`'s statement hierarchy — every `: Stmt` subclass gets
    // an arm, including the two that hold no expression at all, so that adding a
    // statement kind without deciding its await behaviour is a visible omission
    // rather than a silent exemption. Keep the arms in the header's order.
    //
    // `bindingValue` is true at exactly the positions whose value flows directly
    // into a binding or a store and therefore SURVIVES the full expression — a
    // `var`/`using var` initializer, a `const` initializer, an assignment RHS, a
    // `return`/`yield return` value. It is false everywhere the value is merely
    // consumed within the statement (conditions, call arguments, `for` sources,
    // discards, assignment targets, `case` scrutinees and guards).
    using StmtExprSiteVisitor =
        std::function<void(const ast::Expr& e, bool bindingValue)>;
    void visitStmtExprSites(const ast::Stmt& s,
                            const StmtExprSiteVisitor& visit);

    // §28.8.1 "Exception paths are not exempt" (#3080): fill `stmtsInsideTry_`. A
    // purely syntactic pre-pass whose traversal mirrors collectLocalDepthsStmt's
    // — the ownership CFG flattens the control-flow forms, but here we only need
    // to know which statements a `try` lexically encloses. // per §28.8.1
    void collectStmtsInsideTry(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void collectStmtsInsideTryStmt(const ast::Stmt& s, bool insideTry,
                                   const ast::TryStmt* enclosingTry);

    // §28.8.1 (#3080): the section's throwable-expression inventory, as a SEARCH
    // rather than a predicate — returns the first sub-expression of `e` whose
    // evaluation can raise, or null when none can. It returns the NODE, not a
    // bool, because the diagnostic names a source location and the code that
    // names it must be the code that found it. // per §28.8.1
    const ast::Expr* findThrowable28_8_1(const ast::Expr* e) const;

    // §28.8.1 (R4b, #3241): the drop-on-overwrite clause of the non-throwable
    // assignments list — "a store into an `owned` field, a plain-`var` owned
    // local, or an owning-collection slot that may hold a live (non-null, not
    // moved-from) value is throwable". Returns the RHS node to report at when
    // the assignment is throwable by drop-on-overwrite, or nullptr when the
    // store is into a provably moved-from/null/borrow/value-typed location.
    // Distinguished from `findThrowable28_8_1` (which walks RHS sub-expressions
    // for the throwable inventory) by the LHS-side, ownership-lattice check.
    // Non-const because the local-state lookup reads the mutable `states_`
    // map (the lookup itself is non-mutating, but `lookupState` is not
    // const-qualified). // per §28.8.1, #3241 R4b
    const ast::Expr* assignmentIs28_8_1ThrowableByOverwrite(
        const ast::AssignmentStmt& as);

    // §28.8.1 (#3080): the exception-edge half of the field-restoration rule —
    // "a throwable expression between the move and the reassignment introduces an
    // exit path on which the reassignment has not run". Called from processBlock
    // at each statement's ENTRY state. // per §28.8.1
    void checkThrowableWhileFieldMovedFrom(const ast::Stmt& s);

    // §28.8.1 (#3241 R2): fire the deferred in-`try` throwable checks for
    // `ts`. A throwable in the try body whose fieldMovedFrom_ at its site
    // had the field moved-from is a violation iff at least one of the catch
    // arms in `catchArmExitStates` has the same field still moved-from at
    // ITS exit. The catch arm's exit state is the fieldMovedFrom_ snapshot
    // taken right after the arm body's last statement (see visitStmt for
    // TryStmt). The function erases the entries it processed so a later
    // enclosing try does not re-fire them. // per §28.8.1, #3241 R2
    void firePendingInTryChecks(
        const ast::TryStmt* ts,
        const std::vector<FieldMovedFrom>& catchArmExitStates);

    // §28.8.1 (#3241 R2): fire ALL pending in-`try` throwable checks, in
    // one pass. Used as a post-pass in run() after the dataflow has
    // converged; the per-`ts` firePendingInTryChecks above is a legacy
    // wrapper (no-op) for the original design that hooked the fire from
    // the unreachable `visitStmt` for TryStmt. This version uses a
    // SYNTACTIC check on the catch arm body (a top-level
    // `_field := …` assignment is "restoring") because the dataflow's
    // exit state for the catch arm's last block is not reliable for the
    // in-`try` case — pre-existing #3241 R1 residue. // per §28.8.1,
    // #3241 R2
    void fireAllPendingInTryChecks();

    void checkAwaitSites(const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void checkAwaitSitesStmt(
        const ast::Stmt& s,
        const std::unordered_set<const ast::UnaryExpr*>& consumingAwaits);
    void checkAwaitSitesExpr(
        const ast::Expr& e,
        const std::unordered_set<const ast::UnaryExpr*>& consumingAwaits,
        bool bindingValue);

    // §30.5 owned-consuming contexts: collect into `out` every `await`
    // UnaryExpr that appears as the IMMEDIATE value of an owned-consuming
    // position — a LocalDecl `:= await` RHS (using/plain/await-using var), an
    // assignment-to-owned-location `target := await` RHS, an `owned` argument
    // `M(await)` / `coll.Add(await)`, an `owned`/`OwningTask` `return await`,
    // and an owned `yield return await`. A Pattern B await NOT in this set is
    // dropped without discharge and is diagnosed. // per §30.5
    void collectOwnedConsumingAwaits(
        const std::vector<std::unique_ptr<ast::Stmt>>& body,
        std::unordered_set<const ast::UnaryExpr*>& out);
    void collectOwnedConsumingAwaitsStmt(
        const ast::Stmt& s, std::unordered_set<const ast::UnaryExpr*>& out);
    // §30.5: record awaits passed as `owned` arguments (a call's `owned`
    // formal, or a built-in owning-collection owned-sink method) — those are
    // owned-consuming positions. Recurses into the expression. // per §30.5
    void collectOwnedConsumingInExpr(
        const ast::Expr& e, std::unordered_set<const ast::UnaryExpr*>& out);

    // The await UnaryExpr at the root of `e` when `e` is exactly `await X`
    // (the immediate-value form an owned-consuming position admits), else null.
    static const ast::UnaryExpr* awaitRoot(const ast::Expr& e);

    // -- #1530 (§30.3 / §30.5, v0.179): `Task<T>.Result` (Pattern A, class T)
    // owning-location check ------------------------------------------------
    //
    // Reading `.Result` on a completed `Task<T>` whose T is a class is
    // additionally subject to the SAME owning-source rule as `await Task<T>`
    // (§30.3): the read produces a borrow whose source is the task
    // expression's own location, so the receiver must occupy a syntactically-
    // visible owning location exactly as an awaited Pattern A operand must
    // (`awaitOperandIsOwningLocation`, reused verbatim — a `.Result` receiver
    // and an `await` operand are the same "task expression" shape). Unlike
    // `await`, there is no chained-slot admission for a bare producer call
    // (`return await Producer()`'s exception) — `.Result` is a synchronous
    // read, not part of an async state machine's return-await chain — but as
    // of v0.182 (§30.3/§28.3, #1570) a bare-producer receiver IS admitted when
    // its borrowed result is confined to the same full expression
    // (`SomeProducer().Result`, consumed immediately), exactly like the
    // `await` sibling rule; only an escaping borrow (bound to a `var`, stored,
    // returned) remains rejected. Runs UNCONDITIONALLY over every method body
    // (sync and async) — unlike the at-await-site checks above, which are
    // gated on `isAsync_` because `await` only appears in async bodies,
    // `.Result` is the synchronous escape hatch and is typically read from
    // ordinary (non-async) code. // per §30.3, §30.5, §28.3
    void checkResultSites(const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void checkResultSitesStmt(const ast::Stmt& s);
    void checkResultSitesExpr(const ast::Expr& e, bool bindingValue);

    // §15.4 / §30.5 (#1616): Task.WhenAll/WhenAny are compiler intrinsics with
    // no MethodDecl parameter metadata, but their sole argument is the borrowing
    // target Array<Task>. Reject each fresh non-trivial-dispose Task producer in
    // an inline literal; otherwise its full-expression auto-disposal obligation
    // is lost in the borrowing array. Bound task borrows remain admitted.
    void checkBorrowingTaskArrayLiteral(const ast::CallExpr& call);

    // -- #1526 (§28.3 "Deferred-activation callees", v0.179) --------------------
    //
    // A call whose return type is a §29.3/§30.7 iterator/async-iterator
    // interface, a §29.11 lazy query, or a Task-family type (Task/Task<T>/
    // OwningTask<T>) returns a frame that carries a BORROW of its plain
    // (non-`owned`) reference-typed arguments until the frame itself
    // completes or is disposed (iterator/lazy query) or the task settles
    // (Task family). When such an argument is an UNBOUND OWNED TEMPORARY
    // (§28.3 "Unbound owned temporaries") — a bare `new`/call producing an
    // owned value, not bound to any name — the temporary is disposed at the
    // end of the FULL EXPRESSION that produces it, so the frame's borrow of
    // it dangles unless the frame is itself fully consumed within that same
    // full expression (awaited/blocked-on, for the Task family). Where the
    // frame instead escapes the expression — bound to a name (`var`/`using
    // var`), returned, stored, used as a `for`/`await for` source, or passed
    // to `Task.FireAndForget` — the program must be rejected.
    //
    // Implemented as a whole-body walk mirroring checkAwaitSites /
    // checkResultSites: `escaping` plays the role `bindingValue` plays
    // there, true at exactly the escaping positions above (LocalDecl
    // initializer, assignment RHS, return value, yield value, and — unlike
    // the await/.Result siblings — a ForStmt's `iterable`, since a `for`/
    // `await for` source is itself an escape here, §29.2) and propagated
    // through the same pass-through forms (postfix `!`, `?:` branches).
    // Every other recursion (a unary operand — including an `await`
    // operand, which always fully consumes its operand to settlement — a
    // binary operand, a member-access/index target, an ordinary call
    // argument) resets to false, exactly as the sibling checks reset
    // `bindingValue`: being borrowed by a further operation within the same
    // statement is the definition of "consumed within the full expression."
    // The one argument-position exception is `Task.FireAndForget`'s sole
    // argument, which is itself named as an escape by the spec. // per §28.3
    void checkDeferredActivationTempSites(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void checkDeferredActivationTempSitesStmt(const ast::Stmt& s);
    // `forSource` marks the ONE escaping position whose frame is bounded by a
    // loop rather than binding/returning/storing: a `for`/`await for` source
    // (§29.2's desugared `using var`). The #1526 unbound-temp check fires on it
    // (a temporary source dies at the full expression's end, before the loop
    // runs), but the #1818 capture-set check does NOT — a captured method-scope
    // owned source outlives the loop, so a direct for-source over a capturing
    // frame is sound. Propagated through the pass-through forms. // per §28.3,
    // §28.14, v0.196
    void checkDeferredActivationTempSitesExpr(const ast::Expr& e,
                                               bool escaping,
                                               bool forSource = false);

    // §28.3 / stdlib §5 (#1917): a lazy LINQ `Select(selector)` whose inline
    // lambda selector MINTS a fresh cleanup-bearing value per element — a
    // freshly-`new`'d owned class (`(x) => new Box(x)`) or an `owned`-returning
    // call — launders that value out through the
    // projected sequence's receiver-sourced-borrow classification (stdlib §5
    // "Ownership at class-typed substitutions"): the pipeline takes no disposal
    // obligation on the projected elements (they are treated as borrows drawn
    // from the receiver), so every minted projection leaks and there is no
    // consumer that can reclaim it (`ToArray` owns only the CONTAINER, borrowing
    // elements; no lazy materializer takes ELEMENT ownership). This is the same
    // §28.3 laundering class as the `Aggregate` minted-seed rejection
    // (checkBareBorrowTempLaunder) and the Min/Max minting-selector case (#1915);
    // reject the launder at the selector. Called for every CallExpr the
    // deferred-activation walk visits (position-independent — a minting Select
    // leaks in for-source, binding, materialization, and terminal positions
    // alike). // per §28.3 / stdlib §5 (#1917)
    void checkLazySelectMintingSelector(const ast::CallExpr& ce);
    // §28.3 / stdlib §5 (#1915): a LINQ selector `Min<U>(selector)` /
    // `Max<U>(selector)` whose inline lambda selector MINTS a fresh
    // cleanup-bearing value per element — a freshly-`new`'d owned class
    // (`(o) => new Box(o)`) or an `owned`-returning call. Stdlib §5 ("Ownership at class-typed substitutions",
    // v0.194) classifies the selector `Min<U>/Max<U>`'s result `U` as a
    // RECEIVER-SOURCED BORROW (the #1876 carve, re-enabled with the #1901 result
    // type fix), so the pointer-U aggregation path takes NO disposal obligation on
    // ANY projected value — correct for a receiver-sourced projection (identity /
    // field-borrow), but a minting selector's projections are freshly owned and
    // leak (winner AND losers: the selector runs on every element to find the
    // extremum, and nothing reclaims any of the minted values). This is the same
    // §28.3 laundering class as the `Aggregate` minted-seed rejection
    // (checkBareBorrowTempLaunder) and the lazy `Select` minting selector (#1917);
    // reject the launder at the selector. Called for every CallExpr the
    // deferred-activation walk visits (position-independent). // per §28.3 /
    // stdlib §5 (#1915)
    void checkMinMaxMintingSelector(const ast::CallExpr& ce);
    // §28.3 / stdlib §5 (#9374): the SAME laundering class as
    // checkMinMaxMintingSelector, reached through a GENERIC method's
    // PARAMETER instead of through an inline lambda.
    //
    // The #1915 gate classifies the selector by its BODY, so it fires only for
    // an inline lambda spelled at the `Min`/`Max` call site. The generic form
    // of stdlib §5's selector aggregation reaches the aggregation through a
    // PARAMETER — `static method H<T,U>(a: Array<T>, f: (T) -> U): U where
    // U: IComparable<U> => a.Max(f);` — so the gate sees no lambda at the
    // `Max` call and the laundering passes. The selector's body is visible
    // only at the INSTANTIATION — the call site of `H`, where the argument is
    // an inline lambda again — so this check runs THERE: it finds the
    // `Min`/`Max` call in the callee's own body, maps the callee's parameter
    // to the argument at this call site, and rejects when that argument
    // MINTS.
    //
    // The same laundering, the same remedy: stdlib §5 ("Ownership at
    // class-typed substitutions", v0.194) classifies the selector
    // `Min<U>`/`Max<U>`'s result `U` as a receiver-sourced borrow, so the
    // aggregation takes no disposal obligation on any projected value and
    // every minted projection leaks (winner and losers alike). // per §28.3 /
    // stdlib §5 (#9374)
    void checkMinMaxMintingSelectorThroughParam(const ast::CallExpr& ce);
    // §28.3 / stdlib §5 (#9540): the SAME laundering class as
    // checkMinMaxMintingSelector, reached through a CALL THROUGH A FUNCTION
    // VALUE instead of through an inline lambda.
    //
    // The #1915 gate classifies the selector by its BODY, and a body that is a
    // call through a FUNCTION VALUE is not in its mint set — the gate reads the
    // selector's own body, and a function value's body is a value, not an
    // expression it can read. The shape is
    //     static method S(a: Array<Box>, f: (Box) -> string): string
    //         => a.Max(lambda(x) => f(x));
    // — the §5 selector is an inline lambda whose body FORWARDS to one of the
    // enclosing method's own parameters, so the callback's result is the §5
    // PROJECTION. When that callback MINTS a fresh owned / runtime-managed
    // value per call, every projection leaks: stdlib §5 ("Ownership at
    // class-typed substitutions", v0.194) classifies the selector
    // `Min<U>`/`Max<U>`'s result `U` as a receiver-sourced borrow, so the
    // aggregation takes no disposal obligation on any projected value (winner
    // and losers alike) and nothing reclaims them.
    //
    // The callback's body is visible only at the INSTANTIATION — the call site
    // of `S`, where the argument is an inline lambda again — so this check
    // runs THERE: it finds the `Min`/`Max` call in the callee's own body,
    // recognises the selector lambda that forwards to one of the callee's
    // parameters, maps that parameter to the argument at this call site, and
    // rejects when the CALLBACK MINTS — the same predicate the #1915 gate
    // reads, at the one place the callback is spelled out. // per §28.3 /
    // stdlib §5 (#9540)
    void checkMinMaxMintingSelectorThroughCallback(const ast::CallExpr& ce);
    // §28.3 / stdlib §5 (#7201): a lazy LINQ `Zip<U,R>(other, combine)` whose
    // combiner MINTS a fresh cleanup-bearing value per PAIR — an inline lambda
    // combiner (`lambda(a, b) => a + b`) or a METHOD-REFERENCE combiner whose
    // own body mints (`Cat(a, b) => a + b`) — launders that value out through
    // the zipped sequence's receiver-sourced-borrow classification (stdlib §5
    // "Ownership at class-typed substitutions", the same rule the `Select`
    // projection (#1917) and the `Min`/`Max` projection (#1915) follow): the
    // lazy pipeline takes NO disposal obligation on the combined elements, so
    // every minted combination leaks and no consumer reclaims it (`ToArray`
    // owns only the CONTAINER, borrowing elements). Same §28.3 laundering
    // class as the `Aggregate` minted-seed rejection; reject the launder at
    // the combiner. Called for every CallExpr the deferred-activation walk
    // visits (position-independent). // per §28.3 / stdlib §5 (#7201)
    void checkLazyZipMintingCombiner(const ast::CallExpr& ce);
    // The first return-path expression of `lam` (an inline lambda selector) that
    // MINTS a fresh cleanup-bearing value (lazySelectSelectorReturnMints), or
    // nullptr if none does. Scans the `=> E` body or the block body's `return`
    // statements, never crossing a nested lambda (its returns belong to it) —
    // mirrors the SB01-B return walk. Shared by the `Select` (#1917), `Min`/
    // `Max` (#1915) and `Zip` (#7201) minting-callback rejects. // per §28.3 /
    // stdlib §5
    const ast::Expr* selectorLambdaMintingReturn(const ast::LambdaExpr& lam);
    // The first return-path expression of a METHOD-REFERENCE callback — the
    // callee's OWN body — that MINTS a fresh cleanup-bearing value, or nullptr
    // if none does. The same return-path walk as selectorLambdaMintingReturn,
    // over the method's `=> E` body or its block body's `return` statements. An
    // `async` method projects a Task frame (a different ownership contract) and
    // is never a mint. // per §28.3 / stdlib §5 (#7201)
    const ast::Expr* callbackMethodMintingReturn(const ast::MethodDecl& decl);
    // True when `retExpr` — a lazy `Select` selector's return value — mints a
    // fresh owned/heap value with no borrow source: an owned-class producer
    // (producerState == Owned), or a conditional either of whose arms mints.
    // A fresh STRING is no longer a mint (fix #7170 / #7215: §28.3 *Calls
    // mint* clause 7, *Bare-type-parameter returns* callee-side clause 1, K1.6,
    // stdlib §5, v0.361 — no ownership attaches at a runtime-managed
    // substitution; the runtime pools the results instead). A borrowed
    // projection (the element itself, a field / index read, a value-typed
    // projection) is NOT a mint and is admitted. // per §28.3 / stdlib §5
    // (#1917, #1931)
    bool lazySelectSelectorReturnMints(const ast::Expr& retExpr);
    // §28.3 / stdlib §9.6 (#1931): true when `ce` is a CALL to a STDLIB string-
    // minting method on a string receiver — the documented stdlib §9.6 (v0.197)
    // mint set (`ToUpper`/`ToLower`/`Substring`/`Trim`/`TrimStart`/`TrimEnd`/
    // `Replace`/`PadLeft`/`PadRight`/`Insert`/`Remove`). User overrides (which
    // may return a borrow) and non-string receivers are excluded. // per §28.3
    // / stdlib §9.6 (#1931)
    bool isStdlibStringMintingCall(const ast::CallExpr& ce);

    // True when `callResult`'s resolved type is one of the deferred-
    // activation frame shapes above: an iterator/async-iterator interface,
    // the lazy-query sentinel (mirrors DefiniteAssignment's
    // isLazyEnumerableExprType / codegen's isLazyEnumerableType — a Named
    // TypeRef with no declaration/astNode and at least one generic arg), or
    // Task/Task<T>/OwningTask<T>. // per §28.3, §29.3, §29.11, §30.1
    bool isDeferredActivationCallResult(const ast::Expr& callResult) const;

    // True when the enclosing method's DECLARED return type (`returnType_`) is
    // one of the deferred-activation frame shapes — an iterator/async-iterator
    // interface or a Task-family type. Read from the AST return-type node's head
    // name (as checkBorrowReturnedThroughOwningType reads it), so a frame
    // RETURNED under a deferred-activation type is recognized as the announced
    // frame residence rather than an escape (§28.14 *Call-bounded × deferred
    // activation*, v0.196). The lazy-query sentinel never appears as a written
    // return type, so only the named interfaces / Task are matched here.
    // // per §28.14, §28.3 v0.196
    bool returnTypeIsDeferredActivation() const;

    // #2343 (§28.14 *Call-bounded × deferred activation*, v0.196): per-lambda
    // sibling of returnTypeIsDeferredActivation, for the lambda's OWN `=>`
    // expression body. The frame-residence carve-out at an expr-body implicit
    // return needs the LAMBDA's return type (what ITS caller sees and
    // re-establishes against), not the enclosing method's returnType_. A lambda
    // with an explicit return-type ascription (lam->retType) reads that AST
    // node with the same head-name navigation as returnTypeIsDeferredActivation;
    // a lambda with an INFERRED return type has it equal to the exprBody's
    // resolved type, so isDeferredActivationCallResult(exprBody) alone is the
    // equivalent announcement (the inferred return type composes iff the body
    // is a frame). // per §28.14, v0.196, #2343
    bool lambdaReturnTypeIsDeferredActivation(
        const ast::LambdaExpr& lam, const ast::Expr& exprBody) const;

    // True when `arg` is a plain-argument "unbound owned temporary" per the
    // §28.3 Producers table: a bare `new T(...)` or call already classified
    // Owned by producerState, OR a call to a STATIC method (no receiver)
    // returning a disposable class/interface with no `owned` annotation —
    // the §28.3 "Factory methods and sourceless returns" rule, which treats
    // an unannotated static factory return as owned unconditionally (the
    // iterator-method carve-out there is a WARNING exemption only, not a
    // classification exemption — but producerState's own
    // staticFactoryReturnsFreshOwned helper deliberately excludes a
    // yield-only body, since it scans `return` statements for ITS purpose,
    // the local auto-drop obligation; that exclusion does not apply here).
    // // per §28.3
    bool isUnboundOwnedTempArg(const ast::Expr& arg);
    // Or a call that lends such an argument on, at a bare type parameter (§36.6).
    bool lendsUnboundTemporary(const ast::Expr& value);

    // True when argument `pos` of the deferred-activation call `ce` sits at a
    // PLAIN (non-`owned`) reference-typed parameter of a USER method/ctor — the
    // §28.3 "plain reference-typed arguments" the frame borrows. The borrow gate
    // that narrows the deferred-activation temp rule: an `owned`-parameter sink
    // (§29.8/§30.14 owned transfer) and any builtin callee with no resolvable
    // param list (Task.FromException/FromResult, Domain.Spawn, lazy queries —
    // which OWN or copy their args) return false, so an owned temp transferred
    // into a sink is not over-rejected. // per §28.3, §28.8, §29.8, §30.14
    bool deferredActivationArgIsPlainRefParam(const ast::CallExpr& ce,
                                              std::size_t pos) const;

    // #1818 (§28.3 "capture-set contribution", §28.14 frame residence, v0.196):
    // a carried source contributed to a deferred-activation frame by a plain
    // function-typed argument's captures. `ownedObligation` is true when the
    // captured source is a *live owned obligation of the enclosing frame* — an
    // `owned` parameter, or an owned local (a disposing `using var`, or a plain
    // owned local that auto-drops / becomes owned at scope end): a source the
    // enclosing frame itself disposes at scope exit, so a frame that captures it
    // and then escapes that scope would strand a borrow of a disposed object.
    // A plain (borrow) parameter or a borrow local is a carried source too but
    // NOT an owned obligation — it outlives the enclosing frame and the caller
    // re-establishes it (the transitive rows are later #1818 sub-tasks). // per
    // §28.3, §28.14, v0.196
    struct CapSource {
        const ast::IdentifierExpr* id;
        sema::Symbol* sym;
        bool ownedObligation;
    };

    // #1818 (§28.3 "capture-set contribution", v0.196): collect the carried
    // sources a plain function-typed ARGUMENT contributes to a deferred-
    // activation frame. Two provenance rows are handled: a LAMBDA LITERAL (T2 —
    // enumerate its captures via scopedCollectCaptures) and a METHOD REFERENCE
    // `obj.M` (T3 — its captured environment is the receiver, §27.6, reduced via
    // scopedCaptureWalkExpr; a static method reference reduces to a type root
    // that drops out). Both feed the SAME reduction, EXACTLY as
    // checkScopedAdmission does (`this`/`base` and receiver-mediated members
    // contribute nothing — a receiver is a caller-frame borrow that outlives
    // every local of this frame; a static / const / type / module ref
    // contributes nothing; a value-typed local lives in its heap capture cell —
    // the isBorrowableType gate; a lambda-internal parameter is not a capture of
    // the enclosing frame). A third row (T5, §28.3, v0.196) traces a plain
    // IDENTIFIER argument bound to a LOCAL to its provenance and contributes the
    // UNION of the traced forms' sources: a local bound to a lambda literal
    // (scopedLambdaLocalInit_) or a method reference (deferredMethodRefLocalInit_)
    // and never reassigned (scopedAssignedSyms_) recurses into that function
    // value's own row; a local carrying a call-bounded parameter
    // (callBoundedAlias_) contributes itself (a plain function param the caller
    // re-establishes — admitted). A reassigned or untraceable local contributes
    // nothing (conservative admit). An opaque function-typed parameter and a
    // plain-storage field fetch are later provenance rows and contribute nothing
    // here. // per §28.3, §27.6, §28.14, v0.196
    void deferredActivationCaptureSources(const ast::Expr& arg,
                                          std::vector<CapSource>& out);
    // True when the LocalSymbol names a *live owned obligation* — an owned local
    // the enclosing frame disposes at scope exit (a disposing `using var`, an
    // affine auto-drop local, or a null-then-reassigned owned local). The
    // owned-ness flags are populated by the dataflow before this post-pass runs
    // (Ownership.cpp). // per §28.3 v0.196
    bool localIsOwnedObligation(const sema::LocalSymbol* ls) const;

    // fix #5661 (§28.3 *Argument contributions* clause 4, v0.326): whether a
    // CAPTURED binding's declared type is borrow-bearing for the capture-set
    // reduction. isBorrowableType alone is not the whole answer in a generic
    // body: it classifies a bare type parameter as NOT borrowable (a Named
    // TypeRef with a null declaration, §28.9's runtime-managed remainder), so a
    // `var t := new T()` captured by a closure riding a returned frame was
    // silently dropped as a value-typed capture. Clause 4 reads a type-parameter-
    // typed argument "at a type parameter admitting a class or interface
    // substitution, what a class- or interface-typed argument contributes", and
    // §28.1 clauses 3/5 fix the generic body's weakest assumption to
    // class-or-interface with the `where T: value` exclusion — so such a capture
    // IS borrow-bearing here. Everything else (value builtins, primitives,
    // function values, records) keeps isBorrowableType's answer verbatim.
    // // per §28.3 v0.326, §28.1 v0.326, §14.2
    bool captureTypeIsBorrowBearing(const sema::TypeRef* t) const;
    // fix #9221 (§28.1 clause 3, §35.5, §19.3, v0.359): the type-parameter
    // row of `captureTypeIsBorrowBearing`, asked on its own — is `t` a BARE
    // type parameter of the analysed body that admits a class or interface
    // substitution (not `where T: value`)? §28.1 clause 3: "The generic body
    // type-checks under the class-or-interface assumption", so a value of such
    // a type is held to the rules a class-typed value is held to. Recognized
    // by the AST head name against the body's own parameter name set, never
    // by the null-declaration Named shape alone (which builtins share).
    // // per §28.1 v0.359, §14.2
    bool typeRefIsClassAssumedTypeParam(const sema::TypeRef* t) const;
    // fix #5661: true when `head` names one of the analysed body's own generic
    // parameters (method-level or enclosing-type-level, the extension-block
    // vector included) and is NOT `where T: value`-constrained — §28.1 clause 5's
    // exclusion. Recognized POSITIONALLY (the name-set membership test
    // computeBareReturnContext uses), so a 0-arity builtin sharing the
    // null-declaration Named shape is not mistaken for a type parameter.
    // // per §28.1 v0.326, §28.3 v0.326, §14.2
    bool typeParamAdmitsClassOrInterface(std::string_view head) const;
    // fix #8785: the two halves of the question above, asked separately —
    // does `head` name one of the analysed body's own generic parameters, and
    // is that parameter `where T: value`-constrained (§14.2)?
    // // per §28.1 v0.326, §14.2
    bool typeParamIsDeclaredHere(std::string_view head) const;
    bool typeParamIsValueConstrained(std::string_view head) const;

    // fix #9053 (§28.3 K3.1, §28.11, §14.2, §14.4, §3.6 rule 2, v0.359): the
    // OWNING-COLLECTION ELEMENT-CATEGORY question's own two predicates, over
    // the scope `setGenericScope` installs (NOT `genericCtx_` — see that
    // setter's header):
    //
    //   * `owningElemParamIsDeclaredHere(head)` — does `head` name one of the
    //     analysed body's own type parameters (method-level or enclosing-type-
    //     level)? Recognized POSITIONALLY, so a 0-arity builtin sharing the
    //     declaration-less Named shape (`Guid`, `Range`, …) is not mistaken
    //     for a type parameter.
    //   * `owningElemParamIsClassForced(head)` — is that parameter `where
    //     T: class`? §14.2's `class` constraint states exactly that every
    //     substitution is a class or interface, so the element category
    //     (§28.11 / §3.6 rule 2) is settled at the declaration.
    // // per §14.2, §28.11, §3.6 rule 2
    bool owningElemParamIsDeclaredHere(std::string_view head) const;
    bool owningElemParamIsClassForced(std::string_view head) const;

    // fix #3746 (§28.3 *Captured owned bindings*, v0.286): the ONE both-kinds
    // form of the question above — "is this symbol a binding whose owned value
    // THIS frame disposes?" §28.3 names the category once ("an owned local or
    // `owned` parameter of the enclosing body"); #1818's capture reduction had
    // already answered it for both, spelled inline at one site, and the
    // store-escape source resolution answered a narrower question at another.
    // This is that one spelling, so the two cannot drift. A symbol that is
    // neither a local nor a parameter (a field, a method) is not a binding of
    // this frame and answers false. // per §28.3, v0.286
    bool symbolIsOwnedObligation(const sema::Symbol* sym) const;

    // #1818 (§28.14 "Call-bounded × deferred activation", v0.196): true when
    // argument `pos` of the deferred-activation call `ce` sits at a PLAIN
    // (empty-modifier) parameter of a resolved USER method/ctor — the frame-
    // residence position whose callback captures the returned frame carries.
    // A `scoped` function parameter is storage-bounded and its capture admission
    // is handled by checkScopedAdmission (excluded here to avoid a double
    // diagnostic); an `owned`/`ref`/`out` parameter is a sink; a builtin callee
    // with no resolvable param list stays out of this FIRST-row check
    // (conservative — the stdlib lazy operators are a later #1818 sub-task).
    // // per §28.14 v0.196
    bool deferredActivationArgIsPlainFuncSlot(const ast::CallExpr& ce,
                                              std::size_t pos) const;

    // #1818 T9 (§28.14 `scoped`-field read-out bar, v0.196): true when `e` reads
    // a `scoped` FIELD as a value — a bare `_f`, `this._f`, or another object's
    // `other._f` — resolving to a `scoped`-modified FieldSymbol; names it in
    // `nameOut`. Passing such a read into a deferred-activation plain function-
    // typed position is the barred escaping read-out §28.14 names (the critique's
    // `Sneak` counterexample): the stored capture-bearing callback would ride the
    // returned frame beyond the bounding object's control and past severance's
    // reach. `this`'s OWN scoped field read out as a bare `_f`/`this._f` is
    // already rejected by the callee-side scoped scan (scopedCalleeWalkExpr,
    // kind 2); this covers the case that scan misses — another object's scoped
    // field — with a distinct diagnostic. // per §28.14 v0.196
    bool scopedFieldReadArg(const ast::Expr& e,
                            std::string_view* nameOut = nullptr) const;

    // #1818 T10 (§28.14 frame residence / §30.1, v0.196): true when the call
    // result is a Task-family (async) deferred-activation frame — `Task<T>` /
    // `OwningTask<T>`. The carried-source reject uses it to speak the §30.1
    // async settlement remedy (await the task in the source's scope) rather than
    // the iterator/lazy-query "materialize a collection" remedy. // per §28.14,
    // §30.1 v0.196
    bool callResultIsAsyncTask(const ast::CallExpr& ce) const;

    // -- Async-readiness 3c: SuspendLocal annotation + completion edges --------
    //
    // §30.5 / §30.9. Classify each owned local as suspend-local (live range
    // crosses an await) vs activation-local, recording the result on its
    // LocalOwnership.suspendLocal. Adds synthetic completion edges from each
    // await-bearing CFG block to the exit so the abandonment/cancellation
    // exits give a suspend-local the same frame-disposal treatment as the
    // §28.3 exception-path discharge. See the rationale block in Ownership.cpp.
    // // per §30.5, §30.9, §30.8
    void annotateSuspendLocals(const flow::CFG& cfg);
    void addCompletionEdges(flow::CFG& cfg);

    // Async-readiness 3c: the set of LocalDecls whose owned local is a
    // suspend-local candidate (declared at/before an await in CFG order; the
    // conservative over-approximation `annotateSuspendLocals` computes). Read
    // by handleLocalDecl to set LocalOwnership.suspendLocal when the local is
    // created. Empty for a synchronous body (annotateSuspendLocals is not
    // called) and for an async body with no await. // per §30.5
    std::unordered_set<const ast::Node*> suspendLocalDecls_;

    // Async-readiness 3c (§30.5 line ~6068): the set of `await` UnaryExprs that
    // appear directly as the value of a `return` statement. A Pattern A
    // `return await Producer()` is an explicitly-admitted owning position even
    // though `Producer()` is a bare call — the producer's task is owned by the
    // enclosing state machine and the borrow flows into the outer Pattern A
    // task's result slot. Populated by collectOwnedConsumingAwaitsStmt's
    // ReturnStmt branch (alongside the owned-consuming set) and consulted by
    // the Pattern A site check. // per §30.5
    std::unordered_set<const ast::UnaryExpr*> returnPositionAwaits_;

    // Async-readiness 3c (§30.5 line ~6110): the Pattern B await is
    // owned-consuming WITH RESPECT TO ITS OPERAND — awaiting an owned task
    // local consumes that local. When the await's operand is a bare owned
    // task local, mark it consumed (Disposed) so a straight-line SECOND await
    // of the same bound local is a read-after-consume (the statically-
    // detectable slice of the §30.4 single-consumer rule). Called from the
    // discharge/decl transfer functions on each await operand. // per §30.5
    void recordAwaitOperandConsume(const ast::Expr& awaitOperand,
                                   SourceLocation loc);

    // §30.5 / §30.4 (#834): true when `e`'s static type is `OwningTask<...>`
    // (the single-consumer owning task an `await` consumes); generic-safe
    // (name-head based), unlike awaitTaskKind's result-class gate.
    bool operandIsOwnedTaskType(const ast::Expr& e);

    // -- §28.14 (v0.175, #808): scoped callback parameters -------------------
    //
    // Storage-bounded capture. Two checker halves:
    //   CALL-SITE ADMISSION — a closure argument bound to a `scoped` formal is
    //   admitted iff the call's BOUNDING OBJECT resolves to a `using var` /
    //   `await using var` local L (constructor→constructed, owned-return-as-
    //   initializer→returned, else receiver) and every captured source is
    //   declared BEFORE L; the sources are then FROZEN (no move / dispose /
    //   reassign) until L's scope exits.
    //   CALLEE VERIFICATION — a `scoped` parameter may only be invoked, stored
    //   into a `scoped` field of `this`, or forwarded to a `scoped` parameter
    //   of a call on `this`; a `scoped` FIELD may only be invoked, overwritten
    //   from a `scoped` parameter, cleared to null, or null-compared.
    //
    // Both run as SYNTACTIC pre-passes at the start of run() (before the CFG
    // dataflow), so each diagnostic is emitted exactly once and the freeze map
    // is complete before the dataflow's enforcement hooks fire. // per §28.14

    // Declaration-order index of every local declaration node, assigned in
    // source order by scopedPreScan (which — unlike collectLocalDepths — also
    // walks lambda bodies). Keys: LocalDecl*, ForStmt* (iteration variable),
    // `out owned var` IdentifierExpr*. Parameters and `this` precede every
    // local (they have no entry; absence + ParameterSymbol/this = index -1).
    std::unordered_map<const ast::Node*, int> scopedDeclOrder_;
    int scopedDeclCounter_ = 0;
    // Initializer expression -> its `using var`/`await using var` LocalDecl,
    // for bounding forms 1 (constructor) and 2 (owned-return initializer).
    std::unordered_map<const ast::Expr*, const ast::LocalDecl*>
        scopedInitOfUsingLocal_;
    // §28.14 form 3 (v0.180, #1541): the RHS call expression of a `:=` whose
    // target is an `owned` field of `this` (`_sub := ticks.Subscribe(h)`). When
    // such a call's return is owned, its stored callback is bounded by `this`
    // (the owned field is disposed with `this`, severing the registration).
    std::unordered_set<const ast::Expr*> scopedInitOfOwnedFieldOfThis_;
    // The enclosing method's own parameter symbols — distinguishes a real
    // capture of a method parameter from a lambda-internal parameter.
    std::unordered_set<sema::Symbol*> methodParamSet_;
    // #2342 (§28.14): when non-null, `scopedCollectCaptures` records each
    // visited lambda's OWN parameter symbols into the pointed-to set. Set
    // transiently by `checkScopedAdmission` while collecting the captures of
    // the FORWARDED lambda (its own params + those of any lambda nested
    // within it are NOT captures — they are internal to the forwarded
    // closure; params of an enclosing lambda or the method ARE captures).
    // Null outside that one collection so the many other `scopedCollectCaptures`
    // call sites are unaffected. // per §28.14, #2342
    std::unordered_set<sema::Symbol*>* scopedLambdaInternalSink_ = nullptr;
    // §28.3 v0.196 (#1910): the enclosing method's ordered parameter symbol
    // list (matches md->params position-for-position). Used by
    // checkInstanceBorrowReturn to map a ParameterSymbol* back to its
    // positional index when the S10 carve-out's positional-source check
    // needs to know whether the parameter is at a SOURCE position in the
    // inherited declaration. Empty when no params were threaded (rare —
    // constructors/destructors).
    std::vector<sema::Symbol*> paramSyms_;
    // §28.14 freeze (v0.273): source symbol -> {bounding local's name,
    // admission call site, scope-exit offset}. A frozen source may not be
    // moved from, disposed, or reassigned in the INTERVAL
    // [admissionLoc.offset, scopeEndLoc.offset). The freeze ends at L's
    // scope exit (v0.273); L's scope-exit offset is the end of L's enclosing
    // block, computed at pre-scan time (scopedLocalScopeEnd_ below) and
    // stamped here. v0.273 corrects the v1 bound that kept the freeze for
    // the rest of the method — sound but over-rejecting mutation after L's
    // block closed (the `do … end` lift idiom Guide 1 §10 and stdlib §2.21
    // teach). // per §28.14 (v0.273)
    struct ScopedFreeze {
        std::string_view boundingName;
        SourceLocation admissionLoc;
        SourceLocation scopeEndLoc;
    };
    std::unordered_map<sema::Symbol*, ScopedFreeze> scopedFrozen_;
    // §28.14 v0.273: a `using var`/`await using var` local's scope-exit
    // offset is the END of its enclosing block — the offset just past the
    // `end` (or, at the outermost level, past the last body statement).
    // Populated by `scopedPreScan` (and the recursive `scopedPreScanStmt`)
    // using `scopedBlockEndStack_`; consulted at the freeze-emplace site in
    // `checkScopedAdmission`. Keys: the LocalDecl* of a using-var local.
    std::unordered_map<const ast::Node*, SourceLocation> scopedLocalScopeEnd_;
    // §28.14 v0.273: stack of enclosing-block `span.end` offsets maintained
    // during pre-scan. Initialized with the method body's effective end (the
    // last statement's `span.end`); pushed when entering a `do … end` block
    // (its `span.end` is the offset past the `end`); popped on exit. Other
    // block forms (if/while/for/try/case) currently share the enclosing
    // stack frame — `for`/`while` ALSO push their own `span.end` onto the
    // sibling `scopedLoopEndStack_` (below) for bound 2(b); the
    // freeze-interval upper bound for a `using var` is the MAX of the two
    // stacks' tops at declaration time. // per §28.14 (v0.273)
    std::vector<SourceLocation> scopedBlockEndStack_;
    // §28.14 v0.273 bound 2(b): stack of enclosing-LOOP `span.end` offsets.
    // When a `using var` is declared inside a loop body, its scope-exit is
    // pushed out to the innermost enclosing loop's end (the loop ends AFTER
    // the inner block, and a lift at the block's end would otherwise re-admit
    // the capture over a source the previous iteration consumed). Pushed at
    // while/for entry, popped at exit. Empty when no enclosing loop; in that
    // case the freeze interval uses `scopedBlockEndStack_.back()` alone.
    // // per §28.14 (v0.273, bound 2(b))
    std::vector<SourceLocation> scopedLoopEndStack_;
    // #7406 (§28.10 *`using var` initialized from a borrow*, v0.350): the
    // end of a `using var`'s INNERMOST enclosing statement list — the
    // using-var's lexical scope, over which a borrow-pin freezes its source
    // ("until the using-var's scope ends"). Unlike `scopedLocalScopeEnd_`
    // (the §28.14 bound, which stamps only `do … end` / loop ends and widens
    // to the enclosing loop by bound 2(b)), every block form is a scope here:
    // the method or lambda body, an `if` / `elif` / `else` branch, a `while`
    // or `for` body, a `do … end`, a `try` body, a `catch` arm, a `finally`
    // and a `case` arm. Stamped by `scopedPreScan`; read only by
    // `checkConsumeFreeze`'s pin loop. Keys: the `using var`'s LocalDecl.
    std::unordered_map<const ast::Node*, SourceLocation> usingPinScopeEnd_;
    // #7406 (§28.10, v0.350): every `x := …` rebind of a local `x` (any
    // depth, lambda bodies included), as {target offset, root symbol of an
    // alias-producing right-hand side or null}. At a pin over the alias `x`
    // the pin loop reads the rebinds that REACH the pin
    // (`usingPinRebindReachesPin`): a rebind killed by a later rebind that
    // dominates the pin, or one in a branch disjoint from the pin, names
    // nothing the alias can hold at the pin. Stamped by `scopedPreScan`.
    std::unordered_map<const sema::Symbol*,
                       std::vector<std::pair<std::uint32_t, const sema::Symbol*>>>
        usingPinAliasRebinds_;
    // #7406 (§28.10, v0.350): the structure `usingPinRebindReachesPin` reads
    // the rebinds against, all as [begin, end] source-offset spans stamped by
    // `scopedPreScan`:
    //   * `usingPinBlockSpans_` — every statement list that is a dominance
    //     boundary: the method body, an `if` / `elif` / `else` branch, a
    //     loop body, a `try` body, a `catch` arm, a `finally`, a `case` arm
    //     and a lambda body. A `do … end` body is NOT one: it always runs, so
    //     a statement in it dominates what follows the block exactly as a
    //     statement of the enclosing list does. A rebind dominates the pin
    //     when its innermost block span contains the pin.
    //   * `usingPinLambdaSpans_` — every lambda literal. A rebind in another
    //     function body than the pin's runs at an unknown time relative to
    //     the pin, so it is read at its lambda's formation point when that
    //     lambda is nested in the pin's body, is never killed, and — when the
    //     pin is the one inside a lambda — always reaches the pin unless a
    //     rebind of the pin's own body kills it.
    //   * `usingPinLoopSpans_` — every `while` / `for` statement. A rebind
    //     after the pin in a loop body they share reaches the pin around the
    //     back edge unless a rebind between the loop's start and the pin
    //     dominates the pin.
    //   * `usingPinArmGroups_` — the arms of every `if` (each branch), `case`
    //     statement or expression (each arm) and `try` (each `catch` arm):
    //     one execution of the construct runs ONE arm, so a rebind in one
    //     arm and a pin in another are disjoint, and the rebind reaches the
    //     pin only around an enclosing loop's back edge.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> usingPinBlockSpans_;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> usingPinLambdaSpans_;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> usingPinLoopSpans_;
    std::vector<std::vector<std::pair<std::uint32_t, std::uint32_t>>>
        usingPinArmGroups_;
    // #7406 (§28.10, v0.350): does a rebind of the pinned alias at `rebindOff`
    // reach the pin at `pinAt` — can the alias still hold that rebind's
    // right-hand side when the pin is evaluated? `rebinds` is the alias's
    // whole rebind list (the kill candidates; the alias's own declaration is
    // passed in it as a rebind at the declaration's offset). See the span
    // members above for the rules.
    bool usingPinRebindReachesPin(
        std::uint32_t rebindOff, std::uint32_t pinAt,
        const std::vector<std::pair<std::uint32_t, const sema::Symbol*>>&
            rebinds) const;
    // #7406: the root symbol of an alias-producing right-hand side (`a`,
    // `a!`, `a.F`, `a?.F`, `a[i]`), or null for any other shape. Shared by
    // the pre-scan's rebind arm and the pin loop's declaration read.
    const sema::Symbol* usingPinAliasRhsRoot(const ast::Expr& v);
    // #7406: record a `while` / `for` statement's extent in
    // `usingPinLoopSpans_`.
    void noteUsingPinLoopSpan(
        const ast::Stmt& loop,
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    // #7406: record one construct's arms (the extent of each non-empty
    // statement list) as a group in `usingPinArmGroups_`.
    void noteUsingPinArmGroup(
        const std::vector<const std::vector<std::unique_ptr<ast::Stmt>>*>&
            arms);
    // #7406 (§28.10 *`using var` initialized from a borrow*, v0.350): does a
    // `using var` of this type HOLD a borrow of its initializer's source, so
    // that the pin freezes the source? A class or interface reference does
    // (a nullable one too, §3.6 *Nullable forms*), as does a value type that
    // holds borrows (§3.6 holds-borrows: a borrow-bearing record, inline
    // array or choice) and a bare type parameter the body reads under §28.1's
    // class-or-interface assumption. A value type that holds none, and a
    // runtime-managed type (a string, a function value, the `Type` token,
    // §28.9), hold no borrow: §28.10 "`using var` accepts a value-type or
    // runtime-managed right-hand side … the only effect is the
    // reassignability restriction", and §28.3.9 "a value-typed argument read
    // from it … is no borrow". An unresolved type is read as holding one.
    bool usingPinTypeHoldsBorrow(const sema::TypeRef* t) const;

    // §28.14 verifiable-subset widening (#1420 triage): a local initialized
    // with a LAMBDA LITERAL and never reassigned is a verifiable function
    // value at a scoped call site — its captures are the literal's captures
    // (`var h := (v) => box.Add(v); … evt.Subscribe(h);`). Maps the
    // LocalSymbol to its initializer lambda; consulted only when the symbol
    // is absent from scopedAssignedSyms_.
    std::unordered_map<sema::Symbol*, const ast::LambdaExpr*>
        scopedLambdaLocalInit_;
    // #1818 (§28.3 traced-local provenance row, v0.196): a local initialized
    // with a METHOD REFERENCE `obj.M` and never reassigned traces to that
    // reference's captured receiver — the deferred-activation capture check
    // (deferredActivationCaptureSources' traced-local row) consults this
    // alongside scopedLambdaLocalInit_ to reduce `var f := scale.Apply;
    // return Doubled(nums, f);` to the owned receiver `scale`. Maps the
    // LocalSymbol to its initializer MemberAccessExpr; consulted only when the
    // symbol is absent from scopedAssignedSyms_. Recorded by scopedPreScanStmt
    // in the same LocalDecl pass as scopedLambdaLocalInit_. // per §28.3 v0.196
    std::unordered_map<sema::Symbol*, const ast::Expr*>
        deferredMethodRefLocalInit_;
    // fix #7025 (follow-up, §21.1 / §27.6 / §28.2, v0.340): a local bound to
    // a method-group REFERENCE over a CLASS's own compiler-generated `Dispose`
    // (`var f := d.Dispose;` / `const f := d.Dispose;`) — the shape the
    // generated member leaves SYMBOL-less (§28.2: "the name is the
    // compiler's"), so `deferredMethodRefLocalInit_`'s MethodSymbol test
    // misses it and the §28.2 use-after-dispose machinery never saw the
    // group's CAPTURE of the receiver (§27.6: "the instance is captured at
    // formation — by reference for class- or interface-typed receivers").
    //
    // Keyed on the local's DECLARATION NODE (not its LocalSymbol) so the §21.1
    // `const` spelling — whose declaration is an `ast::LocalConstDecl`, a
    // different node — is found by the same lookup. Recorded by
    // scopedPreScanStmt; consulted at the group's INVOCATION site, where the
    // captured borrow is read (§28.2's use-after-dispose warning regime).
    std::unordered_map<const void*, const ast::MemberAccessExpr*>
        deferredGeneratedDisposeRefDecl_;
    // Every symbol that is an assignment target anywhere in the body
    // (including through an `out`/`ref` call argument). A lambda-literal
    // local among them is NOT verifiable (the binding may have been swapped
    // before the call site — the pre-scan is flow-insensitive).
    std::unordered_set<sema::Symbol*> scopedAssignedSyms_;
    // Every value that an assignment, or an argument of a call with a `ref` or `out`
    // location, can leave in a binding.
    std::unordered_map<const sema::Symbol*, std::vector<const ast::Expr*>>
        storedValues_;
    // §28.2 (v0.357) holder rule, #7435 / #7441 — two flow-insensitive sets
    // the same pre-scan fills, both consulted by `bindHeldBorrows`:
    //   heldBorrowOpaqueSyms_   a symbol stored into where the dataflow's
    //     `handleAssignment` does not see the store at its program point — an
    //     assignment inside a lambda body, or an `out` / `ref` argument. Such
    //     a variable is never a tracked SOURCE (the pass cannot say which value
    //     it holds when it is disposed).
    //   heldBorrowMemberStoreRoots_   the root local of a member / index chain
    //     that is an assignment target or an `out` / `ref` argument
    //     (`p.Item := e`, `M(ref p.Item)`). A record VALUE stored into that way
    //     gains sources (§9.7 *Member stores*: a member store "adds the
    //     sources of the borrows `e` carries to that set"), so it is never a
    //     tracked record HOLDER.
    // // per §28.2, §9.7
    std::unordered_set<const sema::Symbol*> heldBorrowOpaqueSyms_;
    std::unordered_set<const sema::Symbol*> heldBorrowMemberStoreRoots_;
    // The holders `bindHeldBorrows` tracked as a BOUND METHOD REFERENCE
    // (§27.6) — the diagnostic's wording only. A holder is never re-bound
    // (it would not be tracked), so the fact is the declaration's.
    // // per §28.2, §27.6
    std::unordered_set<const sema::Symbol*> heldBorrowMethodRefHolders_;
    // The holders `bindHeldBorrows` tracked as a CLOSURE over tracked holders
    // (#7441) — the diagnostic's wording only, as the set above.
    // // per §28.2, §27.5
    std::unordered_set<const sema::Symbol*> heldBorrowClosureHolders_;
    // The holders `bindHeldBorrows` tracked as a SPAN over the source's value
    // (#7441) — the diagnostic's wording only. // per §28.2, §28.3.9
    std::unordered_set<const sema::Symbol*> heldBorrowSpanHolders_;
    std::unordered_set<const sema::Symbol*> heldBorrowMemberHolders_;
    std::unordered_set<const sema::Symbol*> heldBorrowFrameHolders_;
    // The locals declared with a call whose value is a frame.
    std::unordered_set<const sema::Symbol*> heldFrameLocals_;
    // The scrutinee that an arm binding borrows from: a whole-value one
    // (`case a.F of var v => …`), or a payload of an owning choice. // per §39.3
    std::unordered_map<const sema::Symbol*, const ast::Expr*>
        matchBindingScrutinee_;
    // Every binding of a match that may hold a borrow, by the scrutinee. The match gives
    // each the sources that the scrutinee has there (§19.3), as a holder in `states_`.
    std::unordered_map<const ast::Expr*, std::vector<sema::Symbol*>> matchBindings_;
    void nameMatchBindingSources(const ast::Expr& scrutinee);
    // Set once any holder is bound in this method (`bindHeldBorrows`): the
    // `catch`-dispatch edge transform runs only for a method that binds one.
    bool anyHeldBorrows_ = false;
    // fix #9085: > 0 while the lambda-body pre-pass
    // (`applyUsingVarBorrowPinInLambdaStmt`) is walking a statement; read by
    // `checkInvokedClosureOverDisposedCapture`.
    int lambdaPrepassStmtDepth_ = 0;
    // Every `try … finally` of the body: where its uncertain kills begin and its
    // `finally` body's extent (source offsets), recorded by the pre-scan for
    // `heldBorrowKillPrecedesFinally`. // per §28.2
    struct HeldBorrowFinallySpan {
        std::uint32_t tryBegin = 0;
        std::uint32_t finallyBegin = 0;
        std::uint32_t finallyEnd = 0;
    };
    std::vector<HeldBorrowFinallySpan> heldBorrowFinallySpans_;
    // Deferred §28.14 admission work items: the walk indexes declarations and
    // records the maps above; the admission checks run AFTER the full walk so
    // scopedLambdaLocalInit_ / scopedAssignedSyms_ are complete. (Declaration-
    // order comparisons are unchanged: a source declared after the bounding
    // local now carries a LARGER index instead of no index — rejected the
    // same way.)
    struct ScopedAdmission {
        const ast::Expr* callNode;
        const ast::Expr* callee;
        const ast::NewExpr* ne;
        const ast::Expr* arg;
        // §28.14 form 4 (v0.180, #1541): non-null for an `event += handler`
        // store — the event member-access expression whose chain head bounds
        // the callback. When set, the bound is resolved by
        // resolveChainHead(eventTarget) rather than the callee/using-var path.
        const ast::Expr* eventTarget = nullptr;
    };
    std::vector<ScopedAdmission> scopedAdmissionQueue_;

    // §32.5 (v0.186, #1719): extern calls whose argument list contains both an
    // `out` recipient and a callback are checked after scopedPreScan's whole-body
    // walk, when traceable lambda-local initializers and reassignment facts are
    // complete. The callback may run before native code initializes the `out`
    // recipient, so its capture set must not contain that same binding. Direct
    // lambdas, method references, and never-reassigned lambda/method-reference
    // locals have statically visible capture sets. // per §32.5
    std::vector<const ast::CallExpr*> externOutCaptureCallQueue_;
    void checkExternOutCallbackCapture(const ast::CallExpr& call);

    // §28.14 (v0.180) bounding-object resolution result. The object whose
    // teardown bounds a stored callback: a `using var`/`await using var` local
    // (forms 1/2/5, and form 4 with a local chain head), or `this` (forms 3/4 —
    // an `owned` field of `this`, or a `this`-rooted owned/event-backing member
    // chain). None = no usable bound (capture-free callbacks only).
    struct ScopedBound {
        enum class Kind { None, UsingLocal, This } kind = Kind::None;
        const ast::LocalDecl* local = nullptr;  // valid iff kind == UsingLocal
    };

    // Walk the body once: assign scopedDeclOrder_, record using-var
    // initializer anchors, then check every call with a `scoped` formal
    // (admission) and every use of a `scoped` param / field (callee rules).
    void scopedPreScan(const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void scopedPreScanVerdicts();
    void scopedPreScanStmt(const ast::Stmt& s);
    void scopedPreScanExpr(const ast::Expr& e);

    // fix #7025 (follow-up, §27.6 / §28.2, v0.343): TRUE while the pre-scan
    // is visiting a CALL's CALLEE.
    //
    // A callee member access (`d.Dispose()`, `d.Ping()`) is a CALL to the
    // member, NOT a method-group FORMATION (§27.6 forms the group only when
    // the member access is used as a VALUE). So the callee must NOT stamp the
    // receiver's §27.6 borrow fact: stamping it would make EVERY explicit
    // `Dispose()` defer its reclaim — a wholesale change of the disposal
    // lowering, far beyond the shape this fix is about.
    //
    // Everything else that reaches a member access — a call ARGUMENT, a
    // `return` value, a discarded expression statement, a lambda body, a
    // collection literal element — IS a formation site and does stamp.
    bool preScanInCallCallee_ = false;

    // True when the call's formal at `argPos` is `scoped`. Resolves user
    // methods/ctors via sema symbols, builtin TaskScope.Spawn by receiver
    // type name, and function-VALUE callees via their Function TypeRef.
    //
    // fix #3785 (§22.5 / §28.14, v0.286): the METHOD arm reads the
    // §22.5-BOUND formal, not the source position — passing the call's
    // argument list lets it look the bound formal up by name.
    bool scopedFormalAt(const ast::Expr* callee, const ast::NewExpr* ne,
                        const std::vector<ast::CallArgument>* args,
                        std::size_t argPos);

    // §24 / stdlib §6.5, §6.1 (v0.175 signatures; enforced per #1420): true
    // when `callee` is a builtin subscribe-and-store call whose handler formal
    // at `argPos` is `scoped` — `<event>.Subscribe(handler)` (the target
    // resolves to an EventSymbol, or the receiver's static type is
    // EventSource / AsyncEventSource / IEvent / IAsyncEvent) or
    // `<token>.Register(callback)` (receiver type CancellationToken). Both
    // return `owned Subscription` (stdlib §2.11), so the §28.14 bounding
    // object resolves per form 2 (owned return initializing a `using var`) —
    // see scopedBoundingLocal. As of v0.180 (#1541) `EventSource<T>.Add` /
    // `AsyncEventSource<T>.Add` are `scoped` too (§24): a bare/qualified
    // `<event>.Add(handler)` (and the `+=` desugaring) admits per §28.14
    // bounding form 4 (the event's containing instance). `Remove` stays
    // call-bounded.
    bool builtinScopedCallbackFormal(const ast::Expr* callee,
                                     std::size_t argPos) const;
    // Name-head matchers for the builtin receiver types above (the same three
    // TypeRef fallbacks as typeRefIsTaskScope).
    bool typeRefIsEventSourceLike(const sema::TypeRef* rt) const;
    bool typeRefIsCancellationToken(const sema::TypeRef* rt) const;

    // §28.14 call-site admission for one argument bound to a scoped formal.
    // `callNode` is the CallExpr / NullCondCallExpr / NewExpr node; `eventTarget`
    // is non-null only for the `event += handler` store (form 4).
    void checkScopedAdmission(const ast::Expr& callNode,
                              const ast::Expr* callee, const ast::NewExpr* ne,
                              const ast::Expr& arg,
                              const ast::Expr* eventTarget = nullptr);

    // Resolve the §28.14 bounding object of a call: forms 1/2 (using-var
    // initializer), form 3 (owned-return → `owned` field of `this`), forms 4/5
    // (the receiver's member-chain head). ScopedBound::None when no bound is
    // usable (plain expression receiver, borrow-field hop, non-initializer
    // owned return, …). // per §28.14
    ScopedBound scopedBoundingLocal(const ast::Expr& callNode,
                                    const ast::Expr* callee,
                                    const ast::NewExpr* ne);

    // §28.14 (v0.180, #1439/#1545 "scoped construction"): true when `e`'s
    // resolved static type is a non-value-builtin class or interface — the
    // type category `checkScopedIsFunctionTyped` admits alongside function
    // types (TypeResolution_Names.cpp). Used to route a `scoped` call-site
    // argument to the single-source borrow-admission path below instead of
    // the closure-capture path above.
    bool scopedArgIsClassBorrow(const ast::Expr& e) const;

    // §28.14 (v0.180, #1439/#1545): true when `target` is `this.<field>` (or
    // the bare implicit-`this` field spelling) resolving to a FieldSymbol
    // that is NOT `owned` — the admitted storage slot for a class/interface-
    // typed `scoped` parameter (an ORDINARY non-owned back-reference field,
    // §28.5/§28.3 — no `scoped` field marker is used or required for this
    // shape, unlike the function-typed case's `scoped` field).
    bool exprIsReceiverPlainFieldOfThis(const ast::Expr& target) const;

    // §28.14 forms 4/5 (v0.180): resolve the chain head of a subscription
    // receiver (`<recv>.Add`/`+=`, or the receiver of a scoped call). Every hop
    // must be an `owned` field or a compiler-generated event backing member;
    // the head is `this` (forms 3/4) or a `using var` local (form 4 with a
    // local chain head / a form-5 receiver). A bare `this`/`base` *direct*
    // receiver is form 5 and yields no bound (only forms 3/4 reach `this`,
    // through a member hop). A borrow-field hop, an indexer, a getter, or a
    // plain-local head yields None.
    ScopedBound resolveChainHead(const ast::Expr* recv);
    ScopedBound chainHeadRec(const ast::Expr* e);

    // COMPLETE capture enumeration for a lambda argument (statements,
    // expressions, patterns, nested lambdas; `this` is an IdentifierExpr and
    // is collected like any identifier). Unlike collectLambdaIdentifiers this
    // walks every statement/expression form — a missed capture would be a
    // silently-admitted escape. `declared` accumulates the lambda's own
    // params/locals so uses of lambda-internal names are not captures.
    // §28.3 closure bullet *Set-erasing positions* (v0.330): a function value
    // with a non-empty source set may not be passed to a set-erasing
    // parameter.  Determines whether `arg` is a function value with captures.
    bool exprIsFunctionValueWithNonEmptyCaptureSet(const ast::Expr& arg);
    // fix #8785 (fix-forward; §28.3 closure bullet, *Provenance* clause 6,
    // v0.359): the set-erasing positions `scopedPreScanExpr` meets — the
    // receiver of an extension call whose head is `Object`, an argument of a
    // parameter declared at a bare type parameter, an argument of a parameter
    // declared `Object` — queued in walk order and judged by `scopedPreScan`
    // AFTER the walk (`reportSetErasingPosition`), as the §28.14 admissions
    // are (`scopedAdmissionQueue_`). A local's set is "the union ... over
    // every assignment that reaches the read", and the walk has not yet
    // recorded an assignment that follows the read in the text: one that
    // reaches it around a loop's back edge, or from a lambda body. Judged
    // inline, such a local read as never reassigned.
    enum class SetErasingPosition {
        ExtensionObjectReceiver,
        BareTypeParameter,
        ObjectParameter,
    };
    struct SetErasingCheck {
        SetErasingPosition position;
        const ast::Expr* value;
    };
    std::vector<SetErasingCheck> setErasingCheckQueue_;
    void reportSetErasingPosition(const SetErasingCheck& c);
    // fix #8963 (§28.3 closure bullet, *Provenance* clause 3 / *Set-erasing
    // positions*, v0.359): the set-erasing positions the DECLARATION-SITE and
    // EXPRESSION-BODY walk meets are queued in the SAME queue
    // `scopedPreScanExpr` fills and judged by the SAME
    // `reportSetErasingPosition`, so the two walks cannot disagree about a
    // verdict.
    //
    // Queue the set-erasing position of ONE argument at ONE formal — the
    // same two positions `scopedPreScanExpr` queues (a parameter declared
    // `Object`, and a bare type parameter), read off the SAME `CalleeFormals`
    // view, so the two walks cannot disagree about which argument sits at
    // which formal. // per §28.3
    void queueSetErasingPosition(const CalleeFormals& f, std::size_t bp,
                                 const ast::Expr& value);
    // True while the declaration-site / expression-body set-erasing walk
    // runs: it seeds each lambda's own call-bounded parameters and queues the
    // set-erasing positions it meets.
    bool setErasingDeclWalk_ = false;
    // fix #8871 (§28.3 closure bullet, *Provenance* clauses 1 and 6, v0.359):
    // the flow facts the set-erasing verdict reads a local or parameter
    // through. "A local or parameter contributes, at each read, the union of
    // the sets of the forms the flow analysis traces it to, over every
    // assignment that reaches the read — a captured local or parameter over
    // every assignment to it in any body (clause 1)". Built by
    // `setErasingFlowBuild` — its own COMPLETE walk of the body (every
    // statement kind, every expression kind through `forEachSyncSubExpr`,
    // lambda bodies and binding atoms included), run only for a body that
    // queued a set-erasing position. The walk records, in evaluation order:
    //   * a STRUCTURE tree (`SetErasingFlowNode`): one node per conditional
    //     arm (an `if` branch, a `case` arm, a `catch` arm), per `try` body
    //     and `finally` block, per loop, per lambda body. A position is
    //     (innermost node, sequence number) — never a source span;
    //   * every definition of a local or parameter: its declaration
    //     (`seFlowDeclPos_`, keyed by the declaring node) and each
    //     assignment (`seFlowDefs_`); an `out`/`ref` argument is an untraced,
    //     non-killing definition;
    //   * the position of every identifier read (`seFlowReads_`);
    //   * the CAPTURED bindings (`seFlowCaptured_`): used in a lambda body
    //     that does not declare them.
    enum class SetErasingFlowKind { Root, Arm, Block, Loop, Lambda };
    struct SetErasingFlowNode {
        int parent;
        SetErasingFlowKind kind;
        const void* group;  // an Arm's construct: sibling arms are disjoint
        int lambda;         // innermost enclosing Lambda node, 0 = the body
    };
    struct SetErasingFlowPos {
        int node = 0;
        unsigned seq = 0;
    };
    struct SetErasingFlowDef {
        const ast::Expr* value;  // null with `traced`: contributes nothing
        bool traced;             // false: a form this body cannot trace
        bool kills;              // a plain `:=` or a declaration
        bool positioned;         // false: reaches every read
        SetErasingFlowPos pos;
        // fix #8896 (§28.3 *Provenance* clause 3, v0.359): with `traced` and
        // a null `value`, a definition whose set is NON-EMPTY on its own — a
        // plain function-typed parameter's incoming value, which "contributes
        // itself".
        bool nonEmpty = false;
        // fix #9075 (§28.3 *Provenance* clause 6 and *A `ref` or plain `out`
        // location outlives the call*, v0.359): an `out`/`ref` argument
        // overwrites its local with a value this body does not trace, but the
        // callee can only write into it a value it holds: the current value
        // of a `ref` argument of the SAME call (this one's own prior value
        // and, for a swap, its sibling's). Those reads' sets are joined into
        // the definition's.
        std::vector<const ast::Expr*> refSources;
        // fix #9310 (§28.3 *Provenance* clause 1, v0.359): the definition
        // STORES its `value` into the binding — a declaration's initializer,
        // a `:=` or a `??=` (not a compound assignment, whose value is an
        // operand, nor an `out`/`ref` argument).
        bool stores = false;
    };
    std::vector<SetErasingFlowNode> seFlowNodes_;
    int seFlowCur_ = 0;
    unsigned seFlowSeq_ = 0;
    bool seFlowComplete_ = false;
    std::unordered_map<const sema::Symbol*, std::vector<SetErasingFlowDef>>
        seFlowDefs_;
    std::unordered_map<const ast::Node*, SetErasingFlowPos> seFlowDeclPos_;
    std::unordered_map<const ast::Expr*, SetErasingFlowPos> seFlowReads_;
    std::unordered_map<const sema::Symbol*, int> seFlowParamLambda_;
    std::unordered_set<const sema::Symbol*> seFlowCaptured_;
    void setErasingFlowBuild(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void setErasingFlowBuildExpr(const ast::Expr& e);
    void setErasingFlowReset();
    std::unordered_set<const void*> seFlowExhaustive_;
    void setErasingFlowStmt(const ast::Stmt& s);
    void setErasingFlowStmts(const std::vector<std::unique_ptr<ast::Stmt>>& ss);
    void setErasingFlowExpr(const ast::Expr* e);
    void setErasingFlowUse(const ast::IdentifierExpr& id);
    // fix #9034 (§28.3 closure bullet, *Provenance* clause 3 / *Set-erasing
    // positions*, v0.359): true while the ACCESSOR-BODY set-erasing walk runs
    // (`checkSetErasingPositionsInAccessorBody`).  The walk is the ownership
    // pass's own flow walk, which already reaches every statement and every
    // expression of the body (lambda bodies included); the flag asks it for
    // the two things the §28.3 verdict needs and that walk does not
    // otherwise do — seed each LAMBDA's own plain function-typed parameters
    // as call-bounded (Provenance clause 3), and queue the set-erasing
    // positions the body meets.
    bool setErasingAccessorWalk_ = false;
    // fix #9034: queue the set-erasing positions of ONE call — the three
    // positions the block-body walk queues at a call: an argument of a
    // parameter declared `Object`, an argument of a parameter declared at a
    // bare type parameter, and the receiver of an extension call whose head
    // is `Object` — read off the SAME `CalleeFormals` view the block-body
    // walk reads, so the two walks cannot disagree about which argument sits
    // at which formal. // per §28.3
    void queueAccessorSetErasingPositions(
        const ast::Expr* callee, const std::vector<ast::CallArgument>& args,
        const ast::NewExpr* ctor);
    template <typename F>
    void setErasingFlowIn(SetErasingFlowKind kind, const void* group, F&& f) {
        const int saved = seFlowCur_;
        const int self = static_cast<int>(seFlowNodes_.size());
        seFlowNodes_.push_back(
            {saved, kind, group,
             kind == SetErasingFlowKind::Lambda ? self
                                                : seFlowNodes_[saved].lambda});
        seFlowCur_ = self;
        f();
        seFlowCur_ = saved;
    }
    bool setErasingFlowAncestorOrEqual(int anc, int node) const;
    bool setErasingFlowDisjointArms(int a, int b) const;
    int setErasingFlowCommonLoop(int a, int b) const;
    void setErasingFlowLocalDefs(const sema::LocalSymbol& ls,
                                 std::vector<SetErasingFlowDef>& defs) const;
    bool setErasingFlowReaches(const SetErasingFlowDef& d,
                               const SetErasingFlowPos& read,
                               const std::vector<SetErasingFlowDef>& defs) const;
    // The source set of a function-valued expression, as far as this body
    // traces it. `Untraced` is a form whose provenance the trace does not
    // follow (a method call's result, a member read, an `out` argument, a
    // `scoped` parameter's incoming value). // per §28.3
    enum class SetErasingSourceSet { Empty, NonEmpty, Untraced };
    SetErasingSourceSet setErasingSourceSet(
        const ast::Expr& e, bool direct,
        std::unordered_set<const ast::Expr*>& visited);
    bool lambdaHasCountedCapture(const ast::LambdaExpr& lam, bool countAll);
    // fix #8785 (§28.3 closure bullet *Provenance* clause 1, v0.359): does this
    // CAPTURED binding contribute a source to the closure's source set?  Only
    // a capture POSITIVELY identified as a value type that holds no borrow
    // (`captureTypeHoldsNoBorrow`) contributes nothing, so the closure stays
    // capture-free and is admitted at a §28.3 set-erasing position; every
    // other capture — an owned binding of any type, a `ref`/`out` parameter,
    // a declaration-less stdlib class, a span, an unknown type — is counted.
    bool captureContributesSource(const sema::Symbol* sym);
    // fix #8785: the closed, positive "a value type that holds none" test of
    // §28.3 clause 1 (§3.6, §9.7, §35.4). `topLevel` is true at the capture's
    // own declared type (a captured `string` binding stays counted there; a
    // type parameter, `where T: value` included, is counted at every level);
    // `seen` is the record/choice walk's path guard and `env` its
    // instantiation substitution. // per §28.3, §3.6, §9.7
    bool captureTypeHoldsNoBorrow(
        const sema::TypeRef* t, std::unordered_set<const sema::TypeRef*>& seen,
        const common::RecordSubstEnv* env, bool topLevel);
    // fix #10474 (§27.6, §9.4, §28.14, v0.361): does the §27.6 capture of
    // THIS body's receiver contribute a source to the formed function value's
    // source set?
    //
    // The receiver is the enclosing type for a declared member's body and the
    // block's target type for an extension's body; the capture is BY COPY for
    // a value-shaped receiver (§27.6) and BY REFERENCE for a class- or
    // interface-typed one, and §9.4 reads the by-copy capture as "exactly
    // what a captured local of the receiver's type contributes — nothing
    // where the type holds no borrows (§3.6)". The verdict is therefore
    // `captureTypeHoldsNoBorrow` over the receiver's own type: a class or an
    // interface holds borrows (counted), a primitive or an enum or a
    // borrow-free record or choice holds none (contributes nothing), and a
    // GENERIC receiver is never positively no-borrow (§3.6 rule 2 reads it
    // per instantiation, and the body is not re-checked at one) — so it
    // stays COUNTED and the capture keeps needing a bound.
    bool receiverCaptureContributesSource();
    void scopedCollectCaptures(const ast::LambdaExpr& lam,
                               std::vector<const ast::IdentifierExpr*>& out);
    void scopedCaptureWalkStmt(const ast::Stmt& s,
                               std::vector<const ast::IdentifierExpr*>& out);
    void scopedCaptureWalkExpr(const ast::Expr& e,
                               std::vector<const ast::IdentifierExpr*>& out);

    // §28.14 freeze enforcement: report when `name` resolves to a frozen
    // source and the mutation site `loc` is at-or-after the admission site.
    // `action` names the rejected operation for the diagnostic.
    void checkScopedFreeze(std::string_view name, SourceLocation loc,
                           std::string_view action,
                           const sema::Symbol* sym = nullptr);

    // §28.14 callee verification pre-pass (see the header comment above).
    void scopedCalleeScan(const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void scopedCalleeWalkStmt(const ast::Stmt& s);
    // `allowInvokeOf` lets a CallExpr's callee identifier through (invoke).
    void scopedCalleeWalkExpr(const ast::Expr& e);
    // Report + true when `e` is a bare use of a scoped param / scoped field
    // outside every admitted context.
    bool scopedRestrictedUse(const ast::Expr& e, std::string_view context);
    // True when `e` is an identifier/member-access denoting a `scoped`
    // parameter of THIS method (kind=1) or a `scoped` field (kind=2, bare or
    // this-qualified). Returns 0 otherwise.
    int scopedUseKind(const ast::Expr& e, std::string_view* nameOut = nullptr);

    // §28.14 *The callee's bound* (v0.366): the objects a call site's
    // resolution of the bounding object can name. A callee cannot see which
    // form its call sites resolve, so every store and every forward of a
    // `scoped` parameter "must be severed by each of them":
    //   1. a constructor: `this`;
    //   2. an instance or extension method with no `owned` return: `this`;
    //   3. a static method: the returned object;
    //   4. an instance or extension method whose own or inherited declaration
    //      has an `owned` return: both.
    // A method body's lambdas are judged against the METHOD's bound: the
    // walk reads the method's own `scoped` parameters only.
    bool calleeBoundHasReceiver() const { return !isStatic_; }
    bool calleeBoundHasReturned() const {
        return isStatic_ || returnOwned_ || inheritsOwnedReturn_;
    }
    // "A callee whose declared return type is mint-announcing … returns a
    // frame, not the forwarded call's result", so the returned object severs
    // nothing it forwards. The type is read "with nullability stripped"
    // (§28.3.5) and through its aliases, unlike the call-bounded tier's
    // `returnTypeIsDeferredActivation`.
    bool calleeReturnsFrame() const;
    // What this callee may do with a `scoped` parameter of `kind` (1 or 3),
    // for a diagnostic. A static method is offered nothing on `this`.
    std::string scopedAdmittedUses(int kind) const;
    // The sentence a rejection appends to say what the bound demands; empty
    // where the bound is `this` alone, which the base text already names.
    std::string calleeBoundNote(int kind) const;
    // Report the bare `scoped` parameter `arg` forwarded where the callee's
    // bound does not admit it.
    void reportScopedForward(const ast::Expr& arg);
    // Is the forward made by this call severed by `this` / by the returned
    // object / by every object of the bound? `callee` is null for a
    // constructor call (`ne`). `kind` is the forwarded parameter's
    // `scopedUseKind` (1 or 3).
    bool scopedForwardSeveredByThis(const ast::Expr& callNode,
                                    const ast::Expr* callee,
                                    const ast::NewExpr* ne);
    bool scopedForwardSeveredByReturned(const ast::Expr& callNode,
                                        const ast::Expr* callee,
                                        const ast::NewExpr* ne) const;
    bool scopedForwardMeetsBound(const ast::Expr& callNode,
                                 const ast::Expr* callee,
                                 const ast::NewExpr* ne, int kind);
    // Does the bound of the called member contain its receiver? A function
    // value names none, a static method has none, and
    // `CancellationToken.Register`'s bound omits it (stdlib §6.1).
    bool scopedCalleeBoundHasReceiver(const ast::CallExpr& ce);
    // Is the call's result `owned`, so that forms 2 and 3 can resolve it?
    bool scopedCallReturnsOwned(const ast::Expr* callee) const;
    // The same question of a FORWARD in this body: a function value whose
    // type returns `owned` counts too ("the returned object (forms 2/3; a
    // function-value invocation names no receiver)", §28.14).
    bool scopedForwardResultOwned(const ast::Expr* callee) const;
    // The value the method returns — the whole expression body, or the whole
    // operand of the `return` being walked (one inside a lambda excluded).
    const ast::Expr* scopedReturnedExpr_ = nullptr;

    // fix #9310 (§28.14 *The `scoped` modifier*, §28.3 closure bullet, v0.359):
    // a CLOSURE that captures the method's own `scoped` function-typed
    // parameter carries it in its source set, so the callee obligations that
    // bind the parameter ("may not return it, move it into non-`scoped`
    // storage, or store it in any other object") bind the closure too.
    // `scopedCarrierSource` answers "does `e` carry a scoped formal?" (a
    // lambda literal capturing one, a conditional / `??` / expression-`case`
    // / `!` over such a value, an invocation of one, or
    // a local bound from one); `scopedCarrierEscape`
    // reports a carrier at a sink (return); `scopedCarrierAtCallArg` judges a
    // carrier handed to a call argument position. Syntactic, like the rest of
    // the callee walk.
    bool scopedCallLiterallyOnThis(const ast::CallExpr& ce);
    bool scopedCarrierSource(const ast::Expr& e, std::string_view& nameOut);
    bool scopedCarrierEscape(const ast::Expr& e, std::string_view context);
    void scopedCarrierAtCallArg(const ast::Expr& callNode,
                                const ast::Expr* callee,
                                const ast::NewExpr* ne,
                                const std::vector<ast::CallArgument>* args,
                                std::size_t argPos, const ast::Expr& arg,
                                std::string_view formalName);
    // Locals bound from a carrier anywhere in the body, mapped to the
    // carried parameter's name: the UNION over every definition, computed by
    // `scopedCarrierPrepare` as a fixed point BEFORE the sink walk, so a
    // carrier that reaches a sink only around a loop's back edge is in it
    // (fix-forward #9310). It is the whole answer for a binding a lambda
    // captures (§28.3 clause 1: "every value it is ever assigned … whatever
    // the assignment's position") and wherever the flow facts are not exact.
    std::unordered_map<sema::Symbol*, std::string_view> scopedCarrierLocals_;
    // fix-forward #9310 (§28.3 *Provenance* clause 1, v0.359): "a binding no
    // lambda captures contributes the assignments that reach the read". True
    // while the sink walk runs over a body whose flow facts
    // (`setErasingFlowBuild`) `scopedCarrierPrepare` built: a read of an
    // UNCAPTURED local is then a carrier iff a definition that REACHES it
    // (`setErasingFlowReaches`, the §28.3 reaching-assignment test) stores a
    // carrier.
    bool scopedCarrierFlowExact_ = false;
    void scopedCarrierPrepare(
        const std::vector<std::unique_ptr<ast::Stmt>>* body,
        const ast::Expr* exprBody);
    void scopedCarrierFinish();
    bool scopedCarrierSourceIn(const ast::Expr& e, std::string_view& nameOut,
                               std::unordered_set<const ast::Expr*>& visited);
    // fix-forward #9310 (§28.3 *Function-typed holders*, §28.14, v0.359): a
    // carrier stored into a function-typed record component — a generated
    // primary constructor's argument or a `with` override.
    void scopedCarrierReportRecordStore(const ast::Expr& value,
                                        std::string_view formalName);
    void scopedCarrierWithStore(const ast::WithExpr& we);
    // fix-forward 2 #9310: a carrier stored into a collection slot not
    // reachable beyond the call (a collection literal's element, a local
    // collection's mutator).
    void scopedCarrierReportCollectionStore(const ast::Expr& value,
                                            std::string_view formalName);
    // fix #9352 (§28.3 *Function-typed holders*, §28.14, v0.359): a carrier
    // stored into a CHOICE CASE's function-typed payload field — §28.3 names
    // "a choice case's payload field" among the function-typed holders, and
    // "a payload argument at a case construction (§35.3, the declared-result
    // form included)" among their stores.
    void scopedCarrierReportChoicePayloadStore(const ast::Expr& value,
                                                std::string_view formalName);
    // fix #9352 / #9353 (§28.3 *Function-typed holders*, §28.14, v0.359): the
    // two HOLDERS the §28.3 rule names that the `scoped` walk and the
    // call-bounded walk both judge — a choice case's function-typed payload
    // field and a collection slot. Each predicate answers "is the argument at
    // source position `argPos` a store into such a holder?", so both walks
    // read the site the same way (§22.5's binder: a named argument binds the
    // member of that name, a positional one the next member in declaration
    // order).
    bool choicePayloadHolderIsFunctionTyped(
        const ast::Expr* callee, const std::vector<ast::CallArgument>* args,
        std::size_t argPos) const;
    bool collectionFillHolderIsFunctionTyped(
        const ast::NewExpr& ne, const std::vector<ast::CallArgument>* args,
        std::size_t argPos) const;
    // > 0 while the callee walk is inside a lambda BODY: a `return` there
    // returns from the lambda, not from the method.
    int scopedLambdaDepth_ = 0;

    // -- §28.14 v0.177 (#1419): the call-bounded default ----------------------
    //
    // A PLAIN (no-modifier) function-typed parameter is CALL-BOUNDED in this
    // callee: it may be invoked, bound to locals, and passed to another plain
    // function-typed parameter; it may NOT be stored in a field of any object,
    // stored into any collection, a local one included (§40.1; a task or a frame
    // that carries it may be held in a purely local one), returned (including a
    // `yield return` or a write through an out/ref
    // parameter, both of which hand the value beyond the call), captured by a
    // closure that itself escapes by these same rules (transitively, followed
    // through local bindings), or forwarded into a `scoped` parameter position
    // (the callee cannot vouch for captures it cannot see). Compiler-verified
    // for user-authored callees — structural sink checks, no interprocedural
    // analysis; builtin callees state their retention in their signatures
    // (`scoped` where they store; §30.11 and the lazy query operators stay on
    // the stdlib-certified legacy path). Runs as a syntactic pre-pass beside
    // scopedCalleeScan, BEFORE scopedPreScan so the alias map is complete when
    // the §28.14 admission consults it for the forward-to-scoped shapes.
    // // per §28.14, §28.3, §22.3 (v0.177)

    // The enclosing method's plain function-typed parameters.
    std::unordered_set<sema::Symbol*> callBoundedParams_;
    // Locals that transitively CARRY a call-bounded parameter: bound from the
    // parameter directly, from a closure capturing one (or capturing another
    // carrier), from a conditional over carriers, or from a collection literal
    // containing one. Maps the carrier to the parameter it carries. Recorded
    // in source order; flow-insensitive (an alias is never un-recorded —
    // conservative, may over-reject a rebound name, never under-rejects).
    std::unordered_map<sema::Symbol*, sema::ParameterSymbol*> callBoundedAlias_;
    // fix #9506 (§28.14 / §28.3.8 / §28.9, v0.360): the locals bound from a
    // MIXED conditional whose arms carry a call-bounded parameter on ONE arm
    // only. §28.9 gives the merge a reference of its own (the #9257
    // normalization retains the borrow arm in the merge's own block), so the
    // merge is an OWNED function value that CARRIES the parameter's
    // reference — a value the §28.14 sink rule cannot admit in a
    // function-typed holder (§28.3.8). Maps the merge local to the
    // parameter it carries. Recorded in source order, flow-insensitive (the
    // same conservative discipline as `callBoundedAlias_`).
    std::unordered_map<sema::Symbol*, sema::ParameterSymbol*>
        callBoundedMergeAlias_;
    // The captured function-typed bindings that the running `callBoundedSourceOf`
    // has followed.
    std::unordered_set<const sema::Symbol*> callBoundedFollowed_;
    // Locals whose initializer is ROOTED at a parameter / field / `this` /
    // call result — a collection reached through one is reachable beyond the
    // call. (Only consulted for collection receivers.)
    std::unordered_set<sema::Symbol*> beyondCallRooted_;
    // fix #9084 (§28.14, v0.359): set by `checkAccessorCallBounded` only. A
    // method body's forward of a call-bounded parameter into a `scoped`
    // position is reported by the §28.14 admission (`checkScopedAdmission`,
    // driven by `scopedPreScan`), so the call-bounded scan skips it; an
    // accessor body that runs ONLY the call-bounded scan has no admission
    // pass, so the scan reports that sink itself, with the same diagnostic
    // (`reportCallBoundedScopedForward`).
    bool callBoundedReportsScopedForward_ = false;
    // fix #9084 (§28.14, v0.359): `run`'s seed of a body's own plain
    // function-typed formals into `callBoundedParams_`, for the accessor
    // drivers (`checkAccessorCallBounded`).
    void seedCallBoundedFormals(const std::vector<sema::Symbol*>& paramSyms);
    // The §28.14 forward-into-a-`scoped`-position diagnostic, shared by
    // `checkScopedAdmission` and the accessor scan so the two cannot drift.
    void reportCallBoundedScopedForward(SourceLocation loc,
                                        std::string_view paramName);

    // The pre-pass driver + walkers (statement coverage mirrors
    // scopedCalleeWalkStmt).
    void callBoundedScan(const std::vector<std::unique_ptr<ast::Stmt>>& body);
    void callBoundedWalkStmt(const ast::Stmt& s);
    void callBoundedWalkExpr(const ast::Expr& e);
    // #1432 (§28.14 v0.177): a LAMBDA is a user-authored callee too — its OWN
    // plain function-typed parameters are call-bounded within its own body,
    // exactly as an enclosing method's/constructor's formals are (the seeding
    // in run() above). Called from callBoundedWalkExpr's LambdaExpr case
    // before descending into the body; inserts each eligible parameter symbol
    // (looked up via ctx_.lambdaParams, position-for-position with
    // lam.params) into callBoundedParams_. NOT popped after the body walk:
    // scopedPreScan's deferred checkScopedAdmission queue runs AFTER the
    // whole callBoundedScan walk finishes and must still see a lambda's own
    // parameter as call-bounded if it is forwarded to a `scoped` position
    // from inside that same lambda's body. Sound because each lambda
    // occurrence mints its own distinct ParameterSymbol* — no two lambdas
    // (sibling or nested) ever share one, so a resident entry cannot make an
    // unrelated identifier resolve to it. // per §28.14, v0.177, #1432
    void seedLambdaCallBoundedParams(const ast::LambdaExpr& lam);
    // The call-bounded parameter `e` denotes or transitively carries (bare
    // identifier, carrier local, capturing lambda, conditional, collection
    // literal, postfix-bang), or null.
    sema::ParameterSymbol* callBoundedSourceOf(const ast::Expr& e);
    // fix #9506 (§28.14 / §28.3.8 / §28.9, v0.360): the call-bounded
    // parameter a MIXED conditional's merge carries, or null. A merge is
    // MIXED when exactly one of its arms carries a call-bounded source and
    // the other does not — the §28.3.4 meet of an owned arm with a borrow
    // arm. §28.9 ("runtime management governs the function value itself")
    // and #9257's normalization give the merge a reference of its OWN, so it
    // is an OWNED function value that CARRIES the parameter's reference.
    sema::ParameterSymbol* callBoundedMixedMergeSource(const ast::Expr& e);
    // fix #9506: the same, for a VALUE at a store site: a local bound from
    // a mixed conditional (the carrier map) or the conditional itself.
    sema::ParameterSymbol* callBoundedMixedMergeSourceOf(const ast::Expr& e);
    // True when `recv` (a collection receiver / index-store target) is
    // reachable beyond the call: rooted at a parameter, field, `this`, a call
    // result, or a beyond-call-rooted local. Conservative for unresolved
    // roots.
    bool exprReachableBeyondCall(const ast::Expr& recv);
    // True when `callee` is a builtin-collection STORING mutator
    // (Add / Insert / Push / Enqueue / …) — the §28.14 collection-store sink.
    // User methods never match (their formals carry their own obligations).
    bool builtinCollectionStoreCallee(const ast::Expr* callee);
    // Report the §28.14 v0.177 sink violation, naming the parameter and the
    // spec-stated fix.
    void reportCallBounded(SourceLocation loc, std::string_view paramName,
                           std::string_view sink);
    // fix #9352 / #9353 (§28.3 *Function-typed holders*, §28.14, v0.359): the
    // §28.14 CALL-BOUNDED tier's holder store — a choice case's function-typed
    // payload field (#9352) or a collection slot (#9353). §28.14's call-bounded
    // tier names both stores; a `scoped` parameter is storage-bounded and may
    // not be stored in a holder either, so the remedy is a capture-free
    // closure, not a `scoped` declaration.
    void reportCallBoundedHolderStore(const ast::Expr& value,
                                      std::string_view paramName,
                                      std::string_view sink);
    // True when the call's formal at `argPos` resolves to a USER-authored
    // PLAIN function-typed parameter — a position v0.177 verifies callee-side
    // as call-bounded, so the CALLER may pass any capture-bearing closure
    // there (checkClosureEscapesOnReturn skips its legacy rejection for such
    // arguments). Builtin callees (the lazy query operators' storing
    // signatures), function-value callees, and unresolved callees stay on the
    // legacy caller-side rejection — the stdlib-certified path §28.14 v0.177
    // records. // per §28.14, §28.3 (v0.177)
    //
    // fix #3785 (§22.5 / §28.14, v0.286): the METHOD arm reads the
    // §22.5-BOUND formal, not the source position — passing the call's
    // argument list lets it look the bound formal up by name.
    bool verifiedCallBoundedFormalAt(const ast::Expr* callee,
                                     const ast::NewExpr* ne,
                                     const std::vector<ast::CallArgument>* args,
                                     std::size_t argPos);

    // -- §28.14 v0.179 (#1527): call-bounded × TASK-ABANDONMENT escape sink --
    //
    // A call-bounded callback's OWN signature may itself return a Task-family
    // value (`() -> Task`, `(int) -> Task<T>`, …). INVOKING it mints a task
    // that "inherits the call bound" (§28.14 v0.179, Appendix C.6): a
    // synchronous callee has no consuming position for the returned task (no
    // `await`), so the invocation itself is rejected — declare the parameter
    // `scoped` or make the callee `async`. An async callee must await the
    // minted task to settlement, on every normal-exit path, before it
    // returns — directly, or by accumulating it in a purely-local collection
    // fully discharged by an aggregation-helper await (`await
    // Task.WhenAll(pending)`); returning it, storing it, passing it to
    // `Task.FireAndForget`, or binding it and dropping it undisposed-to-
    // settlement is the same escape sink the other §28.14 sinks are.
    //
    // Runs as its own structural pre-pass AFTER callBoundedScan (needs the
    // completed callBoundedAlias_ map for the local-rebinding idiom `var g :=
    // f; …`). Deliberately does NOT descend into a nested LambdaExpr's own
    // body (mirrors checkTaskScopeConsumption's own scope): a lambda's
    // async-ness may differ from the enclosing callable's, and #1432 already
    // scoped the call-bounded machinery's lambda interactions narrowly —
    // extending task-settlement tracking across that boundary is left to a
    // follow-up issue if evidence demands it. Likewise recognizes the
    // invocation only at a fixed set of STATEMENT-level positions (a
    // LocalDecl initializer, an assignment RHS, a return/discard value, a
    // fan-out `.Add(...)` argument, a bare expression-statement, an `await`
    // operand) — a task-returning invocation reached only through some OTHER
    // nested expression position (an argument to an unrelated call, a
    // chained member access, …) is not specifically recognized; a deliberate,
    // recorded "provable subset" scope, the same posture v1 admission bound
    // #3 already states for this section. // per §28.14 v0.179, Appendix C.6
    void checkCallBoundedTaskSettlement(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    // True + resolves the invoked call-bounded parameter's name when `ce`
    // invokes THIS callable's own call-bounded parameter (or a local alias,
    // §28.14 v0.177's carrier machinery) — the CALLEE position, not an
    // argument — AND `ce`'s result type is Task-family
    // (`callResultIsAsyncTask`) — the §28.14 v0.179 (2) invocation shape.
    bool callBoundedTaskInvocation(const ast::CallExpr& ce,
                                   std::string_view* paramNameOut);

    // -- stdlib §6.10 (v0.175, #808): TaskScope consumption rules ------------
    // TaskScope may only be consumed by `await using`; a plain `using var`, an
    // undisposed drop, or an explicit .Dispose() is a compile error naming the
    // rule; `await L.Join()` must appear on the normal path (checked
    // syntactically: error only when no such await exists AND the scope local
    // is never delegated as a call argument — the provable subset).
    bool exprTypeIsTaskScope(const ast::Expr& e) const;
    bool typeRefIsTaskScope(const sema::TypeRef* rt) const;
    // fix #8160 (stdlib §6.10, v0.355; #5657): the DECLARED return type of
    // the body under analysis is `OwningTask<T>` (the owning task — its
    // RESULT slot is an owning position, §30.3 / §30.10) or `Object` (the
    // builtin root class — the one class-typed `static` return the §28.3.6
    // declaration-site rule does not reach, MEASURED). Used by
    // handleReturn to place the §6.10 owning-position
    // rejection on those two slots.
    // // per stdlib §6.10, spec §28.3.6, §30.3, §30.10, §8.1, v0.355
    bool declaredReturnIsOwningTask() const;
    bool declaredReturnIsObject() const;
    // fix-forward #8118 (stdlib §6.10, v0.355; #5657): report `e` when it is
    // an expression of static type `TaskScope` placed into an OWNING position
    // — an `owned` return slot, an `owned` parameter / payload / owned-sink
    // argument, an `owned` field, an owning inline-array slot. The position's
    // own static type does not matter: §6.10 names "an owning position of a
    // wider static type reached by a language spec §5.1 reference conversion
    // (an `owned Object` return, an `owned IAsyncDisposable` parameter, ...)"
    // as a compile error exactly like a `TaskScope`-typed one. Borrows are
    // never reported (callers invoke this only for owning positions).
    // `position` names the position in the diagnostic.
    void reportTaskScopeInOwningPosition(const ast::Expr& e,
                                         std::string_view position);
    void checkTaskScopeConsumption(
        const std::vector<std::unique_ptr<ast::Stmt>>& body);
    // Scan helpers: does `await <name>.Join()` / a bare-`name` argument occur?
    void taskScopeUsageScanStmt(const ast::Stmt& s, std::string_view name,
                                bool& sawAwaitJoin, bool& sawDelegation);
    void taskScopeUsageScanExpr(const ast::Expr& e, std::string_view name,
                                bool& sawAwaitJoin, bool& sawDelegation);
};

} // namespace bezel::ownership
