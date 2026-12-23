#pragma once

// The BUILT-IN stdlib VALUE-RECORD type predicates — the ones sema and
// codegen must AGREE on, because one of them ADMITS a program and the other
// LOWERS it.
//
// WHY THIS HEADER EXISTS. stdlib §2.6 (v0.355) declares
//
//     public record Guid: IComparable<Guid>, IEquatable<Guid>
//
// with "CompareTo = lexicographic over the 16 canonical big-endian bytes".
// So `Guid` satisfies the `where T: IComparable<T>` constraint that stdlib
// §4.4 puts on `Array<T>.Sort()` / `Sorted()` and that spec §14.2 admits
// ("records ... implementing it").
//
// A BUILT-IN value record carries no user `TypeDecl`, so the class/interface
// arms of sema's constraint gate — which read `baseTypeRefs` — never see the
// conformance, and the gate REFUSED `Array<Guid>.Sort()` with "Guid does not
// implement IComparable<Guid>" (issue #8237). The same shape was fixed for
// stdlib §2.5's temporal records by #7766.
//
// THE TWO SIDES MUST AGREE, or the fix buys a WORSE defect than the refusal
// it removes. Sema's gate ADMITS the element; codegen then has to ORDER it
// by §2.6's rule. A codegen that failed to recognise an admitted `Guid`
// would fall through to the `bz$intcmp` fallback — an i32 LOAD out of a
// 16-byte value — and sort the array by the low half of the Guid's first
// word. A silent WRONG ORDER is worse than a refusal: the program compiles,
// runs, and answers something false.
//
// ⇒ The predicate below is THE ONE definition, consulted by BOTH sides.
//
// A USER type named `Guid` — locally declared, or imported from another
// module — is NOT the built-in: `isUserDeclaredTypeSym` (sema/Symbol.hpp) is
// the house discriminator for that (#5272's rule: a real `ast::TypeDecl`, or
// a populated `moduleName`).
//
// A NULLABLE element never satisfies a type bound: §14.2 — "a type-bound
// constraint — naming a class or interface — implies non-null T".

#include <string_view>

#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// stdlib §2.6 (v0.355): is `t` the BUILT-IN `Guid` value record?
//
// The three shapes a built-in reaches a program in:
//
//   (a) the synthetic `builtinClassSym("Guid")` — a TypeSymbol with no
//       `decl` and no `moduleName` (SemaContext::builtinClassSym);
//   (b) the DECLARATION-LESS Named ref the built-in-name admission in
//       TypeResolution produces — the type of a `Guid`-annotated local,
//       parameter or field (see #1463's note: the value builtins keep
//       `declaration = null` so `lowerNew`'s closed-constructor gate fires);
//   (c) the metadata spelling (`importedName`) of a type reconstructed from
//       another module's metadata.
//
// (a) and (b) are the two a program actually meets for `Guid`.
inline bool isStdlibGuidType(const TypeRef* t) {
    if (!t || t->kind != TypeRef::Kind::Named) return false;
    if (t->nullable) return false;  // §14.2: a type bound implies non-null T
    if (t->declaration) {
        if (isUserDeclaredTypeSym(t->declaration)) return false;  // a user type
        return t->declaration->name == "Guid";
    }
    // The DECLARATION-LESS shape: the name is the LAST part of the
    // (possibly qualified) spelling — `System.Guid` names the same built-in
    // as `Guid` (§2.6's module is `System`).
    if (t->astNode && t->astNode->name && !t->astNode->name->parts.empty())
        return t->astNode->name->parts.back() == "Guid";
    if (!t->astNode && !t->importedName.empty())
        return t->importedName == "Guid";
    return false;
}

// fix #8287 (stdlib §2.2, §9.4, §10.0, spec §14.2, v0.355): the built-in value
// types that declare NO `IComparable<T>`: `Boolean` lists `IEquatable<bool>`
// only (stdlib §9.4) and `IntPtr` / `UIntPtr` list no base at all (stdlib
// §10.0), so none satisfies `Math.Min` / `Max` / `Clamp`'s `where T:
// IComparable<T>`. Returns the spelling to name in the diagnostic, or an
// empty view when `t` is not one of them. A user type of the same name, and
// any nullable (§7's question), is not one.
//
// fix #10442 (spec §14.2 *Interface conformance* rules 1 and 5, §8.1, stdlib
// §2.2 / §2.8, v0.361): the ROOT CLASS `Object` joins that list — it is the
// one built-in that conforms to NOTHING.
//
//   * §8.1 declares `public class Object` with NO inheritance clause and NO
//     `CompareTo`, so §14.2 rule 1 ("T is a class that lists I (or any
//     interface extending I) in its inheritance clause …") does not admit it.
//   * `Object` is modelled here as a PRIMITIVE lookup key
//     (`PrimitiveType::Object` — "§4 Object class — treated as a primitive
//     lookup key"), so §14.2 rule 5 ("T is a primitive. A primitive conforms
//     to the interfaces its standard-library declaration lists …") is the
//     second rule that refuses it: stdlib §9 declares no `Object` record at
//     all, so its standard-library declaration lists NO interface.
//   * stdlib §2.8 records the same from the other side: "no
//     `IComparable<Object>`/`IEquatable<Object>` view of them exists" —
//     object-keyed equality is `Equals`/`GetHashCode` (spec §8.3), not a
//     comparison.
//
// The collection gate's twin already refuses it for exactly this ground —
// `Array<Object>.Min()` (#8326): "rule 1 (a class that LISTS I in its
// inheritance clause — `Object` lists none) and rule 5 (a primitive conforms
// to the interfaces its standard-library declaration lists — `Object`'s
// lists none). So `Object` does NOT conform to `IComparable<Object>`".
//
// The root is the ONLY `Object`: §8.1 — "User code cannot redeclare or
// replace `Object`" — and a nested type or a type parameter named `Object`
// SHADOWS the root (§8.1's shadowing rule, §2.7), so it resolves as a
// Named type, never as this primitive; a user's own `Object` is therefore
// NOT refused here.
inline std::string_view stdlibNonComparableValueHead(const TypeRef* t) {
    if (!t || t->nullable) return {};
    if (t->kind == TypeRef::Kind::Primitive) {
        if (t->primitive == PrimitiveType::Bool) return "bool";
        if (t->primitive == PrimitiveType::Object) return "Object";
        return {};
    }
    if (t->kind != TypeRef::Kind::Named) return {};
    std::string_view name;
    if (t->declaration) {
        if (isUserDeclaredTypeSym(t->declaration)) return {};
        name = t->declaration->name;
    } else if (t->astNode && t->astNode->name &&
               !t->astNode->name->parts.empty()) {
        name = t->astNode->name->parts.back();
    } else if (!t->astNode && !t->importedName.empty()) {
        name = t->importedName;
    }
    if (name == "Boolean") return "bool";
    if (name == "IntPtr" || name == "UIntPtr") return name;
    return {};
}

