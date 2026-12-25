#include "sema/DeclaredSupertypes.hpp"

#include <cstddef>

#include "common/BuiltinDeclaredBases.hpp"
#include "common/BuiltinRegistry.hpp"
#include "sema/BuiltinInterfaceAncestors.hpp"
#include "sema/DictionaryElem.hpp"
#include "sema/SemaContext.hpp"
#include "sema/SubstArgs.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeResolution.hpp"

namespace bezel::sema {

namespace {

bool isNamedNonParam(const TypeRef* t) {
    return t && t->kind == TypeRef::Kind::Named && !t->isResolvedTypeParam();
}

}  // namespace

// A library interface that the compiler gives a symbol of its own
// (`IComparable`, `IReadOnlySpan`, `IFailure`, ...) has a declaration and is
// no user's type. It is known by identity (#1867): a user's own
// `interface IComparable<T>` is another type (§2.2).
bool DeclaredSupertypes::isUserDeclared(const TypeRef* t) const {
    return t->declaration && isUserDeclaredTypeSym(t->declaration) &&
           t->declaration !=
               ctx_.builtinInterfaceSymIfCached(t->declaration->name);
}

bool DeclaredSupertypes::sameInstantiation(const TypeRef* a,
                                           const TypeRef* b) const {
    if (!sameHead(a, b)) return false;
    for (std::size_t i = 0; i < a->genericArgs.size(); ++i)
        if (!typeRefEqual(a->genericArgs[i], b->genericArgs[i])) return false;
    return true;
}

bool DeclaredSupertypes::sameHead(const TypeRef* a, const TypeRef* b) const {
    if (!isNamedNonParam(a) || !isNamedNonParam(b)) return false;
    const bool userA = isUserDeclared(a), userB = isUserDeclared(b);
    if (userA || userB)
        return userA && userB && a->declaration == b->declaration;
    const std::string_view name = namedTypeSimpleName(a);
    return !name.empty() && name == namedTypeSimpleName(b) &&
           a->genericArgs.size() == b->genericArgs.size() &&
           a->counterView == b->counterView;
}

const TypeRef* DeclaredSupertypes::builtinRef(Closure& into,
                                              std::string_view head,
                                              std::vector<TypeRef*> args) {
    auto ref = std::make_unique<TypeRef>();
    ref->kind = TypeRef::Kind::Named;
    ref->declaration = nullptr;
    ref->importedName = head;  // a table row's text or a literal: both static
    ref->genericArgs = std::move(args);
    into.owned.push_back(std::move(ref));
    return into.owned.back().get();
}

// Type ::= Name ('<' Type (',' Type)* '>')? '?'?  |  '$' Digit+ '?'?
TypeRef* DeclaredSupertypes::buildBase(Closure& into, std::string_view& expr,
                                       const std::vector<TypeRef*>& args) {
    TypeRef* built = nullptr;
    if (!expr.empty() && expr.front() == '$') {
        std::size_t index = 0, used = 1;
        while (used < expr.size() && expr[used] >= '0' && expr[used] <= '9')
            index = index * 10 + static_cast<std::size_t>(expr[used++] - '0');
        expr.remove_prefix(used);
        if (used == 1 || index >= args.size() || !args[index]) return nullptr;
        built = args[index];
    } else {
        std::size_t used = 0;
        while (used < expr.size() && expr[used] != '<' && expr[used] != '>' &&
               expr[used] != ',' && expr[used] != '?')
            ++used;
        const std::string_view name = expr.substr(0, used);
        expr.remove_prefix(used);
        if (name.empty()) return nullptr;
        std::vector<TypeRef*> inner;
        if (!expr.empty() && expr.front() == '<') {
            do {
                expr.remove_prefix(1);  // '<' or ','
                TypeRef* arg = buildBase(into, expr, args);
                if (!arg) return nullptr;
                inner.push_back(arg);
            } while (!expr.empty() && expr.front() == ',');
            if (expr.empty() || expr.front() != '>') return nullptr;
            expr.remove_prefix(1);
        }
        const PrimitiveType prim = primitiveFromName(name);
        if (prim != PrimitiveType::None) {
            if (!inner.empty()) return nullptr;
            built = ctx_.primitiveTypeRef(prim);
        } else if (name == "DictionaryEntry") {
            // The one representation of the element type (DictionaryElem.hpp).
            if (inner.size() != 2) return nullptr;
            built = dictionaryEntryElementTypeOf(ctx_, inner[0], inner[1]);
        } else {
            built = const_cast<TypeRef*>(builtinRef(into, name, std::move(inner)));
        }
    }
    if (!expr.empty() && expr.front() == '?') {
        expr.remove_prefix(1);
        built = nullableFormRefOf(ctx_, built);
    }
    return built;
}

DeclaredSupertypes::Read DeclaredSupertypes::directSupertypes(
    const TypeRef* t, Closure& into, std::vector<const TypeRef*>& out) {
    if (!isNamedNonParam(t)) return Read::NotAll;
    if (isUserDeclared(t)) {
        const TypeSymbol* decl = t->declaration;
        bool all = decl->genericParams.size() == t->genericArgs.size();
        const auto add = [&](TypeRef* declared) {
            if (declared && declared->kind == TypeRef::Kind::Primitive)
                return;  // `Object`, or an enum's underlying type
            const TypeRef* base =
                declared && declared->kind == TypeRef::Kind::Named
                    ? typeAtInstantiation(declared, decl, t, ctx_)
                    : nullptr;
            if (base) out.push_back(base);
            else all = false;
        };
        for (TypeRef* declared : decl->baseTypeRefs) add(declared);
        for (TypeRef* declared : nonSymbolBaseRefsOf(decl)) add(declared);
        // per §37.1: "Every class implicitly implements `IDisposable`"
        if (decl->kind == ast::TypeDeclKind::Class)
            out.push_back(builtinRef(into, "IDisposable", {}));
        return all ? Read::All : Read::NotAll;
    }
    // stdlib §4.20 declares `Counter<K>` at K alone; the compiler types it
    // as a view of `Dictionary<K, int>` (TypeRef::counterView).
    const bool counter = t->counterView && t->genericArgs.size() == 2;
    if (t->counterView && !counter) return Read::NotAll;
    const std::string_view head = counter ? "Counter" : namedTypeSimpleName(t);
    if (head.empty()) return Read::NotAll;
    const std::vector<TypeRef*> typeArgs =
        counter ? std::vector<TypeRef*>{t->genericArgs[0]} : t->genericArgs;
    bool all = true;
    if (common::isBuiltinExceptionName(head) && t->genericArgs.empty()) {
        // The class chain is the exception table's. Which exception classes
        // carry the `IFailure` marker is stated in prose (§31.4, stdlib §1),
        // so that one head stays open; an exception class lists no other
        // interface (§31.4).
        const std::string_view parent = common::builtinExceptionParentOf(head);
        if (!parent.empty()) out.push_back(builtinRef(into, parent, {}));
        // per §37.1: an exception class is a class
        out.push_back(builtinRef(into, "IDisposable", {}));
        into.unlisted.push_back("IFailure");
    }
    const common::BuiltinDeclaredType* row =
        common::builtinDeclaredType(head, typeArgs.size());
    if (!row) {
        if (common::isBuiltinExceptionName(head) && t->genericArgs.empty())
            return Read::All;
        // A standard-library value type is a record: no class and no record
        // is its supertype (§9.6; for the spans stdlib §4.14, v0.370: "Bezel
        // has no implicit record-to-record conversions"). The interfaces it
        // lists are not read here; none of them is a user's.
        return isStdlibValueBuiltinType(t) ? Read::AllButInterfaces
                                           : Read::NotAll;
    }
    // stdlib §4.14 declares `OwningBuffer<T>` once per category of T: the
    // base list is the class form's, and a value-typed T has none.
    const bool classFormOnly = head == "OwningBuffer";
    if (classFormOnly && isDefinitelyValueTypedElement(typeArgs[0])) {
        // no base
    } else {
        std::string_view rest = row->bases;
        while (!rest.empty()) {
            const TypeRef* base = buildBase(into, rest, typeArgs);
            if (!base) { all = false; break; }
            if (base->kind == TypeRef::Kind::Named) out.push_back(base);
            if (!rest.empty()) {
                if (rest.front() != ',') { all = false; break; }
                rest.remove_prefix(1);
            }
        }
    }
    // per §37.1 and §14.2 rule 1 ("the standard library's own classes included")
    if (row->kind == common::BuiltinTypeKind::Class)
        out.push_back(builtinRef(into, "IDisposable", {}));
    return all ? Read::All : Read::NotAll;
}

DeclaredSupertypes::Closure DeclaredSupertypes::closureOf(const TypeRef* t) {
    Closure closure;
    if (!isNamedNonParam(t)) return closure;
    closure.complete = true;
    closure.classesComplete = true;
    std::vector<const TypeRef*> work{t};
    const std::size_t kMaxWalk = 4096;  // a malformed cycle must terminate
    std::size_t walked = 0;
    while (!work.empty()) {
        const TypeRef* cur = work.back();
        work.pop_back();
        if (++walked > kMaxWalk) {
            closure.complete = closure.classesComplete = false;
            break;
        }
        std::vector<const TypeRef*> direct;
        const Read read = directSupertypes(cur, closure, direct);
        if (read != Read::All) closure.complete = false;
        if (read == Read::NotAll) closure.classesComplete = false;
        for (const TypeRef* base : direct) {
            bool seen = sameInstantiation(base, t);
            for (const TypeRef* known : closure.types)
                if (seen || sameInstantiation(base, known)) {
                    seen = true;
                    break;
                }
            if (seen) continue;
            closure.types.push_back(base);
            work.push_back(base);
        }
    }
    return closure;
}

bool DeclaredSupertypes::headIsKnown(const TypeRef* t) const {
    if (!isNamedNonParam(t)) return false;
    if (isUserDeclared(t)) return true;
    if (t->counterView) return t->genericArgs.size() == 2;
    // A standard-library value type is a record: nothing derives from it
    // (§9.6), and "Bezel has no implicit record-to-record conversions"
    // (stdlib §4.14), so it is reached from itself alone.
    if (isStdlibValueBuiltinType(t)) return true;
    const std::string_view head = namedTypeSimpleName(t);
    if (head.empty()) return false;
    if (common::isBuiltinExceptionName(head)) return t->genericArgs.empty();
    return common::builtinDeclaredType(head, t->genericArgs.size()) != nullptr;
}

bool DeclaredSupertypes::isCertainlyNotInterface(const TypeRef* t) const {
    if (!isNamedNonParam(t)) return false;
    if (isUserDeclared(t))
        return t->declaration->kind != ast::TypeDeclKind::Interface;
    if (t->counterView || isStdlibValueBuiltinType(t)) return true;
    const std::string_view head = namedTypeSimpleName(t);
    if (common::isBuiltinExceptionName(head)) return true;
    const common::BuiltinDeclaredType* row =
        common::builtinDeclaredType(head, t->genericArgs.size());
    return row && row->kind != common::BuiltinTypeKind::Interface;
}

bool DeclaredSupertypes::isDowncast(const TypeRef* from, const TypeRef* to) {
    return !sameHead(from, to) && headIsKnown(from) &&
           reach(to, from).verdict == SupertypeReach::Reached;
}

DeclaredSupertypes::Reach DeclaredSupertypes::reach(const TypeRef* from,
                                                    const TypeRef* to) {
    Reach result;
    if (!isNamedNonParam(from) || !headIsKnown(to)) return result;
    if (sameHead(from, to)) {
        result.verdict = SupertypeReach::Reached;
        result.instantiations.push_back(from);
        return result;
    }
    result.closure = closureOf(from);
    for (const TypeRef* super : result.closure.types)
        if (sameHead(super, to)) result.instantiations.push_back(super);
    if (!result.instantiations.empty()) {
        result.verdict = SupertypeReach::Reached;
    } else if (result.closure.complete ||
               (result.closure.classesComplete &&
                (isCertainlyNotInterface(to) ||
                 // per §14.2 rule 2: a standard-library type conforms to what
                 // its library declaration lists, never to a user interface.
                 (isUserDeclared(to) && !isUserDeclared(from) &&
                  isStdlibValueBuiltinType(from))))) {
        for (std::string_view open : result.closure.unlisted)
            if (open == namedTypeSimpleName(to) && !isUserDeclared(to))
                return result;  // Unknown
        // A built-in reaches a built-in of its own name as the table says
        // (`Task<T>` to `Task`). Where the table says nothing, the two may
        // be one type that the resolver wrote in two ways: beside a user
        // record named `Range` the built-in `Range<int>` of a declaration
        // and of a range expression are not the same head here (#7010). So
        // nothing is concluded for two built-ins of one name.
        const bool builtins = !isUserDeclared(from) && !isUserDeclared(to);
        const std::string_view fromName = namedTypeSimpleName(from);
        const std::string_view toName = namedTypeSimpleName(to);
        const bool oneBuiltinName = builtins && fromName == toName;
        // Two pairs of built-in types that the documents do not relate and
        // that the compiler admits today, pinned by tests. Nothing is
        // concluded for them until each is settled:
        //  * `OwningTask<R>` at `Task<R>`. The compiler types an `owned
        //    Task<R>` result (`Domain.Spawn`, §30.14) as `OwningTask<R>` and
        //    admits it at `Task<R>` (#5701), where §14.4 calls the two
        //    "distinct named types with no implicit conversion".
        //  * a synchronous enumerator at a synchronous enumerable
        //    (`IEnumerator<T>` at `IEnumerable<T>`, and their owning twins).
        //    Two controls of #6414 store the result of `GetEnumerator()` in
        //    an owned `IEnumerable<int>` field; stdlib §4.12 declares
        //    `IEnumerator<out T>: IDisposable` and nothing else. The heads
        //    are read off the shared classifier (#3419).
        const bool admittedAgainstTheDocuments =
            builtins && to->genericArgs.size() == 1 &&
            ((fromName == "OwningTask" && toName == "Task") ||
             (common::isSyncIterFormatEnumeratorHead(fromName) &&
              common::isSyncIterFormatEnumerableHead(toName)));
        if (!oneBuiltinName && !admittedAgainstTheDocuments)
            result.verdict = SupertypeReach::NotReached;
    }
    return result;
}

}  // namespace bezel::sema
