#include "codegen/ErasedBodyUse.hpp"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <map>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "llvm/IR/Constants.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"

#include "ast/Node.hpp"
#include "codegen/SymbolQueries.hpp"
#include "common/AwaitScan.hpp"

namespace bezel::codegen::erased_body {

namespace {

using Gap = common::ErasedBodyUse::Gap;
using Slotted = common::ErasedBodyUse::Slotted;

bool isObject(const ast::Expr* e) {
    auto* id = dynamic_cast<const ast::IdentifierExpr*>(e);
    return id && (id->name == "this" || id->name == "base");
}

bool isNull(const ast::Expr* e) {
    return dynamic_cast<const ast::NullLiteralExpr*>(e) != nullptr;
}

// An object of a declared class or interface: a reference, whatever its type
// arguments are.
bool isDeclaredObject(const sema::TypeRef* t) {
    return t && t->kind == sema::TypeRef::Kind::Named && t->declaration &&
           (t->declaration->kind == ast::TypeDeclKind::Class ||
            t->declaration->kind == ast::TypeDeclKind::Interface);
}

// A built-in collection type (`List<T>`, `Array<T>`): it has type arguments and
// no declaration in a module.
bool isBuiltinCollection(const sema::TypeRef* t) {
    return t && t->kind == sema::TypeRef::Kind::Named && !t->declaration &&
           !t->genericArgs.empty();
}

bool has(const std::vector<std::string_view>& modifiers, std::string_view one) {
    return std::find(modifiers.begin(), modifiers.end(), one) != modifiers.end();
}

// Whether `type` is `owner` or an ancestor of it: the classes whose members
// run on an object of `owner`.
bool inFamily(const sema::TypeSymbol* owner, const sema::TypeSymbol* type) {
    for (const sema::TypeSymbol* t = owner; t; t = symbol_queries::baseClassOf(t))
        if (t == type) return true;
    return false;
}

// §12.1: a member that is called through its slot when it is called on an
// object.
bool dispatched(const sema::MemberSymbol& m) {
    return has(m.modifiers, "virtual") || has(m.modifiers, "override") ||
           has(m.modifiers, "abstract");
}

Slotted slotOf(const sema::MemberSymbol& m) {
    auto* method = dynamic_cast<const sema::MethodSymbol*>(&m);
    return {std::string(m.name), method != nullptr,
            method ? static_cast<std::uint32_t>(method->params.size()) : 0u};
}

// What the text of one member says, before what the members that it runs say
// is added.
struct Text {
    Gap gap = Gap::None;
    bool usesTypeParameter = false;
    // One of the uses does more than move a value of the parameter's own type
    // from one place to another (common::ErasedBodyUse::onlyMovesValues).
    bool worksOnTypeParameter = false;
    bool dependsOnTypeIdentity = false;
    bool testsNull = false;
    // The object is handed to code that the recorder does not read, which can
    // reach every member of the object that a slot holds.
    bool passesObject = false;
    // The members of the object whose bodies the text runs: those it names
    // and does not reach through a slot.
    std::vector<const sema::Symbol*> runs;
    // The members of the object that it calls through a slot.
    std::vector<Slotted> slotted;
};

// Reads the text of a member of `owner`. Each kind of statement, expression and
// pattern has a case here; one that has none makes the record say so
// (`Text::gap`) and never counts as "uses nothing". `withoutCase` names one
// kind that is read as if it had no case (see recordUses).
class TextScan {
public:
    // `own`: the type parameters of the member itself, if it is a generic
    // method. They are bound where the method is called, and a call that binds
    // one to a type that follows the class's parameters is counted there.
    TextScan(const sema::SemaContext& ctx, TypeParameterTest isParameter,
             const sema::TypeSymbol* owner, std::string_view withoutCase,
             const std::vector<ast::GenericParam>* own = nullptr)
        : ctx_(ctx), owner_(owner), withoutCase_(withoutCase),
          isParameter_([isParameter, own](const sema::TypeRef& t) {
              return isParameter(t) &&
                     (!own ||
                      std::none_of(own->begin(), own->end(),
                                   [&](const ast::GenericParam& p) {
                                       return p.name == t.headName();
                                   }));
          }) {}

    void expr(const ast::Expr* root) {
        common::forEachSyncSubExpr(root,
                                   [&](const ast::Expr& n) { node(n); });
    }
    void stmts(const std::vector<std::unique_ptr<ast::Stmt>>& body) {
        for (const auto& s : body)
            if (s) stmt(*s);
    }
    void params(const std::vector<ast::Param>& all) {
        for (const ast::Param& p : all) expr(p.defaultValue.get());
    }
    void gap(Gap g) {
        if (text.gap == Gap::None) text.gap = g;
    }
    // `value` is what the member answers with, and the member's own type is
    // `type`: a move if that type is the parameter's own.
    void answer(const ast::Expr* value) {
        if (answersWithParameter_ && lambdas_ == 0) placed(value);
    }
    void answersWith(const sema::TypeRef* type) {
        answersWithParameter_ = isOwnType(type);
    }

