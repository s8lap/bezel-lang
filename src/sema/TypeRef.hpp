#pragma once

// Resolved-type representation. Distinct from ast::Type, which carries the
// syntactic form. A TypeRef ties a Type AST node to its resolved meaning:
// a primitive type, a TypeSymbol* (with resolved generic args), an inline
// array, a function type, the unit type, or an Error sentinel when the
// reference doesn't resolve.
//
// TypeRefs are produced by the Type Resolution pass (sema slice 2) and
// owned by SemaContext. The resolution itself is queried via
// `SemaContext::resolvedType(const ast::Type&)`.

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "ast/Node.hpp"
#include "common/BuiltinRegistry.hpp"  // isBuiltinDisposalFamilyHead — fix #7457

namespace bezel::sema {

struct TypeSymbol;

// §3 builtin types. Lazily mapped from the primitive-type keyword tokens
// that may appear as a NamedType QualifiedName's first part. The `None`
// value signals "not a primitive" — used in transit, not stored.
enum class PrimitiveType {
    None,
    Bool, Char, String,
    Byte, SByte, Short, UShort, Int, UInt, Long, ULong,
    Float, Double, Decimal,
    Object,  // §4 Object class — treated as a primitive lookup key
};

struct TypeRef {
    enum class Kind {
        Error,          // resolution failed; suppress cascade diagnostics
        Primitive,      // PrimitiveType + nullable
        Named,          // user-declared class/interface/record/enum
        Unit,           // ()
        InlineArray,    // [N]T or [N owned]T
        Function,       // (T1, T2) -> T (or owned T)
    };
    Kind kind = Kind::Error;
    bool nullable = false;
    const ast::Type* astNode = nullptr; // back-pointer for diagnostics

    // Primitive:
    PrimitiveType primitive = PrimitiveType::None;

    // Named:
    TypeSymbol* declaration = nullptr;
    std::vector<TypeRef*> genericArgs;
    // §2.5 / §29.3 (issue #495): for a Named TypeRef reconstructed from module
    // metadata, astNode is null (no AST exists) and declaration may be null when
    // the type is a builtin not exported by the dependency (IEnumerable<T>,
    // Array<T>, Task, etc.).  importedName carries the raw type name in that case
    // so codegen (lowerTypeRef) can recognise it and return the correct LLVM type
    // (ptrTy() for heap-allocated builtins) rather than falling through to i32.
    // Always empty for locally-resolved TypeRefs (astNode / declaration carry the
    // name information there).
    std::string_view importedName;

    // #1462 / §27.8 / #578: a type alias (`type OA := OwningArray<R>`) resolves
    // transparently by copying the underlying TypeRef into this one, then
    // RESTORING astNode to the use-site node (the alias name `OA`) so
    // diagnostics point to the use site. That restore hides the underlying
    // type's syntactic name-head from every check that identifies a builtin
    // collection/wrapper by head (they read `astNode->name->parts[0]`, which for
    // an alias says `OA`). aliasResolvedHead carries the underlying builtin head
    // (`OwningArray`) so those checks — in sema, ownership, AND codegen, static
    // or not — see through the alias with no context threading. Empty for a
    // non-alias TypeRef (readers then fall back to astNode/importedName).
    std::string_view aliasResolvedHead;

    // stdlib §4.20 (#8472): `Counter<K>` is a VIEW of the `Dictionary<K, int>`
    // machinery. The resolver builds the ref exactly as it builds
    // `Dictionary<K, int>` — `genericArgs` is `[K, int]` and
    // `aliasResolvedHead` is "Dictionary", so every dictionary path (layout,
    // iteration, the §5 operators, the store rule, disposal) sees the same
    // `bz_dict_t*` with `int` counts — and sets this bit. The bit is what
    // keeps the two TYPES apart: `typeRefEqual` compares it, the member
    // surface (stdlib §4.20's declaration, not §4.8's) reads it, and so do
    // sendability and the `Counter<K>` spelling of the type. A copy of the
    // ref (SubstArgs, an alias arm) carries it, like `aliasResolvedHead`.
    bool counterView = false;

