#include "sema/BuiltinPropertyRead.hpp"

#include "ast/Node.hpp"
#include "common/BuiltinRegistry.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"
#include "sema/WithFamily.hpp"  // builtinRecordComponent

namespace bezel::sema {

namespace {

// The receiver and the member of a `.` or `?.` access; null and empty for any
// other expression. §7.5: both spellings perform the same access.
struct MemberAccess {
    const ast::Expr* target = nullptr;
    std::string_view member;
};

MemberAccess memberAccessOf(const ast::Expr& e) {
    if (const auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&e))
        return {ma->target.get(), ma->member};
    if (const auto* nm = dynamic_cast<const ast::NullCondMemberExpr*>(&e))
        return {nm->target.get(), nm->member};
    return {};
}

bool onExceptionSurface(std::string_view builtinException,
                        std::string_view member) {
    return builtinExceptionSurfaceMemberOf(builtinException, member) !=
           BuiltinExcMember::None;
}

}  // namespace

std::string_view builtinPropertyReceiverHead(const TypeRef* t) {
    if (!t || t->kind != TypeRef::Kind::Named) return {};
    if (!t->declaration) return t->headName();
    if (!isUserDeclaredTypeSym(t->declaration)) return t->declaration->name;
    return {};
}

const common::BuiltinPropertyDecl* builtinPropertyRow(
    const SemaContext& ctx, const ast::Expr& read) {
    // A member the program declares has a symbol.
    const auto [target, member] = memberAccessOf(read);
    if (!target || ctx.exprSymbol(read)) return nullptr;
    // A receiver with a type is a value, not a type path (§2.7 rule 1).
    if (const TypeRef* receiver = ctx.exprType(*target)) {
        const auto* row = common::builtinDeclaredProperty(
            builtinPropertyReceiverHead(receiver), member);
        return row && !row->isStatic ? row : nullptr;
    }
    if (!receiverMayReachBuiltinStaticArm(ctx.exprSymbol(*target)))
        return nullptr;
    std::string_view head;
    if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(target))
        head = id->name;
    else if (const auto* path =
                 dynamic_cast<const ast::MemberAccessExpr*>(target))
        head = path->member;  // `System.Console.In`
    const auto* row = common::builtinDeclaredProperty(head, member);
    return row && row->isStatic ? row : nullptr;
}

bool readsBuiltinProperty(const SemaContext& ctx, const ast::Expr& read) {
    if (builtinPropertyRow(ctx, read)) return true;
    // The §31.4 members remain: a built-in exception hands them down to the
    // program's classes and type parameters, so they are asked by receiver.
    // A local or parameter that reuses a member's name has a symbol.
    if (ctx.exprSymbol(read)) return false;

    // The bare spelling, inside a class that derives from a built-in
    // exception. Sema types a symbol-less identifier with a surface member's
    // name in that position only.
    if (const auto* id = dynamic_cast<const ast::IdentifierExpr*>(&read))
        return ctx.exprType(read) && onExceptionSurface("Exception", id->name);

    const auto [target, member] = memberAccessOf(read);
    if (!target) return false;
    const TypeRef* receiver = ctx.exprType(*target);
    if (!receiver) {
        // `this.CauseChain` / `base.CauseChain`: neither keyword carries a
        // type.
        const auto* id = dynamic_cast<const ast::IdentifierExpr*>(target);
        return id && (id->name == "this" || id->name == "base") &&
               ctx.exprType(read) &&
               onExceptionSurface("Exception", member);
    }
    if (receiver->kind != TypeRef::Kind::Named) return false;
    if (receiver->declaration && isUserDeclaredTypeSym(receiver->declaration))
        return builtinExceptionSurfaceMember(receiver->declaration, member) !=
               BuiltinExcMember::None;
    // §14.2: a type parameter's surface is what its bounds establish. A bound
    // the program declares supplies a symbol; a built-in exception bound
    // supplies the §31.4 members, typed without one.
    if (receiver->isResolvedTypeParam())
        return ctx.exprType(read) && onExceptionSurface("Exception", member);
    const std::string_view head = builtinPropertyReceiverHead(receiver);
    return common::isBuiltinExceptionName(head) &&
           onExceptionSurface(head, member);
}

bool readsBuiltinRecordComponent(const SemaContext& ctx,
                                 const ast::Expr& read) {
    const auto [target, member] = memberAccessOf(read);
    if (!target || ctx.exprSymbol(read)) return false;
    const TypeRef* receiver = ctx.exprType(*target);
    return isBuiltinRecordTypeRef(receiver) &&
           builtinRecordComponent(builtinRecordName(receiver), member);
}

}  // namespace bezel::sema