    Text text;

private:
    template <class T>
    const T* as(const ast::Node& n, std::string_view kind) const {
        auto* typed = dynamic_cast<const T*>(&n);
        return typed && kind != withoutCase_ ? typed : nullptr;
    }
    bool names(const std::unique_ptr<ast::Type>& type) const {
        return type && namesTypeParameter(ctx_.resolvedType(*type), isParameter_);
    }
    // A type that the text gives to a value. A place of the parameter's own
    // type only holds the value.
    void declared(const std::unique_ptr<ast::Type>& type) {
        if (names(type)) uses(/*onlyMoves=*/isOwnType(ctx_.resolvedType(*type)));
    }
    void uses(bool onlyMoves) {
        text.usesTypeParameter = true;
        if (!onlyMoves) text.worksOnTypeParameter = true;
    }
    // `T` or `T?`, and nothing built from it.
    bool isOwnType(const sema::TypeRef* type) const {
        return type && isParameter_(*type);
    }
    // `e` stands where its value goes, as it is, to a place of the parameter's
    // own type or comes from one: the initializer of such a local, either side
    // of an assignment to such a place, the member's answer, and a branch of a
    // conditional or of a `case` that stands in such a position. The code for
    // that is a load and a store, which are the same for every argument that
    // is stored as the placeholder is. Whether `e` itself only passes a value
    // on is decided where `e` is read (node).
    void placed(const ast::Expr* e) {
        if (e && isOwnType(ctx_.exprType(*e))) placed_.insert(e);
    }
    // A type that the text tests a value against.
    void tested(const std::unique_ptr<ast::Type>& type) {
        if (names(type)) text.dependsOnTypeIdentity = true;
    }
    // A name in the place of a type, in a pattern.
    void tested(const ast::QualifiedName* name) {
        if (!name || name->parts.size() != 1) return;
        for (const sema::TypeSymbol* t = owner_; t;
             t = symbol_queries::baseClassOf(t))
            for (const sema::Symbol* gp : t->genericParams)
                if (gp->name == name->parts.front())
                    text.dependsOnTypeIdentity = true;
    }

    void stmt(const ast::Stmt& s);
    void arm(const ast::CaseArm& a, bool walkExpressions);
    void pattern(const ast::Pattern* p, bool walkExpressions);
    void node(const ast::Expr& n);
    void receiver(const ast::Expr* target, std::string_view member);
    void named(const ast::Expr& n, const ast::Expr* target,
               std::string_view member);
    void called(const ast::Expr* callee,
                const std::vector<ast::CallArgument>& args);
    void comparedWithNull(const ast::Expr* null, const ast::Expr* other);