    // stdlib §5 (#9564): the LAZY sentinel minted for the result of
    // `OrderBy` / `OrderByDescending` / `ThenBy` / `ThenByDescending` is
    // stdlib §5's `IOrderedEnumerable<T>`; every other lazy operator mints a
    // plain `IEnumerable<T>`. The bit is what keeps the two apart, so that
    // `ThenBy` (declared only on `IOrderedEnumerable<T>`) is refused on a
    // plain lazy receiver. Read by the `ThenBy` admission gate only.
    bool orderedLazy = false;

    // #1462: the alias-transparent syntactic name-head of a Named TypeRef — the
    // ONE read every builtin-collection/wrapper identity check should use
    // instead of `astNode->name->parts[0]`, so a type alias resolves correctly.
    // Returns aliasResolvedHead (the underlying head, set at alias resolution)
    // when present; otherwise the use-site syntactic head; otherwise the
    // metadata importedName. Empty for a non-Named / headless TypeRef.
    std::string_view headName() const {
        if (!aliasResolvedHead.empty()) return aliasResolvedHead;
        if (astNode && astNode->name && !astNode->name->parts.empty())
            return astNode->name->parts[0];
        return importedName;
    }

    // fix #5241 (§2.2, v0.313): true when this TypeRef names a compiler-built-in
    // that was spelled with an import alias as an extra QUALIFIER
    // (`D.Stopwatch` under `import System.Diagnostics as D;`). §2.2: "The alias
    // is an additional *qualifier*, not a rename", so such a type keeps naming
    // the BUILT-IN and no same-named TYPE PARAMETER may capture it.
    //
    // This is the ONE reader of `astNode->aliasQualifiedBuiltin` for the
    // "is this TypeRef possibly a type parameter?" question, and it reads the
    // SAME field #4698 stamped and #5241's predecessor commit read inline at
    // ten call sites (ExprTypecheck_Exprs.cpp:1804, ExprTypecheck_Calls.cpp:
    // 6755/20009/20176/20312/23105, LlvmBackend_Layout.cpp:1032/2699,
    // ModuleMetadataBuilder.cpp:189). A built-in reaches a type-parameter
    // recognizer with the SAME shape a parameter does — `Kind::Named`, null
    // `declaration`, no generic args (Slice S24 resolves the always-available
    // builtins to exactly that shape) — so the head NAME is the only thing
    // separating them, and `class Box<Stopwatch>` makes the names equal.
    // Spelling the flag read in one place keeps a name-keyed recognizer from
    // silently capturing the built-in a second time.
    bool isAliasQualifiedBuiltin() const {
        return astNode && astNode->aliasQualifiedBuiltin;
    }

