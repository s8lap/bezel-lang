// §30.14 / §3.6 (#600, #2050): the sendability derived-type property.
//
// Implements the §30.14 sendable-type rules for use by both:
//   - the call-site checks (Domain.Spawn args/result, `new Channel<T>()`,
//     `new ChannelSender<T>()`) in ExprTypecheck_Calls.cpp /
//     ExprTypecheck_Exprs.cpp, and
//   - the §14.2 derived-property constraint `where T: sendable` satisfaction
//     check at the instantiation site (Resolver::checkOneConstraint), v0.201.
//
// Both routes feed the SAME computation (§14.2: "the constraint adds no second
// definition of the property"), so this file is the single source of truth for
// §30.14. The body was lifted verbatim from the previous
// `ExprTC::isSendable` member and threaded-`SemaContext&` instead of
// `ctx_`; `ExprTC::isSendable` is now a thin delegating wrapper.

#include "sema/Sendability.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ast/Node.hpp"
#include "common/OwnershipFacts.hpp"  // §35.12 (#2045): classifyChoiceType
#include "sema/FrozenArrayElement.hpp"  // §4.19 FrozenArray<T> element check — #9238
#include "sema/SemaContext.hpp"
#include "sema/SubstArgs.hpp"  // §3.6 rule 2: components at the instantiation
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"
#include "sema/TypeResolution_impl.hpp"  // typeRefEqualSameScope

namespace bezel::sema {

namespace {

// Helper: extract the builtin-name of a TypeRef whose declaration is null
// (i.e., a builtin Named TypeRef with an astNode carrying the type name).
std::string_view builtinTypeName(const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named || rt->declaration)
        return {};
    if (rt->astNode && rt->astNode->name &&
        !rt->astNode->name->parts.empty())
        return rt->headName();
    return {};
}

// Helper: does the TypeRef represent a user-declared class (not builtin)?
bool isUserClass(const TypeRef* rt) {
    return rt && rt->kind == TypeRef::Kind::Named &&
           rt->declaration &&
           rt->declaration->kind == ast::TypeDeclKind::Class;
}

// Helper: does the TypeRef represent a user-declared record?
bool isUserRecord(const TypeRef* rt) {
    return rt && rt->kind == TypeRef::Kind::Named &&
           rt->declaration &&
           rt->declaration->kind == ast::TypeDeclKind::Record;
}

// The records the standard library declares. §30.14's value-type rule
// classifies them (v0.368: "this bullet, not the compiler-known bullet below,
// classifies the standard library's own value types"), so what matters is what
// their components hold.
struct StdlibValueType {
    using Holds = StdlibValueHolds;
    std::string_view name;
    Holds holds;
    bool lowersToStruct;  // §30.15: a channel item of it needs a cell
};
constexpr StdlibValueType kStdlibValueTypes[] = {
    {"DateTime", StdlibValueType::Holds::Copies, false},   // stdlib §2.5
    {"TimeSpan", StdlibValueType::Holds::Copies, false},
    {"DateOnly", StdlibValueType::Holds::Copies, false},
    {"TimeOnly", StdlibValueType::Holds::Copies, false},
    {"Guid", StdlibValueType::Holds::Copies, true},        // §2.6
    {"JsonOptions", StdlibValueType::Holds::Copies, true}, // §2.15
    {"ReadOnlyStringSpan", StdlibValueType::Holds::Copies, true},  // §3.3
    {"ExceptionInfo", StdlibValueType::Holds::Copies, true},  // spec §31.4
    // `T` is an integer type or `char` at every instantiation (§9.8).
    {"Range", StdlibValueType::Holds::Copies, true},
    {"IntPtr", StdlibValueType::Holds::Copies, false},     // §10.0
    {"UIntPtr", StdlibValueType::Holds::Copies, false},
    // An address, whatever `T` is (§10.5 states it).
    {"Ptr", StdlibValueType::Holds::Copies, false},
    {"DictionaryEntry", StdlibValueType::Holds::TypeArguments, true},  // §4.8
    {"CancellationToken", StdlibValueType::Holds::Borrow, false},  // §6.1
    {"Span", StdlibValueType::Holds::Borrow, true},        // §4.14, §4.15
    {"ReadOnlySpan", StdlibValueType::Holds::Borrow, true},
    {"ArraySpan", StdlibValueType::Holds::Borrow, true},
    {"ReadOnlyArraySpan", StdlibValueType::Holds::Borrow, true},
    {"BitReader", StdlibValueType::Holds::Borrow, true},
    {"BitWriter", StdlibValueType::Holds::Borrow, true},
    {"ArrayBitReader", StdlibValueType::Holds::Borrow, true},
    {"ArrayBitWriter", StdlibValueType::Holds::Borrow, true},
};

// The row for `rt`, or null. A built-in arrives as a declaration-less Named
// ref or with a compiler-made symbol whose kind reads `Class` (#1463, #8591);
// both shapes are read here, and a user type of the same name is neither.
const StdlibValueType* stdlibValueType(const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named || rt->isResolvedTypeParam())
        return nullptr;
    std::string_view name;
    if (rt->declaration) {
        if (isUserDeclaredTypeSym(rt->declaration)) return nullptr;
        name = rt->declaration->name;
    } else if (rt->aliasResolvedHead.empty() && rt->astNode &&
               rt->astNode->name && !rt->astNode->name->parts.empty()) {
        name = rt->astNode->name->parts.back();  // `System.Guid` is `Guid`
    } else {
        name = rt->headName();
    }
    for (const StdlibValueType& row : kStdlibValueTypes)
        if (row.name == name) return &row;
    return nullptr;
}

// §37.8's runtime-managed set in the shape a BUILT-IN takes in a TYPE
// position — `Type`, the interned, immutable type-identity token — is read
// by `isRuntimeManagedBuiltinReference` at the end of this file: the ONE
// classification that §30.14 (sendable) and §35.4 (a choice payload that
// carries a borrow) both read, so the two cannot disagree about one type
// (#11151).

// fix #10040 (§9.7 / §30.14, v0.361): is `rt` a REFERENCE TYPE — a class or
// an interface — in the DECLARATION-LESS shape a BUILT-IN takes in a TYPE
// position?
//
// §9.7 (Records and disposal), verbatim: "A field is borrow-carrying when:
// Its type is a reference type (class or interface, nullable or not,
// including the `T?` forms)." And: "Reference-typed fields whose declared
// types are runtime-managed (`string`, `Type`, function types) do not make the
// record borrow-bearing because runtime-managed values have unbounded lifetime
// by construction."
//
// A USER class or interface carries an `ast::TypeDecl` and is read off it. A
// BUILT-IN does not: in a TYPE position a builtin is a DECLARATION-LESS Named
// ref (#1463), so what decides it is the NAME — the same reading
// `sema/FrozenArrayElement.hpp`'s §4.19 element check already makes of a
// declaration-less builtin ("Any other built-in that carries no TypeSymbol is
// a CLASS (`Array<T>`, `Stopwatch`, `Mutex`, …)"), and the same one
// `common::isBorrowBearingBuiltinClassHead` makes for the §28.3 borrow
// carriers.
//
// The exemptions are exactly the runtime-managed set (`Type`; `string` is a
// primitive and a function type is a Function ref, so neither reaches here),
// the standard library's own value types (`isStdlibValueType`), and a TYPE
// PARAMETER (whose substitution decides, §3.6 rule 2).
//
// §9.7 reads the DECLARED field type, so the answer is the same for a
// declaration-less builtin as for a user class: `record R(A: Array<int>)` is
// borrow-bearing, and §30.14's FIRST condition ("a record is sendable iff it
// is not borrow-bearing AND every field's type is sendable … The two
// conditions are independent and neither implies the other") makes it NOT
// sendable, whatever `Array<int>`'s own sendability is.
bool isDeclarationlessBuiltinReferenceType(const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named) return false;
    // A user-declared type carries its own `TypeDecl` — the caller reads it.
    if (rt->declaration) return false;
    // A type PARAMETER: its substitution decides (§3.6 rule 2).
    if (rt->isResolvedTypeParam()) return false;
    // A record of the standard library is a value type, not a reference type.
    if (isStdlibValueType(rt)) return false;
    // §28.9: `Type` is runtime-managed — a shared reference, never a borrow.
    if (isRuntimeManagedBuiltinReference(rt)) return false;
    // Every other declaration-less builtin is a CLASS or an INTERFACE.
    return true;
}

// §9.7: does a value held BY VALUE in a record field or an inline-array slot
// of type `rt` hold a borrow because `rt` is itself a reference type — a class
// or an interface, declared or built in, nullable or not?
bool isBorrowedReferenceComponent(const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named) return false;
    if (!rt->declaration) return isDeclarationlessBuiltinReferenceType(rt);
    // A record of the standard library reached through its compiler-made
    // symbol, whose kind reads `Class` (#8591).
    if (isStdlibValueType(rt)) return false;
    return rt->declaration->kind == ast::TypeDeclKind::Class ||
           rt->declaration->kind == ast::TypeDeclKind::Interface;
}

// fix #10115 (stdlib §4.19 / spec §30.14, v0.361): does the TypeRef name the
// BUILT-IN `FrozenArray<T>` — and not a USER-declared `class FrozenArray<T>`
// (§2.2: a user declaration wins the bare name)?
//
// The built-in reaches a program in TWO shapes (#1463): the DECLARATION-LESS
// Named ref (a TYPE position — an annotation, a field, a parameter, a type
// argument) and the synthetic `builtinClassSym("FrozenArray")` (the RESULT of
// `FrozenArray<T>.From(…)`, which carries no astNode). One predicate covers
// both, so the two spellings of one type cannot give different sendability
// answers.
bool isBuiltinFrozenArray(const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named) return false;
    // A type PARAMETER that happens to be named `FrozenArray` is not the
    // built-in (§2.2: a declaration wins the bare name).
    if (rt->isResolvedTypeParam()) return false;
    if (rt->declaration) {
        if (isUserDeclaredTypeSym(rt->declaration)) return false;  // a user type
        return rt->declaration->name == "FrozenArray";
    }
    return rt->headName() == "FrozenArray";
}

// ── §30.14 rule 2 storage enumeration: ONE walk, both sources ─────────────
//
// One storage member as this file needs it: the name for a diagnostic, the
// declared type, and the §28.5 `owned` bit rule 2 dispatches on.
struct StorageMember {
    std::string_view name;
    const TypeRef* type = nullptr;
    bool isOwned = false;
};

