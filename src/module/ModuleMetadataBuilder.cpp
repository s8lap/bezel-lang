#include "module/ModuleMetadataBuilder.hpp"

#include "module/ModuleLoader.hpp"  // isImplProvidedModuleName

#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ast/Node.hpp"
#include "common/BuiltinRegistry.hpp"
#include "common/IntLiteral.hpp"
#include "common/OwnershipFacts.hpp"
#include "lexer/Lexer.hpp"
#include "sema/ConstFold.hpp"
#include "sema/RefParamStoreSummary.hpp"  // fix-forward #9457: the narrow cross-module channel for the callee-side store discipline
#include "sema/ScopedReceiverRequirement.hpp"  // fix #9293 fix-forward 2: the §28.14 receiver-capture requirement
#include "sema/SemaContext.hpp"
#include "sema/SubstArgs.hpp"  // fix #8678: sema::substituteGenericArgs, the one substitution authority
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"
#include "support/Diagnostic.hpp"

#include "llvm/IR/Constants.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/Module.h"

// Module public-interface metadata builder + emit hook (§2.5 / §2.6, issue #328
// increment 2). See ModuleMetadataBuilder.hpp for the design and the §13
// public-surface filtering rules. This file converts the LIVE sema symbol table
// of the just-compiled module into the by-value Increment-1 schema, then (the
// emit hook) serializes it and embeds it into the LLVM module.

