#pragma once

// fix #10630 (§22.6 / §2.8.2 / §2.8.3 rule 4, v0.361) — the CANONICAL
// SIGNATURE KEY of a member, and the LINKAGE SUFFIX it contributes.
//
// THE DEFECT THIS KEY REMOVES. An imported class's exported OVERLOAD used to
// bind to the WRONG LLVM symbol: the exporter named every method
// `bz$<Class>$<method>` and let LLVM's own uniquifier disambiguate the
// same-named ones by a SUFFIX (`.2`, `.3`, …) assigned in DEFINITION ORDER,
// while the importer — which sees only the EXPORTED surface — asked LLVM for
// the same base name and got ITS OWN suffix sequence. The two sequences
// disagree as soon as a NON-exported sibling shares the name (the private
// overload is not in the metadata, so the importer cannot count it), so the
// consumer's call reached a DIFFERENT overload's body and silently observed
// that sibling's value.
//
// §22.6 defines an overload set by ARITY and PARAMETER TYPES, so the
// disambiguator a linker symbol needs is exactly that: the SIGNATURE. This
// key is that signature, rendered as one canonical string, so the exporter
// and the importer compute the SAME suffix for the SAME member — keyed by
// its full signature, never by its NAME or by DECLARATION ORDER.
//
// THE TWO SIDES AGREE BY CONSTRUCTION. The key is rendered from a
// `sema::TypeRef`:
//   * the EXPORTER renders the resolved TypeRef of the declaration;
//   * the IMPORTER renders the TypeRef that `ModuleLoader::convert` rebuilt
//     from the wire's `MetaType` — a field-for-field structural copy of the
//     very MetaType the exporter wrote.
// The rendering below is the one `ModuleLoader`'s `typeRefSigText` uses (the
// importer's established §14/#705 signature identity, which
// `metaTypeSigText` mirrors), with ONE addition: the Named arm also accepts
// the AST spelling (`astNode`), which is what a LOCAL, not-yet-exported
// reference carries (its `importedName` is empty by construction — see
// `sema::TypeRef::importedName`). That addition is what makes the EXPORTER's
// rendering of a builtin / type-parameter reference ("Array", "T") agree with
// the IMPORTER's rendering of the same reference (the wire's `namedName`).
//
// The known limitation is the one the importer's own signature identity
// already has (#4521): a Named type renders as its QUALIFIED type name, and
// that name is MODULE-INDEPENDENT (§11.6 / §2.8.3 rule 3: the declaring
// module is a separate component of a type's identity), so two overloads
// that differ ONLY in a parameter type whose simple name is the same in two
// different modules would share a key. The importer's method matching
// (§14/#705) already renders that pair identically; this key does not make
// it worse.

#include <string>
#include <string_view>