// Applies `fn` to every §30.14 rule 2 storage member DECLARED BY `ts` (not its
// bases — the class caller walks the base CHAIN itself, as rule 2's "including
// inherited fields" requires), stopping at the first `fn` that returns false.
//
// §2.8.2 clause 1 / umbrella #3152. Until this commit every walk in this file
// existed TWICE — an `ast::TypeDecl` walk and a `TypeSymbol::members` walk,
// selected by casting `ts->decl` to an `ast::TypeDecl` — i.e. by which source
// happened to exist. `ModuleLoader` never assigns `Symbol::decl` for an
// imported type, so that cast picked the AST copy for every local type and the
// symbol copy for every imported one, and the two copies did not agree: the
// symbol copy counted a COMPUTED property as storage (measured: an imported
// `sealed class` with `property Shape: IShape? => null;` was rejected from
// `Channel<T>` and from `where T: sendable` while the byte-identical local
// declaration was accepted, and the §14.2 component path named the computed
// property as a "field"). The audit's rule
// (docs/proposals/papers/imported-symbol-audit-2026-08-13.md §4) is that an accessor
// must consult both sources rather than switch on which one exists, so this
// walk enumerates the members SYMBOL-side — the one enumeration both a local
// and an imported type have — and asks the shared both-sources accessors for
// each member's facts: `sema::storageComponentType` for the type (positional
// `ast::Param` -> body `FieldDecl`/`PropertyDecl` -> `ctx.importedMemberType`)
// and `sema::isAutoPropertyStorageSymbol` for auto-vs-computed
// (`ast::PropertyDecl::bodyKind` -> the #2478 `MetaMember::isAutoProperty`
// wire bit).
//
// What counts as storage is §30.14 rule 2's own wording:
//   - every INSTANCE `FieldSymbol` of a class, and a RECORD's §9.1 positional
//     fields (a record's positional field IS a field, §9.1).
//   - every auto-property, which §9.2 makes storage exactly like a field.
//   - NOT computed (expression- or accessor-bodied) properties, NOT indexers,
//     NOT `const` members (an `ast::ConstDecl` collects to a
//     `ConstMemberSymbol`, a sibling of `FieldSymbol`), NOT events, NOT
//     methods/constructors/nested types.
//   - NOT `static` members, of either shape. §30.14 rule 2 is "Every instance
//     field, including inherited fields"; a static is not one. Static state is
//     process-global and is policed where it is declared — §22.12 rule 2
//     refuses a mutable static of class/interface type outright and rule 4
//     warns a `static readonly` one is "reachable from every domain" — so it
//     never travels with a transferred instance and has no business in the
//     transfer closure. This is a DELIBERATE narrowing, forced by the collapse
//     rather than chosen alongside it: the only both-sources auto-property
//     predicate available is non-static on BOTH sides (the #2478 wire bit
//     mirrors `hasAstAutoPropertyDecl`, which excludes statics), so a static
//     auto-property could not have been kept without a new wire bit — and
//     keeping static FIELDS while dropping static auto-properties would leave
//     the predicate incoherent in a way neither former copy was.
//   - NOT a CLASS's §22.10 primary-constructor parameters, even though
//     SymbolCollection gives each one a `posParam` FieldSymbol exactly as it
//     does a record's positional field (Parser_Decls.cpp sets
//     `hasPositionalFields` for a class too). This is not a shortcut; it is
//     the only answer a SINGLE predicate can give today, and both halves of
//     the reason are structural:
//       * §22.10's rule is capture-iff-body-referenced — "Parameters used only
//         in field initializers ... are *not* captured ... no separate
//         parameter-named field exists" — and the capture bit,
//         `FieldSymbol::posParamBodyRef`, is computed by ExprTypecheck's OWN
//         expression walk. The §14.2 `where T: sendable` query runs from
//         `Resolver::checkOneConstraint`, i.e. inside `resolveTypes()`, which
//         finishes BEFORE that walk begins; #2325 had to move a whole §9.8
//         pass late for exactly this reason (see TypeResolution.hpp's comment
//         on `checkClassSerializationEligibilityLate`). Reading the bit here
//         would answer "uncaptured" for every class on the constraint route
//         and "partially computed" on the ExprTypecheck route — an
//         ORDER-DEPENDENT derived property, which is worse than a uniform one.
//       * The imported side has no such bit at all: ModuleMetadataBuilder
//         emits every `posParam` FieldSymbol as a positional Field member
//         consulting neither `posParamBodyRef` nor `posParam->modifier`, so an
//         imported class primary-ctor parameter arrives indistinguishable from
//         a captured one AND with its `owned` marker lost.
//     Skipping them reproduces what the former AST copy did (it iterated
//     `atd->members`, which never contains primary-ctor parameters) and makes
//     the IMPORTED side agree with it, which is the direction §2.8.2 clause 1
//     requires — measured before this change: `sealed class Node(owned l:
//     Leaf)` was sendable locally and NOT sendable imported.
//     The residue is a pre-existing ACCEPT-HOLE, unchanged in size by this
//     commit and filed as #3165: a captured parameter whose type is NOT
//     sendable is not weighed by rule 2 on either side. Closing it needs the
//     capture bit and the `owned` marker on the wire plus a late-enough query
//     point — a new-channel job on the #2478/#2950 template, not a walk
//     change.
//
// `inst` is the instantiation of `ts` under test (null when none is known):
// each member's type is handed to `fn` AT that instantiation (§3.6 rule 2,
// "after substituting the type arguments"), at any nesting depth — `T`,
// `Box<T>`, `[2]T` (#9982).
bool forEachStorageMember(
    const TypeSymbol* ts, const TypeRef* inst, SemaContext& ctx,
    const std::function<bool(const StorageMember&)>& fn) {
    if (!ts) return true;
    // fix #3169: the storage-walk logic is now centralized in
    // `sema::recordStorageMembers` (SymbolCollection.cpp, the unified
    // primitive of #3145/#3152). This file used to carry a SECOND COPY of
    // the field branch + the auto-property branch + the `static` exclusion +
    // the §28.1 `owned` both-source read + the #3171 generic-base
    // substitution; #3169 makes the unified primitive the single source of
    // truth and this a thin adapter that materialises a `StorageMember` from
    // the per-member facts the primitive yields. The §30.14 rule 2 verdict
    // walks (this file's only callers) need name / type / `isOwned`; the
    // other facts (`isPositional`, `isStatic`, `isAutoProperty`) are
    // computed by the primitive but not re-exposed here — see Symbol.hpp's
    // `RecordStorageMember` for the full set.
    //
    // The pre-#3169 duplicate walked a CLASS parent's primary-ctor parameter
    // only when §22.10 captured it (`posParamBodyRef`); #3165, #3221 (the
    // 18th trailing scalar, additive within v7 — same shape as
    // `isPositional` at #2516 / 17th scalar) made the bit ride the wire.
    // The unified primitive owns that filter; this adapter is unchanged in
    // verdict.
    return recordStorageMembers(
        ts, ctx,
        [&](const RecordStorageMember& rsm) {
            StorageMember sm;
            sm.name = rsm.name;
            sm.type = typeAtInstantiation(rsm.type, ts, inst, ctx);
            sm.isOwned = rsm.isOwned;
            return fn(sm);
        });
}

// §30.14 rule 2's "including inherited fields" — every ANCESTOR of `ts`, not
// just its direct base. Both walks used to stop after one level, so a field on
// a GRANDparent was never weighed: measured before this change (and on `main`),
// `class GrandBase { Shape: IShape? } <- class Mid <- sealed class Leaf` was
// reported sendable, an accept-hole in a data-race rule (pinned by T12 of
// tests/module/xmod_sendability_storage_walk_3152_test.cpp). Bezel classes are
// single-inheritance so the chain is linear. Interfaces in `baseTypes` are
// skipped: an interface declares no storage.
//
// fix #3171: `inst` is the instantiation of `ts` under test. Each base is read
// at the instantiation `ts` names it at, so a `class Leaf<T>: Base<T>` walks
// `Base<int>` when the type under test is `Leaf<int>`.
//
// fix #11177 (§30.14 rule 2, v0.376): the walk's DEPTH CAP is gone. The cap
// read `depth > 64` as "no objection", so a field inherited from more than 64
// levels up was never weighed: a class holding a non-`owned` class-typed field
// 66 levels up was reported sendable, and the borrow that field holds crossed
// a domain boundary with it — a data race, in the one rule whose whole
// purpose is to exclude them. The cap was a hang-guard against a cyclic base
// chain, and a VISITED SET is the right guard for that: a chain that re-enters
// a class it has already walked ends there, and every other chain ends at its
// root. A cyclic base chain is refused at the declaration anyway
// ("circular inheritance detected"), so the guard only has to END the walk.
//
// The walk is a worklist rather than a recursion, so a chain of any depth
// costs heap and not stack, and the ORDER the members are weighed in is the
// one the recursion had: a base's own storage before the storage of the
// base's own bases (Bezel classes are single-inheritance, so the chain is
// linear and the order of the member a diagnostic can name is unchanged).
bool forEachInheritedStorageMember(
    const TypeSymbol* ts, const TypeRef* inst, SemaContext& ctx,
    const std::function<bool(const StorageMember&)>& fn) {
    if (!ts) return true;
    // One frame per class on the base chain: the class, the instantiation it
    // is read at, and the index of the base to take next.
    struct Frame {
        const TypeSymbol* ts;
        const TypeRef* inst;
        std::size_t baseIndex;
    };
    std::vector<Frame> stack;
    // The classes already walked — the guard that ends a cyclic chain.
    std::unordered_set<const TypeSymbol*> visited;
    stack.push_back({ts, inst, 0});
    while (!stack.empty()) {
        const TypeSymbol* cur = stack.back().ts;
        const TypeRef* curInst = stack.back().inst;
        const std::size_t i = stack.back().baseIndex;
        if (i >= cur->baseTypes.size()) {
            stack.pop_back();
            continue;
        }
        ++stack.back().baseIndex;
        const TypeSymbol* base = cur->baseTypes[i];
        if (!base || base->kind != ast::TypeDeclKind::Class) continue;
        // fix #5637 / s30_14_0007 (§30.14 / §12.4, v0.330): the inherited
        // state of a compiler-known class is not read as fields (§30.14 rule 2).
        // Builtin exceptions (§1) are compiler-known and their inherited state is
        // not stated as transfer-compatible — a class that derives from a builtin
        // exception FAILS the rule, not merely skips inherited fields (§30.14
        // verbatim: "and fails it otherwise"). Since no builtin exception declares
        // its inherited state transfer-compatible, any class with a builtin
        // exception base is non-sendable.
        if (!builtinExceptionBaseOf(base).empty()) continue;
        // A base already walked: the chain re-enters it. Stop there — the walk
        // has read that class's storage, and continuing would not terminate.
        if (!visited.insert(base).second) continue;
        // `baseTypeRefs[i]` is parallel to `baseTypes[i]` (#3145 / Symbol.hpp)
        // and carries the instantiated arguments (e.g. `Container<int>`). An
        // imported base's `baseTypeRefs[i]` is populated by ModuleLoader.
        const TypeRef* baseRef =
            i < cur->baseTypeRefs.size()
                ? typeAtInstantiation(cur->baseTypeRefs[i], cur, curInst, ctx)
                : nullptr;
        if (!forEachStorageMember(base, baseRef, ctx, fn)) return false;
        stack.push_back({base, baseRef, 0});
    }
    return true;
}

// ── The types under test ──────────────────────────────────────────────────

