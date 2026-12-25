// §17.14: the finished value of a constant expression of any admitted type. The
// arithmetic is that of the typed folds the type checker itself decides by
// (constIntValueTC, foldBoolConstTC, foldNumConstExprTC); this file dispatches
// between them, follows references, and adds the char and string forms and
// the comparisons. The exporter reads the same evaluator (evaluateConstant), so a
// constant has one value on both sides of a module boundary.

#include <algorithm>
#include <cmath>
#include <compare>
#include <type_traits>
#include <utility>

#include "common/StringLiteral.hpp"
#include "sema/EnumValues.hpp"
#include "sema/NestedTypeWalk.hpp"  // isNestedWithin (§11.6)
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
            dynamic_cast<const EnumConstantSymbol*>(ctx_.exprSymbol(e)))
        return enumConstantValueTC(*constant);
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

std::optional<__int128> ExprTC::constIntOperandTC(const ast::Expr& e,
                                                  int depth) {
    const TypeRef* t = ctx_.exprType(e);
    if (!t || t->kind != TypeRef::Kind::Primitive || t->primitive != P::Char)
        return constIntValueTC(e, depth);
    const auto character = foldTextConstTC(e, depth);
    if (!character || character->type != P::Char) return std::nullopt;
    return character->integer();
}

// ---- The values of enum constants (§10.2, §10.3) -----------------------------

namespace {

P underlyingType(const TypeSymbol& type) {
    const TypeRef* t = type.enumUnderlyingType;
    return t && t->kind == TypeRef::Kind::Primitive ? t->primitive : P::Int;
}

// `place` holds `value` until the end of the block.
template <class T>
class Assigned {
public:
    Assigned(T& place, std::type_identity_t<T> value)
        : place_(place), saved_(std::exchange(place, std::move(value))) {}
    ~Assigned() { place_ = std::move(saved_); }
    Assigned(const Assigned&) = delete;
    Assigned& operator=(const Assigned&) = delete;

private:
    T& place_;
    T saved_;
};

// Whether `decl` is `type` or a type nested in it.
bool declares(const ast::TypeDecl& type, const ast::Node* decl) {
    if (&type == decl) return true;
    for (const auto& m : type.members)
        if (auto* nested = dynamic_cast<const ast::NestedTypeMember*>(m.get()))
            if (nested->decl && declares(*nested->decl, decl)) return true;
    return false;
}

// The name of an integer type in a diagnostic.
const char* integerTypeName(P type) {
    switch (type) {
        case P::Byte:   return "byte";
        case P::SByte:  return "sbyte";
        case P::Short:  return "short";
        case P::UShort: return "ushort";
        case P::UInt:   return "uint";
        case P::Long:   return "long";
        case P::ULong:  return "ulong";
        default:        return "int";
    }
}

}  // namespace

template <class F>
void ExprTC::inTypeBody(TypeSymbol* type, F&& f) {
    // §21.10: a local type that waits for its visit has a scope of its own.
    Scope* root = type->isLocalType ? declRootScope() : moduleScope_.get();
    const std::unordered_set<std::string_view>* enclosing = nullptr;
    for (const auto& local : deferredLocalTypes_)
        if (declares(*local->decl->decl, type->decl)) {
            root = local->root.get();
            enclosing = &local->enclosing;
        }
    const auto enclosingNames =
        enclosing ? *enclosing : localTypeEnclosingNames_;
    const Assigned names(localTypeEnclosingNames_, enclosingNames);
    const Assigned localRoot(localTypeRootScope_,
                             root == moduleScope_.get() ? nullptr : root);
    const Assigned scope(currentScope_, root);
    const Assigned owner(currentType_, type);
    const Assigned hint(currentLiteralWideningHint_, P::None);
    const Assigned dead(constDeadOperandDepth_, 0);
    const Assigned minus(literalUnderUnaryMinus_, false);
    const Assigned arms(inEnumScrutineeCaseArms_, false);
    const Assigned statics(inStaticMember_, false);
    const Assigned field(inFieldInitializer_, false);
    const Assigned value(enumValueOf_, enumValueOf_);
    f();
}

