#pragma once

// §14.1 "Generic declarations" / §12.9 "Variance" / §2.5 "Dependency
// resolution" (v0.254): a type's declared generic parameters — their NAMES, in
// declaration order, and their VARIANCE markers — read from whichever source
// carries them.
//
// WHY THIS IS NOT JUST `ts->decl->genericParams` (umbrella #3152, family #3143).
// `ModuleLoader` never assigns `sema::Symbol::decl` for an imported type: there
// is no `ast::TypeDecl` to assign, because the importing compilation has no AST
// for a dependency's types at all (`reconstructTypeSymbol`, ModuleLoader.cpp).
// So down-casting a TypeSymbol's `decl` to an `ast::TypeDecl` yields null for
// EVERY import. That is not a null-dereference risk — every site guards — but
// the guard's `false` branch was uniformly written as the substantive claim
// "this type has no generic parameters", which is wrong across a module
// boundary and silent.
// Measured on `main` @ a0b655e, on real two-module builds
// (`bezelc -c lib.bzl -o lib.o`, then `bezelc --import lib.o app.bzl`), against
// byte-identical single-module controls that all compile and run correctly:
//
//   * an imported `interface I<out T>`: `var x: I<Animal> := a;` where
//     `a: I<Dog>` — a §12.9 covariant assignment — is REJECTED with "the
//     initializer for `x` has a type that is not implicitly convertible to the
//     target type (§5.1)". Variance read off the absent AST is `""`, i.e.
//     invariant.
//   * an imported `record R<T>(rv: T, rtag: int)` named as a method PARAMETER
//     or RETURN type in the consumer: `Function return type does not match
//     operand type of return inst!` / `Call parameter type does not match
//     function signature!` — `%record.R = type { i32, i32 }`, the erased
//     placeholder layout, against the specialized `%record.R$spec0` value.
//   * an imported generic BASE with a `T`-typed constructor parameter
//     (`class Child : GBase<Cell>`): `Call parameter type does not match
//     function signature!` at `bz$GBase$ctor(ptr, i32)`.
//
// `TypeSymbol::genericParams` is populated on BOTH sides — `SymbolCollection`
// for a local declaration, `ModuleLoader::convertGenericParams` for an imported
// one, which sets `GenericParamSymbol::name` and `::variance` from the
// artifact's `MetaGenericParam` — so this family needs no new field and no
// metadata change. It needs one accessor that consults both sources.
//
// PRECEDENCE. The AST is read first when it exists, so a locally-declared type
// answers exactly as it did before this accessor existed (a strictly additive
// change: only imported symbols see new behaviour). The symbol side is the
// fallback, which is the same shape as the other model accessors in this tree —
// `sema::enumDeclaredValues` (EnumValues.hpp), `sema::builtinExceptionBaseOf`
// (SymbolCollection.cpp, #2950), `Emitter::recordIsPositional`
// (LlvmBackend_impl.hpp).
//
// ⚠ ONE accessor, not N agreeing copies. Six independent spellings of this walk
// existed before #3143 (`genericParamNamesOf`, `RecordSubstGuard`'s two
// branches, and one hand-rolled `td ? … : ts->genericParams` at each of
// LlvmBackend_Calls.cpp, LlvmBackend_Calls2.cpp ×2, LlvmBackend_Layout.cpp);
// the other sixteen sites read the AST only. Two copies of one predicate
// reading different sources is the shape that produced the `recordTypeOfRef`
// and §8.5-rendering divergences — add call sites here, not new walks.

#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

#include "ast/Node.hpp"
#include "common/BuiltinRegistry.hpp"
#include "sema/Symbol.hpp"