// Does `t`, written in `decl`, mention a type parameter of `decl`?
bool mentionsTypeParameter(const TypeRef* t, const TypeSymbol* decl) {
    if (!t) return false;
    if (t->kind == TypeRef::Kind::Named && !t->declaration &&
        t->genericArgs.empty()) {
        if (t->isResolvedTypeParam()) return true;
        for (const Symbol* gp : decl->genericParams)
            if (gp && gp->name == t->headName()) return true;
        return false;
    }
    for (const TypeRef* arg : t->genericArgs)
        if (mentionsTypeParameter(arg, decl)) return true;
    for (const auto& p : t->funcParams)
        if (mentionsTypeParameter(p.type, decl)) return true;
    return mentionsTypeParameter(t->arrayElement, decl) ||
           mentionsTypeParameter(t->funcReturn, decl);
}

// The declared types that `t` names, at any depth.
void collectDeclaredMentions(const TypeRef* t,
                             std::vector<const TypeRef*>& out) {
    if (!t) return;
    if (t->kind == TypeRef::Kind::Named && t->declaration) out.push_back(t);
    for (const TypeRef* arg : t->genericArgs) collectDeclaredMentions(arg, out);
    collectDeclaredMentions(t->arrayElement, out);
}

// The declared types that the components of `decl` (its storage, its case
// payloads, its bases) name, as they are written.
std::vector<const TypeRef*> componentMentions(const TypeSymbol* decl,
                                              SemaContext& ctx) {
    std::vector<const TypeRef*> out;
    forEachStorageMember(decl, nullptr, ctx, [&](const StorageMember& sm) {
        collectDeclaredMentions(sm.type, out);
        return true;
    });
    for (const ChoiceCaseSymbol* ccs : choiceCasesOf(decl)) {
        if (!ccs || !ccs->caseDecl) continue;
        for (const auto& pf : ccs->caseDecl->payload)
            collectDeclaredMentions(
                common::substitutedChoicePayloadType(pf, decl, nullptr, ctx),
                out);
    }
    for (const TypeRef* base : decl->baseTypeRefs)
        collectDeclaredMentions(base, out);
    return out;
}

// Does `t` name `param` and nothing else (`T`, not `T?` and not `Box<T>`)?
bool isBareParameter(const TypeRef* t, const Symbol* param) {
    return t && param && t->kind == TypeRef::Kind::Named && !t->nullable &&
           !t->declaration && t->genericArgs.empty() &&
           t->headName() == param->name;
}

// The classes of this module under the base type each one names, with the base
// clause as it is written (null when it is not recorded).
struct DirectSubclass {
    TypeSymbol* decl;
    const TypeRef* baseClause;
};
using SubclassesByBase =
    std::unordered_map<const TypeSymbol*, std::vector<DirectSubclass>>;
SubclassesByBase subclassesByBase(SemaContext& ctx) {
    SubclassesByBase out;
    for (const auto& sym : ctx.symbols()) {
        auto* sub = dynamic_cast<TypeSymbol*>(sym.get());
        if (!sub || sub->kind != ast::TypeDeclKind::Class) continue;
        for (std::size_t i = 0; i < sub->baseTypes.size(); ++i)
            if (sub->baseTypes[i] != sub)
                out[sub->baseTypes[i]].push_back(
                    {sub, i < sub->baseTypeRefs.size() ? sub->baseTypeRefs[i]
                                                       : nullptr});
    }
    return out;
}

// §14.6 *Bounded instantiation closure*, read over the components of `root`:
// on a cycle back to `root`, does every mention pass each type argument as a
// bare type parameter or a closed type? Where it does, the cycle reaches
// finitely many instantiations. Where it does not (`P<T>` owning a
// `P<Box<T>>`), §14.6 refuses the declaration.
//
// §30.14 rule 1 also leads from a `closed` class to its subclasses, which
// §14.6 does not: with `subclasses` the walk follows those edges too. The edge
// itself never grows an argument (`typeInHierarchy` passes them on as they are).
bool instantiationsAreBounded(const TypeSymbol* root, SemaContext& ctx,
                              SubclassesByBase* subclasses) {
    struct Edge {
        const TypeSymbol* from;
        const TypeRef* to;  // null for the edge to a subclass
    };
    std::unordered_map<const TypeSymbol*, std::vector<Edge>> edgesInto;
    std::unordered_set<const TypeSymbol*> seen{root};
    std::vector<const TypeSymbol*> work{root};
    while (!work.empty()) {
        const TypeSymbol* decl = work.back();
        work.pop_back();
        for (const TypeRef* to : componentMentions(decl, ctx)) {
            edgesInto[to->declaration].push_back({decl, to});
            if (seen.insert(to->declaration).second)
                work.push_back(to->declaration);
        }
        if (!subclasses || !typeIsClosed(decl)) continue;
        for (const DirectSubclass& sub : (*subclasses)[decl]) {
            edgesInto[sub.decl].push_back({decl, nullptr});
            if (seen.insert(sub.decl).second) work.push_back(sub.decl);
        }
    }
    // Backwards from `root`: every edge met lies on a cycle through it.
    std::unordered_set<const TypeSymbol*> onCycle{root};
    work.push_back(root);
    while (!work.empty()) {
        const TypeSymbol* decl = work.back();
        work.pop_back();
        for (const Edge& e : edgesInto[decl]) {
            if (e.to) {
                for (const TypeRef* arg : e.to->genericArgs) {
                    const bool bareParameter =
                        arg && !arg->nullable && !arg->declaration &&
                        arg->genericArgs.empty() &&
                        arg->kind == TypeRef::Kind::Named;
                    if (!bareParameter && mentionsTypeParameter(arg, e.from))
                        return false;
                }
            }
            if (onCycle.insert(e.from).second) work.push_back(e.from);
        }
    }
    return true;
}

// §30.14: "the property is evaluated coinductively (assume the types under
// test sendable, then check the rules)". The declared types that one question
// has met, each at its type arguments: `P<Klass>` met while `P<int>` is under
// test is another type, with rules of its own to check (#10928).
//
// A type stays here until the question is answered, so its rules are checked
// once however many paths lead to it (#11091). That is sound because the
// question is one conjunction: every type entered is a component the root
// needs, and a rule that fails for any of them answers "not sendable" for the
// whole question, on whichever path it was met. When all have passed, the set
// justifies itself, which is what coinduction asks. An assumption is never an
// answer: nothing here outlives the question.
//
// Coinduction is for classes, which refer to each other. A record or a choice
// that is met again inside its own components contains itself by value; §9.7
// and §35.1 refuse it, and it is not sendable.
//
// The set is finite for every program that §14.6 admits, whatever its size, so
// the walk ends. A program that §14.6 refuses can be asked about before it is
// refused. Its unbounded cycle must bring some declaration here at ever new
// arguments, and that declaration is then asked for its bound. The number only
// says when to ask; it decides nothing.
class TypesUnderTest {
public:
    explicit TypesUnderTest(SemaContext& ctx) : ctx_(ctx) {}

    enum class Step {
        Assume,         // sendable, by assumption
        CheckRulesNow,  // a value type met first: `checked` ends this step
        Refuse,         // it contains itself by value, or §14.6 refuses it
    };
    Step meet(const TypeRef* rt) {
        Instantiations& known = byDeclaration_[rt->declaration];
        const std::size_t key = hashOfArguments(rt);
        const auto [first, last] = known.equal_range(key);
        for (auto it = first; it != last; ++it)
            if (sameInstantiation(it->second, rt))
                return beingChecked_.count(it->second) ? Step::Refuse
                                                       : Step::Assume;
        known.emplace(key, rt);
        if (known.size() == kAskForTheBound &&
            !instantiationsAreBounded(rt->declaration, ctx_,
                                      /*subclasses=*/nullptr))
            return Step::Refuse;
        if (rt->declaration->kind == ast::TypeDeclKind::Class) {
            unchecked_.push_back(rt);
            return Step::Assume;
        }
        beingChecked_.insert(rt);
        return Step::CheckRulesNow;
    }
    void checked(const TypeRef* rt) { beingChecked_.erase(rt); }

    // Can a walk through the hierarchy of `closed` class `decl` meet it at ever
    // new arguments (`S<T>: B<T>` owning a `B<Box<T>>`)? §14.6 admits that:
    // an instance of `B` does not make one of `S`.
    bool hierarchyGrows(const TypeSymbol* decl) {
        const auto [it, isNew] = hierarchyGrows_.emplace(decl, false);
        if (isNew)
            it->second = !instantiationsAreBounded(decl, ctx_, &subclasses());
        return it->second;
    }

    // Read once for each question: a hierarchy asks at every class it meets.
    // A walk may hold one entry while it asks for another: a new entry does not
    // move the others.
    SubclassesByBase& subclasses() {
        if (!subclasses_) subclasses_ = subclassesByBase(ctx_);
        return *subclasses_;
    }

    // The next class whose rules are still to be checked, or null.
    const TypeRef* takeUnchecked() {
        if (unchecked_.empty()) return nullptr;
        const TypeRef* rt = unchecked_.back();
        unchecked_.pop_back();
        return rt;
    }

private:
    static constexpr std::size_t kAskForTheBound = 64;

    using Instantiations = std::unordered_multimap<std::size_t, const TypeRef*>;

    // Narrows the search; `sameInstantiation` decides.
    static std::size_t hashOfArguments(const TypeRef* rt) {
        std::size_t h = 0;
        for (const TypeRef* arg : rt->genericArgs) {
            h *= 31;
            if (!arg) continue;
            if (arg->kind == TypeRef::Kind::Primitive)
                h += static_cast<std::size_t>(arg->primitive);
            else if (arg->declaration)
                h += std::hash<const TypeSymbol*>{}(arg->declaration);
            else
                h += std::hash<std::string_view>{}(arg->headName());
        }
        return h;
    }

    // Both are written at one instantiation, so two built-in arguments are
    // told apart by name. An argument that did not resolve equals only itself.
    static bool sameInstantiation(const TypeRef* a, const TypeRef* b) {
        if (a->genericArgs.size() != b->genericArgs.size()) return false;
        for (std::size_t i = 0; i < a->genericArgs.size(); ++i)
            if (a->genericArgs[i] != b->genericArgs[i] &&
                !Resolver::typeRefEqualSameScope(a->genericArgs[i],
                                                 b->genericArgs[i]))
                return false;
        return true;
    }

    SemaContext& ctx_;
    std::unordered_map<const TypeSymbol*, Instantiations> byDeclaration_;
    std::vector<const TypeRef*> unchecked_;
    std::unordered_set<const TypeRef*> beingChecked_;  // value types only
    std::unordered_map<const TypeSymbol*, bool> hierarchyGrows_;
    std::optional<SubclassesByBase> subclasses_;
};

