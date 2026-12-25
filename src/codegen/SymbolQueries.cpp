#include "codegen/SymbolQueries.hpp"

#include <cstddef>
#include <unordered_set>
#include <vector>

namespace bezel::codegen::symbol_queries {

const sema::TypeSymbol* baseClassOf(const sema::TypeSymbol* t) {
    for (const sema::TypeSymbol* b : t->baseTypes) {
        if (b && b->kind == ast::TypeDeclKind::Class) return b;
    }
    return nullptr;
}

const sema::TypeRef* baseTypeRefOf(const sema::TypeSymbol* child,
                                   const sema::TypeSymbol* base) {
    for (std::size_t i = 0; i < child->baseTypes.size() &&
                            i < child->baseTypeRefs.size(); ++i)
        if (child->baseTypes[i] == base && child->baseTypeRefs[i])
            return child->baseTypeRefs[i];
    return nullptr;
}

bool isStaticMethod(const sema::MethodSymbol* ms) {
    if (ms->isOperator) return true;  // §25: operators are always static
    for (auto mod : ms->modifiers) {
        if (mod == "static") return true;
    }
    return false;
}

// fix #11381 (§8.5 / §9.1 / §9.2 / §9.8, v0.377, ruling at #11381): the
// record's COMPONENT list — the members the generated `ToString` and the
// synthesized `Serialize` read.
//
//   an auto-property    → a component
//   a positional field  → a component (§9.1: a positional field is an
//                         auto-property in §23.1's sense)
//   an EXPLICIT field   → NOT a component
//
// §9.2: the generated `ToString` is "over its auto-properties (and only its
// auto-properties)". §9.8: "explicit fields were never serialized
// components" — the serializer's side of the same list.
//
// The POSITIONAL marker is the `posParam` pointer, which is set both locally
// (a real `ast::Param`) and on import (a synthetic one) — the same marker
// `emitRecordSerialize` reads — so an IMPORTED record's components are the
// same list a local one's are.
bool isRecordComponent(const sema::Symbol* m) {
    const auto* fs = dynamic_cast<const sema::FieldSymbol*>(m);
    if (!fs) return true;              // an auto-property
    return fs->posParam != nullptr;    // a positional field
}

bool isVirtualProperty(const sema::PropertySymbol* ps) {
    if (!ps || ps->isIndexer) return false;
    for (auto mod : ps->modifiers) {
        if (mod == "static") return false;
        if (mod == "virtual" || mod == "override" || mod == "abstract")
            return true;
    }
    return ps->parent && ps->parent->kind == ast::TypeDeclKind::Interface;
}

ConstructorChoice constructorByArity(const sema::TypeSymbol* type,
                                     std::size_t argCount) {
    std::vector<const ast::ConstructorDecl*> decls;
    std::vector<const sema::ConstructorSymbol*> symbols;
    for (const sema::Symbol* m : type->members) {
        auto* cs = dynamic_cast<const sema::ConstructorSymbol*>(m);
        if (!cs || cs->isStatic) continue;
        symbols.push_back(cs);
        // SEAM-ACCESSOR: an imported constructor is answered by its symbol.
        if (auto* cd = dynamic_cast<const ast::ConstructorDecl*>(cs->decl))
            decls.push_back(cd);
    }
    if (decls.size() == 1) return {decls[0], nullptr};
    for (auto* cd : decls)
        if (cd->params.size() == argCount) return {cd, nullptr};
    if (symbols.size() == 1) return {nullptr, symbols[0]};
    for (auto* cs : symbols)
        if (cs->params.size() == argCount) return {nullptr, cs};
    return {};
}

std::vector<const sema::TypeRef*> typeParameterBounds(
    std::string_view name, const sema::MethodSymbol* method,
    const sema::TypeSymbol* type, const sema::SemaContext& ctx) {
    std::vector<const sema::TypeRef*> out;
    auto findIn = [](const std::vector<sema::Symbol*>& params,
                     std::string_view n) -> const sema::GenericParamSymbol* {
        for (const sema::Symbol* s : params) {
            auto* gp = dynamic_cast<const sema::GenericParamSymbol*>(s);
            if (gp && gp->name == n) return gp;
        }
        return nullptr;
    };
    auto find = [&](std::string_view n) {
        const sema::GenericParamSymbol* gp =
            method ? findIn(method->genericParams, n) : nullptr;
        if (!gp && type) gp = findIn(type->genericParams, n);
        return gp;
    };
    const sema::GenericParamSymbol* first = find(name);
    if (!first) return out;
    std::vector<const sema::GenericParamSymbol*> chain{first};
    std::unordered_set<const sema::GenericParamSymbol*> visited{first};
    for (std::size_t i = 0; i < chain.size(); ++i) {
        const sema::GenericParamSymbol* cur = chain[i];
        for (const sema::GenericParamConstraint& c : cur->constraints) {
            if (c.kind != "type") continue;
            const sema::TypeRef* bound = c.importedBound;
            if (!bound && c.astBound) bound = ctx.resolvedType(*c.astBound);
            if (!bound) continue;
            if (bound->declaration) {
                out.push_back(bound);
                continue;
            }
            if (bound->kind != sema::TypeRef::Kind::Named ||
                !bound->genericArgs.empty())
                continue;
            const sema::GenericParamSymbol* next = find(bound->headName());
            if (next && visited.insert(next).second) chain.push_back(next);
        }
    }
    return out;
}

bool isAbstractMethod(const sema::MethodSymbol* ms) {
    for (auto mod : ms->modifiers) {
        if (mod == "abstract") return true;
    }
    return false;
}

sema::MethodSymbol* declaredInstanceMethod(const sema::TypeSymbol* t,
                                           std::string_view name,
                                           std::size_t arity) {
    for (sema::Symbol* m : t->members) {
        auto* ms = dynamic_cast<sema::MethodSymbol*>(m);
        if (ms && !isStaticMethod(ms) && ms->name == name &&
            ms->params.size() == arity)
            return ms;
    }
    return nullptr;
}

}  // namespace bezel::codegen::symbol_queries
