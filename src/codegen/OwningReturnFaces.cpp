#include "codegen/OwningReturnFaces.hpp"

#include <algorithm>
#include <string_view>

#include "codegen/SymbolQueries.hpp"
#include "common/BuiltinRegistry.hpp"
#include "sema/GenericParams.hpp"

#include "llvm/IR/Function.h"
#include "llvm/IR/Module.h"

namespace bezel::codegen {
namespace {

// Methods that return each other's results: how many calls are followed.
constexpr int kMaxForwards = 8;

// A record that a slot holds by value.
bool isPlainRecord(const sema::TypeRef* t) {
    return t && t->kind == sema::TypeRef::Kind::Named && !t->nullable &&
           t->declaration && t->declaration->kind == ast::TypeDeclKind::Record &&
           sema::genericParamCount(t->declaration) == 0;
}

// A built-in dictionary that shares its values (§41.1). An owning one moves them.
bool isSharingDictionary(const sema::TypeRef* t) {
    return t && t->kind == sema::TypeRef::Kind::Named && !t->nullable &&
           !t->declaration && common::isDictionaryName(t->headName()) &&
           t->headName() != "OwningDictionary" && t->genericArgs.size() == 2;
}

// A local that the lowering treats alike in a method's function and in its
// face. Reads of `Object` and function values are not: they take references only
// in the method's own function.
bool isPlainLocalType(const sema::TypeRef* t) {
    if (!t) return false;
    if (t->kind == sema::TypeRef::Kind::Primitive)
        return t->primitive != sema::PrimitiveType::Object;
    return isPlainRecord(t) || isSharingDictionary(t);
}

// Does a call run this very body? Not when the method is dispatched on the
// class of the object (§12.1), and an async body returns a task.
bool isBoundStatically(const sema::MethodSymbol& ms) {
    if (!ms.parent || ms.parent->kind != ast::TypeDeclKind::Class) return false;
    for (std::string_view m : ms.modifiers)
        if (m == "virtual" || m == "abstract" || m == "override" || m == "async")
            return false;
    return true;
}

const ast::Expr* plainArgument(const ast::CallArgument& a) {
    return a.modifier.empty() && a.name.empty() ? a.value.get() : nullptr;
}

const sema::Symbol* namedBy(const ast::Expr* e, const sema::SemaContext& ctx) {
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
    return id ? ctx.exprSymbol(*id) : nullptr;
}

// The declaration with the body of `ms`; null when another module holds it.
const ast::MethodDecl* localDeclOf(const sema::MethodSymbol* ms,
                                   const sema::SemaContext& ctx) {
    if (!ms || ctx.isImported(ms)) return nullptr;
    // SEAM-ACCESSOR: the imported case is declined on the line above, because
    // an owning face is a second lowering of the body, which only the AST has.
    return dynamic_cast<const ast::MethodDecl*>(ms->decl);
}

}  // namespace

const sema::MethodSymbol* OwningReturnFaces::calleeOf(
    const ast::CallExpr* call) const {
    return call && call->callee ? dynamic_cast<const sema::MethodSymbol*>(
                                      ctx_.exprSymbol(*call->callee))
                                : nullptr;
}

bool OwningReturnFaces::callsSlotRead(const ast::CallExpr* call) const {
    return slotReadOf(calleeOf(call)) != nullptr;
}

const ast::Expr* OwningReturnFaces::slotReadOf(
    const sema::MethodSymbol* ms) const {
    return slotReadOf(ms, kMaxForwards);
}

const ast::Expr* OwningReturnFaces::slotReadOf(const sema::MethodSymbol* ms,
                                               int depth) const {
    const ast::MethodDecl* md = localDeclOf(ms, ctx_);
    if (!md || depth <= 0 || !isBoundStatically(*ms) ||
        sema::genericParamCount(ms->parent) != 0)
        return nullptr;
    if (!md->returnType || !md->genericParams.empty() ||
        !md->contractClauses.empty())
        return nullptr;
    const sema::TypeRef* result = ctx_.resolvedType(*md->returnType);
    if (!isPlainRecord(result)) return nullptr;

    const ast::Expr* returned = nullptr;
    if (md->bodyKind == ast::MethodBodyKind::Expression) {
        returned = md->exprBody.get();
    } else if (md->bodyKind == ast::MethodBodyKind::Block && !md->stmts.empty()) {
        // Statements that hold no other statement, so the last one is the only
        // `return`.
        for (std::size_t i = 0; i + 1 < md->stmts.size(); ++i) {
            const ast::Stmt* s = md->stmts[i].get();
            const ast::Type* type = nullptr;
            const ast::Expr* init = nullptr;
            if (auto* ld = dynamic_cast<const ast::LocalDecl*>(s)) {
                type = ld->type.get();
                init = ld->initializer.get();
            } else if (auto* lcd = dynamic_cast<const ast::LocalConstDecl*>(s)) {
                type = lcd->type.get();
                init = lcd->value.get();
            } else if (dynamic_cast<const ast::AssignmentStmt*>(s) ||
                       dynamic_cast<const ast::ExpressionStmt*>(s)) {
                continue;
            } else {
                return nullptr;
            }
            if (!isPlainLocalType(type   ? ctx_.resolvedType(*type)
                                  : init ? ctx_.exprType(*init)
                                         : nullptr))
                return nullptr;
        }
        if (auto* rs = dynamic_cast<const ast::ReturnStmt*>(md->stmts.back().get()))
            returned = rs->value.get();
    }
    return isSlotRead(returned, result->declaration, depth) ? returned : nullptr;
}

bool OwningReturnFaces::isSlotRead(const ast::Expr* e,
                                   const sema::TypeSymbol* record,
                                   int depth) const {
    if (auto* ix = dynamic_cast<const ast::IndexExpr*>(e)) {
        const sema::TypeRef* d = ix->target ? ctx_.exprType(*ix->target) : nullptr;
        return isSharingDictionary(d) && isPlainRecord(d->genericArgs[1]) &&
               d->genericArgs[1]->declaration == record &&
               ix->indices.size() == 1 && plainArgument(ix->indices[0]);
    }
    if (auto* call = dynamic_cast<const ast::CallExpr*>(e))
        return slotReadOf(calleeOf(call), depth - 1) != nullptr;
    return false;
}

bool OwningReturnFaces::readsOnlySlotOf(
    const ast::Expr* read, const sema::Symbol* dict,
    std::vector<const ast::Expr*>& operands) const {
    return dict && readsOnlySlotOf(read, dict, operands, kMaxForwards);
}

bool OwningReturnFaces::readsOnlySlotOf(const ast::Expr* read,
                                        const sema::Symbol* dict,
                                        std::vector<const ast::Expr*>& operands,
                                        int depth) const {
    if (depth <= 0) return false;
    if (auto* ix = dynamic_cast<const ast::IndexExpr*>(read)) {
        if (namedBy(ix->target.get(), ctx_) != dict || ix->indices.size() != 1)
            return false;
        operands.push_back(plainArgument(ix->indices[0]));
        return operands.back() != nullptr;
    }
    auto* call = dynamic_cast<const ast::CallExpr*>(read);
    const sema::MethodSymbol* callee = calleeOf(call);
    const ast::Expr* inner = slotReadOf(callee, depth);
    if (!inner || !symbol_queries::isStaticMethod(callee) ||
        call->args.size() != callee->params.size())
        return false;
    const ast::MethodDecl* md = localDeclOf(callee, ctx_);
    if (!md || (md->bodyKind == ast::MethodBodyKind::Block && md->stmts.size() != 1))
        return false;
    const sema::Symbol* param = nullptr;
    for (std::size_t i = 0; i < call->args.size(); ++i) {
        const ast::Expr* a = plainArgument(call->args[i]);
        if (!a) return false;
        if (namedBy(a, ctx_) != dict)
            operands.push_back(a);
        else if (param)
            return false;
        else
            param = callee->params[i];
    }
    std::vector<const ast::Expr*> innerOperands;
    if (!param || !readsOnlySlotOf(inner, param, innerOperands, depth - 1))
        return false;
    // Inside the callee an operand may name anything but the dictionary, and
    // only a literal or another parameter shows that without a walk.
    for (const ast::Expr* o : innerOperands) {
        const sema::Symbol* s = namedBy(o, ctx_);
        const bool otherParam = s && s != param &&
                                dynamic_cast<const sema::ParameterSymbol*>(s);
        if (!otherParam && !dynamic_cast<const ast::StringLiteralExpr*>(o) &&
            !dynamic_cast<const ast::IntLiteralExpr*>(o))
            return false;
    }
    return true;
}

llvm::Function* OwningReturnFaces::bind(const ast::CallExpr* call,
                                        sema::MethodSymbol* ms,
                                        llvm::Function* function) {
    const ast::Expr* read = slotReadOf(ms);
    if (!read) return function;
    llvm::Function*& face = faces_[ms];
    if (!face) {
        face = llvm::Function::Create(function->getFunctionType(),
                                      llvm::Function::PrivateLinkage,
                                      function->getName() + "$owningface",
                                      function->getParent());
        face->setAttributes(function->getAttributes());
        face->setCallingConv(function->getCallingConv());
        bodies_[face] = {ms, read};
        pending_.push_back({ms, face});
    }
    requested_ = nullptr;
    bound_.insert(call);
    return face;
}

const ast::Expr* OwningReturnFaces::returnOf(const llvm::Function* fn) const {
    auto it = bodies_.find(fn);
    return it == bodies_.end() ? nullptr : it->second.read;
}

const sema::MethodSymbol* OwningReturnFaces::methodOf(
    const llvm::Function* fn) const {
    auto it = bodies_.find(fn);
    return it == bodies_.end() ? nullptr : it->second.method;
}

std::vector<std::pair<sema::MethodSymbol*, llvm::Function*>>
OwningReturnFaces::takePending() {
    std::vector<std::pair<sema::MethodSymbol*, llvm::Function*>> batch;
    batch.swap(pending_);
    std::sort(batch.begin(), batch.end(), [](const auto& a, const auto& b) {
        return a.second->getName() < b.second->getName();
    });
    return batch;
}

}  // namespace bezel::codegen