namespace bezel::sema {

// -- THE ONE SOURCE DECISION -----------------------------------------------
//
// Every accessor below routes through this and nothing else, so there is
// exactly one `dynamic_cast` in the family and the "which source" question is
// answered in one place. It returns the AST parameter list when the type has an
// `ast::TypeDecl` (a locally-declared type -- unchanged behaviour), and null
// otherwise, in which case each accessor reads `TypeSymbol::genericParams`.
namespace detail {
inline const std::vector<ast::GenericParam>* astGenericParams(
        const TypeSymbol* ts) {
    if (!ts) return nullptr;
    if (auto* td = dynamic_cast<const ast::TypeDecl*>(ts->decl))
        return &td->genericParams;
    return nullptr;
}
}  // namespace detail

// §14.1: how many generic parameters `ts` DECLARES -- 0 for a null or
// non-generic type. This is also the declared ARITY every caller compares
// against a `TypeRef::genericArgs` size, and it is the whole question at the
// predicate sites ("is the parent generic?"), so it allocates nothing.
inline std::size_t genericParamCount(const TypeSymbol* ts) {
    if (const auto* ast = detail::astGenericParams(ts)) return ast->size();
    return ts ? ts->genericParams.size() : 0;
}

// §14.1: the NAME of the i-th declared parameter -- the key codegen's
// `genericSubst_` / `genericSubstSemaTy_` maps are built on. Empty for an
// out-of-range index, so a caller never reads past the declared list.
//
// Indexing is POSITIONAL against the declared list on both sides, never
// compacted: the maps bind name[i] to `genericArgs[i]`, so a hypothetical null
// slot must leave the following parameters at their own positions rather than
// shifting them onto their neighbours' arguments. (Neither
// `SymbolCollection::collectGenericParams` nor
// `ModuleLoader::convertGenericParams` can produce a null, so this states which
// invariant is load-bearing, not a live case.)
inline std::string_view genericParamNameAt(const TypeSymbol* ts,
                                           std::size_t i) {
    if (const auto* ast = detail::astGenericParams(ts))
        return i < ast->size() ? (*ast)[i].name : std::string_view{};
    if (!ts || i >= ts->genericParams.size()) return {};
    const Symbol* gp = ts->genericParams[i];
    return gp ? gp->name : std::string_view{};
}

// §12.9: the variance marker of `ts`'s i-th declared parameter -- "in", "out",
// or "" for invariant, which is also the answer for an out-of-range index.
// Allocation-free: `variantGenericAssignable` calls this once per type
// ARGUMENT, so building a vector here would make an N-parameter type cost N
// walks and 2N allocations where the AST-only code it replaced did one index.
inline std::string_view genericParamVariance(const TypeSymbol* ts,
                                             std::size_t i) {
    if (const auto* ast = detail::astGenericParams(ts))
        return i < ast->size() ? (*ast)[i].variance : std::string_view{};
    if (!ts || i >= ts->genericParams.size()) return {};
    if (const auto* gps =
            dynamic_cast<const GenericParamSymbol*>(ts->genericParams[i]))
        return gps->variance;
    return {};
}

// §12.9: the marker of every parameter of a built-in generic interface that has
// no declaration. These are the ones declared with `out` (stdlib §4.1, §4.12,
// §6.5); none has `in`, and every other built-in type is invariant.
inline std::string_view builtinInterfaceParamVariance(std::string_view name) {
    if ((common::isIterableInterfaceHead(name) &&
         !common::isOwningIterableInterfaceHead(name)) ||
        name == "IReadOnlyCollection" || name == "IReadOnlyList" ||
        name == "IEvent" || name == "IAsyncEvent")
        return "out";
    return {};
}

// §12.9: does `ts` declare ANY variant (`in`/`out`) parameter? Short-circuits
// on the first one and allocates nothing.
inline bool hasVariantGenericParam(const TypeSymbol* ts) {
    const std::size_t n = genericParamCount(ts);
    for (std::size_t i = 0; i < n; ++i) {
        const std::string_view v = genericParamVariance(ts, i);
        if (v == "in" || v == "out") return true;
    }
    return false;
}

// §14.1: just the NAMES, in declaration order -- for the substitution-building
// sites, which need the whole list anyway because they walk it to fill a map.
// Call it only AFTER the cheap guards (`genericArgs.empty()`, the receiver-type
// checks) have decided a substitution is actually wanted: it is the one
// allocating accessor here.
inline std::vector<std::string_view> genericParamNames(const TypeSymbol* ts) {
    const std::size_t n = genericParamCount(ts);
    std::vector<std::string_view> names;
    names.reserve(n);
    for (std::size_t i = 0; i < n; ++i)
        names.push_back(genericParamNameAt(ts, i));
    return names;
}

// -- §14.2 "A type parameter as the type argument" ---------------------------
//
// fix #9585 (§14.2 *A type parameter as the type argument* case 1, v0.361):
// the answer to "does a type parameter `P`'s OWN declared constraint set
// GUARANTEE the constraint `kind` at every substitution `P` admits?" — ONE
// answer, read by BOTH sites that ask it, so the two cannot drift:
//
//   * the DECLARATION site — a field's type `C<W>` in `class Box<W>` —
//     #5998's `paramGuarantees`, in TypeResolution_Checks.cpp; and
//   * the CALL site — a type argument `T` in `G.Id<T>(x)` inside a generic
//     body — #9585, in ExprTypecheck_Calls.cpp.
//
// §14.2 case 1 (v0.361): "The argument is a type parameter `P` ... the
// constraint is decided at that site, by `P`'s own constraints. `P` satisfies
// the constraint exactly when its constraints guarantee it at every
// substitution they admit, as a matter of language rule — an ordinary
// interface's conforming set is open, so an interface bound excludes only
// what a language rule excludes. ... A derived-property constraint is
// guaranteed only by `P`'s carrying the same constraint, since nothing is
// inferred."
//
// THE DECLARED KINDS. A parameter's clauses live in two shapes in this tree:
// `ast::ConstraintItem` (the AST of a LOCAL declaration) and
// `GenericParamConstraint` (the sema symbol, filled for LOCAL and IMPORTED
// types alike, #3146). Both spell the same closed vocabulary — A.4's
// `Constraint` production admits exactly these — so both sites read the SAME
// set.
enum class TypeParamGuarantee { Yes, No, Undecided };

// The DECLARED constraint kinds ONE type parameter carries.
struct TypeParamConstraintKinds {
    enum Kind : unsigned char {
        kClass = 1u << 0,
        kValue = 1u << 1,
        kNotNull = 1u << 2,
        kNew = 1u << 3,
        kType = 1u << 4,
        kSendable = 1u << 5,
        kHashable = 1u << 6,
    };
    unsigned char mask = 0;