// §30.14 rule 1: the type to weigh for `sub`, a direct subclass of the `closed`
// class `rt`. Where the base clause passes every type parameter of `sub` on as
// it is (`S<T>: B<T>`), the arguments of `rt` are the arguments of `sub`.
// Everywhere else `sub` is weighed as it is declared: a field that mentions a
// type parameter is then not sendable. That covers a base clause that wraps a
// parameter (`B<Box<T>>`, `B<T?>`), a parameter it does not pass on, and a
// hierarchy that grows its own arguments, where no finite walk reads every
// instantiation.
//
// No subclass is left out, not even one whose base clause names another
// instantiation: a wrong omission would let a borrow cross a domain.
const TypeRef* typeInHierarchy(const DirectSubclass& sub, const TypeRef* rt,
                               SemaContext& ctx, TypesUnderTest& underTest) {
    TypeRef* member = ctx.makeTypeRef();
    member->kind = TypeRef::Kind::Named;
    member->declaration = sub.decl;
    if (sub.decl->genericParams.empty() || !sub.baseClause ||
        sub.baseClause->genericArgs.size() != rt->genericArgs.size() ||
        underTest.hierarchyGrows(rt->declaration))
        return member;
    std::vector<TypeRef*> args;
    for (const Symbol* param : sub.decl->genericParams) {
        TypeRef* arg = nullptr;
        for (std::size_t i = 0; i < rt->genericArgs.size() && !arg; ++i)
            if (isBareParameter(sub.baseClause->genericArgs[i], param))
                arg = rt->genericArgs[i];
        if (!arg) return member;
        args.push_back(arg);
    }
    member->genericArgs = std::move(args);
    return member;
}

bool sendableUnderTest(const TypeRef* rt, SemaContext& ctx,
                       TypesUnderTest& underTest);
bool componentsMeetSendableRules(const TypeRef* rt, SemaContext& ctx,
                                 TypesUnderTest& underTest);

// §30.14's value-type rule at ONE component — a record's field, an inline
// array's element, or a COLLECTION's element slot. Its two conditions "are
// independent and neither implies the other": the component is no borrow of
// an object the origin domain owns, and its own type is sendable. Every kind
// of component is judged; a kind this file does not know is not sendable
// (#10879).
//
// fix #10982 (stdlib §4 / §41.1, v0.376): a collection's element slot is
// such a component too, and the condition is the same two clauses read on
// the element: "a borrowing collection … is sendable iff its element category
// (spec §41.1) is sendable-value, `string` or `Type` — copy and
// shared-immutable slots" (stdlib §4). `sendable-value` is §30.14's own
// value-type rule: a primitive or an enum is sendable ("All primitives and
// enums are sendable"), a record is sendable iff it is not borrow-bearing and
// every field's type is sendable, an inline array is sendable iff its element
// type is sendable, and a choice per §35.12. The FIRST clause is §41.1's
// element slot policy: a class or interface element is a BORROW slot, so the
// collection "carries borrows and is not sendable", whatever the element's
// own sendability is.
bool valueComponentSendable(const TypeRef* rt, SemaContext& ctx,
                            TypesUnderTest& underTest) {
    return !isBorrowedReferenceComponent(rt) &&
           sendableUnderTest(rt, ctx, underTest);
}