#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// The canonical TEXT of one parameter type — the §14/#705 signature identity
// (ModuleLoader's `typeRefSigText`), with the AST spelling added for the
// exporter's side of a reference that has no declaration and no imported name.
inline std::string signatureKeyTypeText(const sema::TypeRef* tr) {
    if (!tr) return "?";
    switch (tr->kind) {
        case sema::TypeRef::Kind::Unit:
            return "()";
        case sema::TypeRef::Kind::Primitive: {
            using P = sema::PrimitiveType;
            switch (tr->primitive) {
                case P::Bool:    return "bool";
                case P::Char:    return "char";
                case P::String:  return "string";
                case P::Byte:    return "byte";
                case P::SByte:   return "sbyte";
                case P::Short:   return "short";
                case P::UShort:  return "ushort";
                case P::Int:     return "int";
                case P::UInt:    return "uint";
                case P::Long:    return "long";
                case P::ULong:   return "ulong";
                case P::Float:   return "float";
                case P::Double:  return "double";
                case P::Decimal: return "decimal";
                case P::Object:  return "Object";
                default:         return "?";
            }
        }
        case sema::TypeRef::Kind::Named: {
            std::string s;
            if (tr->declaration) {
                // The QUALIFIED type name ("Outer.Box" for a §11.6 nested
                // type), NOT the simple one: the wire's `namedName` is
                // `declaration->qualifiedTypeName()` (ModuleMetadataBuilder's
                // Named arm), and the importer's `importedName` — the spelling
                // it falls back to when the reference resolves to no
                // declaration — IS that very string. Rendering the qualified
                // name here makes the exporter's key, the wire's `namedName`
                // and the importer's key the same text in EVERY case, whether
                // the importer resolved the type (`declaration` set) or not
                // (`importedName` set).
                s = tr->declaration->qualifiedTypeName();
            } else if (!tr->importedName.empty()) {
                // The importer's spelling: `ModuleLoader::convert` copies the
                // wire's `namedName` here.
                s = std::string(tr->importedName);
            } else if (tr->astNode && tr->astNode->name &&
                       !tr->astNode->name->parts.empty()) {
                // The EXPORTER's spelling for a reference with no declaration
                // and no imported name: a builtin head ("Array"), an
                // alias-transparent head ("OwningArray"), or a type-parameter
                // name ("T"). It is the same string the wire's `namedName`
                // carries (ModuleMetadataBuilder::convertType's Named arm),
                // so the importer renders the same text for it.
                s = tr->aliasResolvedHead.empty()
                        ? std::string(tr->astNode->name->parts[0])
                        : std::string(tr->aliasResolvedHead);
            } else {
                return "?";
            }
            if (!tr->genericArgs.empty()) {
                s += '<';
                for (std::size_t i = 0; i < tr->genericArgs.size(); ++i) {
                    if (i) s += ',';
                    s += signatureKeyTypeText(tr->genericArgs[i]);
                }
                s += '>';
            }
            return s;
        }
        case sema::TypeRef::Kind::Function: {
            std::string s = "(";
            for (std::size_t i = 0; i < tr->funcParams.size(); ++i) {
                if (i) s += ',';
                if (!tr->funcParams[i].modifier.empty())
                    s += std::string(tr->funcParams[i].modifier) + " ";
                s += signatureKeyTypeText(tr->funcParams[i].type);
            }
            s += ")->";
            if (tr->funcReturnOwned) s += "owned ";
            s += signatureKeyTypeText(tr->funcReturn);
            return s;
        }
        case sema::TypeRef::Kind::InlineArray: {
            std::string s = "[";
            s += tr->arraySizeValue > 0 ? std::to_string(tr->arraySizeValue)
                                        : "?";
            if (tr->arrayOwned) s += " owned";
            s += ']';
            s += signatureKeyTypeText(tr->arrayElement);
            return s;
        }
        default:
            return "?";  // Error: the sentinel kind has no canonical spelling
    }
}

// The canonical TEXT of one parameter type, with the §3.3 nullability mark.
inline std::string signatureKeyTypeTextWithNull(const sema::TypeRef* tr) {
    std::string s = signatureKeyTypeText(tr);
    if (tr && tr->nullable && tr->kind != sema::TypeRef::Kind::InlineArray)
        s += '?';
    return s;
}

// One parameter of a member, as the SIGNATURE KEY sees it: its modifier
// (§22.3's `ref` / `out` / `owned`) and its resolved type.
struct SignatureParam {
    std::string_view modifier;
    const sema::TypeRef* type = nullptr;
};

// The canonical SIGNATURE KEY of a member: its parameter list, rendered as
// "modifier type,modifier type" (the §22.6 overload identity). A member with
// NO parameters has the EMPTY key — it cannot be overloaded against anything
// else in its class, so its linkage symbol keeps the name it always had.
inline std::string memberSignatureKeyText(const std::vector<SignatureParam>& params) {
    std::string key;
    for (const SignatureParam& p : params) {
        if (!key.empty()) key += ',';
        if (!p.modifier.empty()) {
            key += std::string(p.modifier);
            key += ' ';
        }
        key += signatureKeyTypeTextWithNull(p.type);
    }
    return key;
}

// `text` as a part of a linker symbol: every character outside [A-Za-z0-9]
// becomes "_<hex>_". The result is legal unquoted, and two different texts never
// encode to the same one.
inline std::string encodeForSymbolName(std::string_view text) {
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9');
        if (safe) {
            out += c;
            continue;
        }
        const unsigned char u = static_cast<unsigned char>(c);
        out += '_';
        out += kHex[(u >> 4) & 0xF];
        out += kHex[u & 0xF];
        out += '_';
    }
    return out;
}

// The LINKAGE SUFFIX a member's signature contributes to its symbol name:
// "$" + the ENCODED key, or the empty string for a parameterless member.
inline std::string memberSignatureKeySuffix(const std::vector<SignatureParam>& params) {
    const std::string key = memberSignatureKeyText(params);
    return key.empty() ? "" : "$" + encodeForSymbolName(key);
}

}  // namespace bezel::sema