// fix #11239 (§7.4 / §22.6 / §7.2, v0.376): is `t` a NULLABLE BUILT-IN VALUE
// type — a built-in value type whose NULLABLE form is §7.2's tagged
// `{i8 hasValue; T}` CARRIER?
//
// WHY THE QUESTION IS ASKED HERE. A §7.4-NARROWED read of a nullable value is
// "of its non-nullable type" (§22.6), but the read still LOADS the declared
// carrier, so every consumer wants the carrier's PAYLOAD. Sema publishes the
// narrowed read (`SemaContext::markNarrowedValueRead`) and codegen's ONE
// central unwrap (fix #6674, `Emitter::lowerExpr`) extracts the payload —
// both halves must agree on the CARRIER FAMILY, so the family is named HERE,
// once, for the whole compiler.
//
// THE FAMILY IS CODEGEN'S, spelled out. The three codegen predicates that
// decide "is this a carrier?" are the authority, and this list is their
// union:
//   * `Emitter::isNullableValueBuiltinTy` (LlvmBackend_Layout.cpp) — the
//     VALUE-SCALAR family: DateTime / TimeSpan / DateOnly / TimeOnly / Guid
//     (stdlib §2.5 / §2.6), IntPtr / UIntPtr (stdlib §10.0) and
//     CancellationToken (stdlib §6.1);
//   * `Emitter::isNullableValueStructBuiltinTy` — the VALUE-STRUCT family:
//     the span views (stdlib §4.14 / §4.15 / §3.3);
//     `Range<T>` (stdlib §9.8);
//     JsonOptions (stdlib §2.15); and
//     ExceptionInfo (spec §31.4);
//   * `Emitter::isNullableDictEntryTy` — `DictionaryEntry<K, V>` (stdlib §4.8),
//     whose payload is the {K, V} pair.
//
// THE SPELLING. The head is read the way codegen reads it — the
// `builtinClassSym` form (a compiler-intrinsic TypeSymbol with no
// declaration of its own and no declaring module) through the declaration's
// name, and the DECLARATION-LESS annotation through the resolved head. A USER
// type that merely shares a built-in's name is a DIFFERENT type (§2.8.3), and
// `isUserDeclaredTypeSym` — the house discriminator — says so.
inline bool isNullableBuiltinValueTypeRef(const TypeRef* t) {
    if (!t || !t->nullable || t->kind != TypeRef::Kind::Named) return false;
    std::string_view n;
    if (t->declaration) {
        if (isUserDeclaredTypeSym(t->declaration)) return false;  // a user type
        n = t->declaration->name;
    } else {
        n = t->headName();
    }
    if (n.empty()) return false;
    // the VALUE-SCALAR family — `Emitter::isNullableValueBuiltinTy`.
    if (n == "DateTime" || n == "TimeSpan" || n == "DateOnly" ||
        n == "TimeOnly" || n == "Guid" || n == "IntPtr" || n == "UIntPtr" ||
        n == "CancellationToken")
        return true;
    // the VALUE-STRUCT family — `Emitter::isNullableValueStructBuiltinTy`.
    if (n == "Span" || n == "ReadOnlySpan" || n == "ArraySpan" ||
        n == "ReadOnlyArraySpan" || n == "ReadOnlyStringSpan" ||
        n == "Range" || n == "JsonOptions" || n == "ExceptionInfo")
        return true;
    // `DictionaryEntry<K, V>` — `Emitter::isNullableDictEntryTy`, which
    // needs the two type arguments to mint the {K, V} payload.
    if (n == "DictionaryEntry")
        return t->genericArgs.size() >= 2 && t->genericArgs[0] &&
               t->genericArgs[1];
    return false;
}

}  // namespace bezel::sema