    // The A.4 spelling. An UNKNOWN spelling contributes NOTHING: it
    // guarantees nothing, and it is not a `type` bound.
    void add(std::string_view kind) {
        if (kind == "class") mask |= kClass;
        else if (kind == "value") mask |= kValue;
        else if (kind == "notnull") mask |= kNotNull;
        else if (kind == "new") mask |= kNew;
        else if (kind == "type") mask |= kType;
        else if (kind == "sendable") mask |= kSendable;
        else if (kind == "hashable") mask |= kHashable;
    }
    bool has(std::string_view kind) const {
        if (kind == "class") return (mask & kClass) != 0;
        if (kind == "value") return (mask & kValue) != 0;
        if (kind == "notnull") return (mask & kNotNull) != 0;
        if (kind == "new") return (mask & kNew) != 0;
        if (kind == "type") return (mask & kType) != 0;
        if (kind == "sendable") return (mask & kSendable) != 0;
        if (kind == "hashable") return (mask & kHashable) != 0;
        return false;
    }
    // A TYPE bound (`where T: IFoo`, `where T: C`) — §14.2 case 1 sends it to
    // the interface-conformance rule rather than deciding it here.
    bool hasType() const { return (mask & kType) != 0; }
    bool hasClass() const { return (mask & kClass) != 0; }
    bool hasValue() const { return (mask & kValue) != 0; }
    // A DERIVED-property constraint (`sendable` / `hashable`).
    bool hasDerived() const { return (mask & (kSendable | kHashable)) != 0; }
};

// THE GUARANTEE RULE (§14.2 case 1). `kind` is the constraint being checked;
// `kinds` is what the parameter declares.
//
//   * `type` is never decided here — §14.2 case 1 routes it to
//     *Interface conformance* rule 6.
//   * The SAME kind guarantees itself: a parameter declared `where P: value`
//     is a value type at every substitution, so it satisfies `where T: value`.
//   * `notnull` is guaranteed by `class`, `value` and a type bound (each
//     implies a non-null T) and by `notnull` itself.
//   * `class`, `value` and `new()` are guaranteed by NOTHING else: `class`
//     admits only reference types, `value` only value types, and `new()`
//     admits both, so no one of them entails another. A TYPE bound leaves
//     the question undecided — the `where T: U` chain may carry it.
//   * A derived-property constraint (`sendable` / `hashable`) is guaranteed
//     only by carrying the same one ("nothing is inferred").
inline TypeParamGuarantee typeParamGuarantees(TypeParamConstraintKinds kinds,
                                               std::string_view kind) {
    if (kind == "type") return TypeParamGuarantee::Undecided;
    if (kinds.has(kind)) return TypeParamGuarantee::Yes;
    if (kind == "notnull") {
        if (kinds.hasClass() || kinds.hasValue() || kinds.hasType())
            return TypeParamGuarantee::Yes;
        return kinds.hasDerived() ? TypeParamGuarantee::Undecided
                                   : TypeParamGuarantee::No;
    }
    if (kind == "class" || kind == "value" || kind == "new")
        return kinds.hasType() ? TypeParamGuarantee::Undecided
                               : TypeParamGuarantee::No;
    return TypeParamGuarantee::No;
}

// -- §7.10 "Generics and nullability": a bare-`T` storage slot -------------
//
// fix #10182 (§7.10, §7.9, §14.2, §17.11, v0.361): is a FIELD of bare type
// `name` — a type parameter the enclosing declaration `owner` declares — one
// §7.9's must-initialize rule reaches? §7.10: "A field or local of bare type
// `T` under an unconstrained parameter — or of any type the constraints in
// scope do not establish defaultable (§17.11 ...) — follows §7.9's
// non-nullable-reference rules (must-initialize, no vacuous `null` default)".
// §14.2 names the only constraint set that establishes defaultable: "`where
// T: value, new()`, the constraints that together establish defaultable
// (§17.11)". Neither half alone does: `value` admits a choice (§17.11: no
// choice is defaultable) and `new()` admits a class. So the slot is strict
// unless the parameter carries BOTH.
//
// Returns nullopt when `name` is not one of `owner`'s own parameters (an
// enclosing declaration's parameter seen from a nested type), whose clauses
// are not in `owner`'s AST — the caller keeps its previous answer there.
inline std::optional<bool> bareTypeParamFieldIsSevenNineStrict(
        const ast::TypeDecl& owner, std::string_view name) {
    bool declared = false;
    for (const ast::GenericParam& gp : owner.genericParams)
        if (gp.name == name) { declared = true; break; }
    if (!declared) return std::nullopt;
    TypeParamConstraintKinds kinds;
    for (const ast::GenericConstraint& gc : owner.genericConstraints) {
        if (gc.typeParam != name) continue;
        if (!gc.modifierConstraint.empty()) continue;
        for (const ast::ConstraintItem& item : gc.items)
            if (!item.kind.empty()) kinds.add(item.kind);
    }
    return !(kinds.hasValue() && kinds.has("new"));
}

// fix #10231 (§7.10, §7.9, §17.11, v0.361): the INLINE-ARRAY sibling of the
// rule above. §7.10 names "an inline array `[3]T`" among the types "the
// constraints in scope do not establish defaultable", so it too follows §7.9's
// non-nullable-reference rules. The array's ELEMENTS are the storage: an
// element of bare type `T` is a non-nullable reference with no default value,
// so the constructor must initialize the field.
//
// Returns nullopt when the slot is not an inline array of the owner's own
// bare type parameter — a `[3]T?` element array (nullable elements), a
// `[3]SomeClass` element array (the R-2 deferred row, not this fix's scope),
// or an enclosing declaration's parameter seen from a nested type (whose
// clauses are not in `owner`'s AST) — and the caller keeps its previous
// answer there.
inline std::optional<bool> bareTypeParamInlineArrayIsSevenNineStrict(
        const ast::TypeDecl& owner, const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::InlineArray) return std::nullopt;
    const TypeRef* elem = rt->arrayElement;
    if (!elem || elem->nullable) return std::nullopt;
    if (elem->declaration || !elem->isResolvedTypeParam()) return std::nullopt;
    return bareTypeParamFieldIsSevenNineStrict(owner, elem->headName());
}

}  // namespace bezel::sema
