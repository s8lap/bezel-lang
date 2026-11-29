#pragma once

// stdlib §5 / §4.12 (v0.360): the ELEMENT type of a USER class or interface
// that IMPLEMENTS the builtin `IEnumerable<T>`.
//
// stdlib §4.12 declares `public interface IEnumerable<out T>`, and stdlib §5
// declares the `public extension IEnumerable<T>` block whose members are
// `Concat(other: IEnumerable<T>)`, `Zip<U, R>(other: IEnumerable<U>, …)`,
// `Union(other: IEnumerable<T>)`, `Intersect(other: IEnumerable<T>)` and
// `Except(other: IEnumerable<T>)`. A user type that implements
// `IEnumerable<int>` is therefore a SEQUENCE OF `int` — as the §5 `other`
// argument and as the §5 receiver alike — and the compiler's own `for`-in
// machinery already treats it as iterable (codegen's `lowerIEnumerableFor`).
//
// WHY THIS PREDICATE IS SHARED. Two layers ask the SAME question — "is this
// user type an `IEnumerable<T>`, and what is T?" — and must answer it
// identically:
//
//   * sema — `ExprTypecheck_Calls.cpp`'s `linqSourceElementType`, the ONE
//     element-type answer the §5 argument-admission predicate
//     (`checkLinqEnumerableOtherArg`) and the LINQ lambda-parameter seeding
//     (`linqLambdaElementType`) both read;
//   * codegen — `LlvmBackend_Calls3.cpp`'s §5 source materialiser, which
//     sizes the materialized element array by T.
//
// Spelling the recognizer twice is how those two drift, and #9491 is that
// drift MEASURED: sema answered "not a sequence" for a user `IEnumerable<int>`
// class, so §5's `Concat` / `Union` / `Zip` refused the very class the
// compiler's `for`-in path already enumerated.
//
// THE WALK. A user type's conformance to a builtin interface is recorded
// NOMINALLY (spec §14.2 *Interface conformance*): the class lists the
// interface among its declared bases. A builtin base carries NO user
// `TypeSymbol`, so it is not in `baseTypes`/`baseTypeRefs` — it is in the
// side list `nonSymbolBaseRefsOf` (Symbol.hpp's own note names `IEnumerable<T>`
// as one of its members), and a USER base (a class or an interface extending
// `IEnumerable<T>`) is in `baseTypeRefs`. The walk therefore reads BOTH
// lists, at every level, until it reaches the builtin `IEnumerable<T>`.
//
// The element type T is read at the level where the `IEnumerable<T>` base
// sits, and that level's OWN instantiation arguments are applied to it
// (spec §14.1): a generic base `Base<T>: IEnumerable<T>` reached as
// `Base<int>` yields the element `int`, not the parameter `T`.

