// fix #10112 (§14.2 *Type-parameter bounds* / §11.1 / §11.2, v0.361) — the
// §14.2 BOUND a call's member was read at. See `IfaceBound.hpp` for the
// rationale.

#include "sema/IfaceBound.hpp"

#include "ast/Node.hpp"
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

thread_local ReparsedBounds* currentReparse = nullptr;

}  // namespace

void setIfaceBound(const ast::Expr* callSite, const TypeRef* bound) {
    if (!callSite) return;
    if (!bound) {
        ifaceBoundTable().erase(callSite);
        return;
    }
    ifaceBoundTable()[callSite] = bound;
    if (currentReparse) currentReparse->made_.push_back(callSite);
}

ReparsedBounds::ReparsedBounds() : outer_(currentReparse) {
    currentReparse = this;
}

ReparsedBounds::~ReparsedBounds() {
    for (const ast::Expr* e : made_) ifaceBoundTable().erase(e);
    currentReparse = outer_;
}

const TypeRef* ifaceBound(const ast::Expr* callSite) {
    if (!callSite) return nullptr;
    auto& table = ifaceBoundTable();
    auto it = table.find(callSite);
    return it == table.end() ? nullptr : it->second;
}

const TypeRef* builtinFace(const ast::Expr& callee) {
    // The table also holds the bound of a CALL, and a call can itself be a
    // callee: `e.Get(x)(y)`.
    return dynamic_cast<const ast::MemberAccessExpr*>(&callee)
               ? ifaceBound(&callee)
               : nullptr;
}

const TypeRef* builtinMemberOwner(const ast::Expr& callee,
                                  const TypeRef* receiver) {
    const TypeRef* face = builtinFace(callee);
    return face ? face : receiver;
}

void clearIfaceBounds() { ifaceBoundTable().clear(); }

}  // namespace sema
}  // namespace bezel