// Is `rt` sendable, given that the types under test are? A declared record,
// choice or class joins them; every other type is answered here.
bool sendableUnderTest(const TypeRef* rt, SemaContext& ctx,
                       TypesUnderTest& underTest) {
    if (!rt) return false;
    if (rt->kind == TypeRef::Kind::Error) return false;

    // §30.14: function-typed values are NEVER sendable.
    if (rt->kind == TypeRef::Kind::Function) return false;

    // §30.14 / §3.6: Unit type is sendable (no state).
    if (rt->kind == TypeRef::Kind::Unit) return true;

    // §30.14 value-type rule:
    //   "Value types are sendable iff they are not borrow-bearing (§9.7)
    //    and not move-only (§15.3 [N owned]T)."
    //
    // Inline array `[N]T` (not owned) is a value type but its element
    // determines borrow-bearing; `[N owned]T` is move-only → not sendable.
    if (rt->kind == TypeRef::Kind::InlineArray) {
        // [N owned]T is move-only per §15.3 → not sendable.
        if (rt->arrayOwned) return false;
        // "an inline array (§15.1) iff its element type is sendable", and not
        // borrow-bearing (an array of class elements holds borrows).
        return valueComponentSendable(rt->arrayElement, ctx, underTest);
    }

    // §30.14: string is sendable.
    if (rt->kind == TypeRef::Kind::Primitive) {
        if (rt->primitive == PrimitiveType::String) return true;
        // Object is NOT sendable (runtime type behind it is unverifiable).
        if (rt->primitive == PrimitiveType::Object) return false;
        // All other primitives (int, bool, char, byte, etc.) are sendable
        // value types.
        return true;
    }

    // Named types:
    if (rt->kind == TypeRef::Kind::Named) {
        // stdlib §2.13 / §37.8 / §30.14: `Type` — the runtime type-identity
        // token — is sendable: a shared, immutable reference that crosses a
        // domain boundary as a shared reference ("`string` and `Type` are
        // sendable; each crosses as a shared reference, which is safe because
        // both are immutable", §30.14).
        //
        // The reading is SHAPE-INDEPENDENT: the local spelling of the token
        // and the IMPORTED one (whose name travels in `importedName` and has
        // no AST node at all) are one type, and §2.2 / #10115's rule is that
        // one type cannot answer two ways. The `bname` block below reads the
        // AST leg only, so the answer lives here.
        if (isRuntimeManagedBuiltinReference(rt)) return true;

        // #10002: the standard library's own records take the value-type rule
        // above, not a statement of their stdlib section.
        if (const StdlibValueType* row = stdlibValueType(rt)) {
            if (row->holds != StdlibValueType::Holds::TypeArguments)
                return row->holds == StdlibValueType::Holds::Copies;
            for (const TypeRef* component : rt->genericArgs)
                if (!valueComponentSendable(component, ctx, underTest))
                    return false;
            return true;
        }

        // stdlib §4.19 (v0.361): `FrozenArray<T>` is sendable.
        //
        // stdlib §4.19, verbatim: "`FrozenArray<T>` is sendable, and it is a
        // member of the §28.13 `Shared`-payload synchronized set — the set's
        // first member admitted by **deep immutability** rather than
        // synchronization machinery (the ruling below) — so
        // `Shared<FrozenArray<T>>` is sendable: clone one handle per worker
        // domain, move the clones, and N domains read one buffer with zero
        // bytes copied."
        //
        // spec §30.14, verbatim: "**Compiler-known standard-library types**
        // take their sendability from the sendability statement in their own
        // stdlib section, the single normative carrier of each such type's
        // classification (stdlib §1 *Sendability statements*); this section
        // states the forms, not the memberships."
        //
        // The ELEMENT type decides it: §4.19 restricts the element type "to
        // **sendable value types and `string`**" — a compiler-intrinsic
        // restriction, checked at instantiation per §3.6 rule 2 (#9238) — and
        // the element's admissibility under that very check IS §4.19's
        // element condition. An element the check refuses cannot appear in a
        // `FrozenArray<T>` at all (the instantiation is refused), and an
        // element it admits makes the whole buffer sendable.
        //
        // An element whose OWN sendability is still UNDECIDED — a type
        // parameter, bare or inside the element — leaves the buffer's verdict
        // undecided too: the #9238 verdict answers "Undecided" for it, and this
        // arm gives no answer where the element check gives none.
        //
        // This arm sits BEFORE the stdlib-override block below because the
        // built-in reaches a program in TWO shapes (#1463): the
        // DECLARATION-LESS Named ref (a type position) and the synthetic
        // `builtinClassSym` (the result of `FrozenArray<T>.From(…)`). One
        // predicate, both shapes — the two spellings of one type cannot
        // disagree.
        if (isBuiltinFrozenArray(rt)) {
            if (rt->genericArgs.empty() || !rt->genericArgs[0]) return false;
            return frozenArrayElementVerdict(rt->genericArgs[0], ctx) ==
                   FrozenArrayElement::Eligible;
        }

        // --- Stdlib-specific overrides (stdlib §1 *Sendability statements*) ---
        std::string_view bname = builtinTypeName(rt);
        if (!bname.empty()) {
            // stdlib §1 *Sendability statements*: NOT sendable (domain-local
            // or borrow-carrying).
            //   Task<T>, OwningTask<T>, Task (bare): domain-local.
            //   Weak<T>: v0.140 lifted Shared<T> handles but NOT Weak<T> — a
            //     Weak<T> across domains leaves TryUpgrade racing with the last
            //     strong drop on another domain; the CAS in TryUpgrade is safe
            //     but the spec text was conservative: only handles (Shared<T>)
            //     were lifted, not weak handles.  Weak stays domain-local.
            //   EventSource<T>, AsyncEventSource<T>: domain-local.
            //   Semaphore: sendable per the §6.2-Mutex precedent (internally
            //     synchronized; SemaphoreToken is the non-sendable guard like Lock).
            //     §6.3 is silent — docs sentence queued in the 0.141 batch (#691).
            //   Lock: held guard is domain-local; must be released in the acquiring
            //     domain (stdlib §6.2 v0.138 / #647).
            //   SemaphoreToken: held permit guard is domain-local (same reasoning
            //     as Lock; §6.3 v0.140 / #647).
            //   CancellationTokenSource: stdlib §6.1 states it.
            // NOTE: Mutex is NOT in this list — sendable per stdlib §6.2 v0.138
            //   / #647: internally synchronized, like Channel<T>.
            // NOTE: Semaphore is NOT in this list — sendable per stdlib §6.3
            //   v0.140 / #647: internally synchronized (same reasoning as Mutex).
            if (bname == "Task" || bname == "OwningTask" ||
                bname == "Weak" ||
                bname == "EventSource" || bname == "AsyncEventSource" ||
                bname == "SemaphoreToken" ||
                bname == "Lock" ||
                bname == "CancellationTokenSource")
                return false;

            // §28.13 v0.140 / #689: Shared<T> is sendable iff T is sendable AND
            // internally synchronized (compiler-known set: Mutex, Atomic<T>,
            // AtomicInteger<T>, Semaphore — per spec §28.13 sendability rule).
            // Shared<string>/Shared<UserClass>/etc. remain domain-local.
            // Prerequisite: the control block counts are now atomic (#689 stage 1).
            if (bname == "Shared") {
                if (rt->genericArgs.empty() || !rt->genericArgs[0])
                    return false;
                const TypeRef* T = rt->genericArgs[0];
                // stdlib §4.19 (v0.361): "`FrozenArray<T>` is sendable, and it
                // is a member of the §28.13 `Shared`-payload synchronized set
                // — the set's first member admitted by deep immutability
                // rather than synchronization machinery — so
                // `Shared<FrozenArray<T>>` is sendable". §28.13 asks for the
                // payload to be sendable too, so the payload's own §4.19
                // answer (the `FrozenArray` arm above) is read here — and the
                // payload's element condition with it.
                if (isBuiltinFrozenArray(T))
                    return sendableUnderTest(T, ctx, underTest);
                // T must be in the compiler-known internally-synchronized set.
                std::string_view tname = builtinTypeName(T);
                if (tname == "Mutex")           return true;
                if (tname == "Atomic")          return true;
                if (tname == "AtomicInteger")   return true;
                if (tname == "Semaphore")       return true;
                // All other T: domain-local, not sendable.
                return false;
            }

            // stdlib §1 *Sendability statements*: sendable iff element sendable.
            //   OwningArray<T>, OwningStack<T>, OwningQueue<T>, OwningSet<T>,
            //   OwningLinkedList<T>, OwningDictionary<K,V>: owning collections.
            if (bname == "OwningArray" || bname == "OwningStack" ||
                bname == "OwningQueue" || bname == "OwningSet" ||
                bname == "OwningLinkedList") {
                // Sendable iff element type is sendable.
                if (rt->genericArgs.empty() || !rt->genericArgs[0])
                    return false;
                return sendableUnderTest(rt->genericArgs[0], ctx, underTest);
            }
            if (bname == "OwningDictionary") {
                // The VALUES are owned (§41.1): the element type is `V`, and
                // the owning family admits only a class element type, so the
                // collection is sendable iff that class is sendable. The KEYS
                // are held as a borrowing map's are, so the borrowing
                // condition applies to them as well.
                if (rt->genericArgs.size() < 2) return false;
                if (!rt->genericArgs[0] || !rt->genericArgs[1]) return false;
                // fix #5597 / l4_9_0009 (§4.9 / §30.14, v0.330):
                // "Its keys are held as a borrowing map's are (spec §41.1), so
                // the borrowing condition applies to them as well: K's category is
                // sendable-value, string or Type. At a class- or interface-typed
                // K the map carries borrows and is not sendable, whatever K's own
                // sendability." §30.14.
                //
                // fix #10982 (stdlib §4 / §41.1, v0.376): that test read
                // `K->declaration`, which a BUILT-IN class does not carry in a
                // type position (#1463) — so `OwningDictionary<Mutex, Sess>`
                // was admitted although `Mutex` is a class and the map carries
                // borrows at its keys. The ONE condition — the borrowing
                // slot's — reads a built-in's class-ness the §41.1 way now.
                if (!valueComponentSendable(rt->genericArgs[0], ctx, underTest))
                    return false;
                return sendableUnderTest(rt->genericArgs[1], ctx, underTest);
            }

            // stdlib §4.20 (#8472): "`Counter<K>` is sendable iff `K`'s
            // element category (language spec §41.1) is sendable-value,
            // `string` or `Type`, the borrowing maps' key condition; its counts
            // are `int`. `Counter<string>` is sendable; a `Counter<K>` at a
            // class- or interface-typed `K` carries borrows and is not." The
            // view's head is the Dictionary machinery's, so it is decided here,
            // before any Dictionary rule could claim it.
            //
            // fix #10982 (stdlib §4.20 / §4, v0.376): the key condition IS
            // "the borrowing maps' key condition", so it is the ONE condition
            // the borrowing collections read — the arm spelled its own list
            // of element kinds and so missed an inline-array key.
            if (rt->counterView) {
                if (rt->genericArgs.empty() || !rt->genericArgs[0])
                    return false;
                return valueComponentSendable(rt->genericArgs[0], ctx, underTest);
            }

            // stdlib §4 *Sendability* + spec §41.1 (the element slot policy):
            // the BORROWING collections — `Array<T>`, `LinkedList<T>`, `Set<T>`,
            // `Stack<T>`, `Queue<T>`, `SortedSet<T>` — "is sendable iff its
            // element category (spec §41.1) is sendable-value, `string` or
            // `Type` — copy and shared-immutable slots".
            //
            // fix #10982 (stdlib §4 / §41.1, v0.376): the arm spelled its
            // own list of element kinds — a primitive, a user record — and so
            // refused every element kind §30.14's value-type rule admits: an
            // ENUM ("All primitives and enums are sendable"), an INLINE ARRAY
            // ("an inline array … iff its element type is sendable"), a CHOICE
            // (per §35.12), a `Type` ("`string` and `Type` are sendable") and
            // the standard library's own value records (`DateTime`, `Guid`, …,
            // which §30.14's value-type rule classifies). The ONE condition
            // — the element slot's — reads every element kind by §30.14's own
            // rules.
            if (bname == "Array" || bname == "Stack" || bname == "Queue" ||
                bname == "Set" || bname == "LinkedList" ||
                bname == "SortedSet") {
                if (rt->genericArgs.empty() || !rt->genericArgs[0])
                    return false;
                return valueComponentSendable(rt->genericArgs[0], ctx, underTest);
            }

            // The MAPS — `Dictionary<K, V>`, `SortedDictionary<K, V>` — read
            // the same condition on BOTH slots: "for the maps, the key's and
            // the value's categories both" (stdlib §4).
            if (bname == "Dictionary" || bname == "SortedDictionary") {
                if (rt->genericArgs.size() < 2) return false;
                if (!rt->genericArgs[0] || !rt->genericArgs[1]) return false;
                return valueComponentSendable(rt->genericArgs[0], ctx, underTest) &&
                       valueComponentSendable(rt->genericArgs[1], ctx, underTest);
            }

            // §30.14 / stdlib §6.9: Channel<T> and ChannelSender<T> are
            // themselves sendable (they carry ownership of the underlying
            // channel object — a move-transfer).
            if (bname == "Channel" || bname == "ChannelSender")
                return true;

            // §30.14 / stdlib §6.4 / #647: Atomic<T> and AtomicInteger<T> are
            // sendable — internally synchronized (all operations seq_cst per §6.4
            // v0.140); may be reached by multiple domains simultaneously. Ownership
            // transfers on move. This entry is the compiler-known companion to the
            // Shared<Atomic<T>> sendability check in the "Shared" branch above.
            if (bname == "Atomic" || bname == "AtomicInteger")
                return true;
            // §30.14 / stdlib §6.2 v0.138 / #647: Mutex is sendable —
            // internally synchronized; may be reached by multiple domains
            // simultaneously (like Channel<T>). Ownership transfers on move.
            if (bname == "Mutex")
                return true;

            // §30.14 / stdlib §6.3 v0.140 / #647: Semaphore is sendable —
            // internally synchronized (counting semaphore); same reasoning as
            // Mutex above. Ownership transfers on move.
            if (bname == "Semaphore")
                return true;

            // stdlib §2.7: Random is sendable — copy-state ground (§30.14).
            if (bname == "Random")
                return true;

            // stdlib §3.1: StringBuilder is sendable — copy-state ground (§30.14).
            if (bname == "StringBuilder")
                return true;

            // fix #5858 / §30.14 (v0.334): stdlib §8.1 states `Stopwatch` is
            // **sendable**, on the same copy-state ground as the two arms above:
            // "its state is a running flag and elapsed-time counters, read and
            // written by value, and no member retains a borrow or exposes an
            // address. A moved running stopwatch keeps measuring."
            //
            // §30.14 makes the stdlib section's Sendability paragraph "the single
            // normative carrier of each such type's classification" — the spec
            // states the forms, the stdlib states the memberships — and stdlib §1
            // closes the other direction: "A compiler-known class type whose
            // section states no sendability ... is not sendable. Such a type
            // becomes sendable only by a statement in its own section." §8.1 has
            // that statement, so `Channel<Stopwatch>` is admitted (§30.15) and
            // `Channel<Stopwatch>.Receive()` returns `OwningTask<Stopwatch>`.
            //
            // This is the sibling the a7db94ef sendability sweep missed: that
            // commit added Random / StringBuilder / Type / OwningBuffer, and
            // `git log -S'Stopwatch' -- src/sema/Sendability.cpp` is empty, so
            // Stopwatch has never had an entry here and fell through to this
            // function's "conservatively not sendable" default. per §30.14
            if (bname == "Stopwatch")
                return true;

            // stdlib §4.14: OwningBuffer<T> is sendable iff its element type is
            // sendable — either a sendable value type (primitive, string) or a
            // sendable class/record. Per spec: "a buffer of a borrow-bearing
            // record is not" sendable. Uses the same element-check as OwningArray:
            // the element's own sendability determines the buffer's.
            if (bname == "OwningBuffer") {
                if (rt->genericArgs.empty() || !rt->genericArgs[0])
                    return false;
                return sendableUnderTest(rt->genericArgs[0], ctx, underTest);
            }

            // Other builtin types with no user TypeDecl: conservatively
            // not sendable unless on the explicit list above.
            return false;
        }

        // --- User-declared types ---
        TypeSymbol* decl = rt->declaration;
        if (!decl) return false;

        // §2.8.2 clause 1 / §30.14 (#1732, #1824, #3152): the record and class
        // branches below walk storage through `forEachStorageMember` (above) —
        // ONE walk that reads whichever source each member has. A
        // cross-module-IMPORTED record or class has no ast::TypeDecl, so an AST
        // walk sees no fields at all and must never be allowed to vacuously
        // default such a type to sendable (that silently lets a borrow-bearing
        // imported value cross a domain boundary: a data race); a locally
        // declared one has no metadata side table. Neither branch may therefore
        // select a walk by which source exists.

        // Enum: value type → sendable.
        if (decl->kind == ast::TypeDeclKind::Enum) return true;

        // Interface: NOT sendable ("no interface-typed fields" rule
        // means interface types themselves cannot be verified).
        if (decl->kind == ast::TypeDeclKind::Interface) return false;

        // Record, choice or class.
        const TypesUnderTest::Step step = underTest.meet(rt);
        if (step != TypesUnderTest::Step::CheckRulesNow)
            return step == TypesUnderTest::Step::Assume;
        const bool meetsRules =
            componentsMeetSendableRules(rt, ctx, underTest);
        underTest.checked(rt);
        return meetsRules;
    }
    return false; // unknown kind
}

