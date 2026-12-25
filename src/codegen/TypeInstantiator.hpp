#pragma once

#include <memory>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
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

    // `t` with every type parameter named in `map` replaced by its argument, at
    // any depth. Returns `t` itself when nothing changes, so a changed pointer
    // means that `t` mentioned a mapped parameter. A `T?` occurrence stays
    // nullable.
    const sema::TypeRef* substitute(
        const sema::TypeRef* t,
        const std::unordered_map<std::string_view, const sema::TypeRef*>& map);

    // §14.1: a type parameter is a name of its own declaration. The own
    // substitution of the instantiation `inst` binds the declared parameters
    // of its type to its arguments. It is keyed by name, like `body`, the
    // substitution of the generic body that `inst` is written in. True when
    // the own substitution gives a parameter of that body which `mentioned`
    // names no type, or another type than `body` does: for `choice G<T>`,
    // `G<U>` in a body over `U`. An expression of the body that is typed by
    // such a parameter cannot be lowered under the own substitution.
    // `unbound`: the parameters of a template body, which `body` does not
    // bind; each stands for itself there.
    bool ownSubstitutionMisbinds(
        const sema::TypeRef* mentioned, const sema::TypeRef* inst,
        const std::unordered_map<std::string_view, const sema::TypeRef*>& body,
        const std::unordered_set<std::string_view>* unbound = nullptr);

    // Every generic base class and interface `ts` reaches through its base
    // clauses with concrete arguments, as (declaration, arguments) pairs
    // without duplicates. One interface reached at two instantiations gives two
    // pairs (§12.7). `initialSubst` binds the type parameters of `ts` itself.
    std::vector<std::pair<const sema::TypeSymbol*,
                          std::vector<const sema::TypeRef*>>>
    concreteGenericBases(
        const sema::TypeSymbol* ts,
        const std::unordered_map<std::string_view, const sema::TypeRef*>*
            initialSubst = nullptr,
        // Selects and tells apart the instantiations by the itab rules, under
        // which a function-typed argument counts (`ifaceInstArgsConcrete`),
        // instead of the descriptor rules.
        bool itabRelaxed = false);

    // Appends to `out` the arguments at which `t` implements `iface`, through
    // its class chain and through interface inheritance. `m` binds the type
    // parameters of `t`. Sets `unknown` when a generic base clause on the way
    // records no arguments.
    void interfaceInstantiations(
        const sema::TypeSymbol* t,
        const std::unordered_map<std::string_view, const sema::TypeRef*>& m,
        const sema::TypeSymbol* iface,
        std::vector<std::vector<const sema::TypeRef*>>& out, bool& unknown,
        int depth = 0);

    // The type-parameter bound `bound` re-expressed at `iface`, the interface
    // that declares the member being read (§14.2, §11.2): with `interface
    // IX<T>: IGet<T>`, the bound `IX<string>` is `IGet<string>` at `IGet`. Null
    // when the bound reaches `iface` at no instantiation, or at two different
    // ones.
    const sema::TypeRef* boundAtDeclaringInterface(
        const sema::TypeRef* bound, const sema::TypeSymbol* iface);

    // The interface instantiation whose itab a call of `ms` through `bound`
    // selects: `boundAtDeclaringInterface` at the parent of `ms`. Null when
    // that has no arguments or they are not concrete.
    const sema::TypeRef* boundForDispatch(const sema::TypeRef* bound,
                                          const sema::MethodSymbol* ms);

private:
    std::vector<std::unique_ptr<sema::TypeRef>> arena_;
};

}  // namespace bezel::codegen
