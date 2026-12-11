#pragma once

// The spelling of a resolved type reference, for diagnostics that name a
// CONSTRUCTED type.
//
// fix #9052 (§14.2 *Constraints* / §14.1 *Instantiation and its site*,
// v0.359): the §14.2 constraint diagnostic names the bound the constraint
// states AT THE INSTANTIATION SITE. A bound is read there AFTER the
// instantiation's own type arguments are substituted into it (§14.1: "An
// instantiation of a generic declaration is the constructed type or
// constructed member obtained by substituting type arguments for its type
// parameters"), so the name the diagnostic carries is `IEntity<int>` — the
// SUBSTITUTED bound. The head-name-only spelling drops the type argument, and
// that is what issue #9052 reports.
//
// ONE spelling for BOTH constraint sites — the type-instantiation site
// (`Resolver::checkOneConstraint`, src/sema/TypeResolution_Checks.cpp) and the
// generic-method call site (`ExprTC::checkMethodGenericConstraints`,
// src/sema/ExprTypecheck_Calls.cpp) — so the two cannot drift. The file-local
// spellers those files already carry (`spellReturnTypeForDiag`,
// `spellTypeRefForDiag`) answer other questions (a return type, a ref/out
// unification operand) and are left alone.
//
// It lives here rather than in `TypeRef.hpp` because a Named TypeRef's
// DECLARATION is a `TypeSymbol*`, and `TypeSymbol` is only complete in
// `Symbol.hpp` — `TypeRef.hpp` sees it forward-declared.

#include <string>

#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// The type-argument SUFFIX of a CONSTRUCTED reference — `<string, int>` —
// or "" when the reference names no type arguments.
//
// fix #10614 (§14.2 *Constraints* / §14.1 *Instantiation and its site*,
// v0.361): the §14.2 constraint diagnostic names the offending TYPE
// ARGUMENT, and the argument's OWN type arguments are part of its identity
// (§14.1: an instantiation is the constructed type obtained by substituting
// type arguments for its type parameters): `Foo<string>` and `Foo<bool>` are
// two DIFFERENT types, and the head name alone cannot tell the reader which
// one failed.
//
// The list is spelled HERE, once, and every argument in it by the SAME
// speller (`spellTypeRefWithArgs`), so a nested argument keeps its own type
// arguments too (`Foo<Bar<int>>`).
inline std::string spellTypeArgsSuffix(const TypeRef* t);

// `IEntity<int>`, `Dictionary<string, int>`, `int?`, `[2]int`, `unit` — the
// resolved reference's own spelling, WITH its type arguments.
inline std::string spellTypeRefWithArgs(const TypeRef* t) {
    if (!t) return "?";
    switch (t->kind) {
        case TypeRef::Kind::Primitive: {
            using P = PrimitiveType;
            const char* n = "?";
            switch (t->primitive) {
                case P::Bool:    n = "bool";    break;
                case P::Char:    n = "char";    break;
                case P::String:  n = "string";  break;
                case P::Byte:    n = "byte";    break;
                case P::SByte:   n = "sbyte";   break;
                case P::Short:   n = "short";   break;
                case P::UShort:  n = "ushort";  break;
                case P::Int:     n = "int";     break;
                case P::UInt:    n = "uint";    break;
                case P::Long:    n = "long";    break;
                case P::ULong:   n = "ulong";   break;
                case P::Float:   n = "float";   break;
                case P::Double:  n = "double";  break;
                case P::Decimal: n = "decimal"; break;
                case P::Object:  n = "Object";  break;
                default:         n = "?";       break;
            }
            std::string s(n);
            if (t->nullable) s += '?';
            return s;
        }
        case TypeRef::Kind::Named: {
            std::string s = t->declaration ? std::string(t->declaration->name)
                                           : std::string(t->headName());
            if (s.empty()) s = "?";
            s += spellTypeArgsSuffix(t);
            if (t->nullable) s += '?';
            return s;
        }
        case TypeRef::Kind::InlineArray: {
            std::string s = std::string("[") +
                            (t->arraySizeValue >= 0
                                 ? std::to_string(t->arraySizeValue)
                                 : std::string("N")) +
                            (t->arrayOwned ? " owned]" : "]");
            s += spellTypeRefWithArgs(t->arrayElement);
            return s;
        }
        case TypeRef::Kind::Unit: return "unit";
        case TypeRef::Kind::Function: {
            // fix #10149 (§14.2 *Interface conformance*, v0.361): a function
            // type spells as its §27.1 form — `(int) -> int`, the parameter's
            // modifier (`ref` / `out` / `owned` / `scoped`) ahead of its
            // type, `owned` ahead of the return type. The §14.2 constraint
            // diagnostic at the type-argument CALL site must NAME the
            // offending argument, and a function type is one of the three
            // shapes that conform to no interface.
            std::string s = "(";
            for (std::size_t i = 0; i < t->funcParams.size(); ++i) {
                if (i) s += ", ";
                if (!t->funcParams[i].modifier.empty())
                    s += std::string(t->funcParams[i].modifier) + " ";
                s += spellTypeRefWithArgs(t->funcParams[i].type);
            }
            s += ") -> ";
            if (t->funcReturnOwned) s += "owned ";
            s += spellTypeRefWithArgs(t->funcReturn);
            if (t->nullable) s += "?";
            return s;
        }
        default: return "?";
    }
}

// The type-argument SUFFIX — see the note above the forward declaration.
inline std::string spellTypeArgsSuffix(const TypeRef* t) {
    if (!t || t->kind != TypeRef::Kind::Named || t->genericArgs.empty())
        return "";
    std::string s = "<";
    for (std::size_t i = 0; i < t->genericArgs.size(); ++i) {
        if (i) s += ", ";
        s += spellTypeRefWithArgs(t->genericArgs[i]);
    }
    s += ">";
    return s;
}

}  // namespace bezel::sema