// §30.14's rules for one type under test, a declared record, choice or class.
bool componentsMeetSendableRules(const TypeRef* rt, SemaContext& ctx,
                                 TypesUnderTest& underTest) {
    TypeSymbol* decl = rt->declaration;
    // §35.12 (v0.200, #2045): a choice is sendable iff it is VALUE-LIKE
    // AND every payload field's type is sendable; a sendable choice
    // crosses as a copy. Borrow-bearing choices are never sendable
    // (they carry origin-domain borrows); owning choices are not
    // directly sendable (the §30.14 move-only exclusion, unchanged).
    // The §35.4 classification already supplies the per-field
    // transitivity (a value-like choice has no class/interface-typed
    // payload and no move-only payload), so a value-like verdict
    // leaves only the per-field sendable recursion over the (value-
    // typed) payloads.
    if (decl->kind == ast::TypeDeclKind::Choice) {
        auto verdict = common::classifyChoiceType(rt, ctx);
        if (!verdict) return false;  // defensive — unresolved
        if (*verdict != common::ChoiceClassification::ValueLike)
            return false;  // borrow-bearing or owning → not sendable
        // §35.12 / §2.8.2 clause 1 (#3144, family F9): this walk WAS
        //
        //     const auto* td = dynamic_cast<const ast::TypeDecl*>(decl->decl);
        //     if (!td) return false;   // fail-safe: unbacked verdict
        //
        // — a deliberate fail-safe added earlier in this run, because an
        // imported choice's case list did not cross the wire at all and the
        // per-payload recursion below therefore could not run. It is now a
        // REAL CHECK: `choiceCasesOf` reads the cases off the symbol, which
        // both a local and an imported choice carry, so an imported
        // value-like choice is examined payload by payload exactly as a
        // local one is. The conservative default is gone because the fact it
        // was standing in for is now available — which is the only good
        // reason to remove one.
        //
        // The fail-safe direction is still covered, one layer up: a choice
        // whose cases this compilation cannot see (a STALE pre-#3144
        // dependency artifact) makes `classifyChoiceType` answer `nullopt`
        // — §35.1 requires at least one case, so zero cases means "unknown",
        // not "value-like with nothing in it" — and the `!verdict` guard
        // above already returns NOT sendable for that. So this walk never
        // runs on an empty case list.
        const auto cases = choiceCasesOf(decl);

        // §35.11 / §35.12 (v0.226, #2211): each payload is weighed at the
        // choice's own instantiation (`Opt<int>` -> `int`), at any nesting
        // depth.
        for (const ChoiceCaseSymbol* ccs : cases) {
            // fix #3144 (review nit N3): a case we cannot inspect must NOT
            // be skipped. `continue` here reads "this case contributes no
            // non-sendable payload" — a substantive claim about a case we
            // did not look at, and the negative-list shape the audit names
            // as one of its three failure modes. Unreachable today (both
            // ChoiceCaseSymbol constructors set caseDecl), but the fail-safe
            // one layer up at :369 was just REPLACED by a real check, so
            // this is now the last line of defence. // per §35.12
            if (!ccs->caseDecl) return false;
            for (const auto& pf : ccs->caseDecl->payload) {
                if (!pf.type) continue;
                if (!sendableUnderTest(common::substitutedChoicePayloadType(
                                           pf, decl, rt, ctx),
                                       ctx, underTest))
                    return false;
            }
        }
        return true;
    }

    // Record: §30.14, "a record is sendable iff it is not borrow-bearing
    // and every field's type is sendable".
    if (decl->kind == ast::TypeDeclKind::Record) {
        // §2.8.2 clause 1 / §30.14 (#1824, #3152): §9.1 positional fields,
        // body fields, and auto-properties (in a record, `public Name: T;`
        // is an auto-property — semantically a field, so §30.14 checks it)
        // all come from the one storage walk, for a locally declared and an
        // IMPORTED record alike. An imported record has no ast::TypeDecl, so
        // an AST field walk would see no fields and vacuously call it
        // sendable — a borrow-bearing imported record would then satisfy the
        // §30.15 Channel<T> element rule and cross a domain boundary: a data
        // race (the sibling of the #1732 class-branch hole). A record cannot
        // carry `owned` fields (§9.7), so the walk's isOwned bit is ignored
        // here — `valueComponentSendable` rejects any class-typed field
        // regardless.
        return forEachStorageMember(
            decl, rt, ctx, [&](const StorageMember& sm) {
                return valueComponentSendable(sm.type, ctx, underTest);
            });
    }

    // Class: sendable iff "transfer-closed" per §30.14.
    if (decl->kind == ast::TypeDeclKind::Class) {
        // §30.14 rule 1 (v0.242, #3052), verbatim: "The class is `sealed`
        // (§12.4); or it is `closed` and every class in its module-closed
        // hierarchy is itself transfer-closed (then the whole closed
        // hierarchy is sendable)." Through v0.241 the second arm was
        // spelled `sealed abstract`; both spellings are accepted here so a
        // program still carrying the retired pair keeps its verdict.
        bool isSealed = false;
        bool isAbstract = false;
        for (auto mod : decl->modifiers) {
            if (mod == "sealed") isSealed = true;
            if (mod == "abstract") isAbstract = true;
        }
        const bool isClosed = typeIsClosed(decl);
        if (!isSealed && !isClosed) return false;

        if (isClosed || isAbstract) {
            // Sendable iff every direct subclass is: a subclass that is
            // `closed` in turn brings its own, and any other must be
            // `sealed`. The fields declared here are weighed with each
            // `sealed` class that inherits them.
            for (const DirectSubclass& sub : underTest.subclasses()[decl])
                if (!sendableUnderTest(typeInHierarchy(sub, rt, ctx, underTest),
                                       ctx, underTest))
                    return false;
            return true;
        }

        // Sealed (non-abstract) class: apply Rule 2 + Rule 3.
        {
            // Helper: check one TypeRef + owned modifier pair.
            // Rule 2: class-typed fields must be `owned` AND the class sendable.
            // Rule 3: no function, Object, or interface-typed fields.
            auto checkField = [&](const TypeRef* ft, bool isOwned) -> bool {
                if (!ft) return true;
                if (ft->kind == TypeRef::Kind::Function) return false;
                if (ft->kind == TypeRef::Kind::Primitive &&
                    ft->primitive == PrimitiveType::Object) return false;
                // Rule 2's "a sendable value type" at a stdlib record,
                // whose symbol's kind reads `Class` (#8591).
                if (isStdlibValueType(ft))
                    return sendableUnderTest(ft, ctx, underTest);
                if (ft->kind == TypeRef::Kind::Named && ft->declaration &&
                    ft->declaration->kind == ast::TypeDeclKind::Interface)
                    return false;
                if (ft->kind == TypeRef::Kind::Named && ft->declaration &&
                    ft->declaration->kind == ast::TypeDeclKind::Class) {
                    // Class field: must be owned AND the class must be sendable.
                    if (!isOwned) return false;
                    return sendableUnderTest(ft, ctx, underTest);
                }
                // fix #10115 (stdlib §4.19 / §30.14 rule 3, v0.361): a
                // NON-`owned` `FrozenArray<T>`-typed field is a
                // back-reference — a borrow of an object the origin
                // domain owns — so the class is not transfer-closed
                // ("no non-`owned` class-typed fields other than
                // `Type`-typed ones"). A BUILT-IN class carries no
                // `TypeSymbol` in a type position, so the class test
                // above — which reads the `TypeSymbol` — cannot see it:
                // the NAME decides. (The general form of this test is
                // #10040's fix.) An `owned` `FrozenArray<T>` field is an
                // ownership TRANSFER of a sendable class type and is
                // admitted by rule 2 — the arm above answers for it.
                if (!isOwned && isBuiltinFrozenArray(ft))
                    return false;
                return sendableUnderTest(ft, ctx, underTest);
            };

            auto memberSendable = [&](const StorageMember& sm) -> bool {
                return checkField(sm.type, sm.isOwned);
            };

            // fix #5637 / s30_14_0007 (§30.14 / §12.4, v0.330): a class that
            // derives from a builtin exception (§1) is not sendable: the builtin
            // exception's inherited state is not stated as transfer-compatible,
            // so the class FAILS the rule (verbatim: "and fails it otherwise").
            // Walk the whole base chain; if any base is a builtin exception,
            // the class is non-sendable.
            {
                unsigned guard = 0;
                for (const TypeSymbol* p = decl; p && guard < 256u;
                     ++guard) {
                    if (!p->builtinExceptionBase.empty()) {
                        return false;
                    }
                    // Advance to the next CLASS base.
                    const TypeSymbol* next = nullptr;
                    for (const TypeSymbol* b : p->baseTypes) {
                        if (b && b->kind == ast::TypeDeclKind::Class) {
                            next = b;
                            break;
                        }
                    }
                    p = next;
                }
            }

            // §2.8.2 clause 1 / §30.14 (#1732, #3152): own fields and
            // auto-properties (in a class an auto-property is a
            // PropertyDecl with bodyKind=Auto; §9.2 makes it storage, so
            // §30.14 rule 2 covers it), from the ONE storage walk. An
            // IMPORTED class has no ast::TypeDecl, so an AST walk sees no
            // fields and would vacuously default it to sendable — that
            // silently lets a non-sendable imported class (one with a
            // non-owned class-typed / interface-typed field) cross a domain
            // boundary: a data race.
            if (!forEachStorageMember(decl, rt, ctx, memberSendable)) {
                return false;
            }
            // §30.14 rule 2's "including inherited fields": the same walk
            // over the whole ancestor chain, imported or local.
            if (!forEachInheritedStorageMember(decl, rt, ctx,
                                               memberSendable)) {
                return false;
            }
        }
        return true;
    }
    return false; // unknown kind
}

}  // namespace

bool isSendableType(const TypeRef* rt, SemaContext& ctx) {
    TypesUnderTest underTest(ctx);
    if (!sendableUnderTest(rt, ctx, underTest)) return false;
    while (const TypeRef* next = underTest.takeUnchecked())
        if (!componentsMeetSendableRules(next, ctx, underTest)) return false;
    return true;
}

// ── §14.2 (v0.201 sharpened §3.6 rule 4, #2059) component-path walker ──────
//
// Given a type that has just FAILED `isSendableType`, walk its structure to
// find the first field/element that violates a §30.14 sub-rule and return a
// fragment (shaped to APPEND to the existing flat diagnostic) naming the
// offending component and the rule it violates. Returns empty when the
// verdict cannot be confidently pinned to a single component (the spec
// sharpening disallows over-promising detail — fall back to the flat
// message rather than guess). Depth is bounded by `kMaxDepth` to keep the
// walk terminating and the message readable.

namespace {

constexpr int kMaxDepth = 3;  // component-path chain length cap.

// Display name for a TypeRef suitable for a diagnostic message: prefers the
// declaration's name; falls back to the syntactic head / stdlib imported
// name; finally a few kind-based spellings. Returns "<type>" on no verdict.
std::string typeDisplayName(const TypeRef* rt) {
    if (!rt) return "<type>";
    if (rt->kind == TypeRef::Kind::Named) {
        if (rt->declaration) return std::string(rt->declaration->name);
        if (!rt->headName().empty()) return std::string(rt->headName());
        return "<type>";
    }
    if (rt->kind == TypeRef::Kind::Primitive) {
        using P = PrimitiveType;
        switch (rt->primitive) {
            case P::Bool:    return "bool";
            case P::Char:    return "char";
            case P::String:  return "string";
            case P::Int:     return "int";
            case P::Object:  return "Object";
            case P::Byte:    return "byte";
            case P::SByte:   return "sbyte";
            case P::Short:   return "short";
            case P::UShort:  return "ushort";
            case P::UInt:    return "uint";
            case P::Long:    return "long";
            case P::ULong:   return "ulong";
            case P::Float:   return "float";
            case P::Double:  return "double";
            case P::Decimal: return "decimal";
            default:         return "primitive";
        }
    }
    if (rt->kind == TypeRef::Kind::Function) return "function type";
    if (rt->kind == TypeRef::Kind::InlineArray)
        return rt->arrayOwned ? "[N owned]T" : "[N]T";
    if (rt->kind == TypeRef::Kind::Unit) return "()";
    return "<type>";
}

// True iff `rt` is a builtin stdlib type whose sendability is decided by a
// stdlib §1 *Sendability statements* override (rather than by walking its
// fields). The component-path walker bails on these — the stdlib rule, not a
// field, is the structural reason, and the flat diagnostic already names
// §30.14.
bool isStdlibSendabilityOverride(const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named) return false;
    if (isStdlibValueType(rt)) return true;  // its fields are not declared
    if (rt->declaration) return false;  // user-declared → walk its fields
    return !rt->headName().empty();     // builtin-name sentinel
}

