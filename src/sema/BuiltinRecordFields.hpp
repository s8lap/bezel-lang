#pragma once

// §19.3 (record destructuring) over a BUILT-IN record — the records the
// spec / stdlib declare as `public record` and the compiler models WITHOUT a
// user TypeDecl.
//
// WHY THIS FILE EXISTS. A §19.3 record-destructuring pattern names the
// record it destructures (`Point(x, y)`), and the compiler binds the record's
// POSITIONAL fields by position (§9.1). For a USER record those fields are
// the record's storage members, read off its TypeSymbol. A BUILT-IN record
// has NO TypeSymbol — the compiler models it as a declaration-less Named
// TypeRef (sema/TypeResolution_Names.cpp's `builtinTypeArity` admits
// `DictionaryEntry` at arity 2 with no TypeSymbol) — so it has no storage
// members to read and no `recordStruct` to build: its runtime layout IS its
// DECLARED COMPONENTS' slots (sema::builtinRecordComponents), and its
// components' DECLARED TYPES come from the SCRUTINEE's INSTANTIATION
// (§14.1: stdlib §4.8's `DictionaryEntry<K, V>`'s `Key: K` / `Value: V` are
// the scrutinee's type arguments).
//
// So the built-in records' positional fields are published HERE, once, and
// both the sema's arm handlers and codegen's pattern lowering read them from
// this one place — the same discipline the built-in records' equality and
// hash halves follow (codegen's `collectBuiltinRecordMembers`, §9.1 / §8.3).
//
// NOT IN SCOPE. stdlib §9.8's `Range<T>` — a record of AUTO-PROPERTIES
// (`Start`, `End`, `Step`, `IsEndInclusive`, `IsOpenEnded`, `IsEmpty`), not a
// positional record, and its runtime layout is NOT its components' slots (the
// endpoints are `i64` slots with an open-ended flag bit beside them, and two
// components are RECOMPUTED). It therefore has no positional-field list, and
// `builtinRecordLayoutIsComponents` (the ONE test) says so. The §3.3 /
// §4.14 / §4.15 span views are excluded for a different reason — their
// source slot holds a raw POINTER to the source's storage, not the source
// VALUE, so a slot binding cannot carry the declared source type; see
// `isIntrinsicSpanRecord` (sema/SpanFamily.hpp).

#include <string_view>
#include <vector>

#include "sema/SemaContext.hpp"
#include "sema/SpanFamily.hpp"
#include "sema/TypeResolution.hpp"  // resolveAliasToTypeSymbol — the alias resolution the USER-record path uses
#include "sema/WithFamily.hpp"

