#pragma once

#include <cstddef>
#include <functional>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ast/Node.hpp"
#include "codegen/SlotSubst.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::codegen {

class TypeInstantiator;

// Decides which declared method of a type answers a base-class or interface
// member: the override of a virtual method, the witness of an interface method
// (§11.2, §12.1). It compares declared signatures under the type arguments each
// base clause gives. Vtable slots, itables and call lowering are its callers'
// concern. It borrows the SemaContext and the TypeInstantiator and owns
// nothing.
class WitnessResolver {
public:
    // Does the method have an LLVM function in this module? Only such a method
    // can be a witness.
    using IsLowered = std::function<bool(sema::MethodSymbol*)>;
    // Does the method have a vtable slot? An abstract method (§12.1) has one
    // and no function.
    using HasVtableSlot = std::function<bool(const sema::MethodSymbol*)>;

    WitnessResolver(const sema::SemaContext& ctx, TypeInstantiator& types,
                    IsLowered isLowered, HasVtableSlot hasVtableSlot)
        : ctx_(ctx), types_(types), isLowered_(std::move(isLowered)),
          hasVtableSlot_(std::move(hasVtableSlot)) {}

    // One class of a base chain, with the substitution that reads its members'
    // types in the scope of the class the chain starts at.
    struct SlotChainLevel {
        const sema::TypeSymbol* type;
        SlotSubst subst;
    };

    // `t` and its base classes, most derived first.
    std::vector<SlotChainLevel> slotChainLevels(const sema::TypeSymbol* t) const;

    // The most derived instance method called `name` in the class chain of
    // `cls`, whatever its signature.
    sema::MethodSymbol* findMethodByName(const sema::TypeSymbol* cls,
                                         std::string_view name) const;

    // The member of `cls` that implements an interface member which takes no
    // parameters: `GetEnumerator`, `MoveNext`, the property `Current`. It is
    // chosen by §11.2, not by its name alone: it is public, not static, has no
    // parameters and no type parameters of its own. An overload with a
    // parameter, and a base class's private member of that name (§12.2), are
    // other members. The most derived class of the chain wins. A method counts
    // when it has a function in this module; with `orAbstract` also when it
    // has only a vtable slot, as an abstract method does (§12.1).
    sema::MemberSymbol* findParameterlessWitness(const sema::TypeSymbol* cls,
                                                 std::string_view name,
                                                 bool orAbstract = false) const;

    // The `GetEnumerator` of `cls` that implements `IEnumerable<T>` (§11.2,
    // §29.2): the one without parameters, whatever is declared before it.
    // `orAbstract` also takes an `abstract` one (fix #9868; §12.1, §29.11): a
    // call through its vtable slot runs the override of the object's class.
    sema::MethodSymbol* getEnumeratorOf(const sema::TypeSymbol* cls,
                                        bool orAbstract) const;

    // The method that a call of `ms` runs on an instance of `cls`: the most
    // derived one with the same name, type-parameter count and parameter types
    // (§12.1, §22.6). `viaWidening` is set when it matches only through §12.1's
    // `T`-to-`T?` widening. Falls back to the first method of that name.
    sema::MethodSymbol* findMethodBySignature(const sema::TypeSymbol* cls,
                                              const sema::MethodSymbol* ms,
                                              bool* viaWidening = nullptr) const;

    // The method of `cls` that implements the interface method `iface` (§11.2).
    // Prefers equal parameter types, then types equal up to `T`-to-`T?`
    // widening, then an equal parameter count, then the name alone. A more
    // derived class wins within each step.
    sema::MethodSymbol* findInterfaceImpl(const sema::TypeSymbol* cls,
                                          const sema::MethodSymbol* iface);

    // The method of `cls` that implements `iface` for ONE instantiation of its
    // generic interface, whose arguments are `args`. A class may list an
    // interface at several instantiations, and §11.2 then asks for a witness
    // for each. `classSubst` binds the type parameters of `cls` when a
    // specialization of it is being emitted. Null when no parameter list
    // matches; the caller then uses `findInterfaceImpl`.
    sema::MethodSymbol* findInterfaceImplAt(
        const sema::TypeSymbol* cls, const sema::MethodSymbol* iface,
        const std::vector<const sema::TypeRef*>& args,
        const std::unordered_map<std::string_view, const sema::TypeRef*>*
            classSubst = nullptr);

    // The type arguments that a declaration's parameters are bound to.
    using TypeArgs = std::unordered_map<std::string_view, const sema::TypeRef*>;

    // An implementing method, with the type arguments its body runs under: the
    // parameters of its declaring type, bound as the implementing type binds
    // them (§14.1). Empty for a method of a non-generic type.
    struct BoundWitness {
        sema::MethodSymbol* method = nullptr;
        TypeArgs typeArgs;
    };