// The §35.12 payload that makes a VALUE-LIKE choice not sendable, or empty: a
// borrow-bearing or owning choice fails for its category (§35.4), not for one
// payload, except an `Object` one, which no choice may send.
std::string choiceFailurePath(const TypeRef* rt, SemaContext& ctx) {
    const bool valueLike = common::classifyChoiceType(rt, ctx) ==
                           common::ChoiceClassification::ValueLike;
    // #3144/F9: the cases come off the SYMBOL, so an imported choice's failing
    // payload is named too. A case that cannot be inspected is skipped: this
    // function EXPLAINS a verdict `isSendableType` already reached, so a skip
    // costs message specificity, not soundness. // per §35.12
    for (const ChoiceCaseSymbol* ccs : choiceCasesOf(rt->declaration)) {
        if (!ccs->caseDecl) continue;
        for (const auto& pf : ccs->caseDecl->payload) {
            const TypeRef* ft = common::substitutedChoicePayloadType(
                pf, rt->declaration, rt, ctx);
            if (!ft || isSendableType(ft, ctx)) continue;
            if (!valueLike && !(ft->kind == TypeRef::Kind::Primitive &&
                                ft->primitive == PrimitiveType::Object))
                continue;
            return "payload `" +
                   std::string(!pf.name.empty() ? pf.name : ccs->name) +
                   "` of type `" + typeDisplayName(ft) +
                   "` is not sendable (§35.12)";
        }
    }
    return {};
}

// One-level walk for a user-declared record: returns the diagnostic fragment
// naming the first field whose own type is non-sendable per the §30.14 /
// §9.7 record rule, or empty when no single field can be pinned.
std::string recordFailurePath(const TypeRef* rt, SemaContext& ctx, int depth) {
    const TypeSymbol* decl = rt->declaration;
    if (!decl) return {};

    // One arm per reason `valueComponentSendable` refuses a field for; the
    // last arm names a field of any other kind.
    auto checkOne = [&](const TypeRef* ft) -> std::string {
        if (!ft) return {};
        if (isStdlibValueType(ft) && isSendableType(ft, ctx)) return {};
        if (ft->kind == TypeRef::Kind::Function)
            return "has function type (§30.14 value-type rule)";
        if (ft->kind == TypeRef::Kind::Primitive &&
            ft->primitive == PrimitiveType::Object)
            return "has `Object` type (§30.14 value-type rule)";
        if (ft->kind == TypeRef::Kind::Named && ft->declaration &&
            ft->declaration->kind == ast::TypeDeclKind::Interface)
            return std::string("has interface type `") +
                   typeDisplayName(ft) + "` (§30.14 value-type rule)";
        if (ft->kind == TypeRef::Kind::Named && ft->declaration &&
            ft->declaration->kind == ast::TypeDeclKind::Class)
            return std::string("has class type `") +
                   typeDisplayName(ft) +
                   "` (§9.7 borrow-bearing record)";
        // fix #10040 (§9.7 / §30.14, v0.361): a DECLARATION-LESS builtin class
        // or interface is the same shape — the field is a borrow-carrying one,
        // so the record is borrow-bearing.
        if (isDeclarationlessBuiltinReferenceType(ft))
            return std::string("has class type `") +
                   typeDisplayName(ft) +
                   "` (§9.7 borrow-bearing record)";
        if (ft->kind == TypeRef::Kind::Named && ft->declaration &&
            ft->declaration->kind == ast::TypeDeclKind::Record) {
            if (isSendableType(ft, ctx)) return {};
            std::string sub;
            if (depth + 1 < kMaxDepth) sub = recordFailurePath(ft, ctx, depth + 1);
            // fix #10896 (§30.14 / §9.7, v0.376): the nested path is a SEPARATE
            // step of the chain, and it needs a SEPARATOR: the fragment was
            // appended with no separator at all, so a nested record read
            // "…that is not sendablefield `K` has class type `Klass`" — two
            // steps run together into one word. The separator the rest of the
            // chain uses is ": " (the choice payload's arm below, the
            // element-record arm, and the class arm's own `kPrefix`).
            return std::string("has record type `") +
                   typeDisplayName(ft) + "` that is not sendable" +
                   (sub.empty() ? std::string() : std::string(": ") + sub);
        }
        if (isSendableType(ft, ctx)) return {};
        // §35.12: "Borrow-bearing choices are never sendable", an owning choice
        // is not either, and a value-like one names its failing payload.
        if (ft->kind == TypeRef::Kind::Named && ft->declaration &&
            ft->declaration->kind == ast::TypeDeclKind::Choice) {
            const std::string payload = choiceFailurePath(ft, ctx);
            return std::string("has choice type `") + typeDisplayName(ft) +
                   "` that is not sendable (§35.12)" +
                   (payload.empty() ? std::string() : ": " + payload);
        }
        if (ft->kind == TypeRef::Kind::InlineArray)
            return std::string("has inline-array type `") +
                   typeDisplayName(ft) + "` that is not sendable";
        return std::string("has type `") + typeDisplayName(ft) +
               "` that is not sendable (§30.14 value-type rule)";
    };

    // #1824 / #3152: §9.1 positional fields, body fields and auto-properties,
    // through the SAME storage walk the verdict uses — so the component this
    // names is always a component the verdict actually weighed. An unnamed
    // member is skipped: it cannot be named in a message.
    std::string path;
    forEachStorageMember(decl, rt, ctx, [&](const StorageMember& sm) {
        if (sm.name.empty() || !sm.type) return true;
        std::string verdict = checkOne(sm.type);
        if (verdict.empty()) return true;
        path = std::string("field `") + std::string(sm.name) + "` " + verdict;
        return false;
    });
    return path;
}

// One-level walk for a user-declared sealed class: returns the diagnostic
// fragment naming the first field that violates §30.14 rule 2 or rule 3
// (after rule 1 — sealing — is already verified by the caller), or empty
// when no single field can be pinned. Mirrors Sendability.cpp's class
// branch `checkField` exactly so the verdict never disagrees with the
// property computation.
std::string sealedClassFailurePath(const TypeRef* rt, SemaContext& ctx,
                                   int depth) {
    const TypeSymbol* decl = rt->declaration;
    if (!decl) return {};

    // Per-field predicate mirroring Sendability.cpp's class branch
    // `checkField`: function / Object / interface / class-not-owned /
    // class-owned-non-sendable / nested-non-sendable.
    auto checkOne = [&](const TypeRef* ft, bool isOwned) -> std::string {
        if (!ft) return {};
        if (isStdlibValueType(ft) && isSendableType(ft, ctx)) return {};
        if (ft->kind == TypeRef::Kind::Function)
            return "has function type (§30.14 rule 3)";
        if (ft->kind == TypeRef::Kind::Primitive &&
            ft->primitive == PrimitiveType::Object)
            return "has `Object` type (§30.14 rule 3)";
        if (ft->kind == TypeRef::Kind::Named && ft->declaration &&
            ft->declaration->kind == ast::TypeDeclKind::Interface)
            return std::string("has interface type `") +
                   typeDisplayName(ft) + "` (§30.14 rule 3)";
        if (ft->kind == TypeRef::Kind::Named && ft->declaration &&
            ft->declaration->kind == ast::TypeDeclKind::Class) {
            if (!isOwned)
                return std::string("has class type `") +
                       typeDisplayName(ft) +
                       "` that is not `owned` (§30.14 rule 3)";
            if (isSendableType(ft, ctx)) return {};
            // Owned-but-non-sendable class field: recurse one level for the
            // inner reason (typically "not sealed" or another offending
            // field) so the diagnostic chain stays informative.
            std::string sub;
            if (depth + 1 < kMaxDepth) {
                bool innerSealed = false;
                for (auto mod : ft->declaration->modifiers)
                    if (mod == "sealed") { innerSealed = true; break; }
                // §30.14 rule 1's second arm (v0.242, #3052): a `closed`
                // root satisfies the sealing requirement, so it must not be
                // reported as "not sealed".
                innerSealed = innerSealed || typeIsClosed(ft->declaration);
                sub = innerSealed ? sealedClassFailurePath(ft, ctx, depth + 1)
                                  : std::string("class `") +
                                        typeDisplayName(ft) +
                                        "` is neither `sealed` nor `closed` "
                                        "(§30.14 rule 1)";
            }
            // fix #10896 (§30.14 / §9.7, v0.376): the nested path is a
            // SEPARATE step of the chain and needs the SAME ": " separator
            // the record arm above now uses — the fragment was appended with
            // no separator (and carried a leading space of its own), so the
            // two steps ran together: "…that is not sendable class `X` is
            // neither `sealed` nor `closed`".
            return std::string("has `owned` class type `") +
                   typeDisplayName(ft) + "` that is not sendable" +
                   (sub.empty() ? std::string() : std::string(": ") + sub);
        }
        if (!isSendableType(ft, ctx))
            return std::string("has type `") + typeDisplayName(ft) +
                   "` that is not sendable (§30.14 rule 2)";
        return {};
    };

    // #1732 / #3152: the SAME storage walks the verdict uses, for a local and
    // an imported class alike, so this never names a component the verdict did
    // not weigh — before this commit the imported copy could name a COMPUTED
    // property as a "field".
    std::string path;
    auto probe = [&](const StorageMember& sm) -> bool {
        if (sm.name.empty() || !sm.type) return true;  // unnameable: skip
        std::string verdict = checkOne(sm.type, sm.isOwned);
        if (verdict.empty()) return true;
        path = std::string("field `") + std::string(sm.name) + "` " + verdict;
        return false;  // stop at the first offender
    };

    // Own members, then §30.14 rule 2's inherited ones.
    if (!forEachStorageMember(decl, rt, ctx, probe)) return path;
    if (!forEachInheritedStorageMember(decl, rt, ctx, probe)) return path;
    return {};
}

}  // namespace