namespace bezel::sema {

// The RECORD a §19.3 destructuring pattern's HEAD names.
//
// §19.3 (v0.377), QUOTED: "A destructuring head — positional or named, at the
// top of a pattern or nested in one — that resolves to nothing, neither to a
// type (§2.7) nor to a case or constant through the prefix omission of §19.8
// and §35.5, is a compile error naming the unresolved name ... An unresolved
// head is never a silently non-matching pattern."
//
// §27.8 (v0.377): "Type aliases — generic or not — see through to the aliased
// type for identity, equality, method dispatch, and overload resolution.
// They are a naming convenience, not a separate type kind." So a head that is
// an ALIAS RESOLVES: `type DE := DictionaryEntry<int, int>` makes the head
// `DE` name the record `DictionaryEntry<int, int>`, and `DE(a, b)` is the
// §19.3 destructuring of that record.
//
// A USER record has a TypeSymbol. A BUILT-IN record has NONE (the compiler
// models it as a declaration-less Named TypeRef — sema/WithFamily.hpp's
// `isBuiltinRecordTypeRef`), so an alias of one resolves to its NAME.
struct DestructuringHeadRecord {
    // The USER record's declaration — null when the head names no user record.
    TypeSymbol* userRecord = nullptr;
    // The BUILT-IN record's NAME (stdlib §4.8's `DictionaryEntry`, ...) —
    // empty when the head names no built-in record.
    std::string_view builtinRecord{};
};

// The record the ALIAS names — §27.8's synonym read.
//
// The USER half is `sema::resolveAliasToTypeSymbol`, the SAME resolution the
// user-record path has always used, so the two cannot drift. The BUILT-IN half
// reads the alias's TARGET through it: a built-in record has no TypeSymbol, so
// that resolution returns null for an alias that names one — and the alias's
// target TypeRef's HEAD NAME is the built-in record's name.
//
// ONE resolution, read by sema's three arm sites and codegen's pattern
// lowering, so a head that names a record through an alias is recognised as
// naming it everywhere.
inline DestructuringHeadRecord destructuringAliasRecord(
        SemaContext& ctx, TypeAliasSymbol* aliasSym) {
    DestructuringHeadRecord out;
    if (!aliasSym) return out;
    if (TypeSymbol* ts = resolveAliasToTypeSymbol(ctx, aliasSym)) {
        if (ts->kind == ast::TypeDeclKind::Record) out.userRecord = ts;
        return out;
    }
    // No user record: the alias may name a BUILT-IN record, which has no
    // TypeSymbol. Its target is the record — a declaration-less Named
    // TypeRef whose head name is the built-in record's name.
    const auto* aliasDecl = dynamic_cast<const ast::TypeAlias*>(aliasSym->decl);
    if (!aliasDecl || !aliasDecl->aliasedType) return out;
    const TypeRef* target = ctx.resolvedType(*aliasDecl->aliasedType);
    if (!target || target->kind != TypeRef::Kind::Named) return out;
    if (target->declaration) return out;  // a user type the call above declined
    const std::string_view n = target->headName();
    if (isBuiltinRecordName(n)) out.builtinRecord = n;
    return out;
}

// One POSITIONAL field of a BUILT-IN record — §9.1's positional fields, the
// ones a §19.3 destructuring pattern binds by position.
struct BuiltinRecordField {
    // The field's DECLARED name (stdlib §4.8's `Key` / `Value`).
    std::string_view name;
    // The field's DECLARED type — the instantiation's type argument for
    // `DictionaryEntry<K, V>`, the components table's own kind for the
    // non-generic records.
    const TypeRef* declaredTy;
    // The field's LAYOUT slot — the index of its component in the record's
    // runtime layout.
    unsigned slot;
};

// The POSITIONAL fields of the BUILT-IN record the pattern head `head` names,
// when the SCRUTINEE has that record's type.
//
// `head` is the pattern head's last name part; `scrutTy` is the scrutinee's
// type — it decides the record's INSTANTIATION (§14.1) and it decides
// whether the head names the scrutinee's record at all (§19.3: the pattern
// names the type it destructures).
//
// False when the head names no built-in record, when the scrutinee is not
// one, or when the built-in record's layout is not its declared components
// (stdlib §9.8's `Range<T>`). The caller's own record path then applies.
inline bool builtinRecordPositionalFields(
        SemaContext& ctx, std::string_view head, const TypeRef* scrutTy,
        std::vector<BuiltinRecordField>& out) {
    out.clear();
    if (head.empty() || !scrutTy) return false;
    if (scrutTy->kind != TypeRef::Kind::Named) return false;
    // A USER record that happens to share a built-in's NAME keeps the
    // ordinary record path: `isBuiltinRecordTypeRef` reads the
    // compiler-SYNTHETIC shape (no AST, no declaring module), so a user's own
    // `record DictionaryEntry(...)` is not one of these.
    if (!isBuiltinRecordTypeRef(scrutTy)) return false;
    if (builtinRecordName(scrutTy) != head) return false;
    const auto comps = builtinRecordComponents(head);
    if (comps.empty()) return false;
    // The layout must BE the components' slots for a slot index to mean
    // anything (stdlib §9.8's `Range<T>` says no).
    if (!builtinRecordLayoutIsComponents(head)) return false;
    for (const BuiltinRecordComponent& c : comps) {
        const TypeRef* declared = nullptr;
        switch (c.type) {
        case BuiltinRecordComponentType::String:
            declared = ctx.primitiveTypeRef(PrimitiveType::String);
            break;
        case BuiltinRecordComponentType::Bool:
            declared = ctx.primitiveTypeRef(PrimitiveType::Bool);
            break;
        case BuiltinRecordComponentType::Int:
            declared = ctx.primitiveTypeRef(PrimitiveType::Int);
            break;
        case BuiltinRecordComponentType::Long:
            declared = ctx.primitiveTypeRef(PrimitiveType::Long);
            break;
        case BuiltinRecordComponentType::Arg0:
            if (scrutTy->genericArgs.empty()) return false;
            declared = scrutTy->genericArgs[0];
            break;
        case BuiltinRecordComponentType::Arg1:
            if (scrutTy->genericArgs.size() < 2) return false;
            declared = scrutTy->genericArgs[1];
            break;
        case BuiltinRecordComponentType::Arg0Nullable:
            // `Range<T>`'s nullable endpoint — not one of the plain-slot
            // families, so unreachable here.
            return false;
        }
        if (!declared) return false;
        out.push_back(BuiltinRecordField{c.name, declared,
                                         static_cast<unsigned>(c.slot)});
    }
    return !out.empty();
}

// One POSITIONAL field of the record a §19.3 destructuring pattern's head
// names — §9.1's positional fields, in DECLARATION order.
struct DestructureField {
    // The field's DECLARED name.
    std::string_view name;
    // The field's DECLARED type; null when the compiler cannot resolve it.
    const TypeRef* declaredTy;
    // The USER record's storage member — null for a BUILT-IN record, which
    // has no user TypeDecl and therefore no storage members.
    const Symbol* member;
};

// The POSITIONAL fields of the record a destructuring pattern's head names.
//
// `userFields` is the USER record's storage members (empty when the head
// resolved to no user record); `head` is the pattern head's last name part;
// `scrutTy` is the SCRUTINEE's type.
//
// A BUILT-IN record's positional fields are its DECLARED COMPONENTS (the ONE
// table, `builtinRecordPositionalFields`), and its components' types come
// from the scrutinee's INSTANTIATION (§14.1).
inline void destructuringPositionalFields(
        SemaContext& ctx, const std::vector<FieldSymbol*>& userFields,
        std::string_view head, const TypeRef* scrutTy,
        std::vector<DestructureField>& out) {
    out.clear();
    out.reserve(userFields.size());
    for (const FieldSymbol* fs : userFields) {
        out.push_back(DestructureField{
            fs->name, storageComponentType(fs, ctx), fs});
    }
    if (!userFields.empty()) return;
    std::vector<BuiltinRecordField> builtin;
    if (!builtinRecordPositionalFields(ctx, head, scrutTy, builtin)) return;
    for (const BuiltinRecordField& bf : builtin)
        out.push_back(DestructureField{bf.name, bf.declaredTy, nullptr});
}

}  // namespace bezel::sema
