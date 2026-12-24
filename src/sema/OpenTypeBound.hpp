// fix-forward #10112 (§14.2 *Type-parameter bounds* / §11.1 / §11.2, v0.361)
// — the §14.2 conformance walk, told whether the bound it checks a type
// argument against is OPEN.
//
// WHAT "OPEN" MEANS. A §14.2 bound is written with the type arguments of the
// declaration it constrains: `where E: IA<T>` names the ENCLOSING
// declaration's type parameter `T`. Such a bound is OPEN — its arguments do
// not name concrete types until the instantiation site supplies them.
//
// WHY THE WALK MUST KNOW. The codegen dispatches an interface call through
// the class's interface descriptor (§11.1 / §11.2), and a class may
// implement ONE generic interface at SEVERAL arguments — `class Impl:
// IA<int>, IA<string>` — each with its own witness overload. The SHARED
// descriptor selects only the FIRST of them, and the itable hand-off can
// only hand over a CONCRETE bound (`descArgsConcrete`): an OPEN bound names
// no instantiation the dispatch could select. So a call that means the
// SECOND instantiation of an interface cannot be dispatched, and admitting the
// type argument would silently run the FIRST instantiation's witness — a
// wrong VALUE where the program was previously REFUSED.
//
// THE RULE. An OPEN bound may only be satisfied at the FIRST instantiation of
// the bound's declaration in the candidate's conformance chain — which is
// exactly the verdict the pre-#10112 walk gave (its cycle guard was keyed by
// the DECLARATION, so a second instantiation of one interface was dropped as
// if it were a cycle). A CONCRETE bound keeps #10112's fix: it may be
// satisfied at any instantiation, because the hand-off can name it.
//
// WHY A HEADER OF ITS OWN. `TypeResolution.hpp` is included by EVERY test
// translation unit, so a declaration added there invalidates the whole test
// tree's build. This header is included by the sema's two conformance sites
// only.

#ifndef BEZEL_SEMA_OPEN_TYPE_BOUND_HPP
#define BEZEL_SEMA_OPEN_TYPE_BOUND_HPP

#include <string_view>

namespace bezel {
namespace sema {

class SemaContext;
struct TypeRef;

// Is the DECLARED §14.2 bound OPEN — do its type arguments still name an
// enclosing type parameter? `declaredBound` is the bound AS WRITTEN (before
// the instantiation site's substitution), e.g. `IA<T>` for `where E: IA<T>`.
bool typeBoundIsOpen(const TypeRef* declaredBound);

// The §14.2 *Interface conformance* walk, told whether the DECLARED bound
// (the one `bound` was read from) is OPEN.
//
// `bound` is the bound the comparison is made with — the DECLARED bound
// under the instantiation site's substitution. `boundIsOpen` says whether the
// DECLARED bound still named an enclosing type parameter; when it did, the
// conformance may only be established at the FIRST instantiation of the
// bound's declaration in the candidate's conformance chain (see the header
// comment).
//
// `selfParamName` names the CONSTRAINT'S OWN type parameter (the one the
// `where` clause constrains). The walk substitutes the CANDIDATE for it at
// every depth of the bound — §14.1/§14.2: the bound is read at the
// instantiation site, under the arguments that instantiation supplies. An
// empty name means the caller does not know it, and the walk then reads the
// bound's bare-parameter marker alone (the pre-#10980 behaviour).
bool argSatisfiesTypeBound(const TypeRef* arg, const TypeRef* bound,
                           SemaContext* ctx, bool boundIsOpen,
                           std::string_view selfParamName = {});

// Does every type that satisfies the bound `have` satisfy the bound `want`?
// §14.2 *A type parameter as the type argument*: the constraints in scope
// decide for a type parameter. The same walk, without rule 3: `have` is an
// interface here, but the type argument is not.
bool typeBoundImplies(const TypeRef* have, const TypeRef* want,
                      SemaContext* ctx);

}  // namespace sema
}  // namespace bezel

#endif  // BEZEL_SEMA_OPEN_TYPE_BOUND_HPP