ExprTC::EnumEvaluation& ExprTC::enumEvaluationOf(const TypeSymbol& type) {
    auto [entry, isNew] = enumEvaluations_.try_emplace(&type);
    EnumEvaluation& all = entry->second;
    if (!isNew) return all;
    // SEAM-ACCESSOR: callers pass a type of this module only; an imported
    // constant carries its value (enumConstantValueTC). #3152
    auto* decl = dynamic_cast<const ast::TypeDecl*>(type.decl);
    if (!decl) return all;
    for (Symbol* m : type.members)
        if (auto* constant = dynamic_cast<EnumConstantSymbol*>(m))
            all.constants.push_back(constant);
    for (const auto& constant : decl->enumConstants)
        all.initializers.push_back(constant.value.get());
    all.constants.resize(
        std::min(all.constants.size(), all.initializers.size()));
    all.started.resize(all.constants.size());
    return all;
}

void ExprTC::computeEnumValues(TypeSymbol& type) {
    if (type.kind == ast::TypeDeclKind::Enum) {
        EnumEvaluation& all = enumEvaluationOf(type);
        for (std::size_t i = 0; i < all.constants.size(); ++i)
            evaluateEnumConstant(type, all, i);
    }
    for (Symbol* m : type.members)
        if (auto* nested = dynamic_cast<NestedTypeSymbol*>(m))
            if (nested->type) computeEnumValues(*nested->type);
}

std::optional<ImportedConstant> ExprTC::enumConstantValueTC(
        const EnumConstantSymbol& constant) {
    if (!constant.valueKnown && constant.parent && moduleScope_) {
        EnumEvaluation& all = enumEvaluationOf(*constant.parent);
        const auto at = std::find(all.constants.begin(), all.constants.end(),
                                  &constant);
        if (at != all.constants.end()) {
            const auto index =
                static_cast<std::size_t>(at - all.constants.begin());
            // An implicit value continues from the nearest explicit one.
            std::size_t first = index;
            while (first > 0 && !all.initializers[first] &&
                   !all.started[first] &&
                   !all.constants[first - 1]->valueKnown)
                --first;
            for (; first <= index; ++first)
                evaluateEnumConstant(*constant.parent, all, first);
        }
    }
    if (!constant.valueKnown) return std::nullopt;
    if (constant.parent && underlyingType(*constant.parent) == P::ULong)
        return ImportedConstant::ofInteger(
            P::ULong, static_cast<std::uint64_t>(constant.value));
    return ImportedConstant::ofInteger(P::Long, constant.value);
}

std::optional<ImportedConstant> ExprTC::enumInitializerValue(
        const ast::Expr& e) {
    // The branches of a conditional may be constants of another enum.
    const TypeRef* t = ctx_.exprType(e);
    if (auto* c = dynamic_cast<const ast::ConditionalExpr*>(&e);
        c && t && t->kind != TypeRef::Kind::Primitive && c->condition &&
        c->thenValue && c->elseValue) {
        const auto condition = foldBoolConstTC(*c->condition);
        if (!condition) return std::nullopt;
        return enumInitializerValue(*condition ? *c->thenValue
                                               : *c->elseValue);
    }
    return constantValueTC(e);
}

void ExprTC::evaluateEnumConstant(const TypeSymbol& type, EnumEvaluation& all,
                                  std::size_t index) {
    if (all.started[index]) return;
    all.started[index] = true;
    EnumConstantSymbol& constant = *all.constants[index];
    const ast::Expr* initializer = all.initializers[index];
    const P target = underlyingType(type);
    auto refuse = [&](const std::string& what) {
        ctx_.diagnostics().report(
            Severity::Error,
            initializer ? constFaultLoc(*initializer) : type.declLoc,
            "enum member `" + std::string(constant.name) + "` " + what);
    };

    std::optional<ImportedConstant> value;
    bool isConstant = false;
    if (initializer) {
        const std::size_t errors = ctx_.diagnostics().errorCount();
        ++enumEvaluationDepth_;
        inTypeBody(constant.parent, [&] {
            enumValueOf_ = &constant;
            // §4.2: an unsuffixed literal beyond `int` takes the declared type.
            if (target == P::Long || target == P::ULong || target == P::UInt)
                currentLiteralWideningHint_ = target;
            visitExpr(*initializer);
            value = enumInitializerValue(*initializer);
            isConstant = isConstInitExpr(*initializer);
        });
        --enumEvaluationDepth_;
        // One diagnostic for an initializer: the visit's own, if it made one.
        if (ctx_.diagnostics().errorCount() == errors &&
            (!isConstant || !value)) {
            refuse("must be initialized with a compile-time-constant "
                   "expression — a literal, an operation on constants, or a "
                   "reference to another const or enum constant "
                   "(§10.2 / §17.14)");
            return;
        }
        if (!value) return;
        if (shiftCountDomainWidth(value->type) == 0 &&
            !convertConstant(*value, target)) {
            refuse(std::string("must be initialized with a constant of the "
                               "underlying type `") +
                   integerTypeName(target) + "` (§10.2)");
            return;
        }
    } else if (index == 0) {
        value = ImportedConstant::ofInteger(P::Long, 0);
    } else if (auto previous = enumConstantValueTC(*all.constants[index - 1])) {
        const __int128 next = previous->integer() + 1;
        if (next > static_cast<__int128>(UINT64_MAX)) {
            refuse("value 18446744073709551616 does not fit the underlying "
                   "type `ulong` (§10.3 — all declared values must fit the "
                   "underlying type's range)");
            return;
        }
        value = ImportedConstant::ofInteger(
            next > static_cast<__int128>(INT64_MAX) ? P::ULong : P::Long, next);
    } else {
        return;  // the previous constant was refused
    }
    const auto converted = convertConstant(*value, target);
    if (!converted) {
        refuse("value " + std::string(value->negative ? "-" : "") +
               std::to_string(value->magnitude) +
               " does not fit the underlying type `" +
               integerTypeName(target) +
               "` (§10.3 — all declared values must fit the underlying "
               "type's range)");
        return;
    }
    constant.value = static_cast<std::int64_t>(converted->bits());
    constant.valueKnown = true;
}