    // The method through which the type `type` implements `iface` at the
    // interface arguments `args`, declared by the type or inherited from a base
    // class (§14.2 rule 1). Every candidate is read at the instantiation its
    // class has in the chain of `type`, so `class C<U>: B<C<string>>` gives
    // no witness of `IComparable<C<int>>`. The method may be abstract: a call
    // of it dispatches to the override. It is null when there is no witness.
    BoundWitness witnessAt(const sema::TypeRef* type,
                           const sema::MethodSymbol* iface,
                           std::vector<const sema::TypeRef*> args) const;

    // The type arguments that the parameters of `declaring` have in the type
    // `type`, for `type`'s own declaration or a base class of it (§14.1).
    // Empty when `declaring` is not generic or not in the chain.
    TypeArgs typeArgsAt(const sema::TypeRef* type,
                        const sema::TypeSymbol* declaring) const;

    // Does a more derived class of the chain override `b`? §12.1 makes the two
    // one member and §11.2 judges the witness at the implementing type, so
    // `findInterfaceImpl` skips a superseded declaration, even where it matches
    // the interface exactly and the override only through widening.
    bool supersededByOverride(const std::vector<SlotChainLevel>& levels,
                              const sema::MethodSymbol* b) const;

    // Are the parameter types of `a` and `b` equal once each is read through
    // its own chain substitution? A reference to the method's own type
    // parameter matches the other method's parameter at the same position; it
    // is checked first, so a class parameter of the same name does not shadow
    // it.
    bool signatureParamsMatchUnder(const sema::MethodSymbol* a,
                                   const SlotSubst* as,
                                   const sema::MethodSymbol* b,
                                   const SlotSubst* bs) const;

private:
    // A method and the level of a chain that declares it.
    struct ChainMatch {
        sema::MethodSymbol* method = nullptr;
        const SlotChainLevel* level = nullptr;
    };

    // The levels of the chain of `type`, each ending at `type`'s own arguments.
    // Empty when `type` does not give every parameter an argument.
    std::vector<SlotChainLevel> levelsAt(const sema::TypeRef* type) const;

    // What the frames of one level bind its parameters to.
    TypeArgs composedArgs(const SlotSubst& subst) const;

    // The method of `levels` whose parameter types are those of `iface`, each
    // read through its own substitution (§11.2): an equal match first, then one
    // that widens `T` to `T?`. The most derived level wins within each step. A
    // declaration that is not `public`, that `usable` refuses, or that a more
    // derived class overrides, is skipped.
    ChainMatch matchInChain(const std::vector<SlotChainLevel>& levels,
                            const sema::MethodSymbol* iface,
                            const SlotSubst& ifaceSubst,
                            const IsLowered& usable) const;

    // Does the `override` `d` override the member that `b` declares? §12.1 is
    // applied in this order:
    //  1. A declaration and its override are one member, so the chain is first
    //     collapsed into members.
    //  2. `d` overrides the member it matches exactly, and that one alone.
    //  3. Otherwise it overrides the NEAREST member it matches through
    //     `T`-to-`T?` widening.
    // Each declaration is read through its level's substitution, so a generic
    // base is compared at the instantiation the derived class names (§14.1).
    bool overrideTargetsMember(const std::vector<SlotChainLevel>& levels,
                               const sema::MethodSymbol* d,
                               const sema::MethodSymbol* b) const;

    // Are the declared parameter types of `a` and `b` equal, with no
    // substitution? The two methods' own type parameters match each other.
    bool signatureParamsMatch(const sema::MethodSymbol* a,
                              const sema::MethodSymbol* b) const;

    // Is the candidate parameter type `c` equal to the interface's `i`, each
    // read through its own frames (`cs` from frame `cf`, `is` from frame
    // `ifr`)? `widen` also admits a nullable `c` for a non-null `i`, at the top
    // level only (§11.2).
    static bool witnessParamEqualUnder(const sema::TypeRef* c,
                                       const SlotSubst* cs, std::size_t cf,
                                       const sema::TypeRef* i,
                                       const SlotSubst* is, std::size_t ifr,
                                       bool widen);

    // Structural equality of two types in a signature. `exact` compares every
    // kind of type by structure. Without it, two names that have no declaration
    // (type parameters or builtins) are equal whatever they are, and two
    // separate function or inline-array types never are.
    static bool signatureTypesEqual(const sema::TypeRef* a,
                                    const sema::TypeRef* b,
                                    bool exact = false);

    // Structural equality of two written types, for parameters that carry no
    // resolved type. Two separately written function or inline-array types
    // never compare equal.
    static bool astTypesEqual(const ast::Type* a, const ast::Type* b);

    const sema::SemaContext& ctx_;
    TypeInstantiator& types_;
    IsLowered isLowered_;
    HasVtableSlot hasVtableSlot_;
};

}  // namespace bezel::codegen