    const sema::SemaContext& ctx_;
    const sema::TypeSymbol* owner_;
    std::string_view withoutCase_;
    std::function<bool(const sema::TypeRef&)> isParameter_;
    std::unordered_set<const ast::Expr*> uncounted_;
    std::unordered_set<const ast::Expr*> placed_;
    bool answersWithParameter_ = false;
    // The lambdas around the statement that is read: a `return` in one is
    // not the member's answer.
    unsigned lambdas_ = 0;
    std::unordered_set<const sema::Symbol*> initializersRead_;
    const ast::DefaultExpr* uncountedDefault_ = nullptr;
};

void TextScan::stmt(const ast::Stmt& s) {
    if (auto* local = as<ast::LocalDecl>(s, "var")) {
        declared(local->type);
        if (!local->type || isOwnType(ctx_.resolvedType(*local->type)))
            placed(local->initializer.get());
        expr(local->initializer.get());
    } else if (auto* constant = as<ast::LocalConstDecl>(s, "const")) {
        declared(constant->type);
        expr(constant->value.get());
    } else if (auto* ret = as<ast::ReturnStmt>(s, "return")) {
        answer(ret->value.get());
        expr(ret->value.get());
    } else if (auto* es = as<ast::ExpressionStmt>(s, "expression statement")) {
        expr(es->expr.get());
    } else if (auto* assign = as<ast::AssignmentStmt>(s, "assignment")) {
        if (assign->op == ":=" && assign->target &&
            isOwnType(ctx_.exprType(*assign->target))) {
            placed(assign->target.get());
            placed(assign->value.get());
        }
        expr(assign->target.get());
        expr(assign->value.get());
    } else if (auto* thrown = as<ast::ThrowStmt>(s, "throw")) {
        expr(thrown->value.get());
    } else if (auto* cond = as<ast::IfStmt>(s, "if")) {
        expr(cond->ifBranch.condition.get());
        stmts(cond->ifBranch.body);
        for (const ast::IfStmt::Branch& b : cond->elifBranches) {
            expr(b.condition.get());
            stmts(b.body);
        }
        stmts(cond->elseBody);
    } else if (auto* loop = as<ast::WhileStmt>(s, "while")) {
        expr(loop->condition.get());
        stmts(loop->body);
    } else if (auto* each = as<ast::ForStmt>(s, "for")) {
        declared(each->varType);
        expr(each->iterable.get());
        expr(each->withExpr.get());
        stmts(each->body);
    } else if (auto* block = as<ast::DoEndBlock>(s, "block")) {
        stmts(block->body);
    } else if (as<ast::BreakStmt>(s, "break") ||
               as<ast::ContinueStmt>(s, "continue")) {
    } else if (auto* inc = as<ast::IncrementStmt>(s, "increment")) {
        expr(inc->target.get());
    } else if (auto* discard = as<ast::DiscardStmt>(s, "discard")) {
        expr(discard->value.get());
    } else if (auto* attempt = as<ast::TryStmt>(s, "try")) {
        stmts(attempt->body);
        for (const ast::CatchArm& c : attempt->catches) {
            // §31.2.1: the arm is chosen by the type of the exception.
            for (const auto& type : c.types) tested(type);
            expr(c.guard.get());
            if (c.body) stmt(*c.body);
        }
        stmts(attempt->finallyBody);
    } else if (auto* choice = as<ast::CaseStmt>(s, "case statement")) {
        expr(choice->scrutinee.get());
        for (const ast::CaseArm& a : choice->arms) arm(a, true);
    } else if (auto* yield = as<ast::YieldStmt>(s, "yield")) {
        expr(yield->value.get());
    } else if (as<ast::LocalTypeDecl>(s, "local type")) {
        gap(Gap::LocalType);
    } else {
        gap(Gap::Statement);
    }
}

// `walkExpressions`: the arm is not part of an expression that `expr` walks,
// which reads the guard, an expression body and the expressions of the pattern
// by itself.
void TextScan::arm(const ast::CaseArm& a, bool walkExpressions) {
    pattern(a.pattern.get(), walkExpressions);
    if (a.bodyKind == ast::CaseArmBodyKind::Block) {
        stmts(a.stmts);
    } else if (walkExpressions) {
        expr(a.exprBody.get());
    }
    if (walkExpressions) expr(a.guard.get());
}

void TextScan::pattern(const ast::Pattern* p, bool walkExpressions) {
    if (!p) return;
    if (as<ast::DiscardPattern>(*p, "discard pattern") ||
        as<ast::NullPattern>(*p, "null pattern")) {
    } else if (auto* binding = as<ast::BindingPattern>(*p, "binding pattern")) {
        // §19.3: a binding with a type matches a value of that type.
        tested(binding->type);
    } else if (auto* type = as<ast::TypePattern>(*p, "type pattern")) {
        tested(type->type);
    } else if (auto* named = as<ast::NamedPattern>(*p, "named pattern")) {
        tested(named->name.get());
    } else if (auto* constants =
                   as<ast::ConstantPattern>(*p, "constant pattern")) {
        if (walkExpressions)
            for (const auto& c : constants->constants) expr(c.get());
    } else if (auto* range = as<ast::RangePattern>(*p, "range pattern")) {
        if (walkExpressions) expr(range->rangeExpr.get());
    } else if (auto* rel = as<ast::RelOpPattern>(*p, "relational pattern")) {
        if (walkExpressions) expr(rel->expr.get());
    } else if (auto* alt = as<ast::AltPattern>(*p, "alternative pattern")) {
        for (const auto& member : alt->members)
            pattern(member.get(), walkExpressions);
    } else if (auto* parts =
                   as<ast::DestructuringPattern>(*p, "destructuring pattern")) {
        tested(parts->typeName.get());
        for (const ast::PositionalPattern& sub : parts->subPatterns) {
            pattern(sub.pattern.get(), walkExpressions);
            if (sub.nakedAnchor) tested(sub.nakedAnchor->type);
        }
    } else {
        gap(Gap::Pattern);
    }
}

// The receiver of `.member`.
void TextScan::receiver(const ast::Expr* target, std::string_view member) {
    if (isObject(target) ||
        ((member == "Count" || member == "Length") && target &&
         isBuiltinCollection(ctx_.exprType(*target))))
        uncounted_.insert(target);
}

// What a name stands for. `target`: the receiver of a member access, null
// for a name that stands alone (a member of the object then, if it is one).
void TextScan::named(const ast::Expr& n, const ast::Expr* target,
                     std::string_view member) {
    const sema::Symbol* s = ctx_.exprSymbol(n);
    if (!s) {
        // Without a symbol, a name that stands alone is a local, a parameter,
        // the object or a type, and a member is one of a built-in type: no
        // code of the class. On the object itself only the members that every
        // object has are known to be that.
        if (isObject(target) && member != "ToString" &&
            member != "GetHashCode" && member != "Equals")
            gap(Gap::ObjectMember);
        return;
    }
    auto generic = [](const sema::TypeSymbol* t) {
        return t && !t->genericParams.empty();
    };
    // A member of the object is read in its turn, unless the call goes
    // through its slot: `base.M()` names the body of the ancestor, every other
    // call of a virtual member runs what the slot holds. An extension member
    // has no class; used on the object, its body sees the type arguments
    // through it.
    auto member_ = [&](const sema::MemberSymbol& m) {
        auto* object = dynamic_cast<const ast::IdentifierExpr*>(target);
        if (!m.parent) {
            if (!target || isObject(target)) gap(Gap::ExtensionMember);
        } else if (!inFamily(owner_, m.parent)) {
        } else if (dispatched(m) && !(object && object->name == "base")) {
            text.slotted.push_back(slotOf(m));
        } else {
            text.runs.push_back(&m);
        }
    };
    if (auto* field = dynamic_cast<const sema::FieldSymbol*>(s)) {
        if (has(field->modifiers, "static") && generic(field->parent)) {
            // SEAM-ACCESSOR: local-path cast; a field of a class of another
            // module counts as state below.
            auto* decl = dynamic_cast<const ast::FieldDecl*>(field->decl);
            if (has(field->modifiers, "readonly") && decl &&
                decl->initializer && !ctx_.isImported(field)) {
                // §22.12: a constant of the class. Each instantiation
                // computes it by the same initializer, which is read here.
                if (initializersRead_.insert(field).second)
                    expr(decl->initializer.get());
            } else {
                // §2.8.3 rule 4: every instantiation has its own static
                // state, and the body reads or writes the placeholder's.
                text.dependsOnTypeIdentity = true;
            }
        }
    } else if (auto* property = dynamic_cast<const sema::PropertySymbol*>(s)) {
        if (has(property->modifiers, "static") && generic(property->parent) &&
            property->isAutoProperty)
            text.dependsOnTypeIdentity = true;
        member_(*property);
    } else if (auto* method = dynamic_cast<const sema::MethodSymbol*>(s)) {
        member_(*method);
    } else if (auto* event = dynamic_cast<const sema::EventSymbol*>(s)) {
        if (!event->parent || inFamily(owner_, event->parent)) gap(Gap::Event);
    } else if (dynamic_cast<const sema::GenericParamSymbol*>(s)) {
        // §11.8: a static member that the type argument supplies.
        text.dependsOnTypeIdentity = true;
    } else if (dynamic_cast<const sema::LocalSymbol*>(s) ||
               dynamic_cast<const sema::ParameterSymbol*>(s) ||
               dynamic_cast<const sema::ConstMemberSymbol*>(s) ||
               dynamic_cast<const sema::EnumConstantSymbol*>(s) ||
               dynamic_cast<const sema::ChoiceCaseSymbol*>(s) ||
               dynamic_cast<const sema::NestedTypeSymbol*>(s) ||
               dynamic_cast<const sema::ConstructorSymbol*>(s) ||
               dynamic_cast<const sema::TypeSymbol*>(s) ||
               dynamic_cast<const sema::TypeAliasSymbol*>(s) ||
               dynamic_cast<const sema::ModuleSymbol*>(s) ||
               dynamic_cast<const sema::ExternDeclSymbol*>(s)) {
        // A value, a constant, a type or code outside every class: what it is
        // does not follow the type arguments beyond its own type.
    } else {
        gap(Gap::Name);
    }
}

void TextScan::called(const ast::Expr* callee,
                      const std::vector<ast::CallArgument>& args) {
    auto* method = callee ? dynamic_cast<const sema::MethodSymbol*>(
                                ctx_.exprSymbol(*callee))
                          : nullptr;
    // A value of a function type that is called runs code that was made
    // elsewhere, by a body that is rebuilt or has a record of its own.
    if (!method) return;
    // A generic method of the class is read as a member, with its own type
    // parameters counted like those of the class; any other generic method is
    // counted by the types of its arguments and of its result.
    if (!method->genericParams.empty()) return;
    // A method that is not generic takes the object as what its parameter says
    // it is, whatever the object's type arguments are.
    for (const ast::CallArgument& arg : args)
        if (isObject(arg.value.get())) {
            uncounted_.insert(arg.value.get());
            text.passesObject = true;
        }
    // `C<T>.M()`, `M` a static method of the class: the class is named only to
    // find `M`, which is read as a member.
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(callee);
    if (ma && symbol_queries::isStaticMethod(method) && method->parent &&
        inFamily(owner_, method->parent))
        uncounted_.insert(ma->target.get());
}

void TextScan::comparedWithNull(const ast::Expr* null, const ast::Expr* other) {
    if (!isNull(null) || !other) return;
    const sema::TypeRef* type = ctx_.exprType(*other);
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(other);
    auto* init = dynamic_cast<const ast::DefaultExpr*>(other);
    if (isDeclaredObject(type)) {
        uncounted_.insert(other);
    } else if (init && type && type->nullable) {
        // `default(T?) = null`: the default of a nullable type is `null`
        // whatever `T` is (§7.2), and the placeholder's is too.
        uncounted_.insert(other);
        uncountedDefault_ = init;
    } else if (type && type->nullable && isParameter_(*type) && ma &&
               isObject(ma->target.get()) &&
               dynamic_cast<const sema::FieldSymbol*>(ctx_.exprSymbol(*other))) {
        // `this.F = null`, `F: T?`: the tag of the field.
        uncounted_.insert(other);
        text.testsNull = true;
    }
}

// One expression. `expr` calls this for every node of a tree, a parent before
// its children: first what the node says of its operands, then the node itself.
void TextScan::node(const ast::Expr& n) {
    auto anyNames = [&](const std::vector<std::unique_ptr<ast::Type>>& types) {
        return std::any_of(types.begin(), types.end(),
                           [&](const auto& t) { return names(t); });
    };
    bool namesOne = false;
    if (as<ast::IntLiteralExpr>(n, "literal") ||
        as<ast::FloatLiteralExpr>(n, "literal") ||
        as<ast::CharLiteralExpr>(n, "literal") ||
        as<ast::StringLiteralExpr>(n, "literal") ||
        as<ast::VerbatimStringExpr>(n, "literal") ||
        as<ast::BoolLiteralExpr>(n, "literal") ||
        as<ast::NullLiteralExpr>(n, "literal") ||
        as<ast::UnitExpr>(n, "literal") || as<ast::NameOfExpr>(n, "nameof")) {
    } else if (auto* id = as<ast::IdentifierExpr>(n, "name")) {
        namesOne = anyNames(id->typeArgs);
        named(n, nullptr, id->name);
    } else if (auto* ma = as<ast::MemberAccessExpr>(n, "member access")) {
        namesOne = anyNames(ma->typeArgs);
        receiver(ma->target.get(), ma->member);
        named(n, ma->target.get(), ma->member);
    } else if (auto* nm = as<ast::NullCondMemberExpr>(n, "member access")) {
        namesOne = anyNames(nm->typeArgs);
        receiver(nm->target.get(), nm->member);
        named(n, nm->target.get(), nm->member);
    } else if (auto* call = as<ast::CallExpr>(n, "call")) {
        called(call->callee.get(), call->args);
    } else if (auto* nc = as<ast::NullCondCallExpr>(n, "call")) {
        called(nc->callee.get(), nc->args);
    } else if (auto* ix = as<ast::IndexExpr>(n, "index")) {
        if (isObject(ix->target.get())) {
            // §23.4: an indexer of the object.
            uncounted_.insert(ix->target.get());
            for (const sema::TypeSymbol* t = owner_; t;
                 t = symbol_queries::baseClassOf(t))
                for (const sema::Symbol* m : t->members)
                    if (auto* p = dynamic_cast<const sema::PropertySymbol*>(m);
                        p && p->isIndexer) {
                        if (dispatched(*p))
                            text.slotted.push_back(slotOf(*p));
                        else
                            text.runs.push_back(p);
                    }
        }
    } else if (auto* made = as<ast::NewExpr>(n, "new")) {
        namesOne = names(made->type);
    } else if (auto* bin = as<ast::BinaryExpr>(n, "binary")) {
        if (bin->op == "=" || bin->op == "<>") {
            comparedWithNull(bin->right.get(), bin->left.get());
            comparedWithNull(bin->left.get(), bin->right.get());
        }
    } else if (as<ast::UnaryExpr>(n, "unary")) {
        // `await` too: what is awaited is an operand with a type of its own.
    } else if (auto* test = as<ast::TypeTestExpr>(n, "type test")) {
        // §19.3: the test is against the type argument, per instantiation.
        tested(test->testType);
    } else if (auto* typeOf = as<ast::TypeOfExpr>(n, "typeof")) {
        tested(typeOf->queriedType);
    } else if (auto* init = as<ast::DefaultExpr>(n, "default")) {
        namesOne = init != uncountedDefault_ && names(init->type);
    } else if (auto* cond = as<ast::ConditionalExpr>(n, "conditional")) {
        if (placed_.count(&n)) {
            placed(cond->thenValue.get());
            placed(cond->elseValue.get());
        }
    } else if (as<ast::InterpolatedStringExpr>(n, "interpolation") ||
               as<ast::PostfixBangExpr>(n, "postfix bang") ||
               as<ast::ThrowExpr>(n, "throw expression") ||
               as<ast::RangeExpr>(n, "range") ||
               as<ast::WithExpr>(n, "with") ||
               as<ast::CollectionLiteralExpr>(n, "collection") ||
               as<ast::MarkedTransferExpr>(n, "transfer")) {
        // The operands are nodes of their own, and the value is counted below.
    } else if (auto* lambda = as<ast::LambdaExpr>(n, "lambda")) {
        for (const ast::Param& p : lambda->params) declared(p.type);
        params(lambda->params);
        declared(lambda->retType);
        ++lambdas_;
        if (lambda->isBlockBody)
            stmts(lambda->stmts);
        else
            expr(lambda->exprBody.get());
        --lambdas_;
    } else if (auto* choice = as<ast::CaseExpr>(n, "case")) {
        if (placed_.count(&n))
            for (const ast::CaseArm& a : choice->arms) placed(a.exprBody.get());
        for (const ast::CaseArm& a : choice->arms) arm(a, false);
    } else if (auto* bind = as<ast::BindExpr>(n, "bind")) {
        for (const auto& clause : bind->clauses)
            if (clause) declared(clause->type);
    } else {
        gap(Gap::Expression);
        return;
    }
    if (uncounted_.count(&n)) return;
    if (namesOne || namesTypeParameter(ctx_.exprType(n), isParameter_)) {
        // A name, a member of an object and a choice between such values
        // pass a value on. Everything else makes one or works on one: a call,
        // an index, an operator, a conversion, `default`.
        const bool passesOn =
            !namesOne && (dynamic_cast<const ast::IdentifierExpr*>(&n) ||
                          dynamic_cast<const ast::MemberAccessExpr*>(&n) ||
                          dynamic_cast<const ast::ConditionalExpr*>(&n) ||
                          dynamic_cast<const ast::CaseExpr*>(&n));
        uses(/*onlyMoves=*/passesOn && placed_.count(&n) != 0);
    }
}

// What the text of `member`, a property or a method of a class of this module,
// says.
Text readMember(const sema::SemaContext& ctx, TypeParameterTest isParameter,
                std::string_view withoutCase, const sema::MemberSymbol& member) {
    // SEAM-ACCESSOR: local-path casts. The caller reads a member of another
    // module from that module's record and does not come here.
    auto* property = dynamic_cast<const ast::PropertyDecl*>(member.decl);
    // SEAM-ACCESSOR: as above.
    auto* method = dynamic_cast<const ast::MethodDecl*>(member.decl);
    TextScan scan(ctx, isParameter, member.parent, withoutCase,
                  method ? &method->genericParams : nullptr);
    // SEAM-ACCESSOR: as above.
    auto* op = dynamic_cast<const ast::OperatorDecl*>(member.decl);
    if (property) {
        scan.params(property->indexerParams);
        // An auto-property is storage: its accessors have no text.
        if (property->type) scan.answersWith(ctx.resolvedType(*property->type));
        scan.answer(property->exprBody.get());
        scan.expr(property->exprBody.get());
        for (const ast::PropertyAccessor& a : property->accessors) {
            if (!a.isSet) scan.answer(a.exprBody.get());
            scan.expr(a.exprBody.get());
            scan.stmts(a.stmts);
        }
    } else if (method) {
        scan.params(method->params);
        // §22.16: the clauses are checked in the body.
        for (const ast::ContractClause& c : method->contractClauses)
            scan.expr(c.expr.get());
        for (const ast::ContractClause* c : member.inheritedRequiresClauses)
            if (c) scan.expr(c->expr.get());
        // An `async` method answers with a task, and a method with type
        // parameters of its own is compiled once for each of their bindings.
        if (method->returnType && method->genericParams.empty() &&
            !has(member.modifiers, "async"))
            scan.answersWith(ctx.resolvedType(*method->returnType));
        scan.answer(method->exprBody.get());
        scan.expr(method->exprBody.get());
        scan.stmts(method->stmts);
    } else if (op) {
        scan.params(op->params);
        scan.expr(op->exprBody.get());
        scan.stmts(op->stmts);
    } else {
        scan.gap(Gap::Synthesized);
    }
    return std::move(scan.text);
}

// What the code reachable from `roots` addresses. `own`: the layouts through
// which the code addresses the member's object, which are those of the class
// and of its ancestors (a derived layout continues its base's, so an index
// means the same member in each). `generic`: the layouts of all generic types.
// Sets `wholeObject` where the code addresses an object in the layout that
// it has with no binding in any other way than member by member: a use of
// the type parameter that is more than a move.
void readCode(llvm::ArrayRef<llvm::Function*> roots,
              const llvm::DataLayout& layout,
              const std::unordered_set<const llvm::StructType*>& own,
              const std::unordered_set<const llvm::StructType*>& generic,
              std::unordered_set<const llvm::Function*>& seen,
              std::map<std::uint32_t, std::uint64_t>& slots,
              bool& wholeObject) {
    std::vector<const llvm::Function*> work(roots.begin(), roots.end());
    while (!work.empty()) {
        const llvm::Function* fn = work.back();
        work.pop_back();
        if (!fn || fn->isDeclaration() || !seen.insert(fn).second) continue;
        for (const llvm::Instruction& inst : llvm::instructions(*fn)) {
            if (auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(&inst)) {
                auto* object =
                    llvm::dyn_cast<llvm::StructType>(gep->getSourceElementType());
                if (object && own.count(object)) {
                    // The address of one member: indices (0, member).
                    auto* first = gep->getNumIndices() >= 2
                                      ? llvm::dyn_cast<llvm::ConstantInt>(
                                            gep->getOperand(1))
                                      : nullptr;
                    auto* member = first && first->isZero()
                                       ? llvm::dyn_cast<llvm::ConstantInt>(
                                             gep->getOperand(2))
                                       : nullptr;
                    if (member) {
                        const auto index =
                            static_cast<std::uint32_t>(member->getZExtValue());
                        slots[index] = layout.getStructLayout(object)
                                           ->getElementOffset(index);
                    } else {
                        wholeObject = true;
                    }
                } else if (object && generic.count(object)) {
                    // An object of another generic type, in the layout it has
                    // with no binding.
                    wholeObject = true;
                }
            } else if (auto* slot = llvm::dyn_cast<llvm::AllocaInst>(&inst)) {
                auto* object =
                    llvm::dyn_cast<llvm::StructType>(slot->getAllocatedType());
                // The place that receives a parameter which the body then
                // leaves alone is written once, from the argument, and never
                // read: the body does not use that value. Whether the caller
                // passes it where the body takes it from is the question of
                // the signature (Emitter::exportedBodyFit). Only a declared
                // parameter arrives as a struct: the object is passed by
                // reference, in a record's method too.
                const bool onlyReceivesAParameter = llvm::all_of(
                    slot->users(), [&](const llvm::User* user) {
                        auto* store = llvm::dyn_cast<llvm::StoreInst>(user);
                        return store && store->getPointerOperand() == slot &&
                               llvm::isa<llvm::Argument>(
                                   store->getValueOperand());
                    });
                if (object && (own.count(object) || generic.count(object)) &&
                    !onlyReceivesAParameter)
                    wholeObject = true;
            }
            for (const llvm::Use& operand : inst.operands())
                if (auto* referenced = llvm::dyn_cast<llvm::Function>(
                        operand.get()->stripPointerCasts()))
                    work.push_back(referenced);
        }
    }
}

// Whether the code of `roots` only moves values (common::ErasedBodyUse::
// onlyMovesValues). The list of instructions is closed: anything else, a call
// included, is something done with a value.
bool onlyMoves(llvm::ArrayRef<llvm::Function*> roots) {
    if (roots.empty()) return false;
    for (const llvm::Function* fn : roots) {
        if (!fn || fn->isDeclaration()) return false;
        for (const llvm::Instruction& inst : llvm::instructions(*fn)) {
            // A jump to the one next block decides nothing.
            if (inst.isTerminator() && inst.getNumSuccessors() == 1) continue;
            switch (inst.getOpcode()) {
                case llvm::Instruction::Alloca:
                case llvm::Instruction::Load:
                case llvm::Instruction::Store:
                case llvm::Instruction::GetElementPtr:
                case llvm::Instruction::Ret:
                    break;
                default:
                    return false;
            }
        }
    }
    return true;
}

}  // namespace

bool namesTypeParameter(const sema::TypeRef* type, TypeParameterTest isParameter) {
    if (!type) return false;
    if (isParameter(*type)) return true;
    for (const sema::TypeRef* arg : type->genericArgs)
        if (namesTypeParameter(arg, isParameter)) return true;
    if (namesTypeParameter(type->arrayElement, isParameter)) return true;
    for (const auto& p : type->funcParams)
        if (namesTypeParameter(p.type, isParameter)) return true;
    return namesTypeParameter(type->funcReturn, isParameter);
}

void recordUses(
    sema::SemaContext& ctx, llvm::Module& module, TypeParameterTest isParameter,
    llvm::function_ref<llvm::StructType*(const sema::TypeSymbol&)> erasedLayout,
    llvm::function_ref<void(const sema::Symbol&,
                            llvm::SmallVectorImpl<llvm::Function*>&)>
        compiledBodies) {
    // The self-check of the closed record: the kind named here is read as if
    // the recorder had no case for it, and every body that has it must then be
    // refused by an importer (tests/module, the row
    // construct_without_a_case_is_refused).
    const char* debug = std::getenv("BEZEL_DEBUG_ERASED_BODY_WITHOUT_CASE");
    const std::string_view withoutCase = debug ? debug : "";

    std::vector<const sema::TypeSymbol*> types;
    std::unordered_set<const llvm::StructType*> generic;
    for (const auto& symbol : ctx.symbols()) {
        auto* type = dynamic_cast<const sema::TypeSymbol*>(symbol.get());
        if (!type ||
            (type->kind != ast::TypeDeclKind::Class &&
             type->kind != ast::TypeDeclKind::Record) ||
            type->genericParams.empty() || ctx.isImported(type))
            continue;
        if (const llvm::StructType* object = erasedLayout(*type)) {
            types.push_back(type);
            generic.insert(object);
        }
    }

    std::unordered_map<const sema::Symbol*, Text> texts;
    // What the text of a member of the object says: read from its declaration
    // in this module, or taken from the record of the module that defines it.
    auto textOf = [&](const sema::MemberSymbol& member) -> const Text& {
        auto found = texts.find(&member);
        if (found != texts.end()) return found->second;
        Text text;
        if (!ctx.isImported(&member)) {
            text = readMember(ctx, isParameter, withoutCase, member);
        } else if (const common::ErasedBodyUse* use = ctx.erasedBodyUse(&member)) {
            text.gap = use->gap == Gap::NotScanned ? Gap::ImportedBase : use->gap;
            text.usesTypeParameter = use->usesTypeParameter;
            text.worksOnTypeParameter =
                use->usesTypeParameter && !use->onlyMovesValues;
            text.dependsOnTypeIdentity = use->dependsOnTypeIdentity;
            text.testsNull = use->testsNullOfTypeParameter;
            text.slotted = use->slotted;
        } else if (member.parent && !member.parent->genericParams.empty()) {
            text.gap = Gap::ImportedBase;
        }
        // The code of a class of another module is not read here: it can
        // call, through the object, what this class overrides.
        text.passesObject = text.passesObject || ctx.isImported(&member);
        return texts.emplace(&member, std::move(text)).first->second;
    };

    for (const sema::TypeSymbol* type : types) {
        std::unordered_set<const llvm::StructType*> own;
        // The members of the object that a slot holds: code that gets the
        // object without knowing its class can call these, and no others.
        std::vector<Slotted> reachable;
        std::unordered_set<std::string_view> obligations{"ToString", "Equals",
                                                         "GetHashCode"};
        {
            // §11.2: a member of an interface that the class implements.
            std::vector<const sema::TypeSymbol*> interfaces;
            std::unordered_set<const sema::TypeSymbol*> listed;
            for (const sema::TypeSymbol* t = type; t;
                 t = symbol_queries::baseClassOf(t))
                interfaces.insert(interfaces.end(), t->baseTypes.begin(),
                                  t->baseTypes.end());
            while (!interfaces.empty()) {
                const sema::TypeSymbol* i = interfaces.back();
                interfaces.pop_back();
                if (!i || i->kind != ast::TypeDeclKind::Interface ||
                    !listed.insert(i).second)
                    continue;
                for (const sema::Symbol* m : i->members)
                    obligations.insert(m->name);
                interfaces.insert(interfaces.end(), i->baseTypes.begin(),
                                  i->baseTypes.end());
            }
        }
        for (const sema::TypeSymbol* t = type; t;
             t = symbol_queries::baseClassOf(t)) {
            if (const llvm::StructType* object = erasedLayout(*t))
                own.insert(object);
            for (const sema::Symbol* m : t->members) {
                auto* member = dynamic_cast<const sema::MemberSymbol*>(m);
                if (member && !has(member->modifiers, "static") &&
                    (dynamic_cast<const sema::MethodSymbol*>(m) ||
                     dynamic_cast<const sema::PropertySymbol*>(m)) &&
                    (dispatched(*member) || obligations.count(member->name)))
                    reachable.push_back(slotOf(*member));
            }
            // §22.16: an invariant is checked in the bodies of the class.
            if (!t->invariantContracts.empty() ||
                !t->importedInvariantExprs.empty()) {
                TextScan scan(ctx, isParameter, t, withoutCase);
                // SEAM-ACCESSOR: local-path cast; a class of another module
                // is declined on the line below.
                auto* decl = dynamic_cast<const ast::TypeDecl*>(t->decl);
                if (ctx.isImported(t) || !decl) {
                    scan.gap(Gap::ImportedBase);
                } else {
                    for (const auto& m : decl->members)
                        if (auto* inv =
                                dynamic_cast<const ast::InvariantDecl*>(m.get()))
                            scan.expr(inv->expr.get());
                }
                texts.emplace(t, std::move(scan.text));
            }
        }
        for (const sema::Symbol* m : type->members) {
            auto* member = dynamic_cast<const sema::MemberSymbol*>(m);
            llvm::SmallVector<llvm::Function*, 2> bodies;
            if (member) compiledBodies(*member, bodies);
            if (bodies.empty()) continue;

            common::ErasedBodyUse use;
            std::map<std::uint32_t, std::uint64_t> slots;
            std::unordered_set<const llvm::Function*> code;
            std::unordered_set<const sema::Symbol*> read;
            std::vector<const sema::Symbol*> work{member};
            // Some text or some code that the member runs does more with a
            // value of the type parameter than move it.
            bool works = false;
            auto add = [&](const Text& text) {
                if (use.gap == Gap::NotScanned && text.gap != Gap::None)
                    use.gap = text.gap;
                use.usesTypeParameter |= text.usesTypeParameter;
                works |= text.worksOnTypeParameter;
                use.dependsOnTypeIdentity |= text.dependsOnTypeIdentity;
                use.testsNullOfTypeParameter |= text.testsNull;
                work.insert(work.end(), text.runs.begin(), text.runs.end());
                use.slotted.insert(use.slotted.end(), text.slotted.begin(),
                                   text.slotted.end());
                if (text.passesObject)
                    use.slotted.insert(use.slotted.end(), reachable.begin(),
                                       reachable.end());
            };
            for (const sema::TypeSymbol* t = type; t;
                 t = symbol_queries::baseClassOf(t))
                if (auto invariant = texts.find(t); invariant != texts.end())
                    add(invariant->second);
            while (!work.empty()) {
                auto* next = dynamic_cast<const sema::MemberSymbol*>(work.back());
                work.pop_back();
                if (!next || !read.insert(next).second) continue;
                add(textOf(*next));
                llvm::SmallVector<llvm::Function*, 2> its;
                compiledBodies(*next, its);
                bool wholeObject = false;
                readCode(its, module.getDataLayout(), own, generic, code, slots,
                         wholeObject);
                use.usesTypeParameter |= wholeObject;
                works |= wholeObject;
                if (const common::ErasedBodyUse* theirs =
                        ctx.isImported(next) ? ctx.erasedBodyUse(next) : nullptr)
                    for (const auto& slot : theirs->storage)
                        slots.emplace(slot.index, slot.offset);
            }
            // Every text was read, and none had a construct without a case.
            if (use.gap == Gap::NotScanned) use.gap = Gap::None;
            // Two proofs, either is enough: the member's own code is nothing
            // but loads, stores and a return (onlyMoves), or no text that it
            // runs does more with a value of the type parameter than move it.
            use.onlyMovesValues = onlyMoves(bodies) || !works;
            for (const auto& [index, offset] : slots)
                use.storage.push_back({index, offset});
            std::sort(use.slotted.begin(), use.slotted.end());
            use.slotted.erase(
                std::unique(use.slotted.begin(), use.slotted.end()),
                use.slotted.end());
            ctx.setErasedBodyUse(member, std::move(use));
        }
    }
}

Fit fit(const common::ErasedBodyUse* use, bool argumentsAreInt,
        bool argumentsAreStoredAsInt, bool argumentsAreValues,
        bool signatureLikeInt, llvm::StructType* object,
        const llvm::DataLayout& layout) {
    if (!use || !use->complete()) return Fit::Unknown;
    if (use->dependsOnTypeIdentity) return Fit::DependsOnTypeIdentity;
    // Code that uses the type parameter is right for `int`. Code that only
    // moves values is right for every argument stored as an `int` is.
    const bool usesItRight =
        !use->usesTypeParameter ||
        (use->onlyMovesValues && argumentsAreStoredAsInt);
    if (!argumentsAreInt &&
        (!usesItRight ||
         (use->testsNullOfTypeParameter && !argumentsAreValues)))
        return Fit::UsesTypeParameter;
    const bool signatureDiffers = !argumentsAreInt && !signatureLikeInt;
    bool storageMoved = false;
    if (!use->storage.empty()) {
        storageMoved = !object || object->isOpaque();
        const llvm::StructLayout* places =
            storageMoved ? nullptr : layout.getStructLayout(object);
        for (const common::ErasedBodyUse::Slot& slot : use->storage)
            storageMoved = storageMoved ||
                           slot.index >= object->getNumElements() ||
                           places->getElementOffset(slot.index) != slot.offset;
    }
    if (signatureDiffers)
        return storageMoved ? Fit::UsesTypeParameter : Fit::SignatureDiffers;
    return storageMoved ? Fit::StorageMoved : Fit::Fits;
}

bool readsMovedMember(const common::ErasedBodyUse* use,
                      llvm::StructType* here, llvm::StructType* erased,
                      const llvm::DataLayout& layout) {
    const llvm::StructLayout* places = layout.getStructLayout(here);
    const llvm::StructLayout* compiled = layout.getStructLayout(erased);
    auto moved = [&](unsigned i) {
        if (i >= here->getNumElements()) return true;
        return here->getElementType(i) == erased->getElementType(i) &&
               places->getElementOffset(i) != compiled->getElementOffset(i);
    };
    if (use && use->complete())
        return std::any_of(use->storage.begin(), use->storage.end(),
                           [&](const auto& slot) { return moved(slot.index); });
    for (unsigned i = 0; i < here->getNumElements(); ++i)
        if (moved(i)) return true;
    return false;
}

std::string reason(Fit fit, const common::ErasedBodyUse* use,
                   const std::string& owner) {
    switch (fit) {
        case Fit::Fits:
            break;
        case Fit::UsesTypeParameter:
            return "that code uses the type parameter of `" + owner +
                   "`, so it is right only for the argument `int`";
        case Fit::SignatureDiffers:
            return "a value that crosses the call, a parameter or the result, "
                   "has the type parameter of `" + owner + "` in its type "
                   "and is not passed as it is for `int`";
        case Fit::DependsOnTypeIdentity:
            return "that code asks what the type parameter of `" + owner +
                   "` is (a type test, a cast, a pattern or a `catch` over "
                   "it), or uses the static state of `" + owner +
                   "`, so it is right for no argument";
        case Fit::StorageMoved:
            return "that code reads or writes a member of the object at the "
                   "offset the member has for an `int` argument, and at this "
                   "argument of `" + owner + "` the member sits elsewhere";
        case Fit::Unknown: {
            const char* what = "a construct that the compiler does not read";
            switch (use ? use->gap : Gap::NotScanned) {
                case Gap::LocalType: what = "a type declared in a body"; break;
                case Gap::Event: what = "an event of the class"; break;
                case Gap::ExtensionMember:
                    what = "an extension member used on the object";
                    break;
                case Gap::ObjectMember:
                    what = "a member of the object that has no declaration";
                    break;
                case Gap::Synthesized:
                    what = "a member that the compiler makes itself";
                    break;
                case Gap::ImportedBase:
                    what = "a member or a contract of a class of a third module";
                    break;
                case Gap::Expression:
                    what = "an expression of a kind that the compiler does not "
                           "read";
                    break;
                case Gap::Statement:
                    what = "a statement of a kind that the compiler does not "
                           "read";
                    break;
                case Gap::Pattern:
                    what = "a pattern of a kind that the compiler does not read";
                    break;
                case Gap::Name:
                    what = "a name of a kind that the compiler does not read";
                    break;
                case Gap::NotScanned:
                case Gap::None:
                    return "the artifact of the module does not say what that "
                           "code needs of the argument";
            }
            return std::string("that code, or code that it runs, has ") + what +
                   ", so the compiler cannot tell what it needs of the argument "
                   "and calls it for none";
        }
    }
    return {};
}

}  // namespace bezel::codegen::erased_body