    // fix #6530 (§14.1, v0.355): set by `Resolver::resolveNamed` when the
    // spelling THIS TypeRef was resolved from bound to a TYPE-PARAMETER
    // marker of the scope it was resolved IN. A declaration-less single-part
    // Named TypeRef has the same shape for a built-in and for a type
    // parameter (see `isAliasQualifiedBuiltin` above), and the NAME cannot
    // tell them apart (`class Box<Guid>` makes the names equal), so this
    // records which one the resolver chose.
    //
    // The record lives on the TypeRef, i.e. on the (spelling, scope) PAIR,
    // never on the shared `ast::Type` node: `resolveType` makes a fresh
    // TypeRef per resolution, while one AST node can be resolved in several
    // scopes — a non-generic alias body (`type GMap := Dictionary<Guid,
    // int>`) is re-resolved at every use site in THAT site's scope, so a
    // stamp on the node written by `F<Guid>(d: GMap)` would leak into
    // `Holder.D: GMap`, whose key is the built-in (review r39-rev-6530b,
    // probe r8). A copy of a TypeRef (`SubstArgs`, the alias arm's copy of
    // the underlying type) carries the record with it, which is right: the
    // copy stands for the same resolution.
    //
    // Readers: `ExprTC::isInScopeTypeParamRef`. A TypeRef built without the
    // resolver (module metadata, sema-synthesised refs) stays false, and the
    // reader falls back to the name test, so such a ref is never read as a
    // type parameter it is not — the fail-closed direction.
    //
    // fix #8213 (§27.8, v0.355): the record is TRI-STATE — the resolver's
    // answer to "does this spelling name a TYPE PARAMETER?" has three
    // answers, and the two the old single bool conflated are exactly the two
    // a substitution has to tell apart:
    //
    //   * `Param`    — the spelling bound to a type-parameter marker of the
    //                   scope it was resolved in.
    //   * `NotParam` — the resolver resolved the spelling to something else
    //                   (a built-in, a module type, an imported type): the
    //                   spelling names a CONCRETE type.
    //   * `Unknown`  — the resolver did not resolve this spelling at all (a
    //                   TypeRef the module loader built, or one a later pass
    //                   synthesised): there is NO record, so a reader falls
    //                   back to the name test.
    //
    // `NotParam` is what lets the substitution walker (§14.1) tell a
    // built-in from a type parameter by ORIGIN instead of by NAME. §27.8: "A
    // type alias is a pure synonym — it does not create a new type": an
    // alias's body is resolved in its DECLARATION scope, so
    // `type GMap := Dictionary<Guid, int>` names the built-in `Guid` at its
    // declaration and keeps naming it at EVERY reference site — an enclosing
    // generic's parameter spelled `Guid` does not capture it (issue #8213).
    enum class TypeParamBinding : unsigned char {
        Unknown = 0,
        Param,
        NotParam,
    };
    TypeParamBinding typeParam = TypeParamBinding::Unknown;
    bool isResolvedTypeParam() const {
        return typeParam == TypeParamBinding::Param;
    }
    // fix #8213: the resolver resolved this spelling and it did NOT name a
    // type parameter — the spelling denotes a concrete type, whatever its
    // NAME says.
    bool isResolvedNonTypeParam() const {
        return typeParam == TypeParamBinding::NotParam;
    }

    // InlineArray:
    const ast::Expr* arraySize = nullptr;   // ConstIntExpr; sema later evaluates
    // #734: the folded compile-time size (>= 0) when arraySize is a literal or a
    // member-level `const` whose initializer is an int literal. -1 = not folded
    // (codegen falls back to the IntLiteralExpr text, or to a scalar default).
    long long arraySizeValue = -1;
    // fix #11461 (§6.1 / §17.14, v0.377): the size expression's evaluation
    // FAULT was already reported (the one integer division whose quotient is
    // not representable). The size is folded in TWO places — at type
    // resolution (a member/module const's size) and in ExprTC (a local
    // const's size, which the resolver could not fold because the local was
    // not bound yet) — and the second fold would report the same fault a
    // second time. The flag is the ONE record that the fault was reported.
    bool arraySizeFaultReported = false;
    bool arrayOwned = false;
    TypeRef* arrayElement = nullptr;

