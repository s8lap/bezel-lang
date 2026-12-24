// §17.14: the finished value of a constant expression of any admitted type. The
// arithmetic is that of the typed folds the type checker itself decides by
// (constIntValueTC, foldBoolConstTC, foldNumConstExprTC); this file dispatches
// between them, follows references, and adds the char and string forms and
// the comparisons. The exporter reads the same evaluator (evaluateConstant), so a
// constant has one value on both sides of a module boundary.

#include <algorithm>
#include <cmath>
#include <compare>

#include "common/StringLiteral.hpp"
#include "sema/EnumValues.hpp"
#include "sema/ExprTypecheck.hpp"
#include "sema/ExprTypecheck_impl.hpp"
#include "sema/ImportedConstant.hpp"

extern "C" std::int32_t bz_decimal_cmp(const void* a, const void* b);

namespace bezel::sema {
namespace {

using P = PrimitiveType;

std::vector<std::uint32_t> characters(const ImportedConstant& string) {
    return common::decodeStringLiteral(string.literal,
                                       string.literal.front() == '@');
}

// A longer concatenation stays unevaluated: doublings of a short constant would
// otherwise exhaust the memory of the compiler.
constexpr std::size_t kMaxConstantString = std::size_t{1} << 20;

std::optional<ImportedConstant> concatenation(const ImportedConstant& left,
                                              const ImportedConstant& right) {
    auto all = characters(left);
    const auto tail = characters(right);
    if (all.size() + tail.size() > kMaxConstantString) return std::nullopt;
    all.insert(all.end(), tail.begin(), tail.end());
    ImportedConstant out;
    out.type = P::String;
    out.literal = common::encodeStringLiteral(all);
    return out;
}

// The type of a node that has not been visited, as far as its form tells: the
// initializer of a constant that is declared further down. `None` for a number,
// a reference and an `(if …)`.
P unvisitedConstantType(const ast::Expr& e) {
    if (dynamic_cast<const ast::BoolLiteralExpr*>(&e)) return P::Bool;
    if (dynamic_cast<const ast::CharLiteralExpr*>(&e)) return P::Char;
    if (dynamic_cast<const ast::StringLiteralExpr*>(&e) ||
        dynamic_cast<const ast::VerbatimStringExpr*>(&e) ||
        dynamic_cast<const ast::NameOfExpr*>(&e))
        return P::String;
    if (auto* u = dynamic_cast<const ast::UnaryExpr*>(&e))
        return u->op == "not" ? P::Bool : P::None;
    if (auto* b = dynamic_cast<const ast::BinaryExpr*>(&e))
        for (std::string_view op :
             {"and", "or", "=", "<>", "<", ">", "<=", ">="})
            if (b->op == op) return P::Bool;
    return P::None;
}

// §6.2: the type that two ordered numbers are compared at, when one of them is
// not an integer.
P commonNumericType(P left, P right) {
    for (P type : {P::Decimal, P::Double})
        if (left == type || right == type) return type;
    return P::Float;
}

// §3.5, §4.6: the order of two constants; nullopt when they are not comparable. A
// NaN is unordered (§4.3.1).
std::optional<std::partial_ordering> compareConstants(
        const ImportedConstant& left, const ImportedConstant& right) {
    auto isReal = [](P type) {
        return type == P::Float || type == P::Double || type == P::Decimal;
    };
    if (left.type == P::String || right.type == P::String) {
        if (left.type != right.type) return std::nullopt;
        return characters(left) <=> characters(right);
    }
    if (!isReal(left.type) && !isReal(right.type)) {
        const __int128 l = left.integer(), r = right.integer();
        return l < r   ? std::partial_ordering::less
               : l > r ? std::partial_ordering::greater
                       : std::partial_ordering::equivalent;
    }
    const P type = commonNumericType(left.type, right.type);
    const auto l = convertConstant(left, type);
    const auto r = convertConstant(right, type);
    if (!l || !r) return std::nullopt;
    if (type == P::Decimal)
        return bz_decimal_cmp(l->decimal.data(), r->decimal.data()) <=> 0;
    return l->binary <=> r->binary;
}

}  // namespace

std::optional<ImportedConstant> evaluateConstant(const ast::Expr& e,
                                                 SemaContext& ctx) {
    return ExprTC(ctx).constantValueTC(e);
}

std::optional<ImportedConstant> ExprTC::constantValueTC(const ast::Expr& e,
                                                        int depth) {
    if (depth > kMaxConstantDepth) return std::nullopt;
    if (auto* constant =
            dynamic_cast<const EnumConstantSymbol*>(ctx_.exprSymbol(e))) {
        if (!constant->parent) return std::nullopt;
        const auto values = enumDeclaredValues(*constant->parent);
        for (const auto& [name, value] : values.constants)
            if (values.complete && name == constant->name)
                return ImportedConstant::ofInteger(P::Long, value);
        return std::nullopt;
    }
    const TypeRef* t = ctx_.exprType(e);
    if (t && t->kind != TypeRef::Kind::Primitive) return std::nullopt;
    const P type = t ? t->primitive : unvisitedConstantType(e);
    if (type == P::Bool) {
        const auto value = foldBoolConstTC(e, depth);
        if (!value) return std::nullopt;
        return ImportedConstant::ofInteger(P::Bool, *value ? 1 : 0);
    }
    if (type == P::Char || type == P::String) return foldTextConstTC(e, depth);
    if (!t && (dynamic_cast<const ast::IdentifierExpr*>(&e) ||
               dynamic_cast<const ast::MemberAccessExpr*>(&e)))
        return referencedConstantTC(e, depth);
    if (shiftCountDomainWidth(type) != 0) {  // an integer type
        const auto value = constIntValueTC(e, depth);
        if (!value) return std::nullopt;
        return ImportedConstant::ofInteger(type, *value);
    }
    const auto number = foldNumConstExprTC(e, depth);
    if (!number) return std::nullopt;
    ImportedConstant out;
    switch (number->kind) {
        case FoldedNumConst::Kind::Int:
            return ImportedConstant::ofInteger(P::Long, number->i);
        case FoldedNumConst::Kind::Float:
        case FoldedNumConst::Kind::Double:
            out.type = number->kind == FoldedNumConst::Kind::Float ? P::Float
                                                                   : P::Double;
            out.binary = number->d;
            return out;
        case FoldedNumConst::Kind::Decimal:
            out.type = P::Decimal;
            std::copy(std::begin(number->dec), std::end(number->dec),
                      out.decimal.begin());
            return out;
    }
    return std::nullopt;
}

std::optional<ImportedConstant> ExprTC::foldTextConstTC(const ast::Expr& e,
                                                        int depth) {
    if (auto* c = dynamic_cast<const ast::CharLiteralExpr*>(&e))
        return readImportedConstant(c->text);
    if (auto* s = dynamic_cast<const ast::StringLiteralExpr*>(&e))
        return readImportedConstant(s->text);
    if (auto* v = dynamic_cast<const ast::VerbatimStringExpr*>(&e))
        return readImportedConstant(v->text);
    if (auto* n = dynamic_cast<const ast::NameOfExpr*>(&e)) {
        // §17.9: the last identifier of the name.
        if (!n->name || n->name->parts.empty()) return std::nullopt;
        return readImportedConstant("\"" + std::string(n->name->parts.back()) +
                                    "\"");
    }
    if (auto* b = dynamic_cast<const ast::BinaryExpr*>(&e)) {
        if (b->op != "+" || !b->left || !b->right) return std::nullopt;
        const auto left = foldTextConstTC(*b->left, depth + 1);
        if (!left || left->type != P::String) return std::nullopt;
        const auto right = foldTextConstTC(*b->right, depth + 1);
        if (!right || right->type != P::String) return std::nullopt;
        return concatenation(*left, *right);
    }
    if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(&e)) {
        if (!c->condition || !c->thenValue || !c->elseValue)
            return std::nullopt;
        const auto condition = foldBoolConstTC(*c->condition, depth + 1);
        if (!condition) return std::nullopt;
        return foldTextConstTC(*condition ? *c->thenValue : *c->elseValue,
                               depth + 1);
    }
    const auto value = referencedConstantTC(e, depth);
    if (value && (value->type == P::Char || value->type == P::String))
        return value;
    return std::nullopt;
}