#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "sema/BuiltinInterfaceAncestors.hpp"  // namedTypeSimpleName
#include "sema/SemaContext.hpp"
#include "sema/SubstArgs.hpp"                  // substituteGenericArgs
#include "sema/Symbol.hpp"                    // TypeSymbol, nonSymbolBaseRefsOf
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// The ELEMENT type T of `rt` when `rt` is a USER class or interface that
// implements the builtin `IEnumerable<T>`; nullptr for every other type —
// including a builtin collection (whose element is at `genericArgs[0]`, read
// by its own path) and a USER's own type named `IEnumerable` (a real user
// type carries a `declaration`, and the builtin interface carries none).
//
// `rt` must be a Named TypeRef WITH a declaration: the caller has already
// decided the type is a user type. The answer is the element type as
// declared, or nullptr when the conformance is absent, when the element is a
// type parameter this walk cannot resolve to a concrete type, or when the
// base closure cannot be walked to an answer.
//
// `rt` is taken by CONST pointer: the walk only READS the type (a user
// type's base closure), and the callers hold the receiver's type in a
// `const TypeRef*` half the time.
//
// fix #9899 (spec §14.1, §29.2; v0.360): `ctx`, when given, lets the walk
// substitute DEEPLY (`IEnumerable<Array<T>>` reached as `GSrc<string>` is
// `Array<string>`, not `Array<T>`) and compose the instantiation THROUGH a
// generic base chain (`Mid<U>: Base<U>`, `Base<T>: IEnumerable<T>`, read at
// `Mid<int>`, is `int`). Without `ctx` the walk substitutes a BARE type
// parameter only (still through the chain) and answers nullptr for a bare
// parameter it cannot resolve.
inline TypeRef* userEnumerableElemType(const TypeRef* rt,
                                       SemaContext* ctx = nullptr) {
    if (!rt || rt->kind != TypeRef::Kind::Named || !rt->declaration)
        return nullptr;

    // One walk LEVEL: a type in the base closure, plus the instantiation
    // arguments of the type that NAMED it (keyed by the named type's own
    // parameter names — spec §14.1), which substitute a bare type parameter
    // in the level's own bases.
    struct Level {
        const TypeRef* ref = nullptr;
        std::unordered_map<std::string_view, TypeRef*> subst;
    };

    std::vector<Level> frontier;
    frontier.push_back({rt, {}});
    std::unordered_set<const TypeSymbol*> seen;
    const std::size_t kMaxLevels = 512;  // defensive bound; base sets are shallow

    while (!frontier.empty() && seen.size() < kMaxLevels) {
        Level lvl = frontier.back();
        frontier.pop_back();
        const TypeRef* cur = lvl.ref;
        if (!cur || cur->kind != TypeRef::Kind::Named) continue;

        // A BUILTIN node (no user TypeSymbol): the builtin `IEnumerable<T>`
        // is the one that answers the question. Every other builtin base is
        // a collection head, which is not a user type's `IEnumerable`
        // conformance.
        if (!cur->declaration) {
            if (namedTypeSimpleName(cur) != "IEnumerable") continue;
            if (cur->genericArgs.size() != 1 || !cur->genericArgs[0])
                return nullptr;
            // The element may be a bare type parameter of the level that
            // named this base, or CONTAIN one (`IEnumerable<Array<T>>`):
            // resolve it through that level's instantiation arguments
            // (spec §14.1).
            TypeRef* elem = cur->genericArgs[0];
            if (ctx) return substituteGenericArgs(elem, {*ctx, lvl.subst});
            if (elem->kind == TypeRef::Kind::Named && !elem->declaration &&
                elem->genericArgs.empty() && !elem->isResolvedNonTypeParam()) {
                auto it = lvl.subst.find(namedTypeSimpleName(elem));
                if (it == lvl.subst.end()) return nullptr;  // unresolvable
                elem = it->second;
            }
            return elem;
        }

        const TypeSymbol* ts = cur->declaration;
        if (!seen.insert(ts).second) continue;

        // The instantiation arguments of THIS level, keyed by its own
        // parameter names (spec §14.1). An argument is written in the scope
        // of the level that NAMED this one (`Mid<U>: Base<U>` names `Base`
        // with `U`), so it is resolved through that level's arguments first:
        // the instantiation composes down the chain (fix #9899).
        std::unordered_map<std::string_view, TypeRef*> subst;
        for (std::size_t i = 0;
             i < ts->genericParams.size() && i < cur->genericArgs.size(); ++i) {
            Symbol* gp = ts->genericParams[i];
            TypeRef* ga = cur->genericArgs[i];
            if (!gp || !ga) continue;
            if (!lvl.subst.empty()) {
                if (ctx) {
                    ga = substituteGenericArgs(ga, {*ctx, lvl.subst});
                } else if (ga->kind == TypeRef::Kind::Named &&
                           !ga->declaration && ga->genericArgs.empty() &&
                           !ga->isResolvedNonTypeParam()) {
                    auto it = lvl.subst.find(namedTypeSimpleName(ga));
                    if (it != lvl.subst.end()) ga = it->second;
                }
            }
            subst[gp->name] = ga;
        }

        auto push = [&](TypeRef* base) {
            if (!base || base->kind != TypeRef::Kind::Named) return;
            // A base that is a bare type parameter cannot be walked.
            if (!base->declaration && base->genericArgs.empty() &&
                namedTypeSimpleName(base) == "IEnumerable")
                return;  // `IEnumerable` with no argument: not a sequence
            frontier.push_back({base, subst});
        };
        // The USER bases (a class, or an interface extending `IEnumerable<T>`)
        // — `baseTypeRefs` (Symbol.hpp: parallel to `baseTypes`, carrying the
        // generic args).
        for (TypeRef* b : ts->baseTypeRefs) push(b);
        // The BUILTIN bases — `nonSymbolBaseRefsOf` (Symbol.hpp's own note:
        // "the compiler-provided interfaces (ISerializable, IDeserializable,
        // IFormattable, `IEnumerable<T>` and the rest of the §4 collection
        // family)").
        for (TypeRef* b : nonSymbolBaseRefsOf(ts)) push(b);
    }
    return nullptr;
}

