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
// concern. It borrows the SemaContext and the TypeInstantiator and owns nothing.
class WitnessResolver {
public:
    // Does the method have an LLVM function in this module? Only such a method
    // can be a witness.
    using IsLowered = std::function<bool(sema::MethodSymbol*)>;

    WitnessResolver(const sema::SemaContext& ctx, TypeInstantiator& types,
                    IsLowered isLowered)
        : ctx_(ctx), types_(types), isLowered_(std::move(isLowered)) {}

    // One class of a base chain, with the substitution that reads its members'
    // types in the scope of the class the chain starts at.
    struct SlotChainLevel {
        const sema::TypeSymbol* type;
        SlotSubst subst;
    };

    // `t` and its base classes, most derived first.
    std::vector<SlotChainLevel> slotChainLevels(const sema::TypeSymbol* t) const;

    // CG35: the class's (or its bases') method implementing interface
    // method `name`, by name match (signatures match per §11.2).
    sema::MethodSymbol* findMethodByName(const sema::TypeSymbol* cls,
                                         std::string_view name) const;

    // fix #5113 (§22.6 / §14.2 / §12, v0.307): the most-derived OVERLOAD of
    // `ms` reachable from class `c`. Match by signature (same name + same
    // generic-param count + same param arity + same param types), not by
    // name alone.
    // `viaWidening` (fix #10784): set when the result was matched only
    // through §12.1's `T`-to-`T?` widening.
    sema::MethodSymbol* findMethodBySignature(const sema::TypeSymbol* cls,
                                              const sema::MethodSymbol* ms,
                                              bool* viaWidening = nullptr) const;

    // #742 / §11.2 / §13: the class method that implements a specific interface
    // method `iface` for v/itable binding. findMethodByName matches by name
    // ONLY, so when the class has multiple overloads of the interface method
    // name it binds the WRONG overload into the itable slot (e.g. `Run()` for
    // an interface `Run(x: int)` → dispatch ignores the argument). Prefer the
    // overload whose parameter COUNT matches `iface` (sema already guarantees
    // one exists — see the arity-conformance check in TypeResolution_Checks).
    // Scans most-derived class first so an override wins. Falls back to a
    // name-only match (single-overload cases are unchanged). NOTE: among
    // same-arity overloads it still takes the first in declaration order;
    // full parameter-TYPE disambiguation is a follow-up.
    sema::MethodSymbol* findInterfaceImpl(const sema::TypeSymbol* cls,
                                          const sema::MethodSymbol* iface);

    // fix #5115 (§11.1 / §11.2, v0.313): the class method witnessing interface
    // method `iface` at ONE instantiation of its generic interface — `args`
    // are that instantiation's concrete type arguments. §11.1 lets a class
    // list a generic interface at two or more instantiations
    // (`Point: IEquatable<Point>, IEquatable<int>`) with one member set, and
    // §11.2's matching rule applies once per obligation under its own
    // substitution — so the witness of `IEquatable<int>.Equals` is the
    // overload whose parameter types equal `iface`'s under `T := int`.
    // Returns nullptr when no same-arity candidate matches exactly; the
    // caller then keeps findInterfaceImpl's arity-based pick.
    //
    // fix #10501 (§14.2 / §11.2, v0.361): `classSubst`, when given, is the
    // active monomorphization of `cls` itself (its own type parameters ->
    // concrete types); each candidate's parameter types are read through it,
    // so `Get(x: X)` of `G2<X>: IGet<X>, IGet<int>` is the witness of
    // `IGet<string>.Get` at `X = string`. Null (Pass D, the erased template)
    // compares the declared types, as before.
    sema::MethodSymbol* findInterfaceImplAt(
        const sema::TypeSymbol* cls, const sema::MethodSymbol* iface,
        const std::vector<const sema::TypeRef*>& args,
        const std::unordered_map<std::string_view, const sema::TypeRef*>*
            classSubst = nullptr);

    // fix #10705 (§12.1 / §11.2, v0.361): is the member `b` SUPERSEDED by a
    // more-derived member of the chain — i.e. is `b` the base declaration an
    // `override` in the chain targets?
    //
    // §12.1 makes an override and the member it overrides ONE member, so `b`
    // is not a separate member of the derived class; and §11.2 judges the
    // interface witness "at the implementing type's declaration", where the
    // member is the OVERRIDE. So a base declaration that a more-derived
    // `override` supersedes is not the witness — the override is, even when
    // the base declaration is the EXACT match for the interface member and
    // the override matches it only through §11.2 rule 1's nullability
    // widening (`override WriteInt(value: long?)` over `virtual WriteInt(value:
    // long)`).
    bool supersededByOverride(const std::vector<SlotChainLevel>& levels,
                              const sema::MethodSymbol* b) const;