std::optional<bool> ExprTC::foldComparisonTC(const ast::BinaryExpr& e,
                                             int depth) {
    const std::string_view op = e.op;
    if (op != "=" && op != "<>" && op != "<" && op != ">" && op != "<=" &&
        op != ">=")
        return std::nullopt;
    if (!e.left || !e.right) return std::nullopt;
    const auto left = constantValueTC(*e.left, depth + 1);
    if (!left) return std::nullopt;
    const auto right = constantValueTC(*e.right, depth + 1);
    if (!right) return std::nullopt;
    const auto order = compareConstants(*left, *right);
    if (!order) return std::nullopt;
    if (op == "=" || op == "<>") {
        // §4.3.1: `=` is reflexive, a NaN included.
        const bool equal = *order == 0 || (std::isnan(left->binary) &&
                                           std::isnan(right->binary));
        return equal == (op == "=");
    }
    if (op == "<") return *order < 0;
    if (op == ">") return *order > 0;
    return op == "<=" ? *order <= 0 : *order >= 0;
}

Symbol* ExprTC::constSymbolOf(const ast::Expr& e) {
    // A visited node knows its symbol. The initializer of a constant that is
    // declared further down is followed before its visit: look its names up.
    if (Symbol* s = ctx_.exprSymbol(e);
        s && (dynamic_cast<ConstMemberSymbol*>(s) ||
              dynamic_cast<const ast::LocalConstDecl*>(s->decl)))
        return s;
    if (auto* id = dynamic_cast<const ast::IdentifierExpr*>(&e))
        // fix #4856: in value position, as the visit of the declaration does.
        return lookupName(id->name, foldInDeclScope_);
    auto* ma = dynamic_cast<const ast::MemberAccessExpr*>(&e);
    if (!ma) return nullptr;
    TypeSymbol* type = nullptr;
    if (auto* head =
            dynamic_cast<const ast::IdentifierExpr*>(ma->target.get())) {
        // C.K, or Alias.K through a type alias of the class (fix #4071).
        Symbol* s = lookupName(head->name);
        type = dynamic_cast<TypeSymbol*>(s);
        if (!type)
            if (auto* alias = dynamic_cast<TypeAliasSymbol*>(s))
                type = resolveAliasToTypeSymbol(alias);
    } else if (auto* qualified = dynamic_cast<const ast::MemberAccessExpr*>(
                   ma->target.get())) {
        // fix #4877: Lib.C.K, Lib an imported module or its alias.
        auto* module = dynamic_cast<const ast::IdentifierExpr*>(
            qualified->target.get());
        if (!module) return nullptr;
        std::string name(module->name);
        if (auto it = importAliases_.find(name); it != importAliases_.end())
            name = it->second;
        else if (!sourceImports_.count(name))
            return nullptr;
        if (const auto* exported = ctx_.importedTypesOf(name))
            for (TypeSymbol* candidate : *exported)
                if (candidate->name == qualified->member) {
                    type = candidate;
                    break;
                }
    }
    return type ? dynamic_cast<ConstMemberSymbol*>(lookupMember(type, ma->member))
                : nullptr;
}

