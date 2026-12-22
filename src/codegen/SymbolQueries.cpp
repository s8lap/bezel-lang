#include "codegen/SymbolQueries.hpp"

#include <cstddef>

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

}  // namespace bezel::codegen::symbol_queries