bool ExprTC::typeSiblingConstant(const ast::Expr& e,
                                 const EnumConstantSymbol& constant) {
    if (!enumValueOf_ || constant.parent != enumValueOf_->parent) return false;
    const auto& constants = enumEvaluationOf(*constant.parent).constants;
    // The first of the two in declaration order.
    const auto first = std::find_if(
        constants.begin(), constants.end(), [&](const EnumConstantSymbol* c) {
            return c == &constant || c == enumValueOf_;
        });
    const std::string member =
        "enum member `" + std::string(enumValueOf_->name) + "` ";
    if (&constant == enumValueOf_)
        ctx_.diagnostics().report(
            Severity::Error, constFaultLoc(e),
            member + "initializer contains a self-reference to its own value "
                     "(§10.2 — a self-reference in an enum member value "
                     "initializer is a compile error)");
    else if (first != constants.end() && *first == enumValueOf_)
        ctx_.diagnostics().report(
            Severity::Error, constFaultLoc(e),
            member + "initializer contains a forward reference to `" +
                std::string(constant.name) +
                "`, which is declared later in the same enum (§10.2 — a "
                "reference to a later enum member is a compile error)");
    ctx_.setExprType(&e, ctx_.primitiveTypeRef(underlyingType(*constant.parent)));
    return true;
}

Symbol* ExprTC::nameEnclosingEnumValueTC(std::string_view name) {
    if (!enumValueOf_ || !ctx_.module()) return nullptr;
    const TypeSymbol* inner = enumValueOf_->parent;
    std::vector<TypeSymbol*> enclosing;  // outermost first
    for (Symbol* child : ctx_.module()->children)
        if (auto* type = dynamic_cast<TypeSymbol*>(child);
            type && isNestedWithin(inner, type)) {
            enclosing.push_back(type);
            break;
        }
    for (std::size_t i = 0; i < enclosing.size(); ++i)
        for (Symbol* m : enclosing[i]->members)
            if (auto* nested = dynamic_cast<NestedTypeSymbol*>(m);
                nested && isNestedWithin(inner, nested->type)) {
                enclosing.push_back(nested->type);
                break;
            }
    for (auto type = enclosing.rbegin(); type != enclosing.rend(); ++type) {
        Symbol* m = lookupMember(*type, name);
        if (!m) continue;
        // The first type that has the name ends the search.
        if (dynamic_cast<NestedTypeSymbol*>(m)) return m;
        auto* constant = dynamic_cast<ConstMemberSymbol*>(m);
        return constant && (*type)->genericParams.empty() &&
                       isMemberAccessible(constant)
                   ? m
                   : nullptr;
    }
    return nullptr;
}

void ExprTC::visitConstMemberNamedByEnumValue(
        const ConstMemberSymbol& constant) {
    if (enumEvaluationDepth_ == 0 || !constant.parent) return;
    // SEAM-ACCESSOR: an imported constant has its type and value on the symbol
    // and in the import tables, and needs no visit. #3152
    auto* decl = dynamic_cast<const ast::ConstDecl*>(constant.decl);
    if (!decl) return;
    inTypeBody(constant.parent, [&] {
        enumValueOf_ = nullptr;
        visitConstMember(*decl);
    });
}

}  // namespace bezel::sema