std::optional<ImportedConstant> ExprTC::referencedConstantTC(const ast::Expr& e,
                                                             int depth) {
    if (!dynamic_cast<const ast::IdentifierExpr*>(&e) &&
        !dynamic_cast<const ast::MemberAccessExpr*>(&e))
        return std::nullopt;
    const Symbol* s = constSymbolOf(e);
    if (!s) return std::nullopt;
    std::optional<ImportedConstant> value;
    if (auto known = constantValues_.find(s); known != constantValues_.end()) {
        value = known->second;
    } else if (const ast::Expr* initializer = sameModuleConstInitializer(s)) {
        // fix #4856 (§17.14 / §2.8.3): in the scope of the declaration.
        value = inConstDeclScope(
            s, [&] { return constantValueTC(*initializer, depth + 1); });
        // A constant may name another one twice, that one the next, and so on.
        if (value && ctx_.exprType(*initializer))
            constantValues_.emplace(s, *value);
    } else if (const std::string* text = ctx_.importedConstValue(s)) {
        value = readImportedConstant(*text);
    }
    if (!value) return std::nullopt;
    // The reference has the declared type of the constant (§5.1).
    if (const TypeRef* t = ctx_.exprType(e)) {
        if (t->kind != TypeRef::Kind::Primitive || t->nullable)
            return std::nullopt;
        return convertConstant(std::move(*value), t->primitive);
    }
    auto* member = dynamic_cast<const ConstMemberSymbol*>(s);
    if (member && member->declaredPrimitiveType)
        return convertConstant(std::move(*value), *member->declaredPrimitiveType);
    return value;
}

}  // namespace bezel::sema
