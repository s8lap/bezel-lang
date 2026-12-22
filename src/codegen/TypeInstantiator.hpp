#pragma once

#include <memory>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::codegen {

// Applies type arguments to types: substitution, and the generic bases and
// interface instantiations a type reaches through its base clauses. It owns
// every TypeRef it builds, so they live as long as the Emitter that holds it.
// It answers in sema types only and knows nothing of LLVM or of descriptors.
class TypeInstantiator {
public:
    // Take ownership of a TypeRef the caller built; returns it.
    const sema::TypeRef* adopt(std::unique_ptr<sema::TypeRef> type);

    // #1843: substitute `map` (param-name → concrete TypeRef) through `t`,
    // allocating in the arena where substitution changes structure.
    const sema::TypeRef* substitute(
        const sema::TypeRef* t,
        const std::unordered_map<std::string_view, const sema::TypeRef*>& map);

    // #1939 leg 3 (§12.7/§31.2.1): every CONCRETE constructed generic ancestor
    // instantiation of `ts` — (base symbol, transitively-substituted concrete
    // args) pairs reached through baseTypeRefs. Used to enrich a SHARED
    // descriptor chain with the per-instantiation base descriptors so a
    // non-generic type deriving/implementing `K<string>` matches the precise
    // `is K<string>` / catch-arm target. Mints nothing (usable for sizing).
    std::vector<std::pair<const sema::TypeSymbol*,
                          std::vector<const sema::TypeRef*>>>
    concreteGenericBases(
        const sema::TypeSymbol* ts,
        const std::unordered_map<std::string_view, const sema::TypeRef*>*
            initialSubst = nullptr,
        // fix #10561 (§11.1 / §11.2, v0.361): the ITAB path reads the
        // instantiations with the ITAB-level predicate (a function-typed
        // argument names an instantiation of its own), and dedups them with
        // the itab key — the strict key collapses every function-typed
        // argument onto one. Every other reader keeps the strict predicate
        // and the strict key.
        bool itabRelaxed = false);

    // fix #6307: the instantiations of interface `iface` that `t` implements
    // through its base clauses (class chain and interface inheritance), each
    // argument read through `m` (`t`'s own parameters -> their arguments).
    // `unknown` is set when a base clause on the way records no arguments.
    void interfaceInstantiations(
        const sema::TypeSymbol* t,
        const std::unordered_map<std::string_view, const sema::TypeRef*>& m,
        const sema::TypeSymbol* iface,
        std::vector<std::vector<const sema::TypeRef*>>& out, bool& unknown,
        int depth = 0);

    // fix-forward #10112 (§14.2 / §11.2, v0.361): the §14.2 BOUND
    // the sema read a call's member at (`sema::ifaceBound`), re-expressed at
    // the member's DECLARING interface `iface`. A bound may name an interface
    // that only INHERITS the member (`where E: IX<int>, IX<string>` with
    // `interface IX<T>: IGet<T>` and `Get` declared in `IGet`), and the
    // dispatch, the slot signature and the result are all read at `iface`'s
    // instantiation — `IGet<string>` for the bound `IX<string>`. The bound's
    // arguments are carried down the base clauses positionally (§11.2), never
    // by name. Returns the bound itself when it already names `iface`, and
    // null when the chain reaches `iface` at no instantiation or at two
    // different ones.
    const sema::TypeRef* boundAtDeclaringInterface(
        const sema::TypeRef* bound, const sema::TypeSymbol* iface);

    // fix-forward #10112 (§14.2 / §7.5 / §11.1 / §11.2, v0.361): the ONE
    // selection both member-call spellings (`.` and `?.`) hand to the itable
    // dispatch — the chosen bound `bound` at the member's declaring interface, when
    // its arguments are concrete; null otherwise.
    const sema::TypeRef* boundForDispatch(const sema::TypeRef* bound,
                                          const sema::MethodSymbol* ms);

private:
    std::vector<std::unique_ptr<sema::TypeRef>> arena_;
};

}  // namespace bezel::codegen
