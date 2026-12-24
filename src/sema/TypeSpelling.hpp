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

// The offending TYPE ARGUMENT's own spelling, for the §14.2 constraint
// refusal that names it — the `where T: class`, `where T: sendable` and
// self-referential `where T: IComparable<T>` arms of
// `Resolver::resolveNamed` (src/sema/TypeResolution_Names.cpp).
//
// fix #10633 (§14.2 *Constraints* / §14.1 *Instantiation and its site*,
// v0.376): the argument is named by the type it IS — its own name with its
// type arguments — because the type arguments are part of its identity
// (§14.1) and because a HEAD alone can name a type that is not the argument
// at all: the first written part of an IMPORTED name is the MODULE
// (`Other2.Box` is a type; `Other2` is not), so a head read off the written
// name can spell a generic instantiation of a module.
//
// The NAME is the WRITTEN path (so an imported or nested type keeps the
// qualifier that says which type it is), and an ALIAS is spelled by its
// EXPANSION (§27.8: "a type alias is a pure synonym — it does not create a
// new type": the alias's own name would say nothing of the type the
// constraint is about). The type-argument LIST is the tree's ONE list
// speller above, read from the RESOLVED reference — which carries the
// expansion's arguments for an alias and the written ones otherwise.
//
// `written` is the argument as written (null when the reference was
// reconstructed from module metadata); `resolved` is the resolved reference.
inline std::string spellConstraintTypeArgument(const ast::Type* written,
                                               const TypeRef* resolved) {
    if (!resolved || resolved->kind != TypeRef::Kind::Named) return "<type>";
    std::string head;
    if (!resolved->aliasResolvedHead.empty()) {
        // An ALIAS: the expansion is the type the constraint is about, and
        // the expansion is read off the RESOLVED reference's own DECLARATION
        // — its qualified type name, plus the declaring module when the
        // expansion is an IMPORTED one.
        //
        // WHY NOT `aliasResolvedHead`: that field carries the expansion's
        // FIRST WRITTEN PART (§27.8 / #1462 — it is the head every builtin
        // identity check reads), and for an IMPORTED expansion the first
        // written part is the MODULE: the expansion of
        // `type LocalAlias := R2B.Box<int>` spelled `R2B` with the
        // expansion's argument list glued on — `R2B<int>`, a generic
        // instantiation of a module, a type that does not exist in the
        // program. The DECLARATION names the type itself (`Box`), and the
        // declaring module (`R2B`) says which one it is.
        //
        // A LOCAL expansion keeps its bare qualified type name (`Box`, and
        // `Outer.Inner` for a nested one — the first written part would stop
        // at `Outer`), and a BUILT-IN expansion keeps its own name: a
        // built-in declares no module, and one materialized on demand has no
        // AST at all.
        const TypeSymbol* decl = resolved->declaration;
        if (decl) {
            head = decl->qualifiedTypeName();
            if (decl->decl == nullptr && !decl->moduleName.empty()) {
                // An IMPORTED type: keep the module qualifier that says
                // which type it is (§2.2 — a qualified name names the type
                // it qualifies).
                head = decl->moduleName + "." + head;
            }
        } else {
            head = std::string(resolved->aliasResolvedHead);
        }
    } else if (written && written->kind == ast::TypeKind::Named &&
               written->name && !written->name->parts.empty()) {
        // The WRITTEN path: an imported or nested type's own name keeps
        // its qualifier (`Other2.Box`).
        for (std::size_t i = 0; i < written->name->parts.size(); ++i) {
            if (i) head += '.';
            head += std::string(written->name->parts[i]);
        }
    } else if (resolved->declaration) {
        head = std::string(resolved->declaration->name);
    } else {
        head = std::string(resolved->headName());
    }
    if (!resolved->genericArgs.empty()) head += spellTypeArgsSuffix(resolved);
    // The argument's NULLABILITY is part of its type — §3.2: a nullable
    // form is a DIFFERENT type from its non-nullable form — so the
    // spelling keeps the marker the argument was written with. The
    // WRITTEN form wins where there is one (the refusal names the type
    // the reader wrote); the resolved reference answers when the
    // reference was reconstructed from module metadata.
    if (written ? written->nullable : resolved->nullable) head += '?';
    return head;
}

// The type's QUALIFIED spelling — `O1.P`, `Box<Klass>` — for a DEDUP KEY.
//
// fix #10986 (stdlib §6.4 / spec §14.1, v0.376): §6.4's `Atomic<T>` refusal
// is reported ONCE per element type, so the key that decides "is this the
// same mistake?" must name the type the way the reader does. The SIMPLE name
// is not enough: `O1.P` and `O2.P` are TWO DIFFERENT types that share the
// simple name `P`, and one message for two mistakes hides the second one
// (measured: `new Atomic<O1.P>(…)` and `new Atomic<O2.P>(…)` — the base
// reported both, the simple-name key reported one).
//
// The QUALIFIED name comes from the spelling the program wrote (the type
// node's own name parts), with the type arguments spelled by the SAME speller
// as everywhere else. A reference with no spelling node falls back to the
// plain spelling.
inline std::string spellTypeRefQualified(const TypeRef* t) {
    if (!t) return "?";
    if (t->kind == TypeRef::Kind::Named && t->astNode && t->astNode->name &&
        !t->astNode->name->parts.empty()) {
        std::string s;
        for (std::size_t i = 0; i < t->astNode->name->parts.size(); ++i) {
            if (i) s += '.';
            s += std::string(t->astNode->name->parts[i]);
        }
        s += spellTypeArgsSuffix(t);
        if (t->nullable) s += '?';
        return s;
    }
    return spellTypeRefWithArgs(t);
}

}  // namespace bezel::sema