    // Function:
    struct FuncParam {
        std::string_view modifier;          // "", "ref", "out", "out owned", "owned"
        std::string_view name;              // optional
        TypeRef* type = nullptr;
    };
    std::vector<FuncParam> funcParams;
    bool funcReturnOwned = false;
    // #11323 (§27.3, §36.5 rows 1 and 4): ONE cell for all function types whose
    // return slot ExprTC infers in one member body (its LambdaExpr arm sets
    // it; copies and `ExprTC::joinedFunctionType` carry it); it is true when
    // some lambda of that member returns a value that is neither a known
    // producer nor a known lend, and then
    // `common::sourceExprProducesItsObject`, its only reader, keeps for a call
    // through any of these types the answer it had before slots were inferred
    // (the `for` disposes its source). It is shared, and must not become a
    // bool of the one type, because the function values of one member reach
    // each other's types (a reassignment, a `??`, a local of another lambda),
    // and a mark that sits on the wrong type reads as "lends" and leaks
    // (measured: 5 of 15 paths). It is no part of the type (no comparison,
    // conversion, overload, instantiation, spelling, mangled name or metadata
    // record reads it, and a written function type never has it), and it goes
    // when sema's record of what a local holds knows every form that the
    // ownership pass knows (#11323, #9228).
    std::shared_ptr<bool> inferredReturnNotDecided;
    bool returnSlotNotDecided() const {
        return inferredReturnNotDecided && *inferredReturnNotDecided;
    }
    TypeRef* funcReturn = nullptr;
};

// Convert a primitive-type keyword's spelling to the PrimitiveType enum.
// Returns PrimitiveType::None for unknown lexemes.
PrimitiveType primitiveFromName(std::string_view name);

// §7.9 / §22.4 (v0.181): true when `t` is a non-nullable reference type — a
// type with *no* default value, for which a read before assignment is a
// definite-assignment error. These are class/interface types (including the
// builtin collection wrappers `Array<T>` / `OwningArray<T>` and other imported
// builtins), `string`, `Object`, and function types. Value types (primitives
// other than string/Object, records, enums, inline arrays, the unit type) and
// every nullable type carry a default (`0`/`false`/all-default/`null`) and are
// *not* reported. An unclassifiable / error TypeRef returns false (lenient — the
// analysis never invents a false positive). Defined in TypeResolution.cpp
// (needs the complete TypeSymbol to read a Named type's declaration kind).
bool isNonNullableReferenceType(const TypeRef* t);

// stdlib §2.19 (v0.176, #807): the compiler-provided primitive conformance
// table for the static-abstraction interfaces. The numeric tower (byte…ulong,
// float, double, decimal) conforms to INumber<T>/ISteppable<T>/IParsable<T>;
// `char` conforms to ISteppable<char> and IParsable<char> only. `string`
// (and every other primitive) conforms to none.
inline bool primitiveConformsToStaticIface(PrimitiveType p,
                                           std::string_view ifaceName) {
    if (ifaceName != "INumber" && ifaceName != "ISteppable" &&
        ifaceName != "IParsable")
        return false;
    switch (p) {
        case PrimitiveType::Byte:  case PrimitiveType::SByte:
        case PrimitiveType::Short: case PrimitiveType::UShort:
        case PrimitiveType::Int:   case PrimitiveType::UInt:
        case PrimitiveType::Long:  case PrimitiveType::ULong:
        case PrimitiveType::Float: case PrimitiveType::Double:
        case PrimitiveType::Decimal:
            return true;  // the numeric tower conforms to all three
        case PrimitiveType::Char:
            return ifaceName != "INumber";  // ISteppable + IParsable only
        default:
            return false;
    }
}

// spec §14.2 clause 5 (v0.196) + stdlib §9: the verdict of testing a PRIMITIVE
// against one of the four synthesized-declaration *instance* builtin interfaces
// (IComparable<T> / IEquatable<T> / IEqualityComparer<T> / IReadOnlySpan<T>).
// A primitive conforms to these ONLY as its stdlib record declaration lists
// them, and with the generic argument being the primitive itself:
//   • IComparable<P> — every primitive EXCEPT `bool` (stdlib §9.4 `Boolean`
//     lists `IEquatable<bool>` only, no `IComparable`).
//   • IEquatable<P>  — every primitive (stdlib §9.1–§9.6).
//   • IEqualityComparer<…> / IReadOnlySpan<…> — NO primitive conforms: these are
//     an equality-comparer *agent* (stdlib §2.18) and a span view (stdlib §4.16),
//     which no primitive's declaration lists.
// The result is three-valued so the constraint checker never invents a false
// positive: Rejects only when the primitive PROVABLY does not conform (a
// non-conforming interface head, or a decided-concrete WRONG generic argument);
// Defer when the generic argument is not a decided concrete primitive (a type
// parameter, a user/builtin Named type such as the PascalCase `Int32`, a
// nullable or missing argument) so an outer substitution or the recheck pass
// can still decide it. Callers pass the head name (the interface's declared
// name) and the resolved bound's generic arguments.
enum class PrimBuiltinIfaceConformance { Conforms, Rejects, Defer };

inline PrimBuiltinIfaceConformance primitiveConformsToBuiltinInstanceIface(
    PrimitiveType p, std::string_view ifaceHead,
    const std::vector<TypeRef*>& boundArgs) {
    // IEqualityComparer / IReadOnlySpan: no primitive conforms, any argument.
    if (ifaceHead == "IEqualityComparer" || ifaceHead == "IReadOnlySpan")
        return PrimBuiltinIfaceConformance::Rejects;
    if (ifaceHead != "IComparable" && ifaceHead != "IEquatable")
        return PrimBuiltinIfaceConformance::Defer;  // not a decided head
    // IComparable: `bool` declares no `IComparable` conformance (stdlib §9.4).
    if (ifaceHead == "IComparable" && p == PrimitiveType::Bool)
        return PrimBuiltinIfaceConformance::Rejects;
    // The single generic argument must be exactly the primitive itself.
    if (boundArgs.size() != 1 || !boundArgs[0])
        return PrimBuiltinIfaceConformance::Defer;
    const TypeRef* a = boundArgs[0];
    if (a->kind != TypeRef::Kind::Primitive || a->nullable)
        return PrimBuiltinIfaceConformance::Defer;  // type-param / Named / nullable
    return a->primitive == p ? PrimBuiltinIfaceConformance::Conforms
                             : PrimBuiltinIfaceConformance::Rejects;
}

// spec §14.2 clause 5 + §28.2/§9.7: `IDisposable`/`IAsyncDisposable` are
// implemented only by classes (implicitly, §28.2); records, enums, and
// primitives can NEVER implement them (§9.7). These auto-imported builtin
// interfaces resolve to a Named TypeRef WITHOUT a synthesized declaration, so a
// primitive tested against such a bound would otherwise fall through to a silent
// defer. True when a primitive against `head` provably cannot conform.
//
// fix #7457 (§9.7 / §14.2 / §28.12; stdlib §2.10 / §4.2 / §4.12 / §4.13,
// v0.345): the question is asked of the WHOLE built-in DISPOSAL FAMILY, not
// of two names.
//
// §9.7: "Records cannot have destructors, `owned` fields, or implement
// `IDisposable` — directly or through an interface extending it,
// `IAsyncDisposable` among them." §14.2's worked example names the closure
// the rule 3 conformance rule reads: "an interface conforms exactly when it
// extends `IDisposable` (rule 3): `IAsyncDisposable`, `IEnumerator<T>`,
// `IAsyncEnumerator<T>`, and any user-defined interface that lists
// `IDisposable` in its extension clause"; stdlib §2.10 states it for the
// bound: "the interfaces that extend `IDisposable` directly or transitively".
//
// So a RECORD (and an enum, and a primitive) can never satisfy a bound
// naming ANY of the family's heads — `IDisposable`, `IAsyncDisposable`,
// `IEnumerator<T>`, `IAsyncEnumerator<T>`, `IOwningCollection<T>`,
// `IOwningList<T>`, and the four `IOwning*` iteration interfaces. The
// two-name answer admitted `where T: IEnumerator<R>` and
// `where T: IAsyncEnumerator<R>` with a RECORD type argument (#7457).
//
// The family is ONE table — `common::isBuiltinDisposalFamilyHead`
// (src/common/BuiltinRegistry.cpp) — read here and by the §28.10 vacuity
// lint (`MethodOwnership::rhsIsDisposableClassType`,
// src/ownership/Ownership.cpp) and by the declaration-site chain table
// (`src/sema/TypeResolution_Checks.cpp`), so the three views cannot
// disagree again.
// per §14.2 clause 5 / §9.7 / §28.2 / §28.12, fix #1867, fix #7457
inline bool primitiveNeverConformsToBuiltinIface(std::string_view head) {
    return common::isBuiltinDisposalFamilyHead(head);
}

// fix #8796 (§14.2 *Type-parameter bounds* / *Interface conformance*, stdlib
// §9.6 `String`, v0.359): a PRIMITIVE against a DECLARATION-LESS built-in
// iteration/collection interface (`IEnumerable<int>`, `IList<char>`...).
//
// §14.2: "a type satisfies an interface bound only by conforming to that
// interface at that instantiation". These interfaces carry no synthesized
// declaration, so the conformance walk has nothing to read and the check
// DEFERRED — which admitted `string` against `IEnumerable<int>` (a string is a
// sequence of `char`) and `int` against `IEnumerable<int>`.
//
// A primitive implements NONE of them, bar `string`, whose stdlib declaration
// (`public class String: IEnumerable<char>, IComparable<string>,
// IEquatable<string>`, stdlib §9.6) lists `IEnumerable<char>` and no other.
// True only when the primitive PROVABLY does not conform; an undecided shape
// stays deferred: `Object` (as #8777 — and, since #10595, the SHARED
// predicate `candidateConformsToDeclLessBuiltinIface` decides it: `Object`
// conforms to nothing, so it is refused there), a bound argument that is a
// built-in name or a type parameter (no declaration to decide it by), a
// nullable or missing argument.
//
// The ONE predicate both §14.2 sites read: the type-instantiation site
// (`Resolver::checkOneConstraint`) and the call site (`typeCall`'s bound
// arms), so the two cannot disagree.
inline bool primitiveRejectedByDeclLessIterationIface(const TypeRef* arg,
                                                      const TypeRef* bound) {
    if (!arg || !bound || arg->kind != TypeRef::Kind::Primitive ||
        arg->nullable)
        return false;
    if (arg->primitive == PrimitiveType::None ||
        arg->primitive == PrimitiveType::Object)
        return false;
    if (bound->kind != TypeRef::Kind::Named || bound->declaration ||
        bound->nullable || bound->isResolvedTypeParam())
        return false;
    const std::string_view head = bound->headName();
    const bool iterationFamily =
        common::isIterableInterfaceHead(head) || head == "IReadOnlyCollection" ||
        head == "IReadOnlyList" || head == "ICollection" || head == "IList" ||
        head == "IOwningCollection" || head == "IOwningList";
    if (!iterationFamily) return false;
    if (arg->primitive != PrimitiveType::String) return true;
    // `string` conforms to `IEnumerable<char>` and to nothing else here.
    if (head != "IEnumerable") return true;
    if (bound->genericArgs.size() != 1 || !bound->genericArgs[0]) return false;
    const TypeRef* e = bound->genericArgs[0];
    if (e->kind == TypeRef::Kind::Primitive &&
        e->primitive != PrimitiveType::None &&
        e->primitive != PrimitiveType::Object)
        return e->nullable || e->primitive != PrimitiveType::Char;
    return false;  // a built-in name / type parameter / user type: defer
}

// fix #3434 (spec §4.7 *The unit type* / §21.7 *The `return` statement*,
// v0.283): does a callable whose return-type ascription RESOLVES to `r`
// produce a value?
//
// §4.7 makes `()` "the type with exactly one value" and "the return type of
// methods declared without an explicit return type", so a written `: ()` and a
// missing ascription name ONE type and one contract — a callable that yields
// nothing. `()?` is a different type ("an optional with two values, `null` and
// `()`"), so a callable ascribed `()?` DOES return a value; that `!nullable`
// conjunct is load-bearing and is #3095's.
//
// The caller supplies the resolved TypeRef for an ascription that EXISTS. A
// missing ascription is the caller's own "no value" case (there is no TypeRef
// to pass), and a null `r` here means an ascription that failed to resolve —
// which must NOT be read as unit, because that would suppress a real diagnostic
// on a broken program.
//
// This exists because the decision had been made TWICE and the two answers had
// drifted: sema's `ExprTC::returnsValue` (which drives §21.7's ReturnCtx, so
// `method Give(): () return C.Nothing(); end Give;` is rejected with "this
// callable has no return type") said yes to the equivalence, while codegen's
// `Emitter::arrowBodyLoweredAsUnit` tested the SPELLING — `!declRet`, whether a
// return type was WRITTEN — and so drew a spurious `#2491` internal-degrade
// note on `method M(): () => UnitCall();`. Both now ask here.
inline bool ascribedReturnTypeProducesValue(const TypeRef* r) {
    return !(r && r->kind == TypeRef::Kind::Unit && !r->nullable);
}

// fix #6966 (§26.4 / §2.8.2, v0.343): does this type reference bind a FREE
// type variable — the shape §26.4 gives an extension head's argument
// positions ("each bare single-segment non-nullable identifier introduces a
// block-level type parameter"), and the shape an extension head has when it
// names no resolvable type at all?
//
// WHY THIS PREDICATE IS SHARED. Two sides must agree on it EXACTLY:
//
//   * the EXPORTER (module/ModuleMetadataBuilder.cpp) uses it to decide that
//     an extension block's cross-module dispatch is not the exported
//     `bz$ext$<T>$<M>` symbol, so the block is carried as a RESOLUTION-ONLY
//     shape (its head, its `where` clause and its member names) rather than
//     dropped; and
//   * the IMPORTER (sema/ExprTypecheck.cpp) uses it to recognise such a
//     carried block and REFUSE to dispatch it, naming the shape in the
//     diagnostic §2.8.2 requires.
//
// If the two sides disagreed, the importer would either dispatch a block whose
// exported symbol was compiled against the exporter's placeholder layout (a
// silent wrong answer — the very defect #6966 is) or refuse a block that IS
// dispatchable (a false rejection, §2.8.2's "No restrictions beyond
// visibility"). One predicate, two call sites, no drift.
//
// The shape recognised here is a NAMED type reference with no resolved
// declaration (`declaration == nullptr`):
//
//   * with NO type arguments — a bare identifier in an argument position
//     (`extension Box<T>`) or a head that names no resolvable type
//     (`extension Task`, a compiler built-in the artifact interface cannot
//     identify); or
//   * WITH type arguments — a bare built-in head (`extension Array<int>`)
//     whose ARGUMENTS are then walked, so `extension Array<T>` and
//     `extension Box<List<T>>` are recognised through their arguments.
//
// A type reference with a resolved declaration is a real, program-wide
// identified type (§2.8.3 rule 3), so it never binds a free variable; only
// its type arguments can.
inline bool typeRefBindsFreeTypeVariable(const TypeRef* t) {
    if (!t || t->kind != TypeRef::Kind::Named) return false;
    if (t->declaration == nullptr && t->genericArgs.empty()) return true;
    for (const TypeRef* ga : t->genericArgs)
        if (typeRefBindsFreeTypeVariable(ga)) return true;
    return false;
}

// fix #9247 (§26.4 / §26.5 rule 2, v0.359): does this extension HEAD bind a
// free type variable?
//
// §26.4 (v0.359) says where a free type variable comes from, and it says it
// precisely: "In the extended type's ARGUMENT positions, each bare
// single-segment non-nullable identifier introduces a fresh block-level type
// parameter — always". So a free type variable lives in an ARGUMENT position,
// NEVER in the head's own name: the head names the extended TYPE, and §26.2
// rejects a head that is a type parameter outright ("Type parameters
// (`extension T` is meaningless)").
//
// `typeRefBindsFreeTypeVariable` above answers the question for a type
// reference that sits in an ARGUMENT position. This one answers it for the
// HEAD, and the difference is the whole of #9247:
//
//   * the head's OWN declaration-less name is a COMPILER BUILT-IN — a built-in
//     has no `ast::TypeDecl`, so its TypeRef carries `declaration == nullptr`
//     exactly like a free type variable's does — NOT a free type variable;
//   * a head that names NO resolvable type at all is not this case either: the
//     resolver reports "unresolved type name" and the declaration is refused
//     (MEASURED: `extension Box` over an unknown `Box` is rejected at the
//     declaration), so such a head never reaches the artifact interface.
//
// MEASURED (issue #9247, on r30-c1 @ 009b0c5de): a library module's
// `public extension TextReader` was classified by the head predicate as a
// RESOLUTION-ONLY block, so the importer REFUSED the call with §2.8.2's "the
// artifact interface cannot carry that block's shape: its head binds a free
// type variable" — although the head names a concrete built-in class and the
// exporter DID emit the block's `bz$ext$<module>.TextReader$<M>` symbol.
// §26.5 rule 2 (v0.359) searches "the current module and all imported
// modules" for extension blocks on the receiver's type, so an imported block
// over a built-in head must be APPLIED.
//
// The predicate is shared with `typeRefBindsFreeTypeVariable` above for the
// same reason that one is: the EXPORTER and the IMPORTER must classify a
// carried block identically, or the importer would dispatch a non-dispatchable
// block (a silent wrong answer) or refuse a dispatchable one (a false
// rejection, §2.8.2's "No restrictions beyond visibility").
inline bool extensionHeadBindsFreeTypeVariable(const TypeRef* t) {
    if (!t || t->kind != TypeRef::Kind::Named) return false;
    for (const TypeRef* ga : t->genericArgs)
        if (typeRefBindsFreeTypeVariable(ga)) return true;
    return false;
}

} // namespace bezel::sema
