// fix #10112 (§14.2 *Type-parameter bounds* / §11.1 / §11.2, v0.361) — the
// §14.2 BOUND a call's member was read at. See `IfaceBound.hpp` for the
// rationale.

#include "sema/IfaceBound.hpp"

#include "sema/TypeRef.hpp"

namespace bezel {
namespace sema {

namespace {

// The per-thread table. `thread_local` because the AOT harness compiles
// programs concurrently inside one process (see `IfaceBound.hpp`).
std::unordered_map<const ast::Expr*, const TypeRef*>& ifaceBoundTable() {
    static thread_local std::unordered_map<const ast::Expr*, const TypeRef*>
        table;
    return table;
}

}  // namespace

void setIfaceBound(const ast::Expr* callSite, const TypeRef* bound) {
    if (!callSite) return;
    if (bound)
        ifaceBoundTable()[callSite] = bound;
    else
        ifaceBoundTable().erase(callSite);
}

const TypeRef* ifaceBound(const ast::Expr* callSite) {
    if (!callSite) return nullptr;
    auto& table = ifaceBoundTable();
    auto it = table.find(callSite);
    return it == table.end() ? nullptr : it->second;
}

void clearIfaceBounds() { ifaceBoundTable().clear(); }

}  // namespace sema
}  // namespace bezel