namespace bezel::module {

namespace {

// --- §13 visibility filter --------------------------------------------------

// §13.2: top-level types may be `public` or `internal` (default internal). Only
// `public` types are part of the exported, downstream-importable interface.
bool isExportedType(const sema::TypeSymbol& t) {
    return t.visibility == ast::Visibility::Public;
}

// §13.1 / §13.3: a member belongs to a public type's downstream-visible surface
// when it is `public` (visible to anyone) or `protected` (visible to derived
// classes, including derived classes in other modules — the inheritance
// contract). `private` and `internal` members can never be bound by a
// downstream importer, so they are dropped. Interface members carry no
// visibility keyword (Visibility::None) and are implicitly public (§13.3), so
// they are exported too.
bool isExportedMember(ast::Visibility v, bool inInterface) {
    if (inInterface) return true;  // §13.3 interface members are public
    return v == ast::Visibility::Public || v == ast::Visibility::Protected;
}

// --- enum / wire conversions ------------------------------------------------

MetaVisibility toMetaVisibility(ast::Visibility v, bool inInterface) {
    if (inInterface && v == ast::Visibility::None) return MetaVisibility::Public;
    switch (v) {
        case ast::Visibility::Public:    return MetaVisibility::Public;
        case ast::Visibility::Private:   return MetaVisibility::Private;
        case ast::Visibility::Internal:  return MetaVisibility::Internal;
        case ast::Visibility::Protected: return MetaVisibility::Protected;
        case ast::Visibility::None:      return MetaVisibility::None;
    }
    return MetaVisibility::None;
}

MetaTypeDeclKind toMetaTypeDeclKind(ast::TypeDeclKind k) {
    switch (k) {
        case ast::TypeDeclKind::Class:     return MetaTypeDeclKind::Class;
        case ast::TypeDeclKind::Interface: return MetaTypeDeclKind::Interface;
        case ast::TypeDeclKind::Record:    return MetaTypeDeclKind::Record;
        case ast::TypeDeclKind::Enum:      return MetaTypeDeclKind::Enum;
        // §35 (v0.200, #2044, #2121): a choice in module metadata is recorded
        // as Choice, not as a Class fallback (the previous silent fallback
        // misdrove any cross-module importer that branched on the kind).
        case ast::TypeDeclKind::Choice:    return MetaTypeDeclKind::Choice;
    }
    return MetaTypeDeclKind::Class;
}

// §4 PrimitiveType → the wire PrimitiveKind. Values are independent enums; the
// switch is the contract between sema's enum and the serialization enum.
PrimitiveKind toPrimitiveKind(sema::PrimitiveType p) {
    switch (p) {
        case sema::PrimitiveType::None:    return PrimitiveKind::None;
        case sema::PrimitiveType::Bool:    return PrimitiveKind::Bool;
        case sema::PrimitiveType::Char:    return PrimitiveKind::Char;
        case sema::PrimitiveType::String:  return PrimitiveKind::String;
        case sema::PrimitiveType::Byte:    return PrimitiveKind::Byte;
        case sema::PrimitiveType::SByte:   return PrimitiveKind::SByte;
        case sema::PrimitiveType::Short:   return PrimitiveKind::Short;
        case sema::PrimitiveType::UShort:  return PrimitiveKind::UShort;
        case sema::PrimitiveType::Int:     return PrimitiveKind::Int;
        case sema::PrimitiveType::UInt:    return PrimitiveKind::UInt;
        case sema::PrimitiveType::Long:    return PrimitiveKind::Long;
        case sema::PrimitiveType::ULong:   return PrimitiveKind::ULong;
        case sema::PrimitiveType::Float:   return PrimitiveKind::Float;
        case sema::PrimitiveType::Double:  return PrimitiveKind::Double;
        case sema::PrimitiveType::Decimal: return PrimitiveKind::Decimal;
        case sema::PrimitiveType::Object:  return PrimitiveKind::Object;
    }
    return PrimitiveKind::None;
}

std::vector<std::string> toStrings(const std::vector<std::string_view>& in) {
    std::vector<std::string> out;
    out.reserve(in.size());
    for (auto sv : in) out.emplace_back(sv);
    return out;
}

// --- §3 TypeRef → MetaType --------------------------------------------------

// §2.8.3 rule 3: write the identity of the type `sym` into `t`. The qualified
// type name (§11.6) comes from `qualifiedTypeName()`, which is also what the
// loader keys its tables on (fix #3540). fix #11110: with it goes the declaring
// module, or the fact that the type is a built-in: the name alone let a type of
// the same name in the importer's closure take the place of the referent.
void nameDeclaredType(MetaType& t, const sema::TypeSymbol& sym) {
    t.kind = TypeKind::Named;
    t.namedName = sym.qualifiedTypeName();
    // A prelude type (`Result<T, E>`, `DayOfWeek`) is compiled into every
    // module, and a synthesized built-in symbol has no declaring module or an
    // implementation-provided one (§2.8.1 rule 5).
    if (sym.isSynthesizedPrelude || sym.moduleName.empty() ||
        isImplProvidedModuleName(sym.moduleName)) {
        t.origin = NamedOrigin::BuiltIn;
        return;
    }
    t.origin = NamedOrigin::Declared;
    t.declaringModule = sym.moduleName;
}

// The origin of a Named reference that has no TypeSymbol: a type parameter or a
// built-in. The resolver records which (`TypeRef::typeParam`); a reference that a
// later pass synthesized has no record, and names a built-in exactly when the
// built-in registry knows the name.
NamedOrigin originOfUndeclaredName(const sema::TypeRef& ref,
                                   std::string_view name) {
    if (name.empty()) return NamedOrigin::Unrecorded;
    if (ref.isResolvedTypeParam()) return NamedOrigin::TypeParameter;
    if (ref.isResolvedNonTypeParam() || common::isReservedBuiltinTypeName(name) ||
        !common::builtinTypeHomeModuleOf(name).empty())
        return NamedOrigin::BuiltIn;
    return NamedOrigin::TypeParameter;
}

// Convert a resolved TypeRef (sema slice 2) into the by-value MetaType wire
// form. Named types are carried by their §2.8.3 identity (the loader resolves
// them against the loaded modules, §2.5) rather than by symbol pointer, so the
// schema survives across compilations.
MetaType convertType(const sema::TypeRef* ref) {
    MetaType t;
    if (ref == nullptr) {
        // No resolved type (a sema gap on this node). Emit the Error sentinel
        // — the loader treats it as unresolved rather than misreading a field.
        t.kind = TypeKind::Error;
        return t;
    }
    t.nullable = ref->nullable;
    switch (ref->kind) {
        case sema::TypeRef::Kind::Error:
            t.kind = TypeKind::Error;
            return t;
        case sema::TypeRef::Kind::Primitive:
            t.kind = TypeKind::Primitive;
            t.primitive = toPrimitiveKind(ref->primitive);
            return t;
        case sema::TypeRef::Kind::Unit:
            t.kind = TypeKind::Unit;
            return t;
        case sema::TypeRef::Kind::Named:
            t.kind = TypeKind::Named;
            if (ref->declaration != nullptr) {
                nameDeclaredType(t, *ref->declaration);
            } else {
                // §2.5 / §29.3 (issue #495): a built-in (`IEnumerable<T>`,
                // `Task`) or a type parameter has no TypeSymbol. Its head name
                // is alias-transparent (§27.8, #6022): an importer has no alias
                // `A` to look up. An import alias before a built-in
                // (`D.Stopwatch`, §2.2, #5241) is no part of the name either;
                // the origin says that it is the built-in.
                const std::string_view head = ref->headName();
                t.namedName = std::string(head);
                t.origin = originOfUndeclaredName(*ref, head);
            }
            for (const sema::TypeRef* arg : ref->genericArgs)
                t.genericArgs.push_back(convertType(arg));
            return t;
        case sema::TypeRef::Kind::InlineArray:
            // §15: [N]T / [N owned]T.
            //
            // fix #3183 (§15.1 / §2.8.3 rule 4, v0.254): carry N. This arm used
            // to leave `arraySize` empty — "the const-expr evaluator is
            // sema-internal and not threaded to the builder" — recording only
            // the element and ownership. It does not need to be threaded:
            // `TypeResolution` has ALREADY folded every foldable size onto
            // `TypeRef::arraySizeValue` (#734, TypeResolution_Names.cpp), so the
            // number is sitting on the very TypeRef this function is converting.
            //
            // WHAT THE OMISSION COST. `Emitter::lowerTypeRef` falls back to a
            // bare `i32` for a size it cannot see, so an importer laid out an
            // imported `[3]int` field in FOUR bytes where the exporter laid out
            // twelve. Measured under `--sanitize=address` on a real two-module
            // build of `record InlineArr(A: [3]int, N: int)`:
            //
            //   AddressSanitizer: stack-buffer-overflow
            //   WRITE of size 12 at 0x... — 8-byte object at [128, 136)
            //
            // i.e. constructing the imported record overruns its own storage.
            // §2.8.3 rule 4 requires one runtime type identity for a type across
            // the boundary, and a 4-vs-12-byte component is not one.
            //
            // The size is TEXTUAL on the wire by schema (`MetaType::arraySize`
            // is a `std::string`), and this writes the folded DECIMAL rather
            // than the source lexeme deliberately: the lexeme would make the
            // loader re-run a const-expr evaluator over identifiers that mean
            // nothing in the importer's scope (`[Limits.Max]int`), which is the
            // very coupling the original comment declined. A decimal is closed.
            //
            // An UNFOLDABLE size stays uncarried (`arraySizeValue < 0`), so the
            // shape that cannot be lowered keeps failing loudly rather than
            // acquiring a wrong number — `sema::serializationComponentType-
            // IsEmittable` and `lowerTypeRef` both key on exactly this
            // condition.
            //
            // Not a schema change: the field is emitted (`emitString`) and
            // parsed unconditionally today and already folds into
            // `semanticHash` (ModuleMetadata.cpp:114), so emission and the hash
            // fold move together by construction. Populating it DOES change the
            // hash for any module with an inline array — intended, the size is
            // part of the type's identity — so dependants must be rebuilt
            // (#3198 is the missing enforcement of that).
            t.kind = TypeKind::InlineArray;
            t.arrayOwned = ref->arrayOwned;
            if (ref->arraySizeValue >= 0)
                t.arraySize = std::to_string(ref->arraySizeValue);
            t.children.push_back(convertType(ref->arrayElement));
            return t;
        case sema::TypeRef::Kind::Function:
            // §27: (T1, …) -> R. children = params… then return; parallel
            // funcParamMods / funcParamNames per the schema (ModuleMetadata.hpp).
            t.kind = TypeKind::Function;
            for (const auto& fp : ref->funcParams) {
                t.children.push_back(convertType(fp.type));
                t.funcParamMods.emplace_back(fp.modifier);
                t.funcParamNames.emplace_back(fp.name);
            }
            t.children.push_back(convertType(ref->funcReturn));
            t.funcReturnOwned = ref->funcReturnOwned;
            return t;
    }
    t.kind = TypeKind::Error;
    return t;
}

// Resolve and convert an ast::Type via the SemaContext side table (§3 type
// resolution). Null type node → unit/error per the caller's needs; here a null
// node yields Unit (used for an omitted `(): ...` return → `()` §3.1).
MetaType convertAstType(const ast::Type* astType, sema::SemaContext& ctx) {
    if (astType == nullptr) {
        MetaType t;
        t.kind = TypeKind::Unit;  // §3.1: an omitted return type means unit
        return t;
    }
    return convertType(ctx.resolvedType(*astType));
}

// --- §22.5 / §11 / §10 textual values ---------------------------------------

// Best-effort textual rendering of a simple constant expression (literal,
// boolean, null, simple identifier/member-access). Used for §22.5 parameter
// defaults, §11 const values, and §10.2 explicit enum values. Returns "" when
// the expression is not a shape we render here — the schema fields are
// advisory (the loader re-parses them for named/optional-arg reproduction), so
// an empty rendering is a safe fallback, not a correctness gap.
//
// `ctx`, when non-null, is consulted to FOLD `IdentifierExpr` /
// `MemberAccessExpr` const references (`SomeConst`, `C.K`) to their initializer
// value rather than rendering them by NAME — fix #3213 (§22.5 / §2.5, v0.254).
// A name has no importer-side meaning (the same reason `foldImportedConstText`
// declines a name today, and the same argument #2898 made for literal
// arithmetic). The ctx-aware path is a no-op for every call site that has no
// SemaContext in scope (e.g. enum value rendering), so the legacy behavior is
// preserved.
std::string renderConstExpr(const ast::Expr* e,
                            sema::SemaContext* ctx = nullptr);

std::string renderConstExpr(const ast::Expr* e, sema::SemaContext* ctx) {
    if (e == nullptr) return "";
    if (auto* i = dynamic_cast<const ast::IntLiteralExpr*>(e))
        return std::string(i->text);
    if (auto* f = dynamic_cast<const ast::FloatLiteralExpr*>(e))
        return std::string(f->text);
    if (auto* c = dynamic_cast<const ast::CharLiteralExpr*>(e))
        return std::string(c->text);
    if (auto* s = dynamic_cast<const ast::StringLiteralExpr*>(e))
        return std::string(s->text);
    if (auto* b = dynamic_cast<const ast::BoolLiteralExpr*>(e))
        return b->value ? "true" : "false";
    if (dynamic_cast<const ast::NullLiteralExpr*>(e))
        return "null";
    // fix #3213 (§22.5 / §2.5, v0.254): a `:= default(T)` default-value
    // expression crosses the module boundary as the canonical `default(T)`
    // text. The importer recognizes this shape (sema::
    // importedDefaultTextIsMaterializable admits `default(`) and materializes
    // it as `Constant::getNullValue(lowerType(formalParamType))` — exactly the
    // path the local-twin codegen takes (LlvmBackend_Assign.cpp:10867 — the
    // same `getNullValue(lowerType(...))` arm). The T written here is the
    // DECLARED default's type spelling, but the importer does NOT consult it:
    // it materializes from the FORMAL PARAMETER's resolved type
    // (MetaParam::type, which is already on the wire), so a same-named shadow
    // on the importer side cannot silently change the value. The T is
    // nevertheless carried so `importedDefaultTextIsMaterializable` can admit
    // it by prefix without a separate wire bit, and so an error message can
    // quote the declared shape.
    if (auto* de = dynamic_cast<const ast::DefaultExpr*>(e)) {
        std::string typeName;
        if (de->type && de->type->name && !de->type->name->parts.empty())
            typeName = std::string(de->type->name->parts.back());
        else
            typeName = "T";  // §17.11 rejects `default(<unresolved>)`; be robust.
        return "default(" + typeName + ")";
    }
    // fix #3213 (§22.5 / §2.5, v0.254): a `:= SomeConst` / `:= C.K` const
    // reference is FOLDED to its value (the constant's own initializer
    // expression) rather than rendered BY NAME. Folding is recursive —
    // transitive const refs unwrap to a literal — and reuses the literal arms
    // above for the leaf. Only `ConstMemberSymbol` is folded here: a
    // §22.12-compatible const initializer is itself a compile-time constant
    // expression, and the const's `ast::ConstDecl::value` IS that expression,
    // so we have exactly the thing `renderConstExpr` already knows how to
    // render. A name has no importer-side meaning: the same reason
    // `foldImportedConstText` declines a name today, and the same argument
    // #2898 made for literal arithmetic (folded, not rendered).
    //
    // Gated on `ctx` so this arm is a no-op for the legacy call sites that
    // pass nullptr (enum value text, const member `valueText` for a const
    // whose initializer is itself a literal — already covered by the literal
    // arms, so the recursion terminates in one step).
    if (ctx != nullptr) {
        sema::Symbol* sym = ctx->exprSymbol(*e);
        if (auto* cms = dynamic_cast<sema::ConstMemberSymbol*>(sym)) {
            if (auto* cd = dynamic_cast<const ast::ConstDecl*>(cms->decl)) {
                if (cd->value) return renderConstExpr(cd->value.get(), ctx);
            }
        }
    }
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(e))
        return std::string(id->name);
    if (auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(e)) {
        std::string base = renderConstExpr(ma->target.get(), ctx);
        if (base.empty()) return "";
        return base + "." + std::string(ma->member);
    }
    // fix #2898 (§17.14 / §2.8.2 clause 2, v0.240): a §17.14 compile-time
    // constant that is not a BARE literal — `:= 100 + 7` — has no arm above, so
    // it rendered "" and every consumer read that as "not a compile-time
    // constant". For an imported generic's instance field that is a FALSE
    // REJECT: #2860's guard is category-blind (it asks whether a value reached
    // the slot), so an empty rendering makes it refuse a construction §2.8.2
    // clause 2 requires to behave exactly as the same-module one does.
    //
    // FOLD, don't render. The alternative — rendering `100 + 7` textually —
    // would widen what `valueText` may CONTAIN, and it is consumed as text by
    // codegen (`constValues_`, ModuleLoader.cpp), so every consumer would have
    // to become an evaluator. Folding keeps `valueText` a literal, the shape
    // they all already assume, so no consumer changes and none can regress.
    //
    // The arithmetic is `sema::foldIntConst`, the ONE §17.14 folder — already
    // shared by type resolution, ExprTypecheck and codegen's enum path — rather
    // than a second evaluator here, which would be free to drift from it.
    //
    // The resolver deliberately answers nullopt for EVERY identifier, so only
    // literal arithmetic folds. That is not a limitation to remove later
    // without thought: `renderConstExpr` above renders a bare `IdentifierExpr`
    // as its NAME, which has no guaranteed importer-side meaning, and resolving
    // names here would let a same-named-but-different const on the importing
    // side silently supply a value. A loud rejection is the correct outcome for
    // anything this cannot fold; #2874 covers carrying genuinely non-constant
    // initializers.
    //
    // Integer-only by construction (foldIntConst's domain): a float-valued
    // constant expression still renders "" and is still rejected, unchanged.
    // Range is deliberately NOT re-checked here — a folded value reaches its
    // slot by exactly the path a bare literal of the same value does, so this
    // makes `:= 100 + 7` behave identically to `:= 107` and introduces no case
    // the literal spelling does not already have (see #2926 for the missing
    // field-initializer assignability check, which governs both spellings).
    if (auto folded = sema::foldIntConst(
            *e, [](std::string_view, int) -> std::optional<long long> {
                return std::nullopt;
            }))
        return std::to_string(*folded);
    return "";
}

// fix #10536 / #10554 / #10559 (§22.10 / §22.5 / §15.4, v0.361): the
// import-side default-text CHANNELS, and which of them can carry a
// COLLECTION LITERAL.
//
// A collection literal has no constant-folded form — §15.4 makes the
// PARAMETER's declared type its target type, so the importer has to LOWER the
// literal against that type rather than fold a constant. So the literal can
// only cross the boundary as TEXT, and only on a channel whose importer
// RE-PARSES that text and lowers it.
//
// The channels whose importer folds the text as a SCALAR constant
// (`foldImportedConstText`) keep `renderConstExpr`'s scalar shapes exactly as
// before: rendering the literal into them would put text on the wire that no
// consumer can use — inert bytes and a changed module hash — for no gain.
// That is the #10536 precedent, applied to the §22.5 PARAMETER channels.
enum class DefaultTextChannel {
    // The importer folds this channel's text as a SCALAR constant
    // (`foldImportedConstText`), which cannot express a collection literal.
    ScalarOnly,
    // The importer re-parses this channel's text into an `ast::Expr` and
    // lowers it against the parameter's declared type (§15.4).
    Lowerable,
};

// fix #10536 (§22.10 / §22.5 / §15.4, v0.361): is a rendered default-value
// text a LITERAL the importer can evaluate on its own?
//
// The admitted set is exactly the literal shapes `renderConstExpr` emits: an
// integer/float literal (possibly signed), a quoted string, a char literal,
// `true`/`false`, or `null`. A rendered NAME (`someConst`, `C.K`) starts with
// a letter and is deliberately EXCLUDED — it names something on the
// EXPORTER's side and has no guaranteed importer-side meaning (the same
// argument `foldImportedConstText` declines a name on, and the same argument
// #2898 made for literal arithmetic: fold, don't render).
//
// `default(T)` is excluded too: it is not a literal, and the importer
// materializes it from the FORMAL PARAMETER's resolved type (the T spelling
// in the text is decorative), so it has no place inside a collection literal's
// element list — §15.4's element list is a list of VALUES.
bool renderedDefaultIsLiteralValue(const std::string& text) {
    if (text.empty()) return false;
    if (text == "true" || text == "false" || text == "null") return true;
    const char c = text.front();
    return (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '"' ||
           c == '\'';
}

// fix #10536 / #10554 / #10559 (§22.10 / §22.5 / §15.4, v0.361): render a
// COLLECTION LITERAL as the Bezel source the importer re-parses.
//
// The sequence form and the dictionary form are distinguished by what follows
// the first element (A.7 `CollectionLiteral`: a `:` means dict form, `,`/`]`
// means sequence form), which is exactly how the importer's re-parse reads it
// back — so the two forms need no separate encoding.
//
// Each ELEMENT is a literal VALUE: a scalar literal (folded by
// `renderConstExpr`, so a const reference inside the literal travels as its
// value and a bare NAME does not travel at all — the #3213 rule) or a NESTED
// collection literal (rendered by this same arm, recursively). §15.4's element
// list is a list of VALUES, and a nested literal is one.
//
// An element that is neither (a name, a call, an arithmetic expression on
// names) makes the WHOLE default unrenderable — the empty text, which the
// importer reads as "no default": the safe direction #3202's comment
// documents.
std::string renderCollectionLiteralText(const ast::CollectionLiteralExpr* cl,
                                        sema::SemaContext* ctx) {
    if (!cl) return "";
    std::string out = "[";
    for (std::size_t i = 0; i < cl->elements.size(); ++i) {
        if (i) out += ", ";
        if (cl->isDict) {
            // A dictionary literal's KEY slot is a borrow slot (§28.11), and
            // the key is part of the literal's value — so it is rendered with
            // the same rules as the value.
            if (i >= cl->keys.size() || !cl->keys[i]) return "";
            const std::string key =
                renderConstExpr(cl->keys[i].get(), ctx);
            if (!renderedDefaultIsLiteralValue(key)) return "";
            out += key;
            out += ": ";
        }
        if (!cl->elements[i]) return "";
        // The element is a scalar literal or a NESTED collection literal. The
        // scalar shapes are `renderConstExpr`'s; the nested shape is this
        // same arm, one level in.
        std::string value = renderConstExpr(cl->elements[i].get(), ctx);
        if (value.empty()) {
            if (const auto* nested = dynamic_cast<const ast::CollectionLiteralExpr*>(
                    cl->elements[i].get()))
                value = renderCollectionLiteralText(nested, ctx);
            if (value.empty()) return "";
        } else if (!renderedDefaultIsLiteralValue(value)) {
            return "";
        }
        out += value;
    }
    out += "]";
    return out;
}

// fix #10536 / #10554 / #10559 (§22.10 "primary constructors" / §22.5
// "Optional parameters and named arguments" / §15.4 "Collection literals",
// v0.361): the ONE renderer for an import-side default-value TEXT —
// `renderConstExpr` plus the COLLECTION-LITERAL arm.
//
// WHY A SEPARATE ENTRY POINT, and not an arm inside `renderConstExpr`.
//
// `renderConstExpr` is the renderer for FOUR wire channels: a §22.5 METHOD
// parameter's default (`MetaParam::defaultText`), a §22.12 const's value
// (`MetaParam::valueText`), an instance field's initializer
// (`MetaParam::valueText`), and the §22.10 primary-constructor parameter's
// default (`MetaMember::posParamDefaultText`). Only the LAST of those four
// has an importer-side consumer that can LOWER a collection literal; the
// other three fold the text as a SCALAR constant (`foldImportedConstText`),
// which declines a collection-literal text outright. Rendering the literal
// into those three channels would put text on the wire that no consumer can
// use — inert bytes, a changed module hash, and a `constValues_` entry that
// used to be absent — for no gain. So the collection-literal arm lives HERE,
// on the channel that can carry it, and the other three keep `renderConstExpr`
// exactly as it was.
//
// fix #10554 / #10559 (§22.5 / §15.4, v0.361): the §22.5 PARAMETER channels
// join the set. A METHOD parameter's default and an EXPLICIT CONSTRUCTOR
// parameter's default both ride `MetaParam::defaultText`, and both now have
// an importer-side consumer that lowers the re-parsed literal against the
// formal's declared type (`Emitter::importedDefaultArgValue` /
// `Emitter::importedCtorDefaultArgValue`, the ONE shared helper). The
// OPERATOR and INDEXER parameter channels still have no such consumer, so
// they keep `ScalarOnly` and their wire text is byte-identical to before.
//
// THE TEXT IS BEZEL SOURCE. The importer re-parses it (ModuleLoader) and
// lowers the parsed AST exactly as the DEFINING module lowered its own
// literal — §22.5 "Where a default is evaluated" allows the default to be
// "evaluated by the callee, or by code generated at the call site against the
// callee's signature", and §15.4 makes the PARAMETER's declared type the
// literal's target type on both sides. So the rendering is the literal as
// written, with each ELEMENT rendered by `renderConstExpr` — which means a
// const reference inside the literal is FOLDED to its value (the #3213 rule)
// and a bare NAME inside the literal is NOT carried (the literal is then not
// renderable, and the whole default falls back to "no default", the safe
// direction #3202's comment documents).
//
// An INLINE-array target (`n: [2]int := [4, 5]`, §15.1) is the SAME literal
// node with a different TARGET TYPE: §15.4 makes the declared type the
// literal's target, and the importer's lowering reads that type off the
// imported field — so the inline-array default needs no special case here
// either.
std::string renderImportableDefaultText(const ast::Expr* e,
                                         sema::SemaContext* ctx,
                                         DefaultTextChannel channel) {
    // The scalar shapes (literals, `default(T)`, folded const references)
    // are `renderConstExpr`'s — the same rendering every one of these channels
    // has always carried, so a scalar default's wire text is byte-identical to
    // the pre-fix one.
    const std::string scalar = renderConstExpr(e, ctx);
    if (!scalar.empty()) return scalar;
    if (channel == DefaultTextChannel::ScalarOnly) return "";
    const auto* cl = dynamic_cast<const ast::CollectionLiteralExpr*>(e);
    if (!cl) return "";
    return renderCollectionLiteralText(cl, ctx);
}

// fix #10610 (§22.10 / §13.1 / §2.8.2, v0.361): does a type NAME one of the
// given non-exported type names anywhere in its structure (a named type, a
// generic argument such as `Array<InternalRecord>`, an inline-array element, a
// function type's parameters or return)? Every dotted segment of a
// qualified name is compared (a nested type is reachable only through its
// containers).
bool metaTypeNamesAny(const MetaType& t,
                      const std::unordered_set<std::string>& names) {
    // EVERY dotted segment: a type reached through a hidden container
    // (`Hid.N`) is itself unreachable for the importer. The names are types
    // that this module declares; a built-in or a type parameter is none.
    std::size_t start = 0;
    while (t.origin == NamedOrigin::Declared && start <= t.namedName.size()) {
        std::size_t dot = t.namedName.find('.', start);
        const std::size_t end = dot == std::string::npos ? t.namedName.size() : dot;
        if (names.count(t.namedName.substr(start, end - start)) != 0) return true;
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    for (const MetaType& a : t.genericArgs)
        if (metaTypeNamesAny(a, names)) return true;
    for (const MetaType& c : t.children)
        if (metaTypeNamesAny(c, names)) return true;
    return false;
}

bool metaMemberSignatureNamesAny(const MetaMember& m,
                                 const std::unordered_set<std::string>& names) {
    if (metaTypeNamesAny(m.type, names)) return true;
    for (const MetaParam& p : m.params)
        if (metaTypeNamesAny(p.type, names)) return true;
    return false;
}

// Try to read a plain non-negative integer from an int-literal expression
// (§10.2 explicit enum value). Returns true + value on success.
bool tryEvalIntLiteral(const ast::Expr* e, std::int64_t& out) {
    auto* i = dynamic_cast<const ast::IntLiteralExpr*>(e);
    if (i == nullptr) return false;
    // fix #2936: decode through the ONE literal parser. This was
    // `std::strtoll(text, &end, 0)`, whose base-0 auto-detection covers `0x`
    // but NOT grammar A.8's `0b` binary form and not `_` digit separators — so
    // a §10.2 explicit enum value written `0b101` continued as if it were 0,
    // and `1_000` as if it were 1.
    out = common::parseIntLiteral(i->text);
    return true;
}

// --- §22.16 contract-record carriage (#2054) -------------------------------

struct CanonicalToken {
    Token token;
    std::size_t offset = 0;  // absolute offset in the compilation source
};

std::vector<CanonicalToken> lexCanonicalTokens(std::string_view text,
                                                std::size_t baseOffset) {
    DiagnosticEngine diagnostics;
    Lexer lexer(text, diagnostics);
    std::vector<CanonicalToken> out;
    for (;;) {
        Token tok = lexer.next();
        if (tok.kind == TokenKind::EndOfFile) break;
        out.push_back({tok, baseOffset + tok.location.offset});
    }
    return out;
}

std::string moduleNameFor(sema::SemaContext& ctx) {
    const sema::ModuleSymbol* mod = ctx.module();
    if (!mod) return {};
    if (auto* decl = dynamic_cast<const ast::ModuleDecl*>(mod->decl)) {
        if (decl->name && !decl->name->parts.empty()) {
            std::string out;
            for (std::size_t i = 0; i < decl->name->parts.size(); ++i) {
                if (i) out += '.';
                out += std::string(decl->name->parts[i]);
            }
            return out;
        }
    }
    return std::string(mod->name);
}

bool hasModifier(const std::vector<std::string_view>& modifiers,
                 std::string_view wanted) {
    return std::find(modifiers.begin(), modifiers.end(), wanted) !=
           modifiers.end();
}

// fix #4600 (§14.5 "Target-typed completion" / §14.1 / §2.8.3 rule 2, v0.307):
// does the AST type `t` syntactically mention any name in `names` — as a bare
// parameter reference, or nested inside a generic argument, an inline-array
// element, or a function type's parameter/return slots? The AST-side twin of
// sema's `collectBoundParamNamesFromRef` (ExprTypecheck_Calls.cpp), which asks
// the same question of the loader's reconstructed `TypeRef`s; the two must
// agree, because this routine decides what crosses the wire and that one
// decides what the importer does with it. A bare parameter reference is a
// single-part `QualifiedName` with no generic arguments of its own — the same
// shape `bareTypeParamRef` recognizes on the TypeRef side.
void astTypeMentionsNames(const ast::Type* t,
                          const std::unordered_set<std::string_view>& names,
                          std::unordered_set<std::string_view>& out) {
    if (!t) return;
    if (t->kind == ast::TypeKind::Named && t->name &&
        t->name->parts.size() == 1 && t->genericArgs.empty() &&
        names.count(t->name->parts.back()))
        out.insert(t->name->parts.back());
    for (const auto& ga : t->genericArgs)
        astTypeMentionsNames(ga.get(), names, out);
    astTypeMentionsNames(t->arrayElement.get(), names, out);
    astTypeMentionsNames(t->funcReturn.get(), names, out);
    for (const auto& fp : t->funcParams)
        astTypeMentionsNames(fp.type.get(), names, out);
}

// fix #4600 (§14.5 phase 3 / §14.1 / §2.5 / §2.8.3 rule 2, v0.307): true when
// `md` declares its OWN type parameters and its DECLARED RETURN TYPE mentions
// at least one that NO formal parameter mentions — a RETURN-ONLY type
// parameter, the shape §14.5 phase 3 ("target-typed completion") exists for.
//
// This is the exporter-side recognizer for the ONE generic-method shape whose
// placeholder-compiled template is unsound cross-module AND is caught by no
// existing gate. The argument-side gate (#1943, LlvmBackend_Calls2.cpp) fires
// when a type-param-typed ARGUMENT reaches the i32-placeholder parameter at a
// different width; a return-only parameter has no such argument, so that loop
// never runs, and the call is emitted against the template whose return is the
// i32 placeholder while the caller's slot is whatever the instantiation is.
// MEASURED (#4600's two-module repro, `Factory.Create<T>(): owned T where T:
// class, new()` called as `using var w: Widget := Factory.Create()`): exit 0
// cross-module against exit 1 for the byte-identical single-module program —
// the constructor never ran — and under generated-code AddressSanitizer a
// `stack-buffer-overflow`, READ of size 8 at a 4-byte stack object.
//
// Shipping the body lets `ModuleLoader`'s existing re-parse attach a live
// `ast::MethodDecl` (its non-generic-class widening already admits any class
// with a non-empty `methodBodyText`) so codegen monomorphizes the call under
// the concrete substitution, exactly as the single-module path does.
//
// DELIBERATELY NARROW — this is the #3645 scope-narrow re-opened for exactly
// one shape, not lifted. A type parameter mentioned in ANY formal parameter is
// excluded, which leaves in force:
//   * #1937 (`Make<A, B>(a: A, b: B): Pair<A, B>`) — both parameters are
//     argument-bound, nothing ships, the sema gate still rejects. Its body
//     constructs a SIBLING generic record, which the single-class synthetic
//     source the importer re-parses cannot resolve, so admitting it here would
//     trade a clean reject for a reconstruction failure.
//   * #1943 (`Count<T>(x: T): int`) — the return mentions no type parameter,
//     nothing ships, the codegen argument-width gate still rejects.
//   * `Echo<T>(x: T): T` — argument-bound, unchanged.
// Verified by measurement, not by reading: with the gate widened to every
// generic method both of those shapes newly COMPILE, which is the broader
// #1937/#428 monomorphization work item and not this fix.
bool isReturnOnlyGenericMethod(const ast::MethodDecl& md) {
    if (md.genericParams.empty() || !md.returnType) return false;
    std::unordered_set<std::string_view> names;
    for (const auto& gp : md.genericParams)
        if (!gp.name.empty()) names.insert(gp.name);
    if (names.empty()) return false;
    std::unordered_set<std::string_view> boundByArg;
    for (const auto& p : md.params)
        astTypeMentionsNames(p.type.get(), names, boundByArg);
    std::unordered_set<std::string_view> mentionedInReturn;
    astTypeMentionsNames(md.returnType.get(), names, mentionedInReturn);
    for (std::string_view nm : mentionedInReturn)
        if (!boundByArg.count(nm)) return true;
    return false;
}

// fix #6947 (§17.11 / §2.8.2 / §14.1, v0.340): true when `md` declares its OWN
// type parameters and at least one is mentioned in NO formal parameter (the
// `DefB<T>(): string => $"{default(T)}"` shape; the return need not mention it).
// No argument carries such a binding across the boundary, so the call can only
// run the template compiled against the `int` placeholder: `DefB<string>()`
// printed 0 where the same-module call is rejected as not defaultable. Shipping
// the body routes the call through the importer's per-instantiation
// monomorphization, so the same-module verdict applies (§2.8.2 clause 1).
bool hasUnmentionedGenericParam(const ast::MethodDecl& md) {
    if (md.genericParams.empty()) return false;
    std::unordered_set<std::string_view> names;
    for (const auto& gp : md.genericParams)
        if (!gp.name.empty()) names.insert(gp.name);
    if (names.empty()) return false;
    std::unordered_set<std::string_view> boundByArg;
    for (const auto& p : md.params)
        astTypeMentionsNames(p.type.get(), names, boundByArg);
    return boundByArg.size() < names.size();
}

// fix #5009 (§14.1 / §14.2 / §2.8.3 rule 2, v0.307): true when `md` declares
// its OWN type parameters and a `where` clause gives one of them a TYPE bound
// (`where T: IShape`, `where T: IComparable<T>`) or `new()`. Those are exactly
// the two §14.2 forms that let a generic body USE a type-parameter-typed value
// beyond copying/holding it: a type bound admits calls to the bound's members
// (`v.Area()`), `new()` admits `new T()`. Neither can be lowered against the
// i32 placeholder the defining module compiles the template with — the body
// degrades to a zero/null return with the INTERNAL #2491 (or #2477) note — so
// every call that reaches that template returns a silent zero. The #1943
// argument-width gate hides it for a pointer-width argument, but not for a
// call with no type-parameter-typed argument (`Mk<T>(): int where T: IShape,
// new()`) nor for an i32-width instantiation (`Cmp<int>` over `where T:
// IComparable<T>`): MEASURED on dcb17d57, both exit 0 where the single-module
// twin returns the constraint method's value.
//
// Shipping the body routes the call through the same importer re-parse and
// per-instantiation monomorphization #4600 uses for a return-only parameter.
// Special-only constraints (`class`, `value`, `notnull`) and modifier
// constraints grant no member access, so a body bounded only by them still
// treats T opaquely and stays on the template — which is what keeps the #1943
// (`Count<T>(x: T): int where T: value`) and #1937 (`where A: value`) shapes
// on their existing clean rejects.
//
// DELIBERATELY NARROW on the bound, too: every TYPE bound on the method's own
// parameters must resolve to a type DECLARED IN THIS MODULE. The importer
// re-parses the body in a fresh SemaContext; an own-module bound there binds to
// the IMPORTED TypeSymbol (the #3645 sibling registry), so the importer's
// §14.2 call-site check and codegen see one identity. A bound on a builtin or
// stdlib interface (`where T: INumber<T>`, `IComparable<T>`) is instead
// re-synthesized by the fresh context as a DIFFERENT TypeSymbol, and the
// identity-keyed conformance check then rejects a conforming argument —
// MEASURED: `GenNum<T>(v: T): int where T: INumber<T> return 4;` called as
// `GenNum<int>(5)` compiles and returns 4 today and was spuriously rejected
// with the body shipped. That shape keeps the template path; it is the
// fresh-context builtin-identity follow-up (#5021), not this fix.
//
// Shipping the body is NOT by itself a guarantee of a correct value. The
// importer attaches it only if its exprSymbol remap binds every reference
// inside the body to a member of the reconstructed type, to a parameter, or
// to the reconstructed type itself. Members of the exporting module's public
// siblings bind by identity. On this route the reconstruction fails closed
// (`failClosed` in ModuleLoader's `parseAndAttachMethodBody`), and a sema-clean
// typecheck alone is not enough. When the body is not attached, the call keeps
// the template: a clean #1943 reject for a non-i32 type-parameter-typed
// argument, but still the placeholder zero for a call with no such argument or
// an i32-width one. That is the pre-existing #5022 residual, for example a
// body that calls a PRIVATE helper the wire does not carry.
//
// Binding is not lowering either. The importer also refuses, on this route, a
// body containing a lambda, a function-valued local or parameter, or a
// generic method call; and when an attached body still does not lower, codegen
// (`emitInlineGenericMethod`) turns the INTERNAL degrade into a located error
// at the call site. So an attached body either produces the single-module
// value or fails the compile.
//
// fix #5009 fix-forward 3 (§14.1 / §2.8.3 rule 4, v0.307): ONLY a method whose
// dispatch is statically resolved. A `virtual`, `override` or `abstract`
// method, or any member of an interface, is excluded. Its call is lowered by
// `emitVirtualGenericDispatch` (per-(class, type-argument) bodies selected by
// the receiver's runtime descriptor), not by `emitInlineGenericMethod`, so
// neither the importer's pre-attach refusal nor the codegen backstop sees it.
// MEASURED on bd0405e6: `virtual VBox<T>(v: T): int where T: IShape` returned
// 0 cross-module (twin 107), the same through an override on a base-typed
// receiver returned 0 (twin 207), and a plain `v.Area() + 100` virtual body
// ran the BASE body for a GV2 receiver, 107 with no warning (twin 207). The
// cross-module override selection that last row exposes is #5031. Keeping the
// body off the wire leaves the call on the pre-#5009 path.
//
// fix #5124 (§14.1 / §2.8.3 rule 4 / §11 override semantics, v0.313): a
// `virtual` or `override` method is shipped again. The importer now lowers
// its call through `emitVirtualGenericDispatch` with every shipped candidate
// monomorphized at the call's type arguments, candidates found among the
// imported classes as well as the local ones, and the constraint-route
// backstop covering those specializations (see that function). Without the
// body the call could only reach the i32-placeholder template, which #5009
// fix-forward 4 refuses at compile time. `abstract` stays excluded: it has
// no body. An interface member is excluded at the caller.
bool isConstraintUsingGenericMethod(const ast::MethodDecl& md,
                                    sema::SemaContext& ctx) {
    if (md.genericParams.empty()) return false;
    if (hasModifier(md.modifiers, "abstract")) return false;
    std::unordered_set<std::string_view> names;
    for (const auto& gp : md.genericParams)
        if (!gp.name.empty()) names.insert(gp.name);
    std::unordered_set<const sema::Symbol*> ownTypes;
    if (const sema::ModuleSymbol* mod = ctx.module())
        for (const sema::Symbol* child : mod->children)
            if (dynamic_cast<const sema::TypeSymbol*>(child))
                ownTypes.insert(child);
    bool usesBound = false;
    for (const auto& gc : md.genericConstraints) {
        if (!names.count(gc.typeParam)) continue;
        for (const auto& item : gc.items) {
            if (item.kind == "new") {
                usesBound = true;
            } else if (item.kind == "type") {
                if (!item.typeArg) return false;
                const sema::TypeRef* b = ctx.resolvedType(*item.typeArg);
                if (!b || !b->declaration ||
                    !ownTypes.count(b->declaration))
                    return false;
                usesBound = true;
            }
        }
    }
    return usesBound;
}

std::string qualifiedSymbolName(const sema::Symbol* symbol,
                                std::string_view moduleName) {
    if (!symbol) return {};
    if (auto* member = dynamic_cast<const sema::MemberSymbol*>(symbol)) {
        if (member->parent) {
            std::string out(moduleName);
            if (!out.empty()) out += '.';
            out += std::string(member->parent->name);
            out += '.';
            out += std::string(member->name);
            return out;
        }
    }
    if (auto* type = dynamic_cast<const sema::TypeSymbol*>(symbol)) {
        std::string out(moduleName);
        if (!out.empty()) out += '.';
        out += std::string(type->name);
        return out;
    }
    // Builtins and contextual names have no declaration-site module. Keeping
    // their spelling is deterministic and avoids inventing a stdlib module
    // qualification that the resolver did not provide.
    return std::string(symbol->name);
}

std::string fallbackExprText(const ast::Expr* e) {
    if (!e) return {};
    std::string literal = renderConstExpr(e);
    if (!literal.empty()) return literal;
    if (auto* b = dynamic_cast<const ast::BinaryExpr*>(e)) {
        return "(" + fallbackExprText(b->left.get()) + " " +
               std::string(b->op) + " " + fallbackExprText(b->right.get()) +
               ")";
    }
    if (auto* u = dynamic_cast<const ast::UnaryExpr*>(e))
        return std::string(u->op) + " " + fallbackExprText(u->operand.get());
    if (auto* m = dynamic_cast<const ast::MemberAccessExpr*>(e))
        return fallbackExprText(m->target.get()) + "." + std::string(m->member);
    if (auto* m = dynamic_cast<const ast::NullCondMemberExpr*>(e))
        return fallbackExprText(m->target.get()) + "?." + std::string(m->member);
    if (auto* c = dynamic_cast<const ast::CallExpr*>(e))
        return fallbackExprText(c->callee.get()) + "(...)";
    if (auto* i = dynamic_cast<const ast::IdentifierExpr*>(e))
        return std::string(i->name);
    return "<expression>";
}

std::string canonicalClauseText(const ast::Expr& expr,
                                const sema::SemaContext& ctx,
                                std::string_view source,
                                const std::vector<sema::Symbol*>& params,
                                const std::vector<sema::Symbol*>& genericParams,
                                std::string_view moduleName,
                                const sema::TypeSymbol* ownerType) {
    const std::size_t begin = expr.span.begin.offset;
    const std::size_t end = expr.span.end.offset;
    if (source.empty() || expr.span.begin.line == 0 || end <= begin ||
        end > source.size())
        return fallbackExprText(&expr);

    const std::vector<CanonicalToken> tokens =
        lexCanonicalTokens(source.substr(begin, end - begin), begin);
    if (tokens.empty()) return fallbackExprText(&expr);

    std::unordered_map<std::size_t, std::string> replacements;
    std::unordered_map<std::string, std::size_t> genericByName;
    for (std::size_t i = 0; i < genericParams.size(); ++i) {
        if (genericParams[i])
            genericByName.emplace(std::string(genericParams[i]->name), i);
    }

    std::unordered_map<std::string, std::string> ownerMembers;
    std::unordered_set<const sema::TypeSymbol*> ownerVisited;
    for (auto* type = ownerType;
         type && ownerVisited.insert(type).second;) {
        for (sema::Symbol* symbol : type->members) {
            auto* member = dynamic_cast<const sema::MemberSymbol*>(symbol);
            if (!member) continue;
            std::string qualified = qualifiedSymbolName(member, moduleName);
            if (!qualified.empty()) ownerMembers.emplace(member->name, qualified);
        }
        const sema::TypeSymbol* next = nullptr;
        for (const sema::TypeSymbol* base : type->baseTypes) {
            if (base && base->kind == ast::TypeDeclKind::Class) {
                next = base;
                break;
            }
        }
        type = next;
    }

    for (const auto& [node, symbol] : ctx.allExprSymbols()) {
        if (!node || !symbol || node->span.begin.line == 0) continue;
        const auto* id = dynamic_cast<const ast::IdentifierExpr*>(node);
        if (!id) continue;
        const std::size_t off = node->span.begin.offset;
        if (off < begin || off >= end) continue;
        if (id->name == "this" || id->name == "base") continue;
        if (auto* parameter = dynamic_cast<const sema::ParameterSymbol*>(symbol)) {
            auto it = std::find(params.begin(), params.end(), parameter);
            if (it != params.end()) {
                replacements[off] = "%" +
                    std::to_string(static_cast<std::size_t>(it - params.begin()));
                continue;
            }
        }
        if (auto* generic = dynamic_cast<const sema::GenericParamSymbol*>(symbol)) {
            auto it = genericByName.find(std::string(generic->name));
            if (it != genericByName.end()) {
                replacements[off] = "%" + std::to_string(it->second);
                continue;
            }
        }
        std::string qualified = qualifiedSymbolName(symbol, moduleName);
        if (!qualified.empty()) replacements[off] = std::move(qualified);
    }
    // MemberAccessExpr nodes do not have a separate member-token location in
    // the AST. For the outer nodes (the parser stamps their spans), locate the
    // member token in the exact `.`/`?.` token pair. Bare field references are
    // covered by the IdentifierExpr loop above; this adds declaration-qualified
    // spelling for the common explicit-receiver form without rewriting syntax.
    std::vector<const ast::MemberAccessExpr*> memberNodes;

    for (const auto& [node, symbol] : ctx.allExprSymbols()) {
        if (!node || !symbol) continue;
        auto* member = dynamic_cast<const ast::MemberAccessExpr*>(node);
        if (!member || member->span.begin.line == 0) continue;
        if (member->span.end.offset <= begin || member->span.begin.offset >= end)
            continue;
        memberNodes.push_back(member);
    }
    std::sort(memberNodes.begin(), memberNodes.end(),
              [](const auto* a, const auto* b) {
                  return a->span.begin.offset < b->span.begin.offset;
              });
    for (const auto* member : memberNodes) {
        sema::Symbol* symbol = ctx.exprSymbol(*member);
        if (!symbol) continue;
        std::string qualified = qualifiedSymbolName(symbol, moduleName);
        if (qualified.empty()) continue;
        for (std::size_t i = 1; i < tokens.size(); ++i) {
            if (tokens[i].offset < member->span.begin.offset ||
                tokens[i].offset >= member->span.end.offset ||
                tokens[i].token.text != member->member)
                continue;
            if (tokens[i - 1].token.text == "." ||
                tokens[i - 1].token.text == "?.") {
                replacements[tokens[i].offset] = qualified;
                break;
            }
        }
    }

    // For nested postfix nodes the parser intentionally leaves `span` empty
    // (the enclosing expression owns the stamped range). Use the resolved
    // member name as a second, ambiguity-safe lookup so `this._field` and
    // `Math.Abs(x)` receive the same declaration qualification even when they
    // occur below a binary/call node. If two declaring types expose the same
    // member spelling in this clause, leave that spelling unchanged rather than
    // guessing; the source-qualified outer node path remains available above.
    std::unordered_map<std::string, std::string> memberQualified;
    std::unordered_set<std::string> ambiguousMembers;
    auto rememberMember = [&](const ast::Expr* node, sema::Symbol* symbol,
                              std::string_view name) {
        if (!node || !symbol || name.empty()) return;
        if (node->span.begin.line != 0 &&
            (node->span.end.offset <= begin || node->span.begin.offset >= end))
            return;
        std::string qualified = qualifiedSymbolName(symbol, moduleName);
        if (qualified.empty()) return;
        auto [it, inserted] = memberQualified.emplace(std::string(name),
                                                       qualified);
        if (!inserted && it->second != qualified)
            ambiguousMembers.insert(std::string(name));
    };
    for (const auto& [node, symbol] : ctx.allExprSymbols()) {
        if (!node || !symbol) continue;
        if (auto* member = dynamic_cast<const ast::MemberAccessExpr*>(node))
            rememberMember(member, symbol, member->member);
        else if (auto* member =
                     dynamic_cast<const ast::NullCondMemberExpr*>(node))
            rememberMember(member, symbol, member->member);
    }

    std::string out;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (i) out.push_back(' ');
        auto it = replacements.find(tokens[i].offset);
        if (it != replacements.end()) {
            out += it->second;
            continue;
        }
        if (ownerType && tokens[i].token.kind == TokenKind::Identifier) {
            const bool bare = i == 0 ||
                (tokens[i - 1].token.text != "." &&
                 tokens[i - 1].token.text != "?.");
            const bool thisMember = i >= 2 &&
                (tokens[i - 1].token.text == "." ||
                 tokens[i - 1].token.text == "?.") &&
                (tokens[i - 2].token.text == "this" ||
                 tokens[i - 2].token.text == "base");
            if (bare || thisMember) {
                auto ownerIt = ownerMembers.find(
                    std::string(tokens[i].token.text));
                if (ownerIt != ownerMembers.end()) {
                    out += ownerIt->second;
                    continue;
                }
            }
        }
        if (i > 0 && (tokens[i - 1].token.text == "." ||
                      tokens[i - 1].token.text == "?.") &&
            tokens[i].token.kind == TokenKind::Identifier) {
            auto memberIt = memberQualified.find(
                std::string(tokens[i].token.text));
            if (memberIt != memberQualified.end() &&
                !ambiguousMembers.count(std::string(tokens[i].token.text))) {
                out += memberIt->second;
                continue;
            }
        }
        // Type-parameter occurrences inside `typeof`/`new` type syntax may not
        // have an Expr side-table entry. Positionalize those lexical names too,
        // but never a member suffix (`obj.T`) and never a keyword/literal.
        if (tokens[i].token.kind == TokenKind::Identifier &&
            (i == 0 || (tokens[i - 1].token.text != "." &&
                        tokens[i - 1].token.text != "?."))) {
            auto git = genericByName.find(std::string(tokens[i].token.text));
            if (git != genericByName.end()) {
                out += "%" + std::to_string(git->second);
                continue;
            }
        }
        out += std::string(tokens[i].token.text);
    }
    return out;
}

std::optional<std::int64_t> constantIntValue(
    const ast::Expr* e, const sema::SemaContext* ctx, int depth = 0) {
    if (!e || depth > 32) return std::nullopt;
    (void)ctx;
    if (auto* literal = dynamic_cast<const ast::IntLiteralExpr*>(e)) {
        char* end = nullptr;
        std::string text(literal->text);
        const long long value = std::strtoll(text.c_str(), &end, 0);
        if (end == text.c_str()) return std::nullopt;
        return static_cast<std::int64_t>(value);
    }
    if (auto* unary = dynamic_cast<const ast::UnaryExpr*>(e)) {
        auto value = constantIntValue(unary->operand.get(), ctx, depth + 1);
        if (!value) return std::nullopt;
        if (unary->op == "+") return *value;
        if (unary->op == "-") return -*value;
        if (unary->op == "~") return ~*value;
        return std::nullopt;
    }
    auto* binary = dynamic_cast<const ast::BinaryExpr*>(e);
    if (!binary) return std::nullopt;
    auto lhs = constantIntValue(binary->left.get(), ctx, depth + 1);
    auto rhs = constantIntValue(binary->right.get(), ctx, depth + 1);
    if (!lhs || !rhs) return std::nullopt;
    if (binary->op == "+") return *lhs + *rhs;
    if (binary->op == "-") return *lhs - *rhs;
    if (binary->op == "*") return *lhs * *rhs;
    if (binary->op == "/" && *rhs != 0) return *lhs / *rhs;
    if (binary->op == "mod" && *rhs != 0) return *lhs % *rhs;
    if (binary->op == "&") return *lhs & *rhs;
    if (binary->op == "|") return *lhs | *rhs;
    if (binary->op == "^") return *lhs ^ *rhs;
    if (binary->op == "<<") return *lhs << *rhs;
    if (binary->op == ">>") return *lhs >> *rhs;
    return std::nullopt;
}

std::optional<bool> constantBoolValue(const ast::Expr* e,
                                      const sema::SemaContext* ctx,
                                      int depth = 0) {
    if (!e || depth > 32) return std::nullopt;
    if (auto* literal = dynamic_cast<const ast::BoolLiteralExpr*>(e))
        return literal->value;
    if (auto* unary = dynamic_cast<const ast::UnaryExpr*>(e)) {
        if (unary->op == "not") {
            auto value = constantBoolValue(unary->operand.get(), ctx, depth + 1);
            if (value) return !*value;
        }
        return std::nullopt;
    }
    auto* binary = dynamic_cast<const ast::BinaryExpr*>(e);
    if (!binary) return std::nullopt;
    auto lhsBool = constantBoolValue(binary->left.get(), ctx, depth + 1);
    auto rhsBool = constantBoolValue(binary->right.get(), ctx, depth + 1);
    if (binary->op == "and" && lhsBool && rhsBool) return *lhsBool && *rhsBool;
    if (binary->op == "or" && lhsBool && rhsBool) return *lhsBool || *rhsBool;
    if ((binary->op == "=" || binary->op == "<>") && lhsBool && rhsBool)
        return binary->op == "=" ? *lhsBool == *rhsBool
                                   : *lhsBool != *rhsBool;

    auto lhsInt = constantIntValue(binary->left.get(), ctx, depth + 1);
    auto rhsInt = constantIntValue(binary->right.get(), ctx, depth + 1);
    if (!lhsInt || !rhsInt) return std::nullopt;
    if (binary->op == "=") return *lhsInt == *rhsInt;
    if (binary->op == "<>") return *lhsInt != *rhsInt;
    if (binary->op == "<") return *lhsInt < *rhsInt;
    if (binary->op == ">") return *lhsInt > *rhsInt;
    if (binary->op == "<=") return *lhsInt <= *rhsInt;
    if (binary->op == ">=") return *lhsInt >= *rhsInt;
    return std::nullopt;
}

MetaContractTier contractTier(const ast::ContractClause& clause,
                              const sema::SemaContext& ctx) {
    // §22.16: `static` demands proof. The v0.204 prover floor also records a
    // declaration-only constant-true clause as proven; opportunistic call-site
    // discharge is deliberately not consulted here.
    if (clause.isStatic) return MetaContractTier::Proven;
    if (auto value = constantBoolValue(clause.expr.get(), &ctx); value && *value)
        return MetaContractTier::Proven;
    return MetaContractTier::Checked;
}

MetaContractRecord makeContractRecord(const ast::ContractClause& clause,
                                      const sema::SemaContext& ctx,
                                      std::string_view source,
                                      const std::vector<sema::Symbol*>& params,
                                      const std::vector<sema::Symbol*>& generics,
                                      std::string_view moduleName,
                                      const sema::TypeSymbol* ownerType) {
    MetaContractRecord out;
    out.kind = clause.kind == ast::ContractClause::Kind::Requires
                   ? MetaContractKind::Requires
                   : MetaContractKind::Ensures;
    out.isStatic = clause.isStatic;
    out.tier = contractTier(clause, ctx);
    if (clause.expr)
        out.canonicalText = canonicalClauseText(
            *clause.expr, ctx, source, params, generics, moduleName, ownerType);
    return out;
}

std::vector<MetaContractRecord> convertContracts(
    const std::vector<ast::ContractClause>& clauses,
    const std::vector<ast::Param>& astParams,
    const std::vector<sema::Symbol*>& paramSymbols,
    const std::vector<sema::Symbol*>& genericSymbols,
    sema::SemaContext& ctx, std::string_view source,
    std::string_view moduleName, const sema::TypeSymbol* ownerType) {
    std::vector<MetaContractRecord> out;
    // §22.4: `when` is the shipped static-ensures family. It is emitted before
    // authored clauses because its source position is in the parameter list and
    // its desugared declaration precedes the post-signature clause region.
    for (std::size_t i = 0; i < astParams.size(); ++i) {
        const ast::Param& p = astParams[i];
        if (p.outNullPostcond == ast::OutNullWhen::None) continue;
        MetaContractRecord c;
        c.kind = MetaContractKind::Ensures;
        c.isStatic = true;
        c.tier = MetaContractTier::Proven;
        const char* relation =
            p.outNullPostcond == ast::OutNullWhen::WhenTrue ? "not result or "
                                                             : "result or ";
        c.canonicalText = std::string(relation) + "%" + std::to_string(i) +
                          " <> null";
        out.push_back(std::move(c));
    }
    for (const auto& clause : clauses)
        out.push_back(makeContractRecord(clause, ctx, source, paramSymbols,
                                         genericSymbols, moduleName, ownerType));
    return out;
}

MetaContractRecord convertInvariant(const ast::InvariantDecl& inv,
                                    const std::vector<sema::Symbol*>& generics,
                                    sema::SemaContext& ctx,
                                    std::string_view source,
                                    std::string_view moduleName,
                                    const sema::TypeSymbol* ownerType) {
    MetaContractRecord out;
    out.kind = MetaContractKind::Invariant;
    out.tier = MetaContractTier::Checked;
    if (inv.expr)
        out.canonicalText = canonicalClauseText(
            *inv.expr, ctx, source, {}, generics, moduleName, ownerType);
    return out;
}

void collectInvariants(const sema::TypeSymbol& type,
                       sema::SemaContext& ctx, std::string_view source,
                       std::string_view moduleName,
                       std::vector<MetaContractRecord>& out,
                       std::unordered_set<const sema::TypeSymbol*>& visiting) {
    if (!visiting.insert(&type).second) return;
    for (const sema::TypeSymbol* base : type.baseTypes) {
        if (base && base->kind == ast::TypeDeclKind::Class)
            collectInvariants(*base, ctx, source, moduleName, out, visiting);
    }
    // SEAM-DEBT: #3911 — the builder sees the local module's freshly-
    // parsed `type` AST (we are in the exporter, not a consumer of an
    // imported type), so the AST half is safe to read here.
    auto* td = dynamic_cast<const ast::TypeDecl*>(type.decl);
    if (td) {
        for (const auto& member : td->members) {
            auto* inv = dynamic_cast<const ast::InvariantDecl*>(member.get());
            if (!inv) continue;
            out.push_back(convertInvariant(*inv, type.genericParams, ctx, source,
                                           moduleName, &type));
        }
    } else {
        // Imported base classes have no AST in this compilation. Re-emit the
        // loader's side-table records so a local derived class's interface keeps
        // the required base-first invariant carriage.
        for (const auto& in : type.invariantContracts) {
            MetaContractRecord c;
            c.kind = static_cast<MetaContractKind>(in.kind);
            c.isStatic = in.isStatic;
            c.canonicalText = in.canonicalText;
            c.tier = static_cast<MetaContractTier>(in.tier);
            out.push_back(std::move(c));
        }
    }
    visiting.erase(&type);
}

std::vector<MetaContractRecord> typeInvariants(const sema::TypeSymbol& type,
                                               sema::SemaContext& ctx,
                                               std::string_view source,
                                               std::string_view moduleName) {
    std::vector<MetaContractRecord> out;
    std::unordered_set<const sema::TypeSymbol*> visiting;
    collectInvariants(type, ctx, source, moduleName, out, visiting);
    return out;
}

// --- §22 parameters ---------------------------------------------------------

MetaParam convertParam(const sema::ParameterSymbol& p, sema::SemaContext& ctx) {
    MetaParam mp;
    mp.name = std::string(p.name);
    mp.modifier = std::string(p.modifier);  // "", "ref", "out", "owned", ...
    // Prefer a context-supplied resolved type (§24 event-handler params),
    // else the resolved type of the syntactic annotation.
    if (p.resolvedDeclType != nullptr)
        mp.type = convertType(p.resolvedDeclType);
    else
        mp.type = convertAstType(p.declType, ctx);
    // §22.4 / §12.1 (#2392): carry the `when true`/`when false` out-
    // nullability postcondition so an importer can reconstruct
    // ParameterSymbol::outNullPostcond for an override-signature comparison
    // against this (possibly base) parameter. The `when` clause is ALSO
    // exported as a contract record (below, canonical text like
    // "not result or %0 <> null") — that is the §2.8.2 contract-record
    // mechanism for §22.16 proving/consumption, a distinct purpose from this
    // per-parameter field, which exists so the override-match check has a
    // structured value to compare rather than needing to parse contract text.
    mp.outNullWhen = static_cast<std::uint8_t>(p.outNullPostcond);
    // §22.5 default value (textual). The ast::Param carries the default
    // expression; the ParameterSymbol's `decl` is not the Param, so we read the
    // default from the owning declaration where available. We only have the
    // type node here, so defaults are filled from the member walk below.
    return mp;
}

std::vector<MetaParam> convertParams(const std::vector<sema::Symbol*>& params,
                                     sema::SemaContext& ctx) {
    std::vector<MetaParam> out;
    out.reserve(params.size());
    for (sema::Symbol* s : params) {
        if (auto* p = dynamic_cast<const sema::ParameterSymbol*>(s))
            out.push_back(convertParam(*p, ctx));
    }
    return out;
}

// Fill §22.5 default-value text on a converted parameter list from the AST
// Param list (the symbol list parallels the AST param list in order). The
// `ctx` is forwarded to `renderConstExpr` so the ctx-aware arms for
// `default(T)` and `:= C.K` const references (#3213, v0.254) can resolve the
// expression's symbol — the legacy sites that do not need resolution pass
// `nullptr` and see the old literal-only behavior.
//
// fix #10554 / #10559 (§22.5 / §15.4, v0.361): `channel` says whether this
// parameter list's importer can LOWER a collection literal. A METHOD
// parameter's list and an EXPLICIT CONSTRUCTOR parameter's list are
// `Lowerable` (their importer re-parses the text and lowers it against the
// formal's declared type); an OPERATOR's and an INDEXER's list are
// `ScalarOnly` (their importer folds the text as a scalar constant), so their
// wire text is byte-identical to the pre-fix one.
void fillParamDefaults(std::vector<MetaParam>& out,
                       const std::vector<ast::Param>& astParams,
                       sema::SemaContext* ctx,
                       DefaultTextChannel channel) {
    const std::size_t n = std::min(out.size(), astParams.size());
    for (std::size_t i = 0; i < n; ++i) {
        if (astParams[i].defaultValue) {
            out[i].hasDefault = true;
            out[i].defaultText =
                renderImportableDefaultText(astParams[i].defaultValue.get(),
                                             ctx, channel);
        }
    }
}

// --- §14 generic parameters -------------------------------------------------

// fix #8678 (§14.2, v0.361): re-express a bound that was copied VERBATIM from
// an overridden declaration in the OWNING class's type-parameter scope.
//
// An override that omits its `where` clause inherits the set of the nearest
// ancestor level that WRITES one (§14.2: "Omitting the `where` clauses is the
// recommended spelling and means exactly the inherited set"), and
// `materializeConstraintUpChain` (#5039 / #5075 / #5091) copies that clause
// onto the override's own `GenericParamSymbol::constraints` verbatim, in the
// scope of the WRITING method (`GenericParamConstraint::scopeMethod`) and its
// class (`scopeMethod->parent`). A class-level name in the bound is that
// class's type parameter, whatever name another level of
// the chain gives the same position: `class G<K>` over `class G2<K, V>: G<V>`
// over `class G3: G2<Num, Str2>` reads `where S: IBox<K>` written in `G` as
// `IBox<Str2>` in `G3`'s scope, not `IBox<Num>`.
//
// The substitution is therefore composed LEVEL BY LEVEL up the owner's base
// chain: each base clause maps the WRITING level's parameters positionally to
// that clause's arguments, and an argument is itself written in the level
// below it, so it is re-expressed through the map composed so far before the
// next level is entered. No level's map is ever looked up by a name that
// belongs to another level (the flat name-keyed map this replaces kept the
// NEAREST binding of a reused name, and rewrote the bound with the wrong
// level's). Breadth-first over every base clause (class and interfaces), so
// the first path reaching `scope` wins; it stops at 64 levels.
//
// Returns false when `scope` is not an ancestor of `owner` (nothing is known,
// so the bound is exported as written, the pre-fix behaviour).
bool ownerScopeSubstFor(const sema::TypeSymbol* owner,
                        const sema::TypeSymbol* scope, sema::SemaContext& ctx,
                        std::unordered_map<std::string_view, sema::TypeRef*>& out) {
    if (!owner || !scope || owner == scope) return false;
    struct Level {
        const sema::TypeSymbol* cls;
        // `cls`'s own type parameters, in the OWNER's scope. Empty for the
        // owner itself (identity).
        std::unordered_map<std::string_view, sema::TypeRef*> map;
    };
    std::vector<Level> queue{{owner, {}}};
    for (std::size_t i = 0; i < queue.size() && i < 64; ++i) {
        const sema::TypeSymbol* cls = queue[i].cls;
        const std::unordered_map<std::string_view, sema::TypeRef*> curMap =
            queue[i].map;
        for (std::size_t b = 0; b < cls->baseTypes.size(); ++b) {
            const sema::TypeSymbol* base = cls->baseTypes[b];
            if (!base) continue;
            const sema::TypeRef* bref =
                b < cls->baseTypeRefs.size() ? cls->baseTypeRefs[b] : nullptr;
            if (!bref) continue;
            std::unordered_map<std::string_view, sema::TypeRef*> next;
            for (std::size_t k = 0; k < base->genericParams.size() &&
                                     k < bref->genericArgs.size(); ++k) {
                auto* gp = dynamic_cast<const sema::GenericParamSymbol*>(
                    base->genericParams[k]);
                sema::TypeRef* arg = bref->genericArgs[k];
                if (!gp || !arg) continue;
                // The base clause's argument is written in `cls`'s scope;
                // `curMap` maps `cls`'s parameters into the owner's.
                if (!curMap.empty())
                    arg = sema::substituteGenericArgs(
                        arg, sema::SubstArgs{ctx, curMap});
                next[gp->name] = arg;
            }
            if (base == scope) {
                out = std::move(next);
                return true;
            }
            queue.push_back({base, std::move(next)});
        }
    }
    return false;
}

// fix #8678 fix-forward 2 (§14.2, v0.361): a bare reference to the exporting
// method's own type parameter `name`, the target of the positional method
// type-parameter rename below. The same shape as the resolver's own
// type-parameter TypeRef (and `ExprTC::typeParamTypeRef`): a Named ref with no
// declaration, an astNode carrying the name, and the `Param` binding, so
// `convertType` carries it as the bare name the importer resolves in the
// exporting method's scope. `name` views the parameter symbol's own storage,
// which outlives the compilation. The synthetic node is leaked on purpose, as
// a compiler's synthetic AST node lives for the whole compilation.
sema::TypeRef* methodTypeParamRef(sema::SemaContext& ctx,
                                  std::string_view name) {
    auto* qn = new ast::QualifiedName;
    qn->parts.push_back(name);
    auto* node = new ast::Type;
    node->kind = ast::TypeKind::Named;
    node->name.reset(qn);
    sema::TypeRef* tr = ctx.makeTypeRef();
    tr->kind = sema::TypeRef::Kind::Named;
    tr->declaration = nullptr;
    tr->astNode = node;
    tr->typeParam = sema::TypeRef::TypeParamBinding::Param;
    return tr;
}

// Convert a method's/type's generic parameters. Variance comes from the symbol;
// constraints (§14.2) come from the declaring AST node's GenericConstraints.
//
// `owner` — the class that OWNS the declaration (the scope the exported
// constraint set must be read in). It is null for a TYPE's own parameters
// (a class's `where` clause is written in the class's own scope) and set for
// a MEMBER's (an inherited constraint set is copied from the base's scope and
// must be re-expressed in the owner's — fix #8678).
//
// fix #7094 (§17.11 / §2.8.2 clause 2, v0.343): `requiresDefault`
// is the OWNING generic's set of type parameters whose substitution must have
// a well-defined `default` value — the §17.11 obligation the owning body
// creates (directly, by taking `default(T)`, or through a chain that ends in
// a `default(T)`). The set comes from the owning module's own typecheck
// (`SemaContext::unconstrainedDefaultParamsOfOwner`, keyed by the owning
// declaration). It is shipped so the importer can reach the SAME verdict the
// same-module typechecker reaches at the instantiation site.
std::vector<MetaGenericParam> convertGenericParams(
    const std::vector<sema::Symbol*>& gps,
    const std::vector<ast::GenericConstraint>& constraints,
    sema::SemaContext& ctx,
    const std::vector<std::string>* requiresDefault = nullptr,
    const std::vector<std::string>* requiresBorrowFree = nullptr,
    const sema::TypeSymbol* owner = nullptr) {
    std::vector<MetaGenericParam> out;
    out.reserve(gps.size());
    for (sema::Symbol* s : gps) {
        auto* gp = dynamic_cast<const sema::GenericParamSymbol*>(s);
        if (gp == nullptr) continue;
        MetaGenericParam mg;
        mg.name = std::string(gp->name);
        mg.variance = std::string(gp->variance);  // "", "in", "out"
        // fix #7094 (§17.11, v0.343): the §17.11 obligation rides
        // the parameter it constrains.
        if (requiresDefault)
            for (const std::string& r : *requiresDefault)
                if (r == mg.name) {
                    mg.requiresWellDefinedDefault = true;
                    break;
                }
        // fix #9293 fix-forward 2 (§9.4, §28.14, v0.361): the §28.14
        // receiver-capture requirement the ownership pass published for this
        // record (sema/ScopedReceiverRequirement.hpp).
        if (requiresBorrowFree)
            for (const std::string& r : *requiresBorrowFree)
                if (r == mg.name) {
                    mg.requiresBorrowFreeReceiver = true;
                    break;
                }
        // §14.2: gather constraints whose `where T:` parameter matches.
        bool hasAstConstraint = false;
        for (const ast::GenericConstraint& gc : constraints) {
            if (gc.typeParam != gp->name) continue;
            hasAstConstraint = true;
            for (const ast::ConstraintItem& ci : gc.items) {
                if (ci.kind == "type" && ci.typeArg) {
                    mg.constraintTypes.push_back(convertAstType(ci.typeArg.get(),
                                                                ctx));
                } else if (!ci.kind.empty()) {
                    mg.specialConstraints.emplace_back(ci.kind);  // class/value/new/...
                }
            }
            if (!gc.modifierConstraint.empty())
                mg.specialConstraints.emplace_back(gc.modifierConstraint);
        }
        // fix #5076 (§14.2, v0.307): an override that omits its `where` clause
        // (§14.2's recommended spelling) has an empty `md->genericConstraints`
        // AST list, but `checkOverrideSignatureMatch` already materialized the
        // inherited constraint set into `gp->constraints`.  When the AST gave
        // nothing, fall back to the symbol's materialized set so the metadata
        // writer exports the full constraint set rather than an empty one.
        if (!hasAstConstraint && !gp->constraints.empty()) {
            for (const auto& c : gp->constraints) {
                if (c.kind == "type") {
                    // c.astBound is set for a same-module override.
                    // c.importedBound is set for a cross-module override.
                    //
                    // fix #8678 (§14.2, v0.361): the materialized set is
                    // copied VERBATIM from the scope of the class that WRITES
                    // the clause (`c.scopeMethod`), so before it crosses the
                    // artifact boundary the bound is re-expressed in the
                    // OWNING class's scope, one base clause at a time
                    // (`ownerScopeSubstFor`). Otherwise the exported bound
                    // names a parameter of another class, and the importer
                    // either cannot resolve it (a violating type argument is
                    // admitted) or binds it to a same-named parameter of a
                    // different level (a legal argument is rejected).
                    //
                    // fix #8678 fix-forward 2 (§14.2, v0.361): the bound is
                    // written in the scope of the writing METHOD, so its own
                    // type parameters are renamed too, positionally, to the
                    // exporting method's (`gps`): §14.2 reads the inherited
                    // set "under ... the overridden base's substitution, its
                    // method type parameters renamed positionally". Without
                    // the rename the exported bound kept the writer's method
                    // parameter name (`T` of `Repo<K>.Max<T> where T:
                    // IComparable<T>`), and the importer resolved that stray
                    // `T` in the exporting class's scope, where `class
                    // Mid<T>: Repo<T>` makes it the CLASS parameter: a legal
                    // `d.Max("s")` read the bound as `IComparable<int>` and
                    // was rejected. Both maps go into ONE substitution, so a
                    // name is rewritten once: the writer's class and method
                    // parameters never share a name (§14.1 *Type-parameter
                    // names*), and a value of one map may be a key of the
                    // other (`Mid<S>: G<S>` over `Y<S> where S: IBox<S>`
                    // renamed to `Y<R>`).
                    sema::TypeRef* bound = nullptr;
                    if (c.astBound) bound = ctx.resolvedType(*c.astBound);
                    else if (c.importedBound) bound = c.importedBound;
                    if (bound && c.scopeMethod) {
                        std::unordered_map<std::string_view, sema::TypeRef*>
                            toOwner;
                        if (!ownerScopeSubstFor(owner, c.scopeMethod->parent,
                                                ctx, toOwner))
                            toOwner.clear();
                        const auto& wgps = c.scopeMethod->genericParams;
                        if (wgps.size() == gps.size()) {
                            for (std::size_t k = 0; k < wgps.size(); ++k) {
                                auto* wgp =
                                    dynamic_cast<const sema::GenericParamSymbol*>(
                                        wgps[k]);
                                auto* ogp =
                                    dynamic_cast<const sema::GenericParamSymbol*>(
                                        gps[k]);
                                if (!wgp || !ogp || wgp->name.empty() ||
                                    ogp->name.empty())
                                    continue;
                                // A method parameter shadows a same-named
                                // class one (§2.7), so its entry replaces a
                                // class entry; an unrenamed one maps to itself.
                                if (wgp->name == ogp->name)
                                    toOwner.erase(wgp->name);
                                else
                                    toOwner[wgp->name] =
                                        methodTypeParamRef(ctx, ogp->name);
                            }
                        }
                        if (!toOwner.empty())
                            bound = sema::substituteGenericArgs(
                                bound, sema::SubstArgs{ctx, toOwner});
                    }
                    if (bound) mg.constraintTypes.push_back(convertType(bound));
                } else {
                    mg.specialConstraints.emplace_back(c.kind);
                }
            }
        }
        out.push_back(std::move(mg));
    }
    return out;
}

// --- members ----------------------------------------------------------------

// Forward declaration — defined after appendEnumConstants (§11.3, issue #502):
// convertMember needs to call convertTypeDecl for nested types.
MetaTypeDecl convertTypeDecl(const sema::TypeSymbol& t, sema::SemaContext& ctx,
                              std::string_view source);

// Convert a single exported member. Returns false to skip (kind not part of the
// exported surface — e.g. a destructor, which §13.3 notes is not user-callable;
// its public face is Dispose()).
// `isGenericType` — true when the owning type has generic parameters (§14);
// only then are ctor/dtor body texts extracted for Foundation C.
// `wantPropertyBodyText` — true for extension property members (#2583/#3362,
// §26.3 / §26.5 step 2 / §2.8.3): an extension property has NO exported
// `bz$ext$<T>$<P>$propget` symbol — there is no per-(target,prop) external
// ABI the way a CLASS property's `bz$<Class>$<P>$propget` exists (§23,
// pre-existing). The local-side story `computedGetterOf` reaches the body
// in the importer's fresh sema context via `ps->decl`; for a CROSS-MODULE
// extension property the importer has no local body, so the body must
// ride the wire (the `propertyBodyText` channel already used by generic
// class properties by #2893) and the importer must re-parse + attach —
// exactly the same shape as the generic-class property body carriage, but
// gated on "this is an extension property" rather than "the owning class
// is generic". Default false preserves every existing call site.
bool convertMember(const sema::MemberSymbol& m, bool inInterface,
                   sema::SemaContext& ctx, MetaMember& out,
                   bool isGenericType, std::string_view source,
                   bool wantPropertyBodyText = false) {
    out.visibility = toMetaVisibility(m.visibility, inInterface);
    out.modifiers = toStrings(m.modifiers);
    out.isPure = hasModifier(m.modifiers, "pure");
    out.name = std::string(m.name);
    // fix #3140 (§9.8, family F2 of umbrella #3152): the member's `serialized`
    // clause, taken from the SYMBOL rather than re-derived from whichever AST
    // node this member happens to have. SymbolCollection already resolved it
    // once, from `ast::Param::serialized` for a §9.1 positional field and
    // `ast::PropertyDecl::serialized` for an auto-property — the only two
    // storage-bearing sites the A.4 grammar admits it on — so reading the symbol
    // is what keeps the exported wire contract and the local emitters answering
    // from one place. (An EnumConstant's rename rides `enumWireName`, family F4,
    // and is filled where the constant is converted.)
    out.serializedSkip     = m.serializedSkip;
    out.serializedOptional = m.serializedOptional;
    out.serializedWireName = std::string(m.serializedWireName);
    // §9.2 "The `equality skip` clause" (v0.307; follow-up to fix #4643):
    // §9.2 says "the artifact interface ([§2.8.2]) carries the clause exactly
    // as it carries `serialized` clauses", so it is exported the same way and
    // from the same place — the SYMBOL, which SymbolCollection filled from
    // whichever of the three storage-bearing AST hosts this member has
    // (positional field, auto-property, explicit field). Re-deriving it from
    // `m.decl` here would miss the positional case outright, whose `decl` is
    // the owning TypeDecl.
    out.equalitySkip = m.equalitySkip;

    if (auto* fd = dynamic_cast<const ast::FieldDecl*>(m.decl)) {
        out.kind = MetaMemberKind::Field;
        out.type = convertAstType(fd->type.get(), ctx);
        // §2.5 / §22.8 (issue #328 FINDING [7]): carry an INSTANCE field's
        // constant-foldable initializer textually so the importer can replay it
        // during cross-module construction (step 2 of §22.8). The single-module
        // path emits the initializer at the `new` site; the importer has no AST,
        // so a foldable initializer crosses the boundary via this text (mirrors
        // the §22.12 const valueText path). renderConstExpr returns "" for a
        // non-foldable initializer (`new Array()`, `DateTime.Now`, an expression
        // referencing other members) — that initializer does NOT cross the
        // boundary and is a documented limitation.
        //
        // Static fields of a NON-generic type are exported as EXTERNAL storage
        // globals (their initializer runs once in the DECLARING module's own
        // compilation, §22.12 rule 1), so they need no textual carriage here —
        // no other compilation ever needs to run that initializer.
        //
        // §2.8.2 clause 2 / §22.12 rule 1 / §22.13 (#2351): a GENERIC type's
        // static field is different — each consumer's compilation independently
        // monomorphizes its OWN copy of the per-instantiation static state
        // (#1513's LinkOnceODR-shared cell), and the exporting module's own
        // compilation never itself instantiates every consumer's type
        // arguments, so it cannot run the initializer on the consumer's behalf.
        // §2.8.2 clause 2 requires "an external instantiation behaves
        // identically to a same-module instantiation of the same generic at
        // the same arguments" — so the initializer EXPRESSION source text must
        // cross the boundary (mirrors ctorBodyText/methodBodyText) for the
        // importer to reconstruct and run it. See fieldInitText's doc comment
        // (ModuleMetadata.hpp) for the wire shape.
        bool isStaticField = false;
        for (auto mod : m.modifiers)
            if (mod == "static") isStaticField = true;
        if (!isStaticField && fd->initializer) {
            out.valueText = renderConstExpr(fd->initializer.get());
        }
        // fix #2860 (§2.8.2 "No restrictions beyond visibility" / §22.8 step 2,
        // v0.240): also carry a GENERIC type's INSTANCE field initializer text.
        // A non-generic public class replays every instance field initializer
        // through its exported `bz$<Type>$init` (#328 FINDING [7]), so the
        // `valueText` fold is only a shortcut there. A GENERIC class exports no
        // such symbol — the importer monomorphizes construction — so an
        // initializer `valueText` cannot render (`new Cell()`, `[1,2,3]`, a
        // reference to another member) reaches the consumer as NOTHING, and the
        // field is silently left at its §7.9 default: a non-nullable `owned`
        // field parked on the null watermark. §2.8.2 requires an implementation
        // "unable to carry some body shape in its interface format" to "reject
        // the export, or the import, with a diagnostic naming the shape"; this
        // text is what lets the IMPORT side name the shape at the construction
        // site (SemaContext::importedInstanceFieldInitText → emitOwnFieldInit)
        // instead of shipping the silent default. It is emitted for EVERY
        // generic instance-field initializer, foldable or not, so the consumer's
        // test is the category-blind "did a value actually reach the slot?"
        // rather than a guess about which initializer shapes fold.
        //
        // fix #3723 (§9.1 / §9.2 / §22.8 / §2.8.2, v0.286): widen the gate to
        // `(isGenericType || Record)`, exactly mirroring the ConstructorSymbol
        // branch's `ctorBodyText` gate below (fix #2525) — a RECORD, generic
        // or NOT, has "no cross-module call of any kind to replay a field
        // initializer through" (issue #3723's own words, echoing #2525's
        // rationale for ctorBodyText): §9.1/§9.2 record construction is
        // lowered INLINE BY VALUE at the `new` site, so there is no
        // `bz$<Type>$init` a non-generic record could export for the field
        // branch's own comment above to point to (that mechanism exists only
        // for classes). A non-generic CLASS is deliberately left OUT of this
        // widening — its `bz$<Type>$init` already replays every instance
        // field initializer, foldable or not, so adding text carriage here
        // would be inert data with no consumer (`buildRecordValue`, the sole
        // reader of `fieldInitText` for a non-generic type, is record-only —
        // see LlvmBackend_Exprs2.cpp).
        // fix #3723 review follow-up: a non-generic record's STATIC field
        // must stay on the "external storage global" path the comment two
        // paragraphs up documents — its initializer runs ONCE in the
        // declaring module's own compilation (§22.12 rule 1) and needs no
        // textual carriage. Unlike an INSTANCE field, a record has nothing
        // "inline by value" to reconstruct for a static: the static cell
        // lives at one process-wide address regardless of how many modules
        // import it. Populating fieldInitText for a non-reconstructible
        // static initializer (e.g. one that calls an `internal` sibling)
        // made ModuleLoader.cpp's parseAndAttachFieldInit take its
        // isStatic=true reject path — turning a program that compiled and
        // ran correctly via the external-global mechanism into a hard
        // §2.8.2 import-time reject. A GENERIC type's static field is the
        // opposite case (already excluded from `valueText` above via the
        // same `isStaticField` flag) — #2860/#2871 established that each
        // generic instantiation needs its OWN replayed static-field text
        // (#1513's per-instantiation cell), so `isGenericType` must keep
        // carrying it regardless of `isStaticField`; only the newly-added
        // `isRecordType` arm needs the exclusion.
        const bool isRecordType =
            m.parent && m.parent->kind == ast::TypeDeclKind::Record;
        if ((isGenericType || (isRecordType && !isStaticField)) &&
            fd->initializer && !source.empty()) {
            const ast::Expr* init = fd->initializer.get();
            if (init->span.begin.offset < init->span.end.offset &&
                init->span.end.offset <= source.size()) {
                out.fieldInitText = std::string(
                    source.substr(init->span.begin.offset,
                                  init->span.end.offset -
                                      init->span.begin.offset));
            }
        }
        return true;
    }
    // §9.1 positional record field — the FieldSymbol's decl is the TypeDecl and
    // the type lives on posParam.
    if (auto* fs = dynamic_cast<const sema::FieldSymbol*>(&m)) {
        if (fs->posParam != nullptr) {
            out.kind = MetaMemberKind::Field;
            out.type = convertAstType(fs->posParam->type.get(), ctx);
            // fix #2516 (§9.2/§9.3/§2.8.3 rule 4): carry the positional vs
            // body distinction across the wire — see isPositional's field
            // comment in ModuleMetadata.hpp.
            out.isPositional = true;
            // fix #3164 (§22.10 "`owned` parameters and capture" / §22.3 /
            // §2.8.3 rule 4, v0.254): a §22.10 primary-constructor parameter's
            // `owned` marker. It rides `ast::Param::modifier` and NOWHERE else
            // — `SymbolCollection::collectTypeDecl` builds the positional
            // FieldSymbol without copying it — so `out.modifiers` (assigned
            // from `m.modifiers` at the top of this function) was empty for
            // every positional field and the marker reached the wire from
            // neither side. An importer therefore saw EVERY imported primary-
            // constructor parameter as a borrow: `CalleeFormals::modifier()`
            // (Ownership_impl.hpp) could only answer "", so
            // `new ImportedC(owned r)` drew the spurious "this parameter
            // position does not take ownership" §22.3 reject while the
            // unmarked `new ImportedC(r)` recorded no transfer at all — the
            // #2659 double-free shape, one module further out.
            //
            // Only `owned` can appear here: §22.10 admits plain and `owned`
            // parameters only, and the parser rejects `ref`/`out`/`out owned`/
            // `scoped` at the primary-ctor parameter list (Parser_Decls.cpp),
            // so a well-formed program never reaches this line with anything
            // else. Filtering to `owned` rather than copying the string
            // verbatim keeps that guarantee local to this line instead of
            // resting on a check three files away, and keeps the set of
            // modifiers an imported positional field can carry ENUMERABLE —
            // see the commit message for the reader-by-reader diff.
            //
            // A RECORD's positional field cannot reach this at all:
            // `parsePositionalFieldList` admits no modifiers (Appendix A.3
            // `PositionalField ::= Identifier ":" Type SerializedClause?
            // EqualityClause?`), which is §28.5's "Records may not have `owned`
            // fields" enforced syntactically. Measured: `record R(owned h: T)`
            // is a PARSE error, so this is a class-primary-constructor-only
            // carriage.
            if (fs->posParam->modifier == "owned")
                out.modifiers.emplace_back("owned");
            // fix #3221 (§22.10 "primary-constructor parameters and capture"
            // / §9.8 / §2.8.3 rule 4, v0.254): a §22.10 primary-ctor
            // parameter that is referenced in a body position (ExprTypecheck
            // sets `fs->posParamBodyRef`) is captured into a synthetic private
            // instance field of the same name (#2325's capture enumeration).
            // That synthetic field IS §22.8 instance storage, so the importer's
            // `isInstanceFieldStorageSymbol` predicate (the FIELD twin of
            // `isAutoPropertyStorageSymbol`, fix #3182) must count it — which
            // asks `fs->posParamBodyRef`. Without this bit the importer
            // answers FALSE on every imported captured parameter, and an
            // imported base whose only storage is a captured primary-ctor
            // parameter slips past #2364's base-with-storage guard exactly
            // the way a plain body field did before #3152/#3182. MEASURED on
            // `226aca1`: a `class Base(v: int); public property V: int => v;
            // end Base;` base imported by a derived `class D: Base,
            // ISerializable, IDeserializable` COMPILED AND RAN (exit 9) while
            // its character-identical single-module twin was rejected with
            // #2364. The carriage mirrors isPositional (#2516, the 17th
            // scalar) — the same "the loader already reconstructs posParam,
            // just bridge the bit" mechanism.
            //
            // Records cannot reach this: their positional fields carry no
            // modifiers AND no body references — `record R(x: int)` declares
            // `x` only in the parameter list, never in a body, so the local
            // `posParamBodyRef` stays false; even if it were ever true,
            // records have no instance fields beyond the positional ones, so
            // the answer is structurally the same. Measured: `record
            // R(v: int)` local compilation emits `posParamBodyRef = false`.
            out.posParamBodyRef = fs->posParamBodyRef;
            // fix #3202 (§22.10 "primary constructors" / §22.5 "Optional
            // parameters and named arguments" / §2.8.3 rule 4, v0.254):
            // carry the positional-parameter's default-value expression
            // textually. `parsePositionalFieldList` admits no default syntax
            // (A.3 `PositionalField ::= Identifier ":" Type SerializedClause?
            // EqualityClause?`), so a RECORD cannot reach this line — §28.5's
            // "records may not have owned fields" and §9.1's no-defaults
            // rule are enforced together at the grammar. Only a §22.10
            // CLASS's primary parameter carries a default. `renderConstExpr`
            // returns "" for a non-foldable default (an arbitrary call,
            // `new T()` against a non-trivial-dispose class, anything that
            // isn't a literal/`default(T)`/const reference per #3213); that
            // empty text is the exact "no default" reading the loader and
            // the codegen default arm both treat as "required", which is
            // the safe direction: a default the exporter could not render
            // is a default the importer cannot materialize, so an under-
            // supplied `new` continues to surface the §22.5 reject rather
            // than passing a wrong-value zero. Same machinery
            // `fillParamDefaults` uses for method parameters; the
            // positional arm simply did not reach it.
            //
            // fix #10536 (§22.10 / §22.5 / §15.4, v0.361): the
            // COLLECTION-LITERAL default now travels too.
            // `renderImportableDefaultText` is `renderConstExpr` plus the
            // collection-literal arm, so a scalar default's text is
            // byte-identical to the pre-fix one and a collection-literal
            // default renders as the literal AS WRITTEN — which the importer
            // re-parses and lowers against the parameter's declared type,
            // exactly as the defining module lowered its own literal (§15.4,
            // §22.5 "Where a default is evaluated"). Before this, the text
            // was "" for that shape, so the importer had no default to
            // materialize and the §22.8 step-0 slot kept its calloc zero —
            // the imported class's construction observed an EMPTY collection
            // where the same-module twin observed `[1, 2, 3]`.
            if (fs->posParam && fs->posParam->defaultValue)
                out.posParamDefaultText = renderImportableDefaultText(
                    fs->posParam->defaultValue.get(), &ctx,
                    DefaultTextChannel::Lowerable);
            // fix #10560 (§22.10 / §22.5 / §2.8.2, v0.361): the default's
            // SOURCE TEXT, for the defaults the FOLDED form cannot express.
            //
            // `renderImportableDefaultText` renders a default only when it
            // folds to a constant (a literal, `default(T)`, a folded const
            // reference) or is a collection literal whose ELEMENTS are
            // literal values. §22.5 "Permitted default-value expressions"
            // admits more than that — "call static methods", "read other
            // static state", "read other parameters appearing earlier in the
            // same parameter list" — and every one of those renders "" here.
            // The empty text was indistinguishable from "this parameter has
            // NO default": the importer read the parameter as REQUIRED (a
            // false §22.5 reject, issue #10560's row 4) and, where the
            // omission was admitted, the §22.8 step-0 slot kept its calloc
            // zero (a SILENT wrong value, rows 1 and 2).
            //
            // So the default AS WRITTEN travels too, and the importer
            // re-parses it in a synthetic re-declaration of the class and
            // LOWERS the resolved expression against the parameter's declared
            // type — exactly as the defining module lowered its own default
            // (§22.5 "Where a default is evaluated" lets the importer
            // evaluate it "by code generated at the call site against the
            // callee's signature"; §22.5 "Evaluation timing" makes it FRESH
            // per call).
            //
            // The SOURCE TEXT is the default's own span out of the module's
            // source — the same extraction `fieldInitText` uses for a
            // generic class's instance-field initializer (#2860), so the
            // carriage is the verbatim expression the exporter's own
            // compiler lowered.
            //
            // Emitted ONLY when the folded form is empty, so a module whose
            // primary parameters carry only foldable defaults is
            // byte-identical to before this fix, and the two channels never
            // both answer for one default.
            if (out.posParamDefaultText.empty() && !source.empty() &&
                fs->posParam && fs->posParam->defaultValue) {
                const ast::Expr* dv = fs->posParam->defaultValue.get();
                if (dv->span.begin.offset < dv->span.end.offset &&
                    dv->span.end.offset <= source.size()) {
                    out.posParamDefaultSourceText = std::string(
                        source.substr(dv->span.begin.offset,
                                      dv->span.end.offset -
                                          dv->span.begin.offset));
                }
            }
            return true;
        }
    }
    if (auto* meth = dynamic_cast<const sema::MethodSymbol*>(&m)) {
        out.kind = MetaMemberKind::Method;
        out.isOperator = meth->isOperator;
        // fix-forward #9457 (§22.3 / §28.3 / §28.9, v0.360): ship the
        // method's OWN store-discipline choice — the mask of the formals for
        // which the callee-side store takes the aliased slot's own reference.
        // The importer cannot see this module's method bodies, so it cannot
        // work the choice out for itself; and §22.3's copy-in / copy-out
        // bracket must mirror it exactly (§28.9: one reference in, one out) —
        // a disagreement is a refcount soundness bug (the non-author review
        // of 4f4a34741 measured an imported callee aborting with "refcount
        // over-release" where the base was clean).
        //
        // The mask is the CODEGEN's answer (`closureRefParamStoreMask`),
        // published on the narrow side channel while the body was emitted —
        // the one decision, asked once, on both sides.
        out.refParamStoreMask = refstore::maskOf(meth);
        // fix #9589 (§25 / §28.3 / §28.9, v0.360): ship the method's
        // by-value parameter non-escape verdict the same way — the codegen
        // computed it with the analysis the local path uses, while this
        // module's bodies were visible, and the importer (which cannot see
        // them) reads it back to release the argument it passed.
        out.valueParamNonEscapeMask = refstore::nonEscapeMaskOf(meth);
        // fix #10730 (§9 "Value receivers are borrows" / §28.3 / §28.9,
        // v0.361): ship the member's own RECEIVER verdict the same way — the
        // codegen computed it with the analysis the local path uses
        // (`Emitter::isCalleeValueReceiverNonEscaping`), while this module's
        // bodies were visible, and the importer (which cannot see them) reads
        // it back to release the argument it passed for a member call on a
        // by-value record parameter.
        out.receiverNonEscaping = refstore::receiverNonEscapeOf(meth);
        if (auto* md = dynamic_cast<const ast::MethodDecl*>(m.decl)) {
            out.isPure = hasModifier(md->modifiers, "pure");
            out.type = convertAstType(md->returnType.get(), ctx);
            out.returnOwned = md->returnOwned;
            out.genericParams = convertGenericParams(
                meth->genericParams, md->genericConstraints, ctx,
                // fix #7095 (§17.11 / §2.8.2 clause 2, v0.343): the §17.11
                // obligation this method's OWN body creates for its own type
                // parameters — the direct `default(T)` uses and the DERIVED
                // chain uses alike. The owner key is the method's
                // `ast::MethodDecl`, the key the exporting module's
                // typecheck records both against.
                ctx.unconstrainedDefaultParamsOfOwner(md),
                /*requiresBorrowFree=*/nullptr,
                // fix #8678 (§14.2, v0.361): the OWNING class — the scope an
                // INHERITED constraint set must be re-expressed in before it
                // is exported (the class-level substitution of the ancestors'
                // parameters).
                meth->parent);
            out.params = convertParams(meth->params, ctx);
            // fix #10554 (§22.5 / §15.4, v0.361): a METHOD parameter's default
            // is a `Lowerable` channel — the importer re-parses a
            // collection-literal default's text and lowers it against the
            // formal's declared type (`Emitter::importedDefaultArgValue`).
            fillParamDefaults(out.params, md->params, &ctx,
                              DefaultTextChannel::Lowerable);
            std::vector<sema::Symbol*> contractGenerics;
            if (meth->parent) {
                contractGenerics.insert(contractGenerics.end(),
                                        meth->parent->genericParams.begin(),
                                        meth->parent->genericParams.end());
            }
            contractGenerics.insert(contractGenerics.end(),
                                    meth->genericParams.begin(),
                                    meth->genericParams.end());
            out.contracts = convertContracts(
                md->contractClauses, md->params, meth->params,
                contractGenerics, ctx, source, moduleNameFor(ctx),
                meth->parent);
            // §14.1 / #783: for a GENERIC class, export the full method
            // declaration source text (extracted via the AST span stamped by
            // parseMethodDeclBody) so the importer can re-parse and monomorphize
            // it per instantiation with genericSubst_ active — the same
            // mechanism ctorBodyText uses for constructors. Only block/expression
            // bodies have a span (abstract methods have no body to inline; an
            // operator goes down the OperatorDecl arm). Skip when the span is
            // absent/degenerate (the importer then keeps the §14.1/#783 gate).
            //
            // fix #3645 (§9.7 / §28.9 / §2.8.3 rule 4, v0.286): for a
            // NON-GENERIC class method whose return type is a record class
            // (the imported twin of the local fresh-record-factory shape),
            // ALSO ship the body — the importer re-parses it and attaches a
            // fresh ast::MethodDecl, so the existing body-walk proof
            // `isProvablyFreshRecordFactoryMethod` (LlvmBackend_Setup.cpp) can
            // verify the callee returns `new Pt(...)` and admit the imported
            // twin. Without this, every imported record-returning factory's
            // `ms->decl` is null, the body walk early-returns false, and the
            // scope-end `recordStringFields` Disposal at LlvmBackend_Disposal
            // never registers for the consumer's
            // `var p := Lib.Maker.Make(i)` — measured 8290 B / 400
            // allocations over 200 iterations at the consumer side
            // (#3621's repro, verbatim). The body walk IS the sound gate —
            // a borrow-returning method
            // (`static f(s: string, i: int): Pt => _cache[i]`) is
            // REJECTED by `isFreshRecordConstructionOfExactType` because
            // its body is not `new Pt(...)`, exactly the
            // #2448 UAF class this fix is meant to NOT re-admit. The
            // narrow codegen-only signature-only admission
            // (`isProvablyFreshImportedRecordFactoryMethod_`) is strictly
            // weaker than this body walk — the structural fix supersedes it.
            // Per §2.5 / §2.8.3 the gate is the return type is a Named
            // record class (the same `ctx.resolvedType(...)` the body walk
            // consumes).
            const sema::TypeRef* retMd = md->returnType
                ? ctx.resolvedType(*md->returnType) : nullptr;
            const bool methodReturnsRecord =
                retMd && retMd->kind == sema::TypeRef::Kind::Named &&
                retMd->declaration &&
                retMd->declaration->kind == ast::TypeDeclKind::Record;
            // fix #3645 scope-narrow (the #1937 sibling, v0.286): the
            // record-return widening ONLY ships for a method that is itself
            // non-generic. A GENERIC method on a NON-GENERIC class is the
            // #1937 case — rejected by the §14.1/#1937 sema gate at
            // ExprTypecheck_Calls.cpp:3585, which keys on
            // `!md && ctx_.isImported(ms)`. Attaching a MethodDecl here
            // would set `ms->decl` non-null, silently bypass the gate,
            // and rely on codegen-side `needsInline` to monomorphize the
            // body — the broader #1937/#428 monomorphization fix is a
            // SEPARATE work item, so we deliberately leave the gate in
            // force and skip the wire carriage for that shape. The
            // canonical #3645 case (`Maker.Make(n: int): Pt => new Pt(...)`
            // — non-generic method, non-generic class, return type is a
            // non-parametric record) IS shipped.
            const bool isNonGenericClassRecordReturn =
                methodReturnsRecord && md->genericParams.empty();
            // fix #4600 (§14.5 phase 3 / §14.1 / §2.8.3 rule 2, v0.307): the
            // ONE generic-method shape the scope-narrow above leaves silently
            // miscompiling — see `isReturnOnlyGenericMethod`'s header for the
            // measurement and for why the #1937 and #1943 shapes are excluded
            // rather than swept in. Ships for a generic method on a generic
            // class too, where `isGenericType` already shipped it.
            const bool isReturnOnlyGeneric = isReturnOnlyGenericMethod(*md);
            // fix #5009 (§14.1 / §14.2, v0.307): a generic method whose own
            // type parameter carries a type or `new()` bound — its placeholder
            // template silently returns zero; see
            // `isConstraintUsingGenericMethod`'s header.
            // An interface member dispatches through the itable, so it is
            // excluded like a virtual method (fix-forward 3, see the header).
            const bool isConstraintUsingGeneric =
                !(m.parent &&
                  m.parent->kind == ast::TypeDeclKind::Interface) &&
                isConstraintUsingGenericMethod(*md, ctx);
            const bool isUnmentionedParam =
                !(m.parent &&
                  m.parent->kind == ast::TypeDeclKind::Interface) &&
                !hasModifier(md->modifiers, "abstract") &&
                hasUnmentionedGenericParam(*md);
            if ((isGenericType || isNonGenericClassRecordReturn ||
                 isReturnOnlyGeneric || isConstraintUsingGeneric ||
                 isUnmentionedParam) &&
                !source.empty() &&
                md->span.begin.offset < md->span.end.offset &&
                md->span.end.offset <= source.size()) {
                out.methodBodyText = std::string(
                    source.substr(md->span.begin.offset,
                                  md->span.end.offset - md->span.begin.offset));
            }
        } else if (auto* od = dynamic_cast<const ast::OperatorDecl*>(m.decl)) {
            // §25 operator overload.
            out.isPure = od->isPure;
            out.type = convertAstType(od->returnType.get(), ctx);
            out.returnOwned = od->returnOwned;
            out.params = convertParams(meth->params, ctx);
            // fix #10554 (§22.5 / §15.4, v0.361): the OPERATOR channel keeps
            // `ScalarOnly` — its importer folds the default text as a scalar
            // constant, so a collection-literal default renders exactly as it
            // did before this fix (the empty text, i.e. "not materializable").
            fillParamDefaults(out.params, od->params, &ctx,
                              DefaultTextChannel::ScalarOnly);
            // fix #3226 (§25 / §14.1, v0.254): for a GENERIC record/class with
            // an operator whose RETURN TYPE IS A RECORD (the umbrella #3152 F6
            // residue), the importer must monomorphize the body per instantiation
            // — the exporter compiled it once against the i32-PLACEHOLDER layout,
            // so calling it with `T = string` (a different record layout, `%{ptr,
            // ptr}` vs `%{i32, i32}`) reaches codegen with mismatched arg/return
            // widths and the IR verifier aborts ("Call parameter type does not
            // match function signature"). Mirror the MethodDecl branch's
            // methodBodyText export verbatim: stamp `od->span` is in place since
            // #2418 (OperatorDecl's span is set by parseOperatorDeclBody). The
            // importer parses this text inside its synthetic single-type context
            // (parseAndAttachOperatorBody in ModuleLoader.cpp) and attaches the
            // re-parsed ast::OperatorDecl to the imported MethodSymbol, which
            // lets the codegen HARD route's #1059 emitInlineGenericMethod
            // pathway (it already accepts OperatorDecl via callableInfo) emit a
            // per-instantiation specialization. The primitive-return case (the
            // #3159 regression pin, where `T = int` happens to equal the i32
            // placeholder and the call is therefore always type-correct) needs
            // nothing here — the failure mode is exclusively the record-return
            // shape with a non-placeholder concrete type argument.
            if (isGenericType && !source.empty() &&
                od->span.begin.offset < od->span.end.offset &&
                od->span.end.offset <= source.size()) {
                out.methodBodyText = std::string(
                    source.substr(od->span.begin.offset,
                                  od->span.end.offset - od->span.begin.offset));
            }
        }
        return true;
    }
    if (auto* ctor = dynamic_cast<const sema::ConstructorSymbol*>(&m)) {
        out.kind = MetaMemberKind::Constructor;
        out.params = convertParams(ctor->params, ctx);
        if (auto* cd = dynamic_cast<const ast::ConstructorDecl*>(m.decl)) {
            out.isPure = cd->isPure;
            // fix #10554 / #10559 (§22.5 / §15.4, v0.361): the §22.5
            // PARAMETER channels are both `Lowerable` — the METHOD
            // parameter's list (#10554) and the EXPLICIT CONSTRUCTOR
            // parameter's list (#10559). The importer re-parses a
            // collection-literal default's text and lowers it against the
            // formal's declared type (`Emitter::importedDefaultArgValue` /
            // `Emitter::importedCtorDefaultArgValue` — the ONE shared helper).
            fillParamDefaults(out.params, cd->params, &ctx,
                              DefaultTextChannel::Lowerable);
            std::vector<sema::Symbol*> contractGenerics;
            if (ctor->parent) {
                contractGenerics.insert(contractGenerics.end(),
                                        ctor->parent->genericParams.begin(),
                                        ctor->parent->genericParams.end());
            }
            out.contracts = convertContracts(
                cd->contractClauses, cd->params, ctor->params,
                contractGenerics, ctx, source, moduleNameFor(ctx),
                ctor->parent);
            // §14 / §22.7 / #2525: export record constructor declaration
            // text as well as generic-class bodies. Imported record construction
            // is lowered inline by value, so the consumer needs the body to
            // execute an explicit constructor (the signature alone is not
            // sufficient to recover its field stores).
            if ((isGenericType ||
                 (ctor->parent && ctor->parent->kind == ast::TypeDeclKind::Record)) &&
                !source.empty() &&
                cd->span.begin.offset < cd->span.end.offset &&
                cd->span.end.offset <= source.size()) {
                out.ctorBodyText = std::string(
                    source.substr(cd->span.begin.offset,
                                  cd->span.end.offset - cd->span.begin.offset));
            }
        }
        return true;
    }
    if (auto* prop = dynamic_cast<const sema::PropertySymbol*>(&m)) {
        out.kind =
            prop->isIndexer ? MetaMemberKind::Indexer : MetaMemberKind::Property;
        if (auto* pd = dynamic_cast<const ast::PropertyDecl*>(m.decl)) {
            out.type = convertAstType(pd->type.get(), ctx);
            if (prop->isIndexer) {
                out.params = convertParams(prop->indexerParams, ctx);
                // fix #10554 / #10559 (§22.5 / §15.4, v0.361): the INDEXER
                // channel keeps `ScalarOnly` — its importer folds the default
                // text as a scalar constant, so a collection-literal default
                // renders exactly as it did before this fix (the empty text,
                // i.e. "not materializable").
                fillParamDefaults(out.params, pd->indexerParams, &ctx,
                                  DefaultTextChannel::ScalarOnly);
                // fix #5868 (§23.4 / §1.6, v0.334): carry `blockEndLabel`
                // from the AST so `checkIndexerEndLabel` can consult it
                // without walking the AST decl — the AST walk is null for an
                // imported indexer and the check would skip silently.
                out.blockEndLabel = pd->blockEndLabel;
            }
            // fix #2467 (§9.2/§2.5, v0.235): carry an instance AUTO-PROPERTY's
            // constant-foldable initializer (`property X: T := v;`) textually,
            // mirroring the FieldDecl branch above exactly (same renderConstExpr
            // / §22.8 FINDING [7] wire precedent — `valueText` already "rides
            // every member", ModuleMetadata.hpp v2/v3 notes, so this populates
            // an existing always-serialized-but-previously-always-empty field
            // for Property, no schema bump). The FieldDecl branch above only
            // ever matches `m.decl` as an `ast::FieldDecl` — an auto-property's
            // `PropertyDecl` never takes that branch — so an auto-property's
            // own default value was NOT carried at all before this fix, a
            // strictly separate gap from the Field case (which already
            // worked). This is the root cause of #2467's confirmed repro (a
            // fully public `record BodOnly { public property W: int := 42; }`
            // reading `0` after import): §9.2's record construction
            // (`buildRecordValue`, LlvmBackend_Exprs2.cpp) reads a body
            // member's initializer off `m->decl`, which is null for every
            // imported symbol (no AST crosses the boundary) — with no wire
            // carriage at all, the importer had nothing to fall back to. See
            // buildRecordValue's decl-null fallback (this issue) for the
            // consuming side.
            //
            // Scoped identically to the Field case: only a NON-STATIC
            // auto-property's foldable initializer crosses (a static
            // auto-property is admitted by §22.12 rule 2 but follows the
            // external-storage-global story like a static field — no
            // textual carriage needed here). Applies to BOTH classes and
            // records — for classes this rides alongside the FieldDecl
            // carriage as inert, unconsumed data (classes replay field/auto-
            // property initializers via the exported `bz$<Type>$init`
            // function, #2452, which needs no textual carriage at all,
            // exactly as the Field branch's own comment already notes for
            // the class case) — only `buildRecordValue`'s new fallback
            // (this issue) reads it.
            if (pd->bodyKind == ast::PropertyBodyKind::Auto &&
                pd->autoInitializer) {
                bool isStaticProp = false;
                for (auto mod : m.modifiers)
                    if (mod == "static") { isStaticProp = true; break; }
                if (!isStaticProp)
                    out.valueText = renderConstExpr(pd->autoInitializer.get());
                // fix #3736 (§9.2 / §22.8 step 2 / §2.8.2, v0.286): also carry
                // the RAW initializer source text via `fieldInitText` —
                // reusing the exact wire slot fix #3723 widened for the
                // FieldDecl branch above, rather than adding a new metadata
                // surface (mirrors #2467's own precedent of reusing
                // `valueText` for Property). `out.valueText` above stays
                // reserved for the CONSTANT-FOLDABLE case (renderConstExpr
                // returns "" for a non-foldable initializer); this is the
                // Property twin of the gap #3723 closed for Field — before
                // this fix the PropertySymbol branch had NO fieldInitText
                // carriage at ALL, so `buildRecordValue`'s decl-null fallback
                // (LlvmBackend_Exprs2.cpp, already reads
                // `ctx_.importedInstanceFieldInitExpr`/`Text` generically —
                // no codegen change needed) had nothing to read for an
                // imported auto-property, generic or not, and the field
                // silently stayed at its §7.9 zero default with no
                // diagnostic (issue #3736's own measured repro).
                //
                // Gate mirrors the FieldDecl branch's `(isGenericType ||
                // (isRecordType && !isStaticField))` — a RECORD (generic or
                // not) has no cross-module call to replay ANY body-member
                // initializer through (§9.1/§9.2 construction is lowered
                // inline by value at the `new` site), and a GENERIC class
                // exports no `bz$<Type>$init` at all (the importer
                // monomorphizes construction, #2860) — but with ONE
                // deliberate asymmetry from the Field gate: Field carries
                // for a GENERIC type's STATIC field unconditionally
                // (`isGenericType` alone, regardless of `isStaticField`),
                // because the #2351/#2860 static-field reconstruction path
                // (ModuleLoader.cpp's `parseAndAttachFieldInit` with
                // `isStatic=true`) already exists and is exercised for
                // Field. No such reconstruction path exists for a Property
                // yet — building one is a separate, unfiled gap (a GENERIC
                // type's STATIC auto-property stays on the untouched
                // external-storage-global story, same as before this fix)
                // — so this gate stays `!isStaticProp` UNCONDITIONALLY,
                // never carrying for a static property of ANY type
                // (generic or not). A non-generic CLASS's auto-property is
                // deliberately excluded either way — its `bz$<Type>$init`
                // already replays every instance field/auto-property
                // initializer (#2452), so carrying the text would be inert,
                // unconsumed data, exactly as the FieldDecl branch's own
                // comment documents for the class case.
                const bool isRecordType =
                    m.parent && m.parent->kind == ast::TypeDeclKind::Record;
                if (!isStaticProp && (isGenericType || isRecordType) &&
                    !source.empty()) {
                    const ast::Expr* init = pd->autoInitializer.get();
                    if (init->span.begin.offset < init->span.end.offset &&
                        init->span.end.offset <= source.size()) {
                        out.fieldInitText = std::string(
                            source.substr(init->span.begin.offset,
                                          init->span.end.offset -
                                              init->span.begin.offset));
                    }
                }
            }
            // fix #2478 (§9.2/§22.8, v0.235): carry whether this Property is
            // declared in AUTO form (a real instance-storage member, §9.2) so
            // the importer's `collectInstanceStorage`/`collectRecordValue`
            // storage-layout walk can classify it correctly — mirroring
            // `sema::hasAstAutoPropertyDecl`'s own predicate (Auto bodyKind,
            // non-static) so the wire-carried classification and the local-decl
            // classification agree by construction. See `out.isAutoProperty`'s
            // field comment in ModuleMetadata.hpp for the full rationale and
            // the confirmed live memory-safety hazard this closes.
            //
            // fix #2523 (§12.1/§12.5, v0.236, sibling of #2478): the
            // `!prop->isIndexer` exclusion the original #2478 carried (because
            // an indexer is never *storage*) is dropped — the bit is now set
            // for Auto-body INDEXERS as well, so the importer-side
            // `ctx_.importedPropertyIsAutoStorage(base)` correctly reports
            // "is in §12.5 shorthand form" for the abstract-indexer override
            // check (`checkPropertyOverrideSignatureMatch`,
            // TypeResolution_Checks.cpp ~2680). Storage consumers are
            // UNAFFECTED — `sema/Symbol.hpp`'s `isAutoPropertyStorageSymbol`
            // helper still filters `ps->isIndexer` explicitly
            // (`isAutoPropertyStorageSymbol`, sema/Symbol.hpp)
            // before consulting this side table, so an imported Auto-body
            // indexer never appears in `collectInstanceStorage`/
            // `collectRecordStorage`. The `!prop->isIndexer` exclusion was
            // only here because #2478 thought of the bit in pure-storage
            // terms; the #2523 reuse re-derives the same Auto-bodyKind/non-
            // static predicate at a SEMANTIC level (§12.5 abstract shorthand
            // = get-only, regardless of storage). `sema::hasAstAutoPropertyDecl`
            // itself is deliberately LEFT UNCHANGED (still excludes indexers)
            // — its many call sites (definite assignment, record equality,
            // ARC) treat the predicate as "real storage member", which an
            // indexer isn't; only this wire-bit repurposes it.
            out.isAutoProperty = pd->bodyKind == ast::PropertyBodyKind::Auto;
            for (auto mod : m.modifiers)
                if (mod == "static") { out.isAutoProperty = false; break; }
            // fix #2939 (§12.5/§23.1/§9.2, v0.240): also exclude `abstract`.
            // An `abstract` simple-form property (`public abstract property
            // X: T;`) records `bodyKind == Auto` but has no body by §12.5,
            // verbatim — "`abstract` on a member declares it without a
            // body; every concrete subclass must override it" — so it has
            // no backing field to back. Without this exclusion the wire bit
            // answers `true` for an abstract simple-form property, the
            // importer's `importedPropertyIsAutoStorage` follows, and
            // `isAutoPropertyStorageSymbol`'s decl-null fallback hands that
            // `true` back to `collectInstanceStorage`/`storageMemberOf` —
            // same wasted-slot shape as the local predicate, just cross
            // module. Mirrors the matching exclusion added to
            // `sema::hasAstAutoPropertyDecl` so the wire classification
            // and the local-decl classification agree on the abstract case
            // by construction (the same agreement #2478's body already
            // guarantees for non-abstract members, and #2523's comment
            // already names as the predicate's invariant).
            for (auto mod : m.modifiers)
                if (mod == "abstract") { out.isAutoProperty = false; break; }
            // fix #2400 (§23/§2.8.2/§2.8.3 rule 4): mirror
            // LlvmBackend_impl.hpp's propertyHasSetter exactly. That codegen
            // helper only ever operates on a LOCAL decl (the same `pd`
            // available here, in the same translation unit as the export),
            // so its logic is duplicated at export time rather than shared
            // across the module/codegen boundary. See hasSetter's field
            // comment in ModuleMetadata.hpp for why an importer cannot
            // recover this from `modifiers` alone.
            if (pd->bodyKind == ast::PropertyBodyKind::Expression) {
                out.hasSetter = false;
            } else if (pd->bodyKind == ast::PropertyBodyKind::Auto) {
                out.hasSetter = true;
                for (auto mod : pd->modifiers)
                    if (mod == "readonly") { out.hasSetter = false; break; }
                // fix #2939 follow-on wave-1-regression (§12.5/§23.1/§9.2,
                // v0.240): mirror `propertyDeclHasSetter`'s abstract
                // exclusion. An abstract Auto-bodied property
                // (`public abstract property X: T;`) is implicitly get-only
                // by §12.5 — "abstract on a member declares it without a
                // body" — so it has no setter. Without this exclusion the
                // wire bit answers `true` and the imported-base half of
                // `checkPropertyOverrideSignatureMatch` (the
                // `TypeResolution_Checks.cpp` override-match check at the
                // imported branch) spuriously demanded a setter on the
                // derived side, falsely rejecting the canonical
                // `abstract property X: T;` + `public override property
                // X: T => 7;` idiom across the module boundary. The
                // correction stanza that lived at the override check
                // (the `baseAbstract && isAutoShorthand` correction) used
                // `isAutoProperty` (now correctly false for abstract after
                // #2939) as its proxy; the wire bit itself is the single
                // source of truth, so the correction becomes a no-op.
                for (auto mod : pd->modifiers)
                    if (mod == "abstract") { out.hasSetter = false; break; }
            } else {
                out.hasSetter = false;
                for (const auto& a : pd->accessors)
                    if (a.isSet) { out.hasSetter = true; break; }
            }
            // fix #2461 (§22.3/§23, v0.236): mirror
            // ExprTypecheck_Calls.cpp's propertyDeclIsSetOnly predicate's
            // INVERSE exactly — that LOCAL read-of-write-only gate returns
            // true (write-only) iff Block bodyKind with a `set` arm but no
            // `get` arm, so hasGetter is its negation on the getter axis:
            // Expression/Auto bodyKinds always have a getter (the former's
            // body IS the getter; the latter is backed by compiler storage
            // with a synthesized get), and a Block bodyKind has a getter iff
            // any accessor is a `get` arm. Computed here (export time) rather
            // than shared across the module/codegen boundary because, like
            // hasSetter above, the importer never reconstructs an
            // ast::PropertyDecl to derive this from. Applied to BOTH
            // properties and indexers (an indexer may also be write-only — a
            // `set`-only indexer block — and §22.3's copy-in/getter rule
            // applies to an indexer slot ref/out target identically, per
            // checkRefOutPropertyOperand's IndexExpr path).
            if (pd->bodyKind == ast::PropertyBodyKind::Expression) {
                out.hasGetter = true;
            } else if (pd->bodyKind == ast::PropertyBodyKind::Auto) {
                out.hasGetter = true;
            } else {
                out.hasGetter = false;
                for (const auto& a : pd->accessors)
                    if (!a.isSet) { out.hasGetter = true; break; }
            }
            // fix #2415 (§13.6/§23.3/§2.8.2 clause 1/§2.8.3 rule 4): mirror
            // ExprTypecheck.cpp's local `:=`-assignment-target `sv`
            // computation exactly (and checkRefOutPropertyOperand's ref/out
            // mirror of the same logic) — an accessor-level visibility
            // override (`pd->accessors[i].visibility` for a block property,
            // `pd->autoAccessorVis` for the `private set;` auto-property
            // shorthand, §13.6) wins when present; otherwise the setter
            // inherits the property's own declared visibility. Computed
            // here (export time) rather than shared across the
            // module/codegen boundary because, like hasSetter above, the
            // importer never reconstructs an ast::PropertyDecl to read this
            // from. Only meaningful when out.hasSetter is true; harmless
            // (ignored on read) otherwise.
            ast::Visibility sv = pd->visibility;
            if (pd->bodyKind == ast::PropertyBodyKind::Block) {
                for (const auto& a : pd->accessors)
                    if (a.isSet && a.visibility != ast::Visibility::None) {
                        sv = a.visibility;
                        break;
                    }
            } else if (pd->bodyKind == ast::PropertyBodyKind::Auto &&
                       pd->hasAutoAccessorVis && pd->autoAccessorIsSet) {
                sv = pd->autoAccessorVis;
            }
            out.setterVisibility = toMetaVisibility(sv, inInterface);
            // fix #3618 (§22.15 / §2.8.2 / §2.8.3 rule 4): whether this
            // Property's GETTER ACCESSOR is declared `pure get` (§22.15 "Purity
            // attaches to the getter"). Computed exactly as the LOCAL predicate
            // `propertyGetterIsPure`'s accessor arm does — any accessor with
            // `isPure && !isSet`. Note the two spellings of a pure getter are
            // *independent* and *non-overlapping*: `pure property P` (read-
            // only / expression-bodied shape) rides `out.isPure` / `member-
            // >isPure` via `applyBehavior`/`hasModifier` at the top of
            // `convertMember`; `property P { pure get }` (read-write block-
            // form, the shape §22.15 FORCES here per
            // TypeResolution_Checks.cpp:11524) rides this bit. A well-formed
            // property never carries both at once; the importer-side
            // `propertyGetterIsPure` OR-folds them. Applied to BOTH the
            // Property and Indexer arms (an indexer can also be a `pure get`
            // and the rule-6 accessor-read arm applies — see the Property
            // case note in the issue body).
            out.accessorIsPure = false;
            for (const auto& a : pd->accessors)
                if (a.isPure && !a.isSet) {
                    out.accessorIsPure = true;
                    break;
                }
            // fix #5209 (§23.3, v0.313): carry `set(owned)` so the importer's
            // caller-side unbound-temporary disposal (§28.3) skips a setter
            // that takes the value over. See MetaMember::setterTakesOwned.
            out.setterTakesOwned = false;
            for (const auto& a : pd->accessors)
                if (a.isSet && a.setterParamMod == "owned") {
                    out.setterTakesOwned = true;
                    break;
                }
            // §14.1 / §23 / §23.1 / §23.3 / §23.4 / §2.5 / §2.8.2 /
            // §2.8.3 rule 4 (fix #2893, v0.240): export the FULL
            // PropertyDecl source text (from the visibility/modifier
            // prefix through the terminating `;` — `pd->span` is stamped
            // since #2418's parser-side change) for a Property or Indexer
            // member of a GENERIC class. Mirrors ctorBodyText /
            // methodBodyText exactly: the importer re-parses it in a
            // fresh SemaContext (ModuleLoader.cpp parseAndAttachPropertyBody,
            // the property/indexer twin of parseAndAttachCtorBody /
            // -MethodBody), attaches the resulting ast::PropertyDecl to
            // the imported PropertySymbol, and the existing
            // computedGetterOf / blockGetterOf / computedSetterOf /
            // lowerPropertyCompound call-site code falls through to the
            // inline-body path on `pd != null`, with the active
            // `genericSubst_` lowering `pd->type` / `pd->indexerParams`
            // to the substituted layout (T → %record.Pt, not T → i32).
            // This is the cross-module equivalent of the local
            // generic-property lowering that #2884's own T8 control
            // pinned (the same generic class, used inside its OWN
            // module, is fully correct in every spelling — proving the
            // codegen path is right; the only gap is the body-text
            // carriage this fix adds).
            //
            // SCOPE — only an Expression-bodied or Block-bodied
            // property/indexer of a GENERIC class carries a body worth
            // re-parsing:
            //   * Auto body (`property X: T := v;` / `property X: T;`)
            //     — no user body to inline; the storage layout is the
            //     existing `propIsAutoStorage_` /
            //     `isAutoPropertyStorageSymbol` path (#2478). The
            //     exporter exports `isAutoProperty=true` instead.
            //   * abstract (`public abstract property X: T;`) — no body
            //     by §12.5; the §12.5 abstract-shorthand path is the
            //     `isAutoProperty=true` flag above (#2939).
            //   * non-generic class — uses the external
            //     `bz$<Class>$<Prop>$propget` ABI; no per-instantiation
            //     body needed.
            // Same predicate the ctor/method carriages use. The
            // `isGenericType` gate (the parent's `genericParams` is
            // non-empty) is the only predicate; the per-class shape
            // guards above are folded into the bodyKind check. The
            // span gate (`begin.offset < end.offset && end.offset <=
            // source.size()`) matches the ctor/method arms — a
            // degenerate span (zero-width or out of range) is silently
            // skipped, leaving `propertyBodyText` empty (the safe
            // pre-fix state — the §14.1/#783 sema gate for methods
            // stays in force).
            //
            // fix #2893 (v0.240): this block MUST live INSIDE the
            // `if (auto* pd = ...)` arm above so `pd` is in scope
            // (the original commit `5116fc0` placed it outside the
            // `if (pd)` close, and the salvage WIP for the parallel
            // #3348 scaffolding re-applied that placement — both
            // failed to compile with "use of undeclared identifier
            // 'pd'" at the `pd->span` access).
            if ((isGenericType || wantPropertyBodyText) &&
                (pd->bodyKind == ast::PropertyBodyKind::Expression ||
                 pd->bodyKind == ast::PropertyBodyKind::Block) &&
                !source.empty() &&
                pd->span.begin.offset < pd->span.end.offset &&
                pd->span.end.offset <= source.size()) {
                out.propertyBodyText = std::string(
                    source.substr(pd->span.begin.offset,
                                  pd->span.end.offset - pd->span.begin.offset));
            }
        }
        return true;
    }
    if (dynamic_cast<const sema::EventSymbol*>(&m)) {
        out.kind = MetaMemberKind::Event;
        if (auto* ed = dynamic_cast<const ast::EventDecl*>(m.decl)) {
            out.type = convertAstType(ed->type.get(), ctx);  // §24 payload type
            // fix #2421 (§24/§2.8.2): carry the two ast::EventDecl layout
            // classification bits across the boundary so the importer's
            // collectInstanceStorage/emitOwnFieldInit/ctor-cleanup (isStatic)
            // and ifaceEventIndex_ mirror + itab$C$I build (isAsync) classify
            // an imported event IDENTICALLY to the exporter — the only way to
            // avoid an itable/struct-layout mismatch (see MetaMember::
            // isEventStatic/isEventAsync's field comment).
            out.isEventStatic = ed->isStatic;
            out.isEventAsync = ed->isAsync;
        }
        return true;
    }
    if (dynamic_cast<const sema::ConstMemberSymbol*>(&m)) {
        out.kind = MetaMemberKind::Const;
        if (auto* cd = dynamic_cast<const ast::ConstDecl*>(m.decl)) {
            out.type = convertAstType(cd->type.get(), ctx);
            // §22.12: a class-level `const` initializer "must be a compile-time-
            // constant expression", so its value is carried textually in the
            // metadata and FOLDED at the importer's read site (issue #328
            // FINDING [3] BUG A) — the library emits NO storage global for a
            // const, so a cross-module read cannot bind to one.
            out.valueText = renderConstExpr(cd->value.get());
        }
        return true;
    }
    // Destructor (§13.3: not part of the public surface — Dispose() is): skip.
    if (dynamic_cast<const sema::DestructorSymbol*>(&m)) return false;
    // §11.3 (schema v4, issue #502): emit public nested types so that a
    // downstream importer can reconstruct a NestedTypeSymbol and resolve
    // `new Outer.Inner()` / `Outer.Inner.Method()` across module boundaries.
    if (auto* nts = dynamic_cast<const sema::NestedTypeSymbol*>(&m)) {
        if (!nts->type) return false;  // degenerate nested type (parse error)
        out.kind = MetaMemberKind::NestedType;
        // The NestedTypeSymbol wrapper's name/visibility/modifiers are already
        // set above (out.name = mm.name, out.visibility = ..., out.modifiers = ...).
        // Emit the inner TypeSymbol's full declaration as `nestedType`.
        out.nestedType = std::make_unique<MetaTypeDecl>(
            convertTypeDecl(*nts->type, ctx, source));
        return true;
    }
    return false;
}

// --- §10 enum constants -----------------------------------------------------

// Append the enum constants of `td` to `out.members` with their underlying
// values per §10.1 (implicit from 0) / §10.2 (explicit + continuation).
// §35.1 / §35.3 / §35.4 (fix #3144, family F9 of umbrella #3152): export the
// choice's CASES. The walk is SYMBOL-side (`t.members` → `ChoiceCaseSymbol`),
// not `td->choiceCases`, so the exporter and every consumer read one list in
// one order — the same order `choiceCasesOf` gives codegen, which is the tag
// order. The per-case payload comes off `cc->caseDecl` (never null on this
// side: SymbolCollection points it at the real `ast::ChoiceCase`).
//
// Before this, `MetaTypeDeclKind::Choice` crossed and the cases did not, so an
// importer laid the choice out as `{ i32 }` (tag only) against the exporter's
// full `{ i32, payload0, payload1, … }` — a silent ABI mismatch measured as a
// SEGV inside the dependency's own compiled function. See the field comment on
// `MetaTypeDecl::choiceCases`.
void appendChoiceCases(const sema::TypeSymbol& t, sema::SemaContext& ctx,
                       MetaTypeDecl& out) {
    for (const sema::Symbol* m : t.members) {
        const auto* cc = dynamic_cast<const sema::ChoiceCaseSymbol*>(m);
        if (!cc || !cc->caseDecl) continue;
        MetaChoiceCase mc;
        mc.name = std::string(cc->name);
        // §A.3: the `serialized` clause on a case admits the RENAME form only.
        if (cc->caseDecl->serialized) {
            mc.hasSerialized = true;
            mc.serializedName = std::string(cc->caseDecl->serialized->name);
        }
        for (const ast::Param& pf : cc->caseDecl->payload) {
            MetaChoicePayloadField mp;
            mp.name = std::string(pf.name);
            mp.modifier = std::string(pf.modifier);  // "" or "owned" (§28.1)
            mp.type = convertAstType(pf.type.get(), ctx);
            if (pf.serialized) {
                mp.hasSerialized = true;
                mp.serializedSkip = pf.serialized->isSkip;
                mp.serializedOptional = pf.serialized->isOptional;
                mp.serializedName = std::string(pf.serialized->name);
            }
            // §35.7 / §9.2 "The `equality skip` clause" (v0.307, #4652):
            // export the SAME way `serialized` above is — from the AST, which
            // is always real on THIS side (the exporter's `caseDecl` is never
            // an imported reconstruction; it is the module's own
            // `ast::ChoiceCase`, per this function's header comment).
            if (pf.equality) mp.equalitySkip = pf.equality->isSkip;
            mc.payload.push_back(std::move(mp));
        }
        out.choiceCases.push_back(std::move(mc));
    }
}

void appendEnumConstants(const ast::TypeDecl& td, MetaTypeDecl& out) {
    std::int64_t next = 0;  // §10.1: declaration order from zero
    for (const ast::EnumConstant& ec : td.enumConstants) {
        MetaMember m;
        m.kind = MetaMemberKind::EnumConstant;
        m.name = std::string(ec.name);
        m.visibility = MetaVisibility::Public;  // §10 constants are public
        std::int64_t value = 0;
        bool known = false;
        if (ec.value) {
            // §10.2 explicit value (only plain integer literals are evaluated
            // here; a non-literal const expression leaves the value unknown,
            // and the continuation counter resets to "unknown+1" — i.e. we stop
            // claiming to know subsequent implicit values).
            if (tryEvalIntLiteral(ec.value.get(), value)) {
                known = true;
                next = value + 1;
            } else {
                known = false;
            }
        } else {
            value = next;       // §10.1 / §10.2 continuation
            known = true;
            next = value + 1;
        }
        m.hasEnumValue = known;
        m.enumValue = value;
        // fix #3140 (§9.8, family F4 of umbrella #3152): the constant's
        // `serialized "<name>"` rename — the string §9.8 puts on the wire. The
        // VALUE has crossed since #328; the wire NAME had no channel at all, so
        // `emitEnumSerialize` read it off the `ast::EnumConstant` and an
        // imported enum (which has no AST) serialized to nothing.
        if (ec.serialized && !ec.serialized->name.empty())
            m.enumWireName = std::string(ec.serialized->name);
        out.members.push_back(std::move(m));
    }
}

// --- types ------------------------------------------------------------------

MetaTypeDecl convertTypeDecl(const sema::TypeSymbol& t, sema::SemaContext& ctx,
                              std::string_view source) {
    MetaTypeDecl out;
    out.name = std::string(t.name);
    out.kind = toMetaTypeDeclKind(t.kind);
    out.visibility = toMetaVisibility(t.visibility, /*inInterface=*/false);
    out.modifiers = toStrings(t.modifiers);
    // §9.2 (schema v4, issue #501): carry the positional-record flag so an
    // importer can reconstruct TypeSymbol::hasPositionalFields and pass the
    // §9.2 auto-equality check without an ast::TypeDecl.
    out.hasPositionalFields = t.hasPositionalFields;

    const bool inInterface = (t.kind == ast::TypeDeclKind::Interface);
    // fix #2871 (§2.8.2 clause 2 / §22.12 rule 1 / §22.13 / §9, v0.240): this
    // predicate was `kind == Class`, which names a CATEGORY where the thing that
    // actually matters is a PROPERTY — "this type is generic, so each consumer
    // monomorphizes its OWN copy of its state and bodies, and the exporting
    // module's compilation cannot run them on the consumer's behalf". That is
    // true of a generic RECORD (§9) exactly as it is of a generic class, and a
    // record fell out of every gate below.
    //
    // Consequence before this fix, MEASURED as a real two-module build: a
    // `public static readonly Seed: int := 107;` on an imported generic RECORD
    // read **0** in the importer with NO diagnostic at any severity, where the
    // identical declarations compiled as ONE module read 107. It was silent
    // rather than rejected because #2351's reject fires on the reconstruction
    // path this flag also gates — so a record reached neither the carriage nor
    // the rejection. The generic-class twin has been a hard located reject since
    // #2351; only the record spelling was silently wrong.
    const bool isGenericMonomorphized =
        !t.genericParams.empty() &&
        (t.kind == ast::TypeDeclKind::Class ||
         t.kind == ast::TypeDeclKind::Record);

    // §14 generic params + their §14.2 constraints (from the TypeDecl AST).
    if (auto* td = dynamic_cast<const ast::TypeDecl*>(t.decl)) {
        out.genericParams =
            convertGenericParams(t.genericParams, td->genericConstraints, ctx,
                                 // fix #7094 (§17.11, v0.343): the
                                 // §17.11 obligation the class's OWN body
                                 // creates for its class-level type
                                 // parameters.
                                 ctx.unconstrainedDefaultParamsOfOwner(td),
                                 // fix #9293 fix-forward 2 (§28.14,
                                 // v0.361): the receiver-capture
                                 // requirement of the record's members.
                                 scopedreq::paramsOf(&t));
    }

    // §12 base class + interfaces (resolved TypeRefs, parallel to baseTypes).
    for (sema::TypeRef* baseRef : t.baseTypeRefs)
        out.baseTypes.push_back(convertType(baseRef));

    // fix #2950 (§12 / §31.4 / §2.8.2, v0.240): the BUILT-IN exception base,
    // which the loop above structurally cannot carry — a built-in exception has
    // no user TypeSymbol, so it is never in `baseTypeRefs` in the first place.
    // It decides the class's LAYOUT (the §31.4 header), so an importer that
    // cannot see it lays the class out 32 bytes shorter than this exporter did
    // and then calls this exporter's own compiled constructor on the short
    // block. Only the DIRECT base is carried; an ancestor chain reconstructs
    // itself, because each exported ancestor carries its own.
    out.builtinExceptionBase = t.builtinExceptionBase;

    // fix #3191 (§3.6 / §28.9 / §21.9 / §2.8.2, family M2 of umbrella #3152):
    // the §3.6 TRIVIAL-DISPOSE verdict, which the member list structurally
    // cannot carry. `convertMember` skips the destructor outright (§13.3: not
    // part of the public surface — `Dispose()` is) and there is no
    // `MetaMemberKind::Destructor`, so the importer's structural walk found no
    // `DestructorSymbol` on ANY non-generic imported class and classified every
    // one of them trivial-dispose.
    //
    // §2.8.2 requires this: the artifact interface carries "the **derived type
    // properties** (§3.6): carried as computed verdicts for non-generic public
    // types", because they are "computed from structure the public surface does
    // not show — private fields, destructor presence", and omitting them "would
    // force the consumer to either reject imported types at those rules or
    // guess."
    //
    // The exporter is the side that CAN see it: here `t.members` still holds the
    // `DestructorSymbol`, so the shared predicate gives the true verdict. Only
    // the class kinds have one — the predicate's walk is over class members and
    // base classes — and it is a pure read of `t`, which is why the parameter is
    // `const` (see OwnershipFacts.hpp).
    //
    // fix #3647/#3648 (§28.9 / §3.6 rule 2 / §2.8.2, v0.286): adopt the
    // TypeRef+SemaContext overload here too, so a freshly rebuilt exporter's
    // carried verdict reflects §28.9's recursive clause ("an `owned` field
    // whose declared type is itself trivial-dispose does not disqualify the
    // holder") for downstream consumers, exactly as it now does for a
    // same-module use. `t` (the TypeSymbol under export) has no TypeRef of
    // its own here — synthesize a bare one, the same "bare TypeRef {
    // declaration = decl }" idiom `sema::isAutoEqualityBearingChoice` uses
    // (SymbolCollection.cpp) for an analogous ad-hoc classification. Empty
    // `genericArgs` on a GENERIC `t` reproduces the pre-#3647 conservative
    // reading exactly (§3.6 rule 2 is inherently per-INSTANTIATION — the
    // exporter describes the declaration, not an instantiation — and the
    // widened walk's own per-instantiation substitution is a no-op without
    // genericArgs, falling through to its "still-bare parameter" conservative
    // reject); the schema field's own contract already promises only
    // "computed verdicts for non-generic public types" (§2.8.2), so this
    // matches what generic exports already were.
    sema::TypeRef selfRef;
    selfRef.kind = sema::TypeRef::Kind::Named;
    selfRef.declaration = const_cast<sema::TypeSymbol*>(&t);
    out.nonTrivialDispose = common::isNonTrivialDisposeClass(&selfRef, ctx);

    // fix #3139 (§9.8 / §18.5 / §21.4 / §2.8.2, family F1 of #3152): the
    // BUILT-IN INTERFACE bases, which the `baseTypeRefs` loop above cannot
    // carry for exactly the same structural reason — `ISerializable`,
    // `IDeserializable`, `IFormattable` and `IEnumerable<T>` have no user
    // TypeSymbol, so Type Resolution's `if (ref->declaration)` guard drops
    // them from `baseTypeRefs` on this side too. They decide what an importer
    // may CALL on the type (§9.8's synthesized `Serialize`/`Deserialize`,
    // §18.5's format-spec admission, §9.8's component eligibility), so an
    // importer that cannot see them REJECTS a program this exporter compiles.
    // Only the DIRECT bases are carried; an ancestor chain reconstructs itself
    // because each exported ancestor carries its own.
    //
    // `nonSymbolBaseRefs` also holds an enum's §10.3 primitive underlying base
    // and, on an erroring compile, an unresolved base. Neither is a
    // conformance and neither has a use on the far side (the underlying width
    // rides `enumUnderlyingType`; an erroring module never gets this far), so
    // only Named entries cross.
    for (sema::TypeRef* ifaceRef : t.nonSymbolBaseRefs)
        if (ifaceRef && ifaceRef->kind == sema::TypeRef::Kind::Named)
            out.builtinInterfaceBases.push_back(convertType(ifaceRef));

    // §22.16 / §2.8.2 (#2054): carry invariant records in base-first order.
    // The record list is declaration-derived; no per-call-site discharge is
    // consulted while emitting an interface.
    out.invariants = typeInvariants(t, ctx, source, moduleNameFor(ctx));

    // fix #10610 (§22.10 / §22.5 / §13.1 / §2.8.2, v0.361): the NAMES a
    // §22.10 primary-constructor default that travels as SOURCE TEXT (the
    // form the IMPORTER re-parses, the #10560 channel) mentions.
    //
    // §22.5 "Permitted default-value expressions" admits a default that
    // "call[s] static methods" and "read[s] other static state", and a
    // default may call the class's OWN non-public static method — `b: int :=
    // Q.Priv()` where `Priv` is `private`. The importer re-parses that text
    // in a synthetic re-declaration of the class (ModuleLoader's
    // `buildSyntheticPosParamDefaultSource`), and the re-parse must RESOLVE
    // every name the default reads. The §13 exported surface does not carry a
    // `private`/`internal` member (`isExportedMember` drops it), so the
    // re-parse found no `Priv`, did not typecheck, and the reconstruction
    // DECLINED to publish the default (its documented failure policy): the
    // §22.8 step-0 slot kept its calloc ZERO.
    //
    // ONLY the non-exported static methods the default's own text NAMES are
    // carried (see `includeForDefaultHelper` below), not every one: the
    // re-parse binds exactly the names written in the default text, and the
    // callee's BODY is never re-parsed (the shared remap maps the call onto
    // the REAL imported method), so a method the default only reaches
    // THROUGH another method needs no stub. Carrying an unrelated one is not
    // free — a stub whose signature names a type the importer cannot resolve
    // (a non-exported enum/record, `Array<InternalRecord>`) makes the WHOLE
    // synthetic re-parse fail and the default is silently dropped, a
    // regression for a program the base compiled correctly.
    //
    // A FOLDED default is not re-parsed (the importer folds the constant), so
    // it names nothing here; only a default with no folded rendering does.
    std::unordered_set<std::string> defaultSourceNames;
    for (sema::Symbol* pm : t.members) {
        auto* pfs = dynamic_cast<sema::FieldSymbol*>(pm);
        if (!pfs || !pfs->posParam || !pfs->posParam->defaultValue) continue;
        const ast::Expr* dv = pfs->posParam->defaultValue.get();
        if (!renderImportableDefaultText(dv, &ctx,
                                         DefaultTextChannel::Lowerable)
                 .empty())
            continue;  // a FOLDED default — the importer folds it, no re-parse
        if (source.empty() || dv->span.begin.offset >= dv->span.end.offset ||
            dv->span.end.offset > source.size())
            continue;
        const std::size_t begin = dv->span.begin.offset;
        for (const CanonicalToken& ct : lexCanonicalTokens(
                 source.substr(begin, dv->span.end.offset - begin), begin))
            if (ct.token.kind == TokenKind::Identifier)
                defaultSourceNames.insert(std::string(ct.token.text));
    }
    // The module's NON-EXPORTED type names: every §13.2 internal top-level
    // type, and EVERY non-public NESTED type of any type in the module
    // (recursively). A carried stub whose signature names one — as the whole
    // spelling or as ANY dotted SEGMENT of it (`Hid.N` with `Hid` internal,
    // `Other.Inner` with `Inner` an internal nested class, `Q.H.N` with `H`
    // private) — cannot be re-declared by the importer, which refuses the
    // reconstruction ("cannot lower imported Named type"). Decided by name
    // (the wire carries a type as a name): a name collision with an exported
    // type only makes the stub decline, which is the base behaviour.
    //
    // fix #10785 fix-forward round 1 (§12.1 / §2.8.3 rule 3, v0.363): the
    // set is now collected UNCONDITIONALLY. It used to be collected only when
    // the class also carried a lowerable pos-param default (the §22.10
    // default-helper path below), so the VTABLE-SLOT carriage — which has
    // the same "a signature naming a non-exported type cannot be
    // re-declared" shape — never saw it, and the importer refused the WHOLE
    // import instead (issue #10785's fix-forward review, FINDING 1). The
    // default-helper path keeps its own trigger below, so its behaviour is
    // unchanged.
    std::unordered_set<std::string> hiddenTypeNames;
    {
        auto collectNested = [&](auto&& self, const sema::TypeSymbol& owner) -> void {
            // A nested type is a `NestedTypeSymbol` wrapper in `members`
            // (its visibility is the WRAPPER's; the inner TypeSymbol is
            // `->type`).
            for (sema::Symbol* pm : owner.members)
                if (auto* nts = dynamic_cast<const sema::NestedTypeSymbol*>(pm)) {
                    if (!nts->type) continue;
                    if (nts->visibility != ast::Visibility::Public &&
                        nts->visibility != ast::Visibility::Protected)
                        hiddenTypeNames.insert(std::string(nts->name));
                    self(self, *nts->type);
                }
        };
        if (const sema::ModuleSymbol* modSym = ctx.module())
            for (sema::Symbol* child : modSym->children)
                if (auto* cts = dynamic_cast<const sema::TypeSymbol*>(child)) {
                    if (!isExportedType(*cts))
                        hiddenTypeNames.insert(std::string(cts->name));
                    collectNested(collectNested, *cts);
                }
    }

    // Members — the §13 exported surface (public/protected).
    // §14/#662c / #695: for generic classes, also include private METHOD
    // signatures so the importer can reconstruct stubs for re-parsing the
    // ctor/dtor body source text (which may call private methods).  Only
    // signatures are exported — no body text, no different ABI — so the
    // private-member contract (not callable by downstream code outside the
    // class) is preserved; the stubs are used solely for sema name-resolution
    // inside the re-parsed ctor/dtor body.
    for (sema::Symbol* ms : t.members) {
        auto* member = dynamic_cast<const sema::MemberSymbol*>(ms);
        if (member == nullptr) continue;
        bool isMethod = dynamic_cast<const sema::MethodSymbol*>(ms) != nullptr;
        bool isField  = !isMethod &&
            dynamic_cast<const sema::FieldSymbol*>(ms) != nullptr;
        // fix #2473 (§9.2/§23.1/§22.8/§13, v0.236): an instance auto-property
        // (`private property W: int := 41;` — backed by compiler-generated
        // storage, §23.1 "the compiler generates the backing field") is a real
        // instance-storage member exactly like a plain field, but is a
        // PropertySymbol, not a FieldSymbol — so the existing `isField` test
        // never matched it, and a private/internal auto-property was dropped
        // from `out.members` entirely (the identical layout-aliasing/
        // under-allocation hazard #2456 fixed for plain FIELDS, just for the
        // auto-property subtype of storage member; #2478 closed the
        // IMPORTER-SIDE classification but presupposed the PropertySymbol
        // exists in `t->members` at all, which for a private/internal
        // auto-property it did not). `sema::hasAstAutoPropertyDecl` excludes
        // indexers and static auto-properties, so this matches ONLY instance-
        // storage auto-properties — the storage members
        // `collectInstanceStorage`/`collectRecordStorage`
        // (LlvmBackend_impl.hpp) count via `sema::isAutoPropertyStorageSymbol`
        // (sema/Symbol.hpp), whose importer-side arm is the #2478 wire bit this
        // very line computes. On the EXPORTER side (here) the decl is always
        // present, so the AST-only predicate is exact — and it is also the
        // right one to call: this is the authority the wire bit records, so
        // reading the bit back here would be circular (#3152).
        bool isAutoPropStorage = !isMethod && sema::hasAstAutoPropertyDecl(ms);
        bool exported = isExportedMember(member->visibility, inInterface);
        // For generic classes, also include private/internal METHODS so the
        // importer's ctor/dtor body re-parsing can resolve self-calls (#695).
        bool includeForCtorBody = isGenericMonomorphized && isMethod &&
            !exported &&
            (member->visibility == ast::Visibility::Private ||
             member->visibility == ast::Visibility::Internal);
        // §14.1 / #1224: for generic classes, also include private/internal
        // FIELDS so that the importer's method body re-parsing
        // (parseAndAttachMethodBody / buildSyntheticMethodSource) can resolve
        // bare field references such as `_count` inside a static method.
        // Without this, a method body that accesses a private field fails to
        // sema-check in the synthetic fresh context → parseAndAttachMethodBody
        // returns false → ms->decl stays null → the per-instantiation inline
        // monomorphization path is not taken → all instantiations silently
        // share the template-level global, violating §22.12 ("each distinct
        // instantiation has its own static state"). Only name + type is
        // exported — no initializer, no ABI change. Mirrors the private-method
        // rationale (#695): the field is not accessible outside the class;
        // the stub is used solely for sema name-resolution in re-parsed bodies.
        bool includeForMethodBody = isGenericMonomorphized && (isField || isAutoPropStorage) &&
            !exported &&
            (member->visibility == ast::Visibility::Private ||
             member->visibility == ast::Visibility::Internal);
        // fix #10610 (§22.10 / §22.5 / §13.1 / §2.8.2, v0.361): also include
        // private/internal STATIC METHODS of a class whose §22.10
        // primary-constructor default travels as SOURCE TEXT (see
        // `defaultSourceNames` above).
        //
        // The same carriage #695 (`includeForCtorBody`) and #1224
        // (`includeForMethodBody`) already make for a generic class's
        // private methods and fields: SIGNATURES ONLY, so the stub is used
        // solely for name-resolution inside the re-parsed text, and the
        // private-member contract is preserved — the consumer's SOURCE still
        // cannot NAME the member (§13.1's visibility filter reads the
        // imported symbol's own visibility), and no body text and no ABI
        // change crosses.
        //
        // What the stub buys here is the VALUE: the re-parsed default's CALL
        // is remapped onto the REAL imported method (the shared remap's
        // self-method arm), so the importer lowers a call to the DEFINING
        // module's own `bz$<Class>$<method>` symbol — the defining module
        // evaluates the default, and the imported construction observes the
        // defining module's value (§22.5 "Where a default is evaluated":
        // "It is evaluated by the callee, or by code generated at the call
        // site against the callee's signature"; "Evaluation timing" makes it
        // FRESH per call).
        //
        // STATIC methods only: a §22.5 default may not reference instance
        // state ("a default-value expression may not ... reference instance
        // state"), and a static method has no §22.8 instance-layout slot and
        // no vtable entry — so carrying one can neither shift the class's
        // physical layout (#2456) nor its vtable.
        bool includeForDefaultHelper = false;
        if (!defaultSourceNames.empty() && isMethod && !exported &&
            defaultSourceNames.count(std::string(ms->name)) != 0) {
            for (auto mod : member->modifiers) {
                if (mod != "static") continue;
                includeForDefaultHelper =
                    member->visibility == ast::Visibility::Private ||
                    member->visibility == ast::Visibility::Internal;
                break;
            }
        }
        // fix #10785 (§12.1 / §13.1 / §2.8.3 rule 4, v0.363): a non-exported
        // VIRTUAL member occupies a VTABLE SLOT, and the slot's POSITION is
        // fixed by DECLARATION ORDER, not by §13's exported surface — the very
        // shape of #2456's instance-layout rule ("a non-static instance field
        // occupies a slot in the class's PHYSICAL layout regardless of its §13
        // visibility — declaration order, not exported-surface membership,
        // drives §22.8's storage layout"), applied to the vtable instead of
        // the struct.
        //
        // THE DEFECT. `Emitter::buildVtable` (LlvmBackend_Setup.cpp) numbers a
        // class's virtual members in `t->members` order, and the importer
        // rebuilds that very list from the wire — where §13.1's exported
        // surface (public/protected) had DROPPED every private/internal
        // member. So the exporter's slot list held one entry more than the
        // importer's, and EVERY slot after the hidden virtual was off by one.
        // MEASURED on the issue's repro (`private virtual method Priv()` beside
        // `public virtual method Priv(x: int)` and `Priv(y: string)`): the
        // consumer's `Priv(21)` reached the PRIVATE body (`v1=999`, where the
        // single-module twin answers `v1=42`) and `Priv("abc")` read the
        // string argument as the int parameter of the NEXT slot (`v2=4945856`,
        // twin `v2=3`). §2.8.3 rule 4 requires the program to behave the same
        // whichever artifact declared the class.
        //
        // WHY THE SLOT CANNOT BE DROPPED. A private virtual IS overridable:
        // §12.1's override-matching rule requires an override to repeat the
        // base member's VISIBILITY, and `private override method P()` in a
        // derived class compiles and DISPATCHES (MEASURED: the derived body
        // runs). So the hidden virtual holds a real slot whose value the
        // exporter's own `this.Priv()` call reads — dropping the slot would
        // trade a wrong body for a null call.
        //
        // WHAT CROSSES. The member's SIGNATURE ONLY — name, dispatch modifier
        // (`virtual`/`override`/`abstract`), parameter and return types — with
        // its §13 visibility UNCHANGED (`private`/`internal`), so the stub is
        // NOT callable from the consumer's source (§13.1's visibility filter
        // reads the imported symbol's own visibility; MEASURED: a consumer's
        // call to an imported private member is still rejected with the §13.1
        // diagnostic). That is §2.8.2's definition-site clause — "the
        // interface must therefore carry whatever internal machinery its
        // exported generic bodies reach; internal declarations so carried do
        // not become visible to the consumer's source (visibility is
        // unchanged)" — and the same pattern the generic class's private
        // method stubs (#695) already use.
        //
        // The predicate is the codegen's own, spelled once here: a
        // `virtual`/`override`/`abstract` member that is not `static`
        // (`Emitter::isVirtual` / `isVirtualProperty` / `isVirtualIndexer`,
        // LlvmBackend_impl.hpp) — a METHOD and a PROPERTY/INDEXER both take a
        // slot (§12.1 / §12.5 / #481 / #1080). Only a CLASS has this vtable
        // (`buildVtable` runs for classes; an interface dispatches through its
        // itable and a record/enum is a value kind with no vtable).
        bool isVtableSlotMember = false;
        bool isStaticSlotMember = false;
        for (auto mod : member->modifiers) {
            if (mod == "static") { isStaticSlotMember = true; break; }
            if (mod == "virtual" || mod == "override" || mod == "abstract")
                isVtableSlotMember = true;
        }
        bool isPropertySlotMember =
            dynamic_cast<const sema::PropertySymbol*>(ms) != nullptr;
        bool includeForVtableSlot =
            !exported && isVtableSlotMember && !isStaticSlotMember &&
            (isMethod || isPropertySlotMember) &&
            t.kind == ast::TypeDeclKind::Class;
        // fix #4572 (§15.1 / §2.8.3 rule 3, v0.306): for a generic class or
        // record, also include private/internal CONST members. #4514 taught
        // `buildConstStubs` (ModuleLoader.cpp) to declare every `MetaMemberKind
        // ::Const` entry of `td.members` in each synthetic reconstruction
        // source, so a verbatim body/signature text carried across the wire
        // can resolve a const NAME — but that only helps a const that already
        // reached `out.members`, which before this fix meant `exported`
        // (public/protected) only. §15.1 makes an inline-array EXTENT part of
        // the type, and an extent can be spelled as a const name on a
        // PUBLIC constructor signature —
        //   public class MxC<T>
        //     private const MAX: int := 2;
        //     public constructor(a: [MAX]int) … end constructor;
        // — where `constructor(a: [MAX]int)` is unambiguously part of the
        // exported surface (§13.1) even though `MAX` itself is `private`: the
        // VISIBILITY of the const that names an extent is an implementation
        // detail of the exporter, not a property of the signature it appears
        // in (§2.8.3 rule 3: "the artifact interface must carry enough to
        // reconstruct every public signature"). Without this widening,
        // `ctorBodyText` carries `[MAX]int` verbatim but no reconstruction
        // source declares `MAX`, so it re-parses unbound, TypeResolution
        // leaves `arraySizeValue` at -1, and codegen's `lowerTypeRef` answers
        // the unfoldable-extent placeholder — the #4514 guard now reports a
        // clean §15.1 diagnostic instead of reading an unset `llvm::Value*`,
        // but the construction is still rejected where the single-module twin
        // compiles. Only name + type + valueText cross (via `convertMember`,
        // identical to an exported const) — no storage, no ABI change, since
        // §22.12 emits no global for a const. Mirrors `includeForCtorBody`
        // (#695) / `includeForMethodBody` (#1224): the const stays
        // inaccessible outside the class; the stub exists solely for sema
        // name-resolution inside a re-parsed body or signature.
        bool isConst = !isMethod && !isField && !isAutoPropStorage &&
            dynamic_cast<const sema::ConstMemberSymbol*>(ms) != nullptr;
        bool includeForConst = isGenericMonomorphized && isConst &&
            !exported &&
            (member->visibility == ast::Visibility::Private ||
             member->visibility == ast::Visibility::Internal);
        // fix #2456 (§22.8 / §2.8.2-§2.8.3, v0.235): a non-static instance
        // field occupies a slot in the class's PHYSICAL layout regardless of
        // its §13 visibility — declaration order, not exported-surface
        // membership, drives §22.8's storage layout. Before this, a
        // private/internal field on a NON-generic class was invisible to
        // `out.members` entirely (only the generic-class case above,
        // `includeForMethodBody`, carried private fields, and only for sema
        // name-resolution in re-parsed bodies). `collectInstanceStorage`/
        // `classStruct` (LlvmBackend_Layout.cpp) walk an imported base's
        // `t->members` with NO visibility gate at all to lay out a LOCAL
        // derived class's own fields — so a hidden private base field left
        // every subsequent field one slot short of the exporter's own
        // compiled layout: the derived class's own first field silently
        // ALIASED the base's real (invisible) field's physical slot, and a
        // *direct* `new ImportedBase()` under-allocated the instance
        // entirely (missing the hidden field's slot) — a genuine heap-
        // buffer-overflow the moment the exporter's real (correctly-sized)
        // init/ctor/accessor bodies wrote to it. Confirmed via direct
        // instrumentation: the exporter's own compilation of a class with
        // `private _v: int := 42;` lays out `_v` at struct index 2; the
        // importer's reconstruction — before this fix — had ZERO storage
        // members for that same class, so a locally-declared subclass's own
        // `_own` field landed at index 2 too, aliasing `_v`.
        // A static field is excluded: it has no instance-layout footprint
        // (process-global storage, §22.12) — this fix is scoped to §22.8
        // instance layout only, not the separate static cross-module story.
        //
        // fix #2468 (§9.1/§22.8, v0.235): extended to RECORDS. This was
        // originally scoped to CLASSES ONLY because a positional record's
        // storage order interleaves body fields BEFORE the positional fields
        // in `t.members` (confirmed by instrumentation — a record's
        // positional field is appended to `t.members` AFTER its body fields,
        // regardless of source order), and `buildRecordValue`'s positional-
        // constructor-argument-to-slot mapping (LlvmBackend_Exprs2.cpp) used
        // to assume `args[i]` maps to `fields[i]` by raw storage index —
        // widening this for records regressed a previously-CORRECT read
        // (`r.x` went from the right value to 0 once a private record body
        // field became visible for layout). That ordering defect is now
        // root-caused and fixed by #2464: `buildRecordValue` maps each
        // positional argument to the correct POSITIONAL field (the trailing
        // `args.size()` entries of `fields`/`t->members`, which stay a
        // contiguous block regardless of body-field count) rather than by
        // raw index, so a newly-visible hidden body field only shifts WHERE
        // the positional block starts, never which entries are in it.
        // Re-verified directly (this issue): the exact repro that motivated
        // the classes-only scoping —
        //   public record Rec(x: int)
        //     private _hidden: int := 77;
        //     public property Hidden: int => _hidden;
        //   end Rec;
        // — now round-trips `r.x` correctly cross-module with this gate
        // widened (see xmod_record_private_field_layout_import_2468_test.cpp
        // T1). Classes have an analogous non-interleaving guarantee:
        // `collectInstanceStorage` always lays the base class's storage down
        // FIRST, monotonically, before any derived class's own fields
        // (§22.8), so a newly-visible base field only ever shifts LATER
        // fields.
        //
        // NOTE: this makes a private/internal record body field's STORAGE
        // SLOT visible (fixing the identical aliasing/under-allocation
        // hazard #2456 fixes for classes — §9.1's storage layout is a
        // property of declaration order, not of the §13 exported surface,
        // exactly as §22.8 is for classes) but does NOT make its declared
        // DEFAULT VALUE correct cross-module for a PRIVATE member — that
        // value replay gap is #2467, fixed in this same issue pair only for
        // the already-exported (public) case; see buildRecordValue
        // (LlvmBackend_Exprs2.cpp) and this loop's
        // `mm.valueText.clear()` below, which deliberately keeps a
        // layout-only member's carriage genuinely layout-only (no
        // initializer, no ABI change — mirrors the class precedent).
        bool isStaticFieldMember = false;
        for (auto mod : member->modifiers)
            if (mod == "static") { isStaticFieldMember = true; break; }
        // fix #2473 (§9.2/§23.1/§22.8): widen `includeForLayout` to also
        // match an instance auto-property (`isAutoPropStorage`, recognized
        // above) — the same storage-layout hazard #2456 (classes) / #2468
        // (records) fixed for plain fields applies verbatim to an
        // auto-property's compiler-generated backing slot. `isAutoPropStorage`
        // already excludes static auto-properties, so `!isStaticFieldMember`
        // is redundant for that arm but kept for the plain-field path; an
        // indexer (PropertySymbol with `isIndexer`) is excluded by
        // `hasAstAutoPropertyDecl` and never reaches this gate.
        bool includeForLayout = (isField || isAutoPropStorage) &&
            !exported && !isStaticFieldMember &&
            (t.kind == ast::TypeDeclKind::Class ||
             t.kind == ast::TypeDeclKind::Record);
        if (!exported && !includeForCtorBody && !includeForMethodBody &&
            !includeForConst && !includeForLayout &&
            !includeForDefaultHelper && !includeForVtableSlot)
            continue;
        MetaMember mm;
        if (convertMember(*member, inInterface, ctx, mm, isGenericMonomorphized, source)) {
            // fix #11040 (§2.8.3 rule 4 / §14.1, v0.366): what the body that
            // the code generator compiled for this member uses of the
            // instantiation; see common/ErasedBodyUse.hpp.
            if (const common::ErasedBodyUse* use = ctx.erasedBodyUse(member))
                mm.erasedBodyUse = *use;
            // fix #10610: a stub carried ONLY as a §22.10 default helper whose
            // signature names a NON-EXPORTED type cannot be re-declared by the
            // importer (the synthetic re-parse would not resolve the type and
            // would drop the WHOLE default). Decline to carry it: the default
            // then behaves exactly as on the base (the name is unbound, never
            // WORSE than before), and — the case that matters — it cannot
            // poison a default whose own names resolve (an overload of the
            // same name with an exported signature).
            //
            // fix #10785 fix-forward round 1: the hidden-type set is now
            // collected unconditionally (the VTABLE-SLOT carriage below needs
            // it), so this decline keeps its own trigger — the class carries
            // a lowerable pos-param default — to leave this path's behaviour
            // exactly as it was.
            if (includeForDefaultHelper && !includeForCtorBody &&
                !includeForMethodBody && !includeForConst && !includeForLayout &&
                !defaultSourceNames.empty() &&
                metaMemberSignatureNamesAny(mm, hiddenTypeNames))
                continue;
            // fix #10785 (§12.1 / §2.8.3 rule 4, v0.363): a member carried
            // ONLY to hold its VTABLE SLOT crosses as a SIGNATURE, like the
            // generic class's private-method stubs (#695) — no body text. The
            // body is not needed to place the slot, and a body would make the
            // importer re-parse and attach a private body it must never run
            // (the member is not callable from the consumer's source at all).
            if (includeForVtableSlot && !exported && !includeForCtorBody &&
                !includeForMethodBody && !includeForConst &&
                !includeForLayout && !includeForDefaultHelper) {
                mm.methodBodyText.clear();
                mm.propertyBodyText.clear();
                // fix #10785 fix-forward round 1 (§12.1 / §2.8.3 rule 3 /
                // rule 4, v0.363): a member carried ONLY to hold its VTABLE
                // SLOT whose signature names a NON-EXPORTED type cannot be
                // reconstructed by the importer — the importer's TypeRef for
                // that type is a qualified name it cannot resolve, and the
                // codegen then REFUSED THE WHOLE IMPORT ("cannot lower
                // imported Named type `Q.Secret`"): a program that compiled
                // and ran on the base stopped compiling (the fix-forward
                // review's FINDING 1).
                //
                // The importer needs the SLOT (its EXISTENCE and its INDEX —
                // every later virtual's slot is numbered after it), not a
                // callable declaration: the member is not callable from the
                // consumer's source (§13.1 keeps its visibility unchanged),
                // and the consumer cannot even NAME the type in its
                // signature, so it can neither call nor override the member
                // (§12.1's override must repeat the base member's
                // signature). So the member crosses as a SLOT PLACEHOLDER
                // (the `isVtableSlotOnly` bit): its shape crosses (name,
                // visibility, the virtual/abstract modifiers, a property's
                // setter bit) and the importer must not lower it.
                if (metaMemberSignatureNamesAny(mm, hiddenTypeNames)) {
                    mm.isVtableSlotOnly = true;
                    // A PROPERTY/INDEXER's type is lowered by the importer's
                    // accessor machinery (the extern it declares for the
                    // exporter's accessor, and the local thunk it builds for a
                    // derived class's slot), so a hidden-typed one is
                    // replaced by a primitive: the accessor is not callable
                    // from the consumer's source (§13.1), so its ABI is never
                    // observed by anyone. A METHOD's parameter types are NOT
                    // lowered (the importer declares the exporter's body for
                    // a slot placeholder with an OPAQUE type), and they are
                    // kept as they are so the member's SLOT KEY and its
                    // LINKAGE suffix stay exactly the ones the exporter
                    // computed (`methodSlotKey` / `functionName`: the name,
                    // the arity and each parameter's type spelling).
                    if (mm.kind == MetaMemberKind::Property ||
                        mm.kind == MetaMemberKind::Indexer) {
                        MetaType opaque;
                        opaque.kind = TypeKind::Primitive;
                        opaque.primitive = PrimitiveKind::Int;
                        if (metaTypeNamesAny(mm.type, hiddenTypeNames))
                            mm.type = opaque;
                        for (MetaParam& p : mm.params)
                            if (metaTypeNamesAny(p.type, hiddenTypeNames))
                                p.type = opaque;
                    }
                }
            }
            // A field included ONLY for layout (not otherwise exported, and
            // not already carried for generic-body name resolution) is
            // name-invisible outside the class — strip the initializer text
            // convertMember unconditionally attaches for any foldable field
            // initializer. Only the field's NAME, TYPE, and declaration-order
            // POSITION are needed to reconstruct the physical layout; the
            // default value is not, and dropping it keeps this genuinely a
            // layout-only carriage (mirrors the "no initializer, no ABI
            // change" contract the generic-class `includeForMethodBody` case
            // above already documents for the same reason).
            if (includeForLayout && !exported && !includeForMethodBody) {
                mm.valueText.clear();
                // fix #2860 (§2.8.2 definition-site visibility, v0.240): keep
                // `fieldInitText` for a GENERIC class. The whole reason this
                // clears the initializer carriage — "the default value is not
                // needed to reconstruct the physical layout" — holds only where
                // some OTHER mechanism replays the initializer, which for a
                // non-generic class is the exported `bz$<Type>$init`. A generic
                // class has none: its construction is monomorphized in the
                // consumer, so a private field's initializer that does not cross
                // is silently dropped there, exactly like a public one (and
                // §2.8.2's definition-site clause is explicit that the interface
                // "must therefore carry whatever internal machinery its exported
                // generic bodies reach"). This is the text the consumer names in
                // the §2.8.2 diagnostic; it adds no member, no slot and no ABI —
                // the member itself was already being carried for layout.
                //
                // fix #3723: also keep it for a NON-generic RECORD. This gate
                // is a second, independently-drifting spelling of the same
                // "isGenericMonomorphized alone" question the FieldDecl branch
                // above (§9.1/§9.2/§22.8) already widened to `(isGenericType
                // || Record)` — a record has no `bz$<Type>$init` at any
                // arity, so a PRIVATE record field's initializer needs the
                // same replay carriage a PUBLIC one now gets (this gate only
                // ever runs for `!exported` members, so the two never
                // overlap). Left untouched for a non-generic CLASS, matching
                // the FieldDecl branch's own exclusion.
                if (!isGenericMonomorphized && t.kind != ast::TypeDeclKind::Record)
                    mm.fieldInitText.clear();
            }
            out.members.push_back(std::move(mm));
        }
    }

    // §10 enum constants (declared on the TypeDecl, collected as symbols but
    // their values come from the AST per §10.1/§10.2).
    if (t.kind == ast::TypeDeclKind::Enum) {
        if (auto* td = dynamic_cast<const ast::TypeDecl*>(t.decl)) {
            // The symbol walk above already skipped EnumConstantSymbols (they
            // are not MemberSymbol-with-a-decl-type kinds we handle); compute
            // their values from the AST so §10.2 continuation is correct.
            // (EnumConstantSymbol is a MemberSymbol; convertMember returns
            // false for it, so it was filtered out — re-add here with values.)
            appendEnumConstants(*td, out);
        }
    }

    // §35.1 (fix #3144, family F9 of #3152): the choice's cases + payloads.
    // `convertMember` returns false for a ChoiceCaseSymbol (it is not one of
    // the MetaMemberKind shapes), so the symbol walk above filtered them out —
    // exactly as it filters EnumConstantSymbols, and re-added here for the same
    // reason.
    if (t.kind == ast::TypeDeclKind::Choice) appendChoiceCases(t, ctx, out);

    // §14 / #662c: for a GENERIC class, extract the destructor body source text
    // so the importer can run user destructor side-effects (#662 foundation C).
    // The destructor is skipped by convertMember (§13.3 not user-callable), so
    // we walk members here to find a DestructorDecl with a non-empty body.
    if (isGenericMonomorphized && !source.empty()) {
        for (sema::Symbol* ms : t.members) {
            const auto* ds = dynamic_cast<const sema::DestructorSymbol*>(ms);
            if (!ds) continue;
            if (auto* dd = dynamic_cast<const ast::DestructorDecl*>(ds->decl)) {
                if (!dd->body.empty() &&
                    dd->span.begin.offset < dd->span.end.offset &&
                    dd->span.end.offset <= source.size()) {
                    out.dtorBodyText = std::string(
                        source.substr(dd->span.begin.offset,
                                      dd->span.end.offset -
                                          dd->span.begin.offset));
                }
            }
            break;  // at most one destructor per class
        }
    }

    // §22.8 step 1 / §22.10 / §11.1 (#3911/#3916): the source text of this
    // class's OWN inheritance-clause argument list (the `(args...)` after the
    // first base type), for any class that declares one. The whole class-level
    // source carriage exists so a generic imported MIDDLE ancestor's OWN base
    // clause can be replayed locally (the #2374-class gap keeps
    // `TypeSymbol::decl` null for every import — see ModuleLoader.cpp's
    // TypeSymbol-shell comment — and the codegen helpers
    // `emitImplicitBase` / `prePopulateBasePositionalFields` both read
    // `primaryBaseCtorArgs` via `dynamic_cast<ast::TypeDecl*>(cls->decl)`).
    // Read from `t.decl->primaryBaseCtorArgs` (an `ast::TypeDecl`-only field —
    // a class-level property of the class's OWN decl, not of any member) for
    // exactly the same reason the ctor-body / method-body / field-init
    // carriages read from the AST's stamped spans: the parser stamps
    // `CallArgument::value->span` (#873 / Parser_Decls.cpp:3120-323), and
    // span-extracting the source gives the exporter-exact argument text.
    // The exporter does NOT canonicalize or rewrite — the importer re-parses
    // this text verbatim in a fresh SemaContext with a synthetic class header,
    // mirroring #662c's `dtorBodyText` (re-parses the dtor body verbatim in a
    // synthetic class header). Conditional on `hasPositionalFields` AND a
    // non-empty `primaryBaseCtorArgs`, so a class with no `hasPositionalFields`
    // base clause argument list is BYTE-IDENTICAL to a pre-#3916 build (the
    // field is left empty, `emitTypeDecl`'s guard skips the record, and the
    // module's header hash is unchanged).
    //
    // SEAM-DEBT: #3911 — and reused by the §22.16 invariant-text block below.
    // This is the EXPORTER: `t` is the local module's freshly-parsed type, so
    // the AST half is present by construction and the read is safe (same
    // argument `collectInvariants` records at its own identical read). The
    // cast is hoisted here rather than repeated so the #3152 seam ratchet's
    // per-file class-1 count does not rise for a second consumer of the very
    // same local-only fact.
    const auto* selfTd = !source.empty()
                             ? dynamic_cast<const ast::TypeDecl*>(t.decl)
                             : nullptr;
    if (t.hasPositionalFields && selfTd != nullptr &&
        !selfTd->primaryBaseCtorArgs.empty()) {
        std::string joined;
        for (std::size_t i = 0; i < selfTd->primaryBaseCtorArgs.size(); ++i) {
            const auto& a = selfTd->primaryBaseCtorArgs[i];
            if (!a.value) continue;
            const std::size_t begin = a.value->span.begin.offset;
            const std::size_t end = a.value->span.end.offset;
            if (begin >= end || end > source.size() ||
                a.value->span.begin.line == 0)
                continue;
            if (i > 0) joined += ", ";
            joined.append(source.substr(begin, end - begin));
        }
        out.baseCtorArgsText = std::move(joined);
    }

    // §22.16 / §2.8.2 (fix #4592): this class's OWN `invariant(E);` members,
    // re-rendered as source text so the importer can RE-PARSE them into live
    // expressions and evaluate them at §22.16's instrumentation points.
    //
    // WHY THE EXISTING CARRIAGE IS NOT ENOUGH. `out.invariants` (the §2.8.2
    // contract records, built by `typeInvariants` above) already crosses, and
    // `ModuleLoader` already publishes it as `TypeSymbol::invariantContracts`
    // — but a record's payload is `canonicalText`, whose §2.8.2 definition
    // replaces every name with its declaration-resolved, module-qualified
    // spelling. MEASURED: an exported `invariant(v > 0);` over the field `v`
    // canonicalizes to `InvLibA.BaseA.v > 0`, which does not re-parse into an
    // expression evaluable against `this`. §2.8.2 anticipates the split ("An
    // implementation may additionally carry each clause's display text
    // (original names) for diagnostics; display text never participates in
    // identity") — `ownInvariantText` is that second, identity-free channel.
    //
    // The exporter does NOT canonicalize or rewrite: the expression's span is
    // sliced out of `source` verbatim and wrapped back into an `invariant(…);`
    // member, exactly as #662c's `dtorBodyText` and #3916's `baseCtorArgsText`
    // slice their fragments. (v0.338, #5939: the `static` invariant form is a
    // compile error, so every invariant member here is a checked one.)
    //
    // Conditional on the class declaring at least one, so a module whose
    // classes declare none produces BYTE-IDENTICAL metadata to a pre-#4592
    // build (`emitTypeDecl`'s guard skips the record and `hashTypeDecl`'s
    // fold is guarded on the same predicate).
    if (t.kind == ast::TypeDeclKind::Class && selfTd != nullptr) {
        std::string joined;
        for (const auto& member : selfTd->members) {
            const auto* inv =
                dynamic_cast<const ast::InvariantDecl*>(member.get());
            if (!inv || !inv->expr) continue;
            const std::size_t begin = inv->expr->span.begin.offset;
            const std::size_t end = inv->expr->span.end.offset;
            if (begin >= end || end > source.size() ||
                inv->expr->span.begin.line == 0)
                continue;
            joined += "invariant(";
            joined.append(source.substr(begin, end - begin));
            joined += ");\n";
        }
        out.ownInvariantText = std::move(joined);
    }

    // §9.8 / §2.8.3 rule 4 (#3179, family F10 of umbrella #3152): the
    // §9.8 class wire SHAPE and `polymorphic(...)` REGISTRY, on the symbol
    // side (mirrors the place #3140's F2 work wrote them — see
    // `sema::TypeSymbol::serializedShape` / `::serializedPolyCases` in
    // Symbol.hpp). Until this line existed, the §9.8 class serialization
    // surface was correctly ELIGIBLE on the importer side (#3140's interlock
    // is gone, #3185 confirmed the choice-case surface is sound, and the
    // resolver's pre-pass writes the symbol shape on the local side) but the
    // shape and registry were NEVER WRITTEN to the wire — `t.decl` is non-
    // null here so the resolver ran, `t.serializedShape` is the resolver's
    // chosen "tree" / "graph" / "cyclic" string, and the importer has no
    // other path to learn it.
    //
    // Read from the SYMBOL, not from `t.decl->serializedClass->shape`, for
    // the same reason the other class-level deriving properties (the §31.4
    // exception base, #2950; the §28.9 dispose verdict, #3191; the built-in
    // interface bases, #3139) all read from the symbol here: the symbol is
    // what the resolver populates, and reading both sides would re-introduce
    // the AST / symbol drift this same family (F2 #3140) recorded. The
    // symbol-side writer IS authoritative on the local side, by the same
    // resolvability argument.
    //
    // Conditional on `kind == Class`: every non-class kind has an empty
    // shape and registry on the symbol, so a record / enum / choice with no
    // outgoing §9.8 carriage is byte-identical to a pre-#3179 build.
    if (t.kind == ast::TypeDeclKind::Class) {
        out.serializedShape = std::string(t.serializedShape);
        for (const auto& pc : t.serializedPolyCases) {
            MetaTypeDecl::MetaPolyCase outPc;
            outPc.discriminator = std::string(pc.discriminator);
            // The resolver populates SerializedPolyCase::type with a
            // sema::TypeSymbol (the resolved concrete type for the
            // registry entry). The wire carries a MetaType describing the
            // type by name and structure; since the registry's entries are
            // named type references (each `: ISerializable, IDeserializable`
            // is a class or interface, not a primitive or a generic
            // construction), the named-name-with-module form suffices — same
            // convention #3144 uses for `MetaChoicePayloadField::type` and
            // #3139 uses for `builtinInterfaceBases`. The Loader resolves
            // this on import via `convertAstType`, the same code path the
            // rest of the export uses.
            if (pc.type) {
                nameDeclaredType(outPc.type, *pc.type);
                if (!outPc.type.namedName.empty())
                    out.serializedPolyCases.push_back(std::move(outPc));
            } else {
                // No resolved concrete type: still emit the discriminator
                // (it can be useful as a hint in the importer's diagnostic);
                // the type field's error sentinel will surface as a
                // SerializationException at read.
                out.serializedPolyCases.push_back(std::move(outPc));
            }
        }
    }

    return out;
}

// Pin `gv` in the module's `llvm.used` list so it is never dead-stripped (it
// exists only to carry its section bytes; nothing references it). Reimplements
// the relevant slice of ModuleUtils::appendToUsed without depending on the
// TransformUtils LLVM component. `llvm.used` is an appending-linkage array of
// i8* in the special "llvm.metadata" section; we replace any existing one with
// a superset that includes `gv` (this module only ever adds one such global,
// so in practice there is no prior `llvm.used` to merge with).
void pinInLlvmUsed(llvm::Module& module, llvm::GlobalVariable* gv) {
    auto* ptrTy = llvm::PointerType::getUnqual(module.getContext());
    std::vector<llvm::Constant*> used;
    if (auto* existing = module.getGlobalVariable("llvm.used")) {
        if (auto* init =
                llvm::dyn_cast<llvm::ConstantArray>(existing->getInitializer())) {
            for (unsigned i = 0, n = init->getNumOperands(); i < n; ++i)
                used.push_back(init->getOperand(i));
        }
        existing->eraseFromParent();
    }
    used.push_back(llvm::ConstantExpr::getBitCast(gv, ptrTy));

    auto* arrTy = llvm::ArrayType::get(ptrTy, used.size());
    auto* newUsed = new llvm::GlobalVariable(
        module, arrTy, /*isConstant=*/false,
        llvm::GlobalValue::AppendingLinkage,
        llvm::ConstantArray::get(arrTy, used), "llvm.used");
    newUsed->setSection("llvm.metadata");
}

}  // namespace

// §26.5 rule 4 (#2329): preserve an extension block's declared `where` head in
// a compact source-like form. The loader re-parses these clauses into the
// synthetic ExtensionDecl; no constraint-resolution policy is duplicated in
// the metadata layer.
static std::string extensionConstraintTypeText(const ast::Type& t) {
    std::string out;
    if (t.name) {
        for (std::size_t i = 0; i < t.name->parts.size(); ++i) {
            if (i) out += '.';
            out += std::string(t.name->parts[i]);
        }
    }
    if (out.empty()) out = "?";
    if (!t.genericArgs.empty()) {
        out += '<';
        for (std::size_t i = 0; i < t.genericArgs.size(); ++i) {
            if (i) out += ", ";
            out += extensionConstraintTypeText(*t.genericArgs[i]);
        }
        out += '>';
    }
    if (t.nullable) out += '?';
    return out;
}

static std::vector<std::string> extensionConstraintTexts(
    const std::vector<ast::GenericConstraint>& constraints) {
    std::vector<std::string> out;
    out.reserve(constraints.size());
    for (const ast::GenericConstraint& gc : constraints) {
        std::string text = "where " + std::string(gc.typeParam) + ": ";
        if (!gc.modifierConstraint.empty()) {
            text += std::string(gc.modifierConstraint);
        } else {
            for (std::size_t i = 0; i < gc.items.size(); ++i) {
                if (i) text += ", ";
                const ast::ConstraintItem& item = gc.items[i];
                if (item.kind == "type" && item.typeArg)
                    text += extensionConstraintTypeText(*item.typeArg);
                else
                    text += std::string(item.kind);
            }
        }
        out.push_back(std::move(text));
    }
    return out;
}

// §26 / §2.5 (#735): convert one `public extension T` block into its wire form,
// or return false to skip it. `outShapeOnly` reports the RESOLUTION-ONLY
// shapes: a block whose cross-module dispatch is not exactly the exported
// `bz$ext$<T>$<M>` symbol, but whose SHAPE (head, `where` clause, member
// names) the importer must still see — see the fix #6966 note below.
static bool convertExtension(const sema::ExtensionSymbol& ext,
                             sema::SemaContext& ctx, MetaExtension& out,
                             bool& outShapeOnly,
                             std::string_view source,
                             std::string_view sourceFile) {
    const auto* decl = dynamic_cast<const ast::ExtensionDecl*>(ext.decl);
    if (decl == nullptr || !decl->targetType) return false;
    // §13.2 / §26.3: an `internal` block (the default) is not downstream-visible.
    if (decl->visibility != ast::Visibility::Public) return false;
    // §26.5 rule 4 (#2329): extension blocks are nameless, so diagnostics need
    // their original declaration site and complete declared head after import.
    out.sourceSpan.file = std::string(sourceFile);
    out.sourceSpan.beginLine = decl->span.begin.line;
    out.sourceSpan.beginColumn = decl->span.begin.column;
    out.sourceSpan.endLine = decl->span.end.line;
    out.sourceSpan.endColumn = decl->span.end.column;
    out.genericConstraints = extensionConstraintTexts(decl->genericConstraints);
    const sema::TypeRef* target = ctx.resolvedType(*decl->targetType);
    if (target == nullptr) return false;
    // fix #6966 (§26.4 / §2.8.2, v0.343): a block with `where` constraints, or
    // a head that binds a FREE type variable (`extension Box<T>`, or a head that
    // names no resolvable type at all), is NOT dispatchable across a module
    // boundary: the exported symbol was compiled against the exporter's
    // placeholder layout, so dispatching it importer-side needs the #783
    // monomorphization machinery, which does not exist for extension blocks
    // yet.
    //
    // Such a block used to be DROPPED here. Dropping it is what let #6966's
    // silent wrong answer through: the importer then saw only the exporting
    // module's OTHER, less specific block (`extension Object`) and bound THAT
    // one, printing its value, where the same-module program binds the
    // dropped block's member (§26.5.1's specificity order). §2.8.2 requires
    // the implementation to "reject the export, or the import, with a
    // diagnostic naming the shape" — it must never alter the instantiation's
    // semantics. So the shape is CARRIED (its head, its `where` clause and its
    // member names), and the importer refuses to dispatch it, naming it.
    //
    // The predicate is `sema::extensionHeadBindsFreeTypeVariable` — SHARED with
    // the importer (sema/ExprTypecheck.cpp), which must classify a carried
    // block the same way or it would dispatch a non-dispatchable block (a
    // silent wrong answer) or refuse a dispatchable one (a false rejection).
    //
    // fix #9247 (§26.4 / §26.5 rule 2, v0.359): the predicate asks the HEAD
    // question — §26.4 introduces a free type variable only in the extended
    // type's ARGUMENT positions, so the head's own declaration-less name (a
    // COMPILER BUILT-IN, which has no `ast::TypeDecl` and so carries
    // `declaration == nullptr`) is not one. The former head-level test also
    // fired on that name, so a `public extension TextReader` was classified as
    // a RESOLUTION-ONLY block: the exporter shipped it as a shape and the
    // importer REFUSED the call with §2.8.2's "the artifact interface cannot
    // carry that block's shape", although the block's head names a concrete
    // built-in class and the exporter DID emit its `bz$ext$<module>.<T>$<M>`
    // symbol. §26.5 rule 2 searches "the current module and all imported
    // modules" for extension blocks on the receiver's type, so such a block
    // must be dispatched.
    //
    // The `where`-clause half is the OTHER shape §26.4 names: the clause's
    // constraint is read at the receiver's instantiation, so the block applies
    // to some receivers and not others — an APPLICABILITY FILTER (§26.5.1),
    // never a ranking signal — and the exported symbol cannot express it.
    outShapeOnly = !decl->genericConstraints.empty() ||
                   sema::extensionHeadBindsFreeTypeVariable(target);
    // fix #6898 (§26.4 / §2.8.2 clause 2, v0.340): a GROUND head such as
    // `extension IList<int>` binds nothing, so its member is the exact
    // exported `bz$ext$IList$M` symbol and dispatches like any other
    // extension; before #6898 it was dropped from the metadata, so an
    // importer's `il.Foo` found no extension and a bare reference degraded to
    // a zero value. The ground head is exactly the shape the predicate above
    // does NOT flag.
    out.target = convertType(target);
    out.visibility = toMetaVisibility(decl->visibility, /*inInterface=*/false);
    for (sema::Symbol* m : ext.members) {
        // fix #2583 (§26.3, §26.5 step 2, v0.236): the prior declaration
        // accepted only methods and silently dropped property members on the
        // (incorrect) rationale that "A property has no exported accessor
        // symbol (it is inlined at the use site), so only methods cross". The
        // inlining-at-use-site story is true for a LOCAL extension property
        // (codegen calls computedGetterOf, which lowers the body in the local
        // sema context). For a CROSS-MODULE extension property the importer
        // has no local sema body to call, so the property must ride the wire
        // and the importer must re-parse + attach the body — exactly mirroring
        // how a generic-class property rides in `propertyBodyText` (#2893).
        // The method branch below is unchanged.
        if (auto* prop = dynamic_cast<const sema::PropertySymbol*>(m)) {
            // §26.3: an extension property is expression-bodied only
            // (`property Name: Type => expr;`); the block-accessor and auto
            // forms are not admitted by parser/sema. Restate the gate here
            // as a belt-and-braces — a stale or buggy AST shape that reaches
            // this site gets the same decline.
            auto* pd = dynamic_cast<const ast::PropertyDecl*>(prop->decl);
            if (pd == nullptr) continue;
            if (pd->bodyKind != ast::PropertyBodyKind::Expression) continue;
            if (pd->isIndexer) continue;
            if (!isExportedMember(prop->visibility, /*inInterface=*/false))
                continue;
            // (Generic extension properties are impossible by construction:
            // PropertySymbol carries no genericParams — only FunctionSymbol /
            // MethodSymbol / TypeSymbol / ExtensionSymbol do, and the parser /
            // sema never admit a generic property. Importer-side
            // monomorphization is required only for generic methods, handled
            // below.)
            MetaMember mm;
            // Reuse the regular Property-branch of convertMember: it sets
            // kind=Property, type, hasGetter/hasSetter (true/false — §26.3
            // computed read-only), isAutoProperty=false (extensions are
            // never auto), setterVisibility=Public, and — when source
            // carries the full PropertyDecl span — propertyBodyText so the
            // importer can re-parse it. visibility/modifiers ride alongside.
            //
            // fix #3362 (v0.NNN, §26.3 / §26.5 step 2 / §2.8.3): the prior
            // version of this call passed `isGenericType=false`, which meant
            // the Property branch's `propertyBodyText` gate (originally
            // written for the §14.1/#2893 generic-class case) saw false and
            // silently left the body text empty — the importer-half fix
            // (#3362) cannot re-parse a body that was never serialized. Pass
            // `wantPropertyBodyText=true` so the exporter actually carries
            // the source span. The importer mirrors `parseAndAttachProperty
            // Body`'s class-side machinery for the extension side
            // (ModuleLoader.cpp parseAndAttachExtensionPropertyBody).
            //
            // fix #6966 (§26.4 / §2.8.2, v0.343): a RESOLUTION-ONLY block
            // (a free-variable head or a `where` clause) carries NO property
            // body: the importer re-parses that body in ITS OWN context, and
            // a body written against the exporter's block-level type
            // parameter does not resolve there. The block's shape is enough
            // for the importer to refuse the call and name the shape.
            if (convertMember(*prop, /*inInterface=*/false, ctx, mm,
                              /*isGenericType=*/false, source,
                              /*wantPropertyBodyText=*/!outShapeOnly)) {
                // §26.3: extension properties have no setter — the spec read
                // "computed read-only properties" is the only form. Force the
                // wire shape to match even if the exporter-derived conversion
                // accidentally disagreed (a defensive belt).
                mm.hasSetter = false;
                out.members.push_back(std::move(mm));
            }
            continue;
        }
        auto* meth = dynamic_cast<const sema::MethodSymbol*>(m);
        // §26.3: extensions declare methods and computed read-only properties.
        // A property has no exported accessor symbol (it is inlined at the use
        // site), so only methods cross; a generic extension method would need
        // importer-side monomorphization (as above).
        //
        // fix #6966 (§26.4 / §2.8.2, v0.343): in a RESOLUTION-ONLY block the
        // member's NAME and ARITY are what the importer needs (to rank the
        // block against the exporting module's dispatchable blocks and to
        // refuse the call naming the shape); the member is never dispatched,
        // so its signature is carried for resolution alone.
        if (meth == nullptr || meth->isOperator) continue;
        //
        // fix #7223 (§26.4 / §2.8.2 / §26.5.1, v0.344): a GENERIC method
        // cannot be carried WITH A BODY — the importer has no
        // monomorphization machinery for an extension block's generic member
        // — so the method branch used to skip it outright. In a
        // RESOLUTION-ONLY block (a free-variable head or a `where` clause)
        // that skip emptied `out.members`, and the `!out.members.empty()`
        // rule below then DROPPED the whole block: the importer never saw
        // the more specific block, bound the exporting module's LESS
        // SPECIFIC one, and answered with its value (measured: same-module
        // printed 2, cross-module printed 1, exit 0 — a silent wrong
        // answer, the #6966 failure mode).
        //
        // §2.8.2: "An implementation unable to carry some body shape in its
        // interface format must reject the export, or the import, with a
        // diagnostic naming the shape; it must not alter the
        // instantiation's semantics." Carrying the SHAPE (the member's name
        // and arity — the two things the importer needs to rank the block
        // and to refuse the call naming the shape) is the same carriage
        // #6966 established for a resolution-only block's ordinary members:
        // the member is never dispatched, so its signature rides the wire
        // for resolution alone.
        //
        // A DISPATCHABLE block (a ground head) skipped its generic members:
        // there the importer WOULD dispatch the carried member, and the
        // exporter emits ONE symbol for an extension block's generic member
        // (`bz$ext$<module>.<Target>$<M>`) compiled against the PLACEHOLDER
        // layout — the importer would call it with the concrete layout.
        // MEASURED by carrying it anyway: an int-typed type argument "works"
        // only by ABI luck, and a value-typed one fails the LLVM verifier
        // ("Call parameter type does not match function signature" — the
        // placeholder pointer against the concrete `%record`). That is the
        // #2884 unsoundness class, so the DISPATCH is not an option.
        //
        // fix #7280 (§26.4 / §2.8.2 / §26.5.1, v0.344): the DISPATCH is not
        // an option, but the CARRY is — and the carry is what the refusal
        // needs. Skipping the member emptied `out.members`, and the
        // `!out.members.empty()` rule below then DROPPED the whole block: the
        // importer never saw the MORE SPECIFIC block, bound the exporting
        // module's LESS SPECIFIC one, and answered with its value (measured:
        // same-module printed 2, cross-module printed 1, exit 0 — the silent
        // wrong answer #6966 fixed for the resolution-only spelling). So the
        // generic member of a DISPATCHABLE block rides the wire as a SHAPE
        // (its name, arity and type parameters — the three things the
        // importer needs to RANK the block and to REFUSE the call naming the
        // shape), exactly as #6966's resolution-only carriage carries a
        // resolution-only block's ordinary members.
        //
        // The importer refuses that member (§2.8.2, implemented in
        // sema/ExprTypecheck.cpp's `lookupExtensionMember`) instead of
        // dispatching it; the refusal is PER MEMBER, so the block's ORDINARY
        // members — whose exported symbols carry the CONCRETE layout and are
        // dispatchable — keep working.
        if (!isExportedMember(meth->visibility, /*inInterface=*/false)) continue;
        if (dynamic_cast<const ast::MethodDecl*>(meth->decl) == nullptr) continue;
        MetaMember mm;
        if (convertMember(*meth, /*inInterface=*/false, ctx, mm,
                          /*isGenericType=*/false, source)) {
            // fix #7280: the SHAPE rides ALONE — a body must not cross for a
            // member the importer may never dispatch (the exporter's one
            // symbol per member name is compiled against the placeholder
            // layout, so a body would advertise a dispatch that §2.8.2
            // forbids). A RESOLUTION-ONLY block's member keeps its body
            // (the #6966/#7223 carriage is unchanged).
            if (!outShapeOnly && !meth->genericParams.empty())
                mm.methodBodyText.clear();
            out.members.push_back(std::move(mm));
        }
    }
    return !out.members.empty();
}

namespace {

// fix #11111 (§2.8.2, v0.369): the interface "must be sufficient for a consumer,
// given only the artifact". The layout of an exported type needs the types of its
// private fields, and those may be types that are not exported. Carry each such
// type that the interface refers to, and what it refers to in turn.
void appendCarriedTypes(ModuleMetadata& md, sema::SemaContext& ctx) {
    std::unordered_map<std::string, const sema::TypeSymbol*> unexported;
    const auto collect = [&](const auto& self, const sema::TypeSymbol& t,
                             bool exported) -> void {
        if (!exported) unexported.emplace(t.arityEnclosingPath(), &t);
        const bool inInterface = t.kind == ast::TypeDeclKind::Interface;
        for (const sema::Symbol* m : t.members)
            if (auto* nested = dynamic_cast<const sema::NestedTypeSymbol*>(m))
                if (nested->type)
                    self(self, *nested->type,
                         exported &&
                             isExportedMember(nested->visibility, inInterface));
    };
    for (const sema::Symbol* child : ctx.module()->children)
        if (auto* t = dynamic_cast<const sema::TypeSymbol*>(child))
            collect(collect, *t, isExportedType(*t));

    std::vector<const sema::TypeSymbol*> reached;
    const std::function<void(const MetaType&)> reach = [&](const MetaType& t) {
        if (t.origin != NamedOrigin::Declared ||
            t.declaringModule != md.moduleName)
            return;
        auto it = unexported.find(sema::TypeSymbol::arityKeyFor(
            t.namedName, t.genericArgs.size()));
        if (it == unexported.end()) return;
        reached.push_back(it->second);
        unexported.erase(it);
    };
    forEachNamedType(md, reach);
    for (std::size_t i = 0; i < reached.size(); ++i) {
        MetaCarriedType c;
        c.enclosingTypePath = reached[i]->enclosingTypePath;
        c.declaration = convertTypeDecl(*reached[i], ctx, /*source=*/{});
        // A nested type is carried by itself when something refers to it.
        std::erase_if(c.declaration.members, [](const MetaMember& m) {
            return m.kind == MetaMemberKind::NestedType;
        });
        forEachNamedType(c.declaration, reach);
        md.carriedTypes.push_back(std::move(c));
    }
}

}  // namespace

ModuleMetadata buildModuleMetadata(sema::SemaContext& ctx,
                                    std::string_view source,
                                    std::string_view sourceFile) {
    ModuleMetadata md;
    sema::ModuleSymbol* mod = ctx.module();
    if (mod == nullptr) return md;  // no module (front-end error path)

    // §2.1: the module name is the full dotted form (`module Bank.Core;` →
    // "Bank.Core"). It is the identity a downstream `import` matches (§13.4), so
    // the metadata must carry the WHOLE qualified name. ModuleSymbol::name holds
    // only the last identifier ("Core"), so reconstruct the dotted name from the
    // ModuleDecl's QualifiedName.
    md.moduleName = std::string(mod->name);
    if (auto* mdecl = dynamic_cast<const ast::ModuleDecl*>(mod->decl)) {
        if (mdecl->name && !mdecl->name->parts.empty()) {
            std::string dotted;
            for (std::size_t i = 0; i < mdecl->name->parts.size(); ++i) {
                if (i != 0) dotted += '.';
                dotted += std::string(mdecl->name->parts[i]);
            }
            md.moduleName = std::move(dotted);
        }
    }

    // fix #6898 (§26.5 rule 4 / §26.5.1 / §2.8.2 clause 2, v0.340): names of
    // downstream-VISIBLE extension members this module does NOT export (a
    // free-variable head such as `public extension Box<T>`, a `where` block,
    // a generic member), and the exported GROUND generic blocks. An importer
    // that saw `public extension Box<int>`'s `Foo` but not
    // `public extension Box<T>`'s would bind the former where the same-module
    // program reports §26.5.1's ambiguity (identical substituted heads), or
    // where a more specific unexported head (`IList<T>` over `IEnumerable<int>`)
    // wins. So a ground block's member sharing such a name is withheld: the
    // importer then finds no such extension member, never a body the
    // same-module program would not bind.
    std::unordered_set<std::string> unexportedVisibleExtNames;
    std::vector<std::size_t> groundGenericExtIdx;

    for (sema::Symbol* child : mod->children) {
        // §26 / §2.5 (#735): a `public extension T` block IS part of the
        // exported surface — §26.5 step 2 requires an importer to search "all
        // imported modules" for extension blocks on the receiver's type.
        if (auto* ext = dynamic_cast<const sema::ExtensionSymbol*>(child)) {
            MetaExtension me;
            bool shapeOnly = false;
            bool converted = convertExtension(*ext, ctx, me, shapeOnly, source,
                                               sourceFile);
            const auto* edecl =
                dynamic_cast<const ast::ExtensionDecl*>(ext->decl);
            if (edecl && edecl->visibility == ast::Visibility::Public) {
                std::unordered_set<std::string> exportedNames;
                // fix #6966 (§26.4 / §2.8.2, v0.343): a RESOLUTION-ONLY
                // block's members are NOT exported — the importer cannot
                // dispatch them — so their names stay in the
                // "visible but not exported" set below, and a ground generic
                // block's same-named member is still withheld (the #6898
                // rule). What the shape adds is that the IMPORTER now SEES
                // the block, so it can refuse the call and NAME the shape
                // instead of silently binding a less specific block.
                if (converted && !shapeOnly)
                    for (const MetaMember& mm : me.members)
                        // fix #7280 (§26.4 / §2.8.2, v0.344): a GENERIC
                        // member of a DISPATCHABLE block rides the wire as a
                        // SHAPE (§26.4's generic method cannot be carried
                        // WITH a body, and the importer must not dispatch
                        // it), so — exactly like a resolution-only block's
                        // members above — its NAME stays in the "visible
                        // but not exported" set: a ground generic block's
                        // same-named member is still withheld (the #6898
                        // rule), because the importer could otherwise bind
                        // that member where the same-module program binds
                        // the generic one.
                        if (mm.genericParams.empty())
                            exportedNames.insert(mm.name);
                for (sema::Symbol* m : ext->members) {
                    bool visible = false;
                    if (auto* p = dynamic_cast<const sema::PropertySymbol*>(m))
                        visible = isExportedMember(p->visibility, false);
                    else if (auto* mt = dynamic_cast<const sema::MethodSymbol*>(m))
                        visible = isExportedMember(mt->visibility, false);
                    std::string n(m->name);
                    if (visible && !exportedNames.count(n))
                        unexportedVisibleExtNames.insert(std::move(n));
                }
            }
            if (converted) {
                // fix #6966 (§26.4 / §2.8.2, v0.343): only a DISPATCHABLE
                // block with a ground generic head is a candidate for the
                // #6898 withhold below; a resolution-only block is not
                // withholdable (it carries no dispatchable member at all).
                if (!shapeOnly && edecl && edecl->targetType &&
                    !edecl->targetType->genericArgs.empty())
                    groundGenericExtIdx.push_back(md.extensions.size());
                md.extensions.push_back(std::move(me));
            }
            continue;
        }
        auto* ts = dynamic_cast<const sema::TypeSymbol*>(child);
        if (ts == nullptr) continue;  // aliases/externs: see note
        if (!isExportedType(*ts)) continue;  // §13.2 internal types not exported
        // §2.20/#2047: the auto-imported stdlib prelude decl (Result) is NOT
        // part of this module's public interface — every importer injects its
        // own copy, so exporting it would (a) pollute the interface with a
        // decl the module never wrote and (b) mis-kind it as a Class in the
        // schema (Choice has no MetaTypeDeclKind yet, #2121). Also keeps the
        // driver-path metadata identical to the metadata-only build path (the
        // object_section_roundtrip pin).
        if (auto* td = dynamic_cast<const ast::TypeDecl*>(ts->decl))
            if (td->isSynthesizedPrelude) continue;
        md.types.push_back(convertTypeDecl(*ts, ctx, source));
        md.exports.push_back(std::string(ts->name));  // §2.4 exported name
    }

    // fix #6898 (§26.5.1, v0.340): withhold a ground generic block's member
    // that shares its name with a visible-but-unexported one (see above).
    if (!unexportedVisibleExtNames.empty()) {
        for (auto it = groundGenericExtIdx.rbegin();
             it != groundGenericExtIdx.rend(); ++it) {
            auto& members = md.extensions[*it].members;
            members.erase(
                std::remove_if(members.begin(), members.end(),
                               [&](const MetaMember& mm) {
                                   return unexportedVisibleExtNames.count(
                                              mm.name) != 0;
                               }),
                members.end());
            if (members.empty())
                md.extensions.erase(md.extensions.begin() +
                                    static_cast<std::ptrdiff_t>(*it));
        }
    }

    // NOTE (decline-with-reasons, CLAUDE.md §4): the schema also carries
    // top-level functions (MetaFunction) and constants (MetaConstant), but the
    // current AST/parser has NO module-level free-function or free-const
    // TopDecl — TopDecl is only TypeDecl / TypeAlias / ExtensionDecl /
    // ExternBlock (ast::SourceFile::topDecls). So nothing populates md.functions
    // / md.constants here; the fields stay empty until that grammar lands. Type
    // aliases and extern blocks are likewise out of this increment's scope
    // (their cross-module-import semantics are Increment 3+). Extension blocks
    // ARE exported (§26 / #735) — see the loop above and MetaExtension.
    appendCarriedTypes(md, ctx);
    return md;
}

std::size_t embedModuleMetadata(llvm::Module& module, sema::SemaContext& ctx,
                                std::string_view source, bool isExecutable,
                                std::string_view sourceFile) {
    // §2.6 step 4: build → serialize → embed. Build the by-value metadata for
    // the just-compiled module and serialize it with Increment 1's bitstream
    // codec.
    ModuleMetadata md = buildModuleMetadata(ctx, source, sourceFile);
    // §2.8.4 rule 1 / rule 4 (issue #1733, schema v6): record the artifact kind
    // so module::loadDependency can reject this artifact if it is presented as a
    // dependency while being an executable (it carries a native entry symbol).
    md.isExecutable = isExecutable;
    std::vector<std::uint8_t> bytes = serialize(md);

    llvm::LLVMContext& llvm = module.getContext();
    // A byte array constant holding the serialized blob.
    auto* i8 = llvm::Type::getInt8Ty(llvm);
    auto* arrTy = llvm::ArrayType::get(i8, bytes.size());
    std::vector<llvm::Constant*> elems;
    elems.reserve(bytes.size());
    for (std::uint8_t b : bytes)
        elems.push_back(llvm::ConstantInt::get(i8, b));
    llvm::Constant* init = llvm::ConstantArray::get(arrTy, elems);

    // A constant global placed in the dedicated `.bezel.meta` section. The
    // section name carries the bytes into the object (a non-allocated
    // SHT_PROGBITS section the linker preserves by name into the final
    // artifact). The downstream tool recovers the bytes by section name (objcopy
    // / LLVM object API), not by symbol.
    //
    // The object-emission path (codegen::emitObjectFile) runs GlobalDCE before
    // lowering (#10516), which deletes an unreferenced private global; nothing
    // references this one, so it survives only because we pin the global in
    // `llvm.used` by hand, a GlobalDCE root (the
    // ModuleUtils::appendToUsed helper would pull in the TransformUtils LLVM
    // component, which is not linked; building the array directly avoids that
    // extra dependency).
    auto* gv = new llvm::GlobalVariable(
        module, arrTy, /*isConstant=*/true,
        llvm::GlobalValue::PrivateLinkage, init, kMetadataGlobalName);
    gv->setSection(kMetadataSectionName);
    gv->setAlignment(llvm::Align(1));
    pinInLlvmUsed(module, gv);

    return bytes.size();
}

}  // namespace bezel::module