// fix-forward #9491 (stdlib §5 / §4.12 / §29.11, v0.360): the ELEMENT type
// of a USER **CLASS OR INTERFACE** that implements / extends the builtin
// `IEnumerable<T>` — the §5 sources CODEGEN can materialize.
//
// fix #9565 (spec §26.5 step 2, §14.2; stdlib §5, v0.360): a user INTERFACE
// that extends `IEnumerable<T>` (`interface IMine: IEnumerable<int>`, also
// transitively through another user interface, and a generic
// `IMine<T>: IEnumerable<T>`) IS a §5 receiver — §26.5 step 2 searches the
// extension blocks of the receiver's type, its base types AND the interfaces
// it implements or extends. The builtin `IEnumerable<T>` carries no
// itable/vtable dispatch slot, so codegen reaches `GetEnumerator` the way the
// `for`-in path does for the same interface (`lowerIEnumerableFor`, #1776):
// by devirtualizing to the one `GetEnumerator` every implementing class
// shares (`Emitter::uniqueEnumerableImplementer`), and refusing LOUDLY when
// the implementers' `GetEnumerator` methods are distinct. (A user interface in
// the §5 `other` ARGUMENT position is still refused by sema's
// `reportUserEnumerableInterfaceRefusal`.)
inline TypeRef* userEnumerableClassElemType(const TypeRef* rt,
                                            SemaContext* ctx = nullptr) {
    if (!rt || rt->kind != TypeRef::Kind::Named || !rt->declaration)
        return nullptr;
    if (rt->declaration->kind != ast::TypeDeclKind::Class &&
        rt->declaration->kind != ast::TypeDeclKind::Interface)
        return nullptr;
    return userEnumerableElemType(rt, ctx);
}

// fix-forward #9491 (spec §26.5 rule 1, §27.7; stdlib §5, v0.360): does the
// type `ts` — or any of its bases — DECLARE an INSTANCE member named `name`,
// of ANY kind? §26.5 rule 1: "If `x`'s declared type (or any base type)
// *declares* any instance member named `Foo` — of any arity, applicability,
// or accessibility — instance resolution is committed and extension blocks
// are **never consulted** for that name on that receiver." stdlib §5's
// operators are an `extension IEnumerable<T>` block, so such a name on a
// user `IEnumerable<T>` class is NEVER a §5 operator — whether the member is
// a method, a field or a property (§27.7: a function-typed field or property
// is callable, `m.Count()` with `readonly Count: () -> int`).
//
// The walk is sema's own member lookup (`ExprTC::lookupMember`'s BFS over
// `TypeSymbol::members` and `baseTypes`), restricted to INSTANCE members: a
// constructor, destructor, nested type, constant, enum constant or choice case
// is no instance member, and neither is a `static` member or an operator
// (§25: always static). It reads the symbol table, never the AST, so a local
// and an imported class answer alike.
inline bool typeDeclaresInstanceMemberNamed(const TypeSymbol* ts,
                                            std::string_view name) {
    if (!ts) return false;
    auto isStaticByModifier = [](const MemberSymbol* ms) {
        for (auto mod : ms->modifiers)
            if (mod == "static") return true;
        return false;
    };
    std::vector<const TypeSymbol*> frontier{ts};
    std::unordered_set<const TypeSymbol*> seen;
    for (std::size_t i = 0; i < frontier.size(); ++i) {
        const TypeSymbol* t = frontier[i];
        if (!t || !seen.insert(t).second) continue;
        for (const Symbol* m : t->members) {
            if (!m || m->name != name) continue;
            const auto* ms = dynamic_cast<const MemberSymbol*>(m);
            if (!ms || isStaticByModifier(ms)) continue;
            if (const auto* meth = dynamic_cast<const MethodSymbol*>(m)) {
                if (meth->isOperator || meth->extensionDecl) continue;
                return true;
            }
            if (dynamic_cast<const FieldSymbol*>(m) ||
                dynamic_cast<const PropertySymbol*>(m) ||
                dynamic_cast<const EventSymbol*>(m))
                return true;
        }
        for (const TypeSymbol* b : t->baseTypes) frontier.push_back(b);
    }
    return false;
}

}  // namespace bezel::sema
