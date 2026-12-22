#include "codegen/SymbolQueries.hpp"

#include <cstddef>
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

}  // namespace bezel::codegen::symbol_queries