    // fix #6298 (§12.1, v0.338): `signatureParamsMatch` read through the
    // chain substitutions (see findMethodBySignature). A bare reference to the
    // method's OWN type parameter (checked before any substitution, so a
    // class parameter of the same name does not shadow it) matches the other
    // side's own parameter at the same position; everything else is followed
    // through its frames and compared structurally.
    bool signatureParamsMatchUnder(const sema::MethodSymbol* a,
                                   const SlotSubst* as,
                                   const sema::MethodSymbol* b,
                                   const SlotSubst* bs) const;

private:
    // fix #10705 (§12.1 / §11.2, v0.361): does the member `d` — declared
    // `override` — TARGET the member that `b` is a declaration of, so that
    // `b` is not a separate member of the derived class?
    //
    // §12.1 (v0.361) says three things this helper applies, in this order:
    //
    // 1. "An `override` matches exactly one virtual member (an inherited
    //    override and the member it overrides being one)" — so the chain's
    //    declarations are FIRST collapsed into MEMBERS: a declaration and the
    //    more-derived declaration that overrides it are ONE member.  In the
    //    chain `VBase.M(x: long)` -> `Mid.M(x: long)` -> `Leaf.M(x: long?)`
    //    the two base declarations are ONE member, not two.
    // 2. "Where the override's signature matches one such member exactly and
    //    others only through the `T`-to-`T?` widening above, it overrides the
    //    exact one alone — `override Q(x: Animal?)` over `virtual Q(x: Animal)`
    //    beside `virtual Q(x: Animal?)` fills the `Animal?` slot and the
    //    `Animal` slot keeps the base's body" — so the tie-break is applied
    //    to the MEMBERS, not to the chain's raw declarations.
    // 3. "Widening is **monotone down the chain**: an override matches
    //    against the *nearest* overridden declaration" — so among the members
    //    the override matches, the NEAREST one is its target (this is also
    //    the rule sema applies, `TypeResolution_Checks.cpp`'s nearest
    //    overridden-declaration rule).
    //
    // So the base member an override targets is the EXACT member it matches,
    // and — only when no member matches it exactly — the NEAREST member it
    // matches through §11.2 rule 1's admitted nullability widening (the
    // relation `sema::overrideParamTypeMatches` is the §12.1 authority for,
    // read here on SOURCE types under the chain's substitutions).
    //
    // The scan is over the override's OWN base chain, read through the chain
    // substitutions `slotChainLevels` gives (the same construction
    // `findInterfaceImpl` reads), so a generic base's member is compared at
    // the derived class's instantiation of it (§14.1).
    bool overrideTargetsMember(const std::vector<SlotChainLevel>& levels,
                               const sema::MethodSymbol* d,
                               const sema::MethodSymbol* b) const;

    // fix #5113 (§22.6 / §14.2 / §12, v0.307): compare two methods' parameter
    // lists. When the param type is a method-level generic parameter (a
    // Named AST whose single-part name matches one of the OWNING METHOD's
    // genericParams), the override redeclares `<T>` under its own scope, so
    // the AST pointers differ but the references are equivalent.
    bool signatureParamsMatch(const sema::MethodSymbol* a,
                              const sema::MethodSymbol* b) const;

    // fix #6075 (§12.1 / §14.1 / §22.6, v0.338): the witness predicate of
    // findInterfaceImpl read through substitution. A bare type parameter on
    // either side is followed through its frames first (the interface's `T`
    // through the arguments the implementing chain gives it, a candidate's own
    // `T` through its ancestor chain), and generic arguments are compared
    // recursively, so `IG<T>.Foo(x: T)` meets `D.Foo(x: int)` for `D: G<int>`
    // and does NOT meet an unrelated `Foo(x: int)` overload of `C<T>: IG<T>`.
    // `widen` admits a nullable candidate parameter against a non-null one
    // (§11.2, top level only). A leaf compares under the #6171 exact mode.
    static bool witnessParamEqualUnder(const sema::TypeRef* c,
                                       const SlotSubst* cs, std::size_t cf,
                                       const sema::TypeRef* i,
                                       const SlotSubst* is, std::size_t ifr,
                                       bool widen);

    // fix #5113 (§22.6 / §14.2 / §12, v0.307): structural TypeRef equality for
    // method-signature matching in `findMethodBySignature`. Same KIND + same
    // nullability; for Named types, same declaration pointer OR (for type
    // parameters, where declaration is null) consider them equivalent at the
    // SAME method-param position (a method's own `<T>` referenced by position
    // is the same kind of thing on every override). Concrete types still
    // recurse on genericArgs. Unit and Error kinds compare equal.
    // `exact` (fix #6171, §11.2 / §22.6 stage 4): the witness predicate for
    // findInterfaceImpl. Two declaration-less Named refs (a built-in or a type
    // parameter) are equal only when their head names match, and Function /
    // InlineArray types are compared structurally instead of never matching.
    static bool signatureTypesEqual(const sema::TypeRef* a,
                                    const sema::TypeRef* b,
                                    bool exact = false);

    // fix #5113 T40 (spec §22.6 / §14.2, v0.307): structural equality on the
    // raw `ast::Type*` for the no-resolvedDeclType fallback. Two declarations
    // of the same-named type (a base and its override, a class in two modules)
    // produce DIFFERENT AST nodes but represent the same shape — comparing
    // pointers rejects identical signatures and breaks the dispatch.
    static bool astTypesEqual(const ast::Type* a, const ast::Type* b);

    const sema::SemaContext& ctx_;
    TypeInstantiator& types_;
    IsLowered isLowered_;
};

}  // namespace bezel::codegen
