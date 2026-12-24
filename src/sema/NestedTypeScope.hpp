#pragma once

// §11.6 *Nested types of a generic type* (v0.376): the diagnostic for a
// nested type that names its ENCLOSING type's type parameter.
//
// The rule names the sites where the enclosing type's parameters are out of
// scope in a nested type's DECLARATION: "its base list, `where` clauses,
// fields, member signatures and bodies, and those of the types nested in it.
// A reference to one is a compile error naming this rule, whatever else holds
// the name: the parameter is found at its type's link of §2.7's *Through
// nesting* chain (rule 1), where it ends the lookup for its name although it
// cannot be used there".
//
// TWO SITES raise it, and they are the SAME rule — so they say the SAME
// thing. The field site (a nested type's field type) is
// `Resolver::resolveNamed` in src/sema/TypeResolution_Names.cpp; the `where`
// clause site (a nested type's `where` clause naming the enclosing type's
// parameter) is `Resolver::checkGenericConstraintTargets` in
// src/sema/TypeResolution_Checks.cpp. Before this header the second site
// said "unresolved type name `E`" — a name that IS resolved (to the
// enclosing type's parameter, which is then out of scope) and an error that
// named no rule — while the first named the rule.
//
// The remedy is per-site (a field's remedy is not a `where` clause's), so
// the caller supplies it; the rest of the sentence — the one that NAMES the
// rule — is here, once.
//
// The rule also says WHERE the parameter is found: "at its type's link of
// §2.7's *Through nesting* chain (rule 1)". The link that holds it is the
// type that DECLARES it, which is not always the IMMEDIATE enclosing type —
// `class Outer<T> { class Inner<U> { class Deep where T: class } }` names
// `Outer`'s `T` from `Deep`, and `Outer` is the link that holds it. So the
// OWNER is found by walking the chain, and both sites name the owner.

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "sema/NestedTypeWalk.hpp"  // forEachTypeAndNested — the module's own types
#include "sema/Symbol.hpp"           // ModuleSymbol / TypeSymbol

namespace bezel::sema {

// The §11.6 diagnostic, naming the nested type, the offending parameter, the
// enclosing type it belongs to, and the site's own remedy.
//
// `enclosingTypePath` is the enclosing type's §2.8.3 rule 3 path — the same
// spelling the field site already used.
inline std::string nestedTypeEnclosingParamMessage(
    std::string_view nestedTypeName, std::string_view paramName,
    std::string_view enclosingTypePath, std::string_view remedy) {
    return std::string("nested type `") + std::string(nestedTypeName) +
           "` references type parameter `" + std::string(paramName) +
           "` of its enclosing type `" + std::string(enclosingTypePath) +
           "` — a nested type may not use the enclosing type's type "
           "parameters (§11.6 / §14.1, v0.376). " + std::string(remedy);
}

// The module's own types, keyed by their §2.8.3 rule 3 identity path
// (`arityEnclosingPath()` — the qualified name with the generic arity
// appended, so `Outer` and `Outer<T>` are two keys).
//
// A nested type carries the PATH of its enclosing type, not a pointer to it,
// so the chain is read through this table.
inline std::unordered_map<std::string, TypeSymbol*> typePathMap(
    ModuleSymbol* module) {
    std::unordered_map<std::string, TypeSymbol*> byPath;
    forEachTypeAndNested(module, [&](TypeSymbol* t) {
        if (t) byPath[t->arityEnclosingPath()] = t;
    });
    return byPath;
}

// The §2.7 *Through nesting* chain of `t`'s ENCLOSING types, NEAREST first:
// `t`'s enclosing type, that type's enclosing type, and so on.
//
// The walk stops at the first link the table does not carry (a type whose
// enclosing type is not in this module — there is none, but the walk is
// defensive).
inline std::vector<TypeSymbol*> enclosingTypeChain(
    const std::unordered_map<std::string, TypeSymbol*>& byPath, TypeSymbol* t) {
    std::vector<TypeSymbol*> chain;
    for (TypeSymbol* cur = t; cur;) {
        if (cur->enclosingTypePath.empty()) break;
        auto it = byPath.find(cur->enclosingTypePath);
        if (it == byPath.end()) break;
        cur = it->second;
        chain.push_back(cur);
    }
    return chain;
}

// The link of the chain that DECLARES the type parameter `paramName` — the
// type the parameter belongs to, which §11.6's rule finds the name at.
//
// Null when no link of the chain declares it (the name then binds nothing at
// all, and §26.4's ordinary unresolved-name error is the rule).
inline TypeSymbol* enclosingTypeDeclaringParam(
    const std::vector<TypeSymbol*>& chain, std::string_view paramName) {
    for (TypeSymbol* enc : chain) {
        if (!enc) continue;
        for (const Symbol* gp : enc->genericParams) {
            if (gp && gp->name == paramName) return enc;
        }
    }
    return nullptr;
}

}  // namespace bezel::sema