std::string sendableFailureComponentPath(const TypeRef* rt, SemaContext& ctx) {
    if (!rt || rt->kind == TypeRef::Kind::Error) return {};

    // §30.14: function-typed values are never sendable — flat reason at the
    // root, no component chain to walk.
    if (rt->kind == TypeRef::Kind::Function) return {};

    // Fragment prefix — every successful return below starts with this so
    // the message reads naturally after the parent diagnostic's §14.2
    // citation: "...does not satisfy the constraint `where T: sendable`
    // (§14.2): field `f` has class type `X` ...".
    constexpr char kPrefix[] = ": ";

    // InlineArray. [N owned]T is move-only per §15.3 (flat reason); [N]T is
    // a value array whose element determines sendability.
    if (rt->kind == TypeRef::Kind::InlineArray) {
        if (rt->arrayOwned) return {};  // move-only — flat reason
        if (!rt->arrayElement) return {};
        const TypeRef* elem = rt->arrayElement;
        if (isSendableType(elem, ctx)) return {};  // unexpected — bail
        if (elem->kind == TypeRef::Kind::Primitive &&
            elem->primitive == PrimitiveType::Object)
            return std::string(kPrefix) +
                   "element type `Object` is not sendable "
                   "(§30.14 value-type rule)";
        if (isUserClass(elem))
            return std::string(kPrefix) + "element class type `" +
                   typeDisplayName(elem) +
                   "` is a borrow (§30.14 value-type rule)";
        if (isUserRecord(elem)) {
            // Recurse one level into the element record for a deeper chain.
            std::string sub = recordFailurePath(elem, ctx, 1);
            return std::string(kPrefix) + "element record type `" +
                   typeDisplayName(elem) + "` is not sendable" +
                   (sub.empty() ? std::string() : std::string(": ") + sub);
        }
        return std::string(kPrefix) + "element type `" +
               typeDisplayName(elem) +
               "` is not sendable (§30.14 value-type rule)";
    }

    // Primitives: only `Object` fails among the primitives — flat reason.
    if (rt->kind == TypeRef::Kind::Primitive) {
        if (rt->primitive == PrimitiveType::Object)
            return std::string(kPrefix) +
                   "`Object` is not sendable (§30.14 value-type rule)";
        return {};  // other primitives are sendable — unexpected, bail.
    }

    if (rt->kind != TypeRef::Kind::Named) return {};

    // Builtin stdlib type decided by a stdlib §1 *Sendability statements*
    // override (Task<T>, Weak<T>, Channel/atomics, etc.) — the stdlib's own
    // statement, not a field, is the structural reason. The flat diagnostic
    // already names §30.14.
    if (isStdlibSendabilityOverride(rt)) return {};

    const TypeSymbol* decl = rt->declaration;
    if (!decl) return {};

    // Interface at root: flat reason ("interface types are never sendable"
    // per §30.14 rule 3's reasoning) — no component to walk.
    if (decl->kind == ast::TypeDeclKind::Interface) return {};

    // Enum at root: sendable by §30.14 — would not reach here.
    if (decl->kind == ast::TypeDeclKind::Enum) return {};

    // Choice: borrow-bearing / owning choices are non-sendable for a
    // category-level §35.4 / §35.12 reason (flat). Value-like choices with
    // a non-sendable payload field name that payload.
    if (decl->kind == ast::TypeDeclKind::Choice) {
        const std::string payload = choiceFailurePath(rt, ctx);
        return payload.empty() ? std::string() : std::string(kPrefix) + payload;
    }

    // Record: walk fields for the first non-sendable component per §9.7 /
    // §30.14 (borrow-bearing record).
    if (decl->kind == ast::TypeDeclKind::Record) {
        std::string inner = recordFailurePath(rt, ctx, 0);
        return inner.empty() ? std::string() : std::string(kPrefix) + inner;
    }

    // Class: §30.14 transfer-closed rules.
    if (decl->kind == ast::TypeDeclKind::Class) {
        // Rule 1: sealing. A class that is neither `sealed` nor `closed`
        // (v0.242, #3052 — rule 1's two arms) fails at the root for a
        // structural reason the field walk cannot pin — name the rule.
        bool isSealed = false;
        for (auto mod : decl->modifiers)
            if (mod == "sealed") { isSealed = true; break; }
        if (!isSealed && !typeIsClosed(decl))
            return std::string(kPrefix) +
                   "class is neither `sealed` nor `closed` (§30.14 rule 1)";
        // Sealed: walk fields per rule 2/3.
        std::string inner = sealedClassFailurePath(rt, ctx, 0);
        return inner.empty() ? std::string() : std::string(kPrefix) + inner;
    }

    return {};
}

// #5305 / §30.14 (v0.313) / §30.15 / #5305-ff2: the aggregate channel-element
// set — see the declaration in Sendability.hpp for why it lives here and why
// it is keyed on the SEMANTIC type rather than the lowered LLVM type.
//
// #5305-ff2 widened this from `Record || Choice`. The pre-#5305-ff2 members
// were correct for what they covered, but the SET was short of the sendable
// types that also have no ≤64-bit encoding, and the encoder and the three
// decode sites disagreed about the set (the encoder keyed on the lowered LLVM
// type, the decoders on this function), so an element outside the set took
// the encoder's scalar arm and the decoders' non-aggregate arm. Each member
// below is a §30.14-sendable type whose §2.8.3 lowering is an LLVM STRUCT or
// ARRAY — i.e. exactly the types that cannot ride the ptr-sized item word:
//
//   - record / choice — the two kinds §30.14's value-type bullet names (the
//     choice's own sendability rule is §35.12, v0.313);
//   - inline array `[N]T` (§15.1) — lowers to `[N x T]`. §30.14's value-type
//     bullet admits it ("an inline array iff its element type is sendable")
//     and sema admits it at the `Kind::InlineArray` arm above;
//   - `decimal` (§4.4) — a §30.14-sendable PRIMITIVE (every primitive but
//     `Object` is sendable) that lowers to the 16-byte `%bz.decimal` STRUCT,
//     not to a scalar. MEASURED on c32d8f08: with `decimal` outside this set
//     the `await ch.Receive()` result read the cell ADDRESS as the decimal's
//     bytes (a 16-byte `heap-buffer-overflow` under ASan) and the
//     `ReceiveAll()` drain printed the address as the value, while the
//     TryReceive site — the one place that still keyed on the lowered type —
//     happened to be right. Dropping `decimal` from the encoder along with
//     the LLVM-type gate would have turned a working `Channel<decimal>` into
//     an IR-verification abort, so the widening is load-bearing, not
//     cosmetic;
//   - a NULLABLE VALUE type of any element kind (`int?`, `Col?`, `()?`,
//     `P?`, `decimal?`) — §7.11 lowers it to the tagged
//     `{i8 hasValue; T}` struct (isNullableValueTy, LlvmBackend_impl.hpp), so
//     it has no ≤64-bit encoding either. §6.9 declares `TryReceive(out item:
//     T?)`, and `isSendableType` never tests `rt->nullable`, so sema ADMITS a
//     nullable element (`Channel<int?>` compiles). Excluding that shape here
//     would send it down the encoder's scalar arm —
//     `CreateBitCast({i8, i32} to i64)`, an IR-verification abort — turning a
//     (separately broken, see the handback) silent-garbage case into a
//     compile-time failure, so the nullable VALUE forms are members. The
//     nullable REFERENCE forms (`string?`, `Object?`, a nullable
//     class/interface) are not: §8.3 lowers those to a plain `ptr`.
//
//   - a record of the standard library that lowers to a struct (`Guid`,
//     `Range<T>`, …), and the nullable form of any of them.
//
// NOT members: `DateTime` and the other stdlib records that lower to an
// integer, which ride the item word themselves, and the span views, which are
// borrow-bearing and never an element. That is why this predicate keys on the
// SEMANTIC type and not on `lowerTypeRef(...)->isAggregateType()`.
bool isAggregateChannelElement(const TypeRef* rt) {
    if (!rt) return false;
    using K = TypeRef::Kind;
    using P = PrimitiveType;
    if (const StdlibValueType* row = stdlibValueType(rt))
        // `Ptr<T>?` stays one machine word: its null is the null address.
        return row->lowersToStruct || (rt->nullable && row->name != "Ptr");
    // A NULLABLE VALUE type (§7.11) is the tagged {i8 hasValue; T} struct —
    // an aggregate. The nullable REFERENCE forms (§8.3) are a plain `ptr`.
    if (rt->nullable) {
        if (rt->kind == K::Primitive)
            return rt->primitive != P::String && rt->primitive != P::Object;
        if (rt->kind == K::Named && rt->declaration) {
            const ast::TypeDeclKind nk = rt->declaration->kind;
            return nk != ast::TypeDeclKind::Class &&
                   nk != ast::TypeDeclKind::Interface;
        }
        // A nullable INLINE ARRAY would lower to the bare `[N x T]` (§15.1) —
        // `isNullableValueTy` does not list the InlineArray kind, so
        // nullability adds no tag to it — which is an aggregate either way.
        // MEASURED: sema does not admit the type at all today (`var o: [3]int?
        // := null;` is rejected with "the initializer for `o` is nullable but
        // the target type is non-nullable (§7)"), so this arm is unreachable
        // as of this revision and is a forward-compatibility guard only: if
        // the type is ever admitted it must be treated as an aggregate, or
        // the encoder would bitcast an `[N x T]` into the item word.
        if (rt->kind == K::InlineArray) return true;
        return false;
    }
    if (rt->kind == K::InlineArray) return true;      // §15.1 [N x T]
    // `decimal` (§4.4) is the one PRIMITIVE that lowers to a struct.
    if (rt->kind == K::Primitive) return rt->primitive == P::Decimal;
    if (rt->kind != K::Named || !rt->declaration) return false;
    const ast::TypeDeclKind k = rt->declaration->kind;
    return k == ast::TypeDeclKind::Record || k == ast::TypeDeclKind::Choice;
}

// fix #10137 (stdlib §6.8, spec §30.14, v0.361): is `rt` a BUILT-IN class
// (or interface) in the DECLARATION-LESS shape a builtin takes in a TYPE
// position — the shape `Domain.Spawn`'s plain-row check sees for an entry's
// declared parameter or result type?
//
// stdlib §6.8: "a plain `arg: A` row and a plain `R` result row admit no class
// type other than `string` and `Type`." A user class is read off its
// `TypeSymbol`; a builtin carries none in a type position (#1463), so the
// call-site check could not see `Mutex`, `Array<T>`, `Shared<T>`, ... as a
// class and let it cross the boundary as a borrow. This is exactly
// `isDeclarationlessBuiltinReferenceType`'s reading (#10040): `string` is a
// primitive, `Type` and the stdlib value records are exempt there.
bool isDeclarationlessBuiltinClassType(const TypeRef* rt) {
    return isDeclarationlessBuiltinReferenceType(rt);
}

bool crossesDomainAsClass(const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named || isStdlibValueType(rt))
        return false;
    return rt->declaration
               ? rt->declaration->kind == ast::TypeDeclKind::Class
               : isDeclarationlessBuiltinClassType(rt);
}

bool isStdlibValueType(const TypeRef* rt) {
    return stdlibValueType(rt) != nullptr;
}

// §9.7 / §27.1.1 (v0.376): the §9.7 borrow-bearing fact, as a question
// about a SLOT: a class or an interface (declared or built in) is a
// reference type, so a slot of that type lends what it holds. See the
// declaration in Sendability.hpp.
bool isLendingReferenceType(const TypeRef* rt) {
    return isBorrowedReferenceComponent(rt);
}

// §37.8's runtime-managed set in the shape a BUILT-IN takes in a TYPE
// position: `Type` — the interned, immutable type-identity token. (`string`
// is a primitive and a function value is a Function ref, so neither is a
// Named built-in and neither reaches here.)
//
// §30.14: "`string` and `Type` are sendable; each crosses as a shared
// reference, which is safe because both are immutable". §9.7 / §35.4: a
// field or a choice payload of that type carries no borrow and is
// classification-neutral — "runtime-managed values have unbounded lifetime
// by construction".
//
// The name is read the #10115 way — `headName()` — so the LOCAL spelling
// (a type position's AST node) and the IMPORTED one (an `importedName`,
// with no AST at all) are one type and cannot answer differently.
bool isRuntimeManagedBuiltinReference(const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named) return false;
    // A user-declared type carries its own `TypeDecl` — the caller reads it
    // (§2.2: a user declaration wins the bare name).
    if (rt->declaration) return false;
    // A type PARAMETER: its substitution decides (§3.6 rule 2) — and a
    // parameter NAMED `Type` is a parameter, not the token.
    if (rt->isResolvedTypeParam()) return false;
    return rt->headName() == "Type";
}

std::optional<StdlibValueHolds> stdlibValueHolds(const TypeRef* rt) {
    const StdlibValueType* row = stdlibValueType(rt);
    return row ? std::optional(row->holds) : std::nullopt;
}

}  // namespace bezel::sema
