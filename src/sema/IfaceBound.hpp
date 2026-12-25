// fix #10112 (§14.2 *Type-parameter bounds* / §11.1 / §11.2, v0.361) — the
// §14.2 BOUND a call's member was read at.
//
// WHY A TABLE OF ITS OWN (and not a `SemaContext` member).
//
// THE DATA. A call whose receiver is a BARE TYPE PARAMETER
// (`e.Get(x)` under `where E: IA<int>, IA<string>`) reaches its member through
// the receiver's surface (§14.2: "Inside the generic body, T's surface
// includes IFoo's members"), and the surface member is read at the BOUND's
// INSTANTIATION — `IA<string>.Get` is `Get(v: string)`. The DECLARATION alone
// cannot say which instantiation: two bounds may name the SAME generic
// interface at two arguments, and then both bounds contribute the SAME
// `MethodSymbol`.
//
// WHO NEEDS IT. The itable dispatch (§11.1 / §11.2) needs that instantiation
// to select the right itab: a class may implement ONE generic interface at
// SEVERAL arguments, each with its own witness overload, and the SHARED
// interface descriptor selects only the FIRST of them.
//
// WHY IT IS NOT A `SemaContext` MEMBER. The receiver's own type cannot carry
// it — the receiver EXPRESSION is shared by every call on it (two calls on one
// `e` reach two different instantiations) — so the instantiation is per CALL,
// and the call site is the only node that identifies it. The table is keyed by
// the `ast::CallExpr` node.
//
// A `SemaContext` member would be the natural home, but `SemaContext.hpp` is
// included by EVERY test translation unit (through `sema/ExprTypecheck.hpp`),
// so a member added there invalidates the whole test tree's build. This
// header is included by the sema and the codegen only.
//
// THREADING. The table is `thread_local`: the AOT harness compiles programs
// concurrently inside one process, and each compilation's sema and codegen run
// on one thread, so a per-thread table keeps one compilation's bindings out of
// another's.

#ifndef BEZEL_SEMA_IFACE_BOUND_HPP
#define BEZEL_SEMA_IFACE_BOUND_HPP

#include <unordered_map>
#include <vector>

namespace bezel {

namespace ast {
class Expr;
}  // namespace ast

namespace sema {

class TypeRef;

// Record the §14.2 bound the call at `callSite` had its member read at — the
// instantiation of the interface that member belongs to. `bound` is the
// bound's `TypeRef` (e.g. `IA<string>`); null clears the entry.
void setIfaceBound(const ast::Expr* callSite, const TypeRef* bound);

// The §14.2 bound the call at `callSite` had its member read at, or null.
const TypeRef* ifaceBound(const ast::Expr* callSite);

// The built-in interface whose member the callee `x.M` names, when the type of
// `x` does not say so: the bound of a type parameter (§14.2), or the interface
// that the interface of `x` extends (§11.2, v0.376). Null for every other
// callee. `setIfaceBound` records it at the callee, because the rules about a
// built-in member read the callee.
const TypeRef* builtinFace(const ast::Expr& callee);

// The type that declares the built-in member the callee `x.M` names:
// `builtinFace`, or else `receiver`, the type of `x`. A rule about a built-in
// member asks this type, so that it holds for both kinds of receiver.
const TypeRef* builtinMemberOwner(const ast::Expr& callee,
                                  const TypeRef* receiver);

// Drop every recorded binding.
//
// fix #10112 (§14.2 *Type-parameter bounds* / §11.1 / §11.2, v0.361): the
// table is keyed by the ADDRESS of an `ast::CallExpr`, and that address
// belongs to ONE compilation's AST. A process that compiles more than one
// program (the in-process test harness, a future driver loop) frees the
// first AST and may hand the same address to a later node, so a stale entry
// would be read as a live binding — a dangling `TypeRef*`, not merely a stale
// value. The driver's per-compilation reset (`refstore::reset()`,
// `scopedreq::reset()`) is where this belongs, and the shipping compiler and
// the AOT oracle each compile one program per process. Within one compilation
// the copies of an imported body that are not taken are freed too, so the visit
// of a call clears the entries of the call and of its callee before it types
// them.
void clearIfaceBounds();

// The entries that the importer makes while it types one re-parsed body. A copy
// that is not taken is freed, and a later node, also one that no visit reaches
// (the `.` twin of a `?.` call), can get its address: the destructor drops
// the entries unless `keep` was called.
class ReparsedBounds {
public:
    ReparsedBounds();
    ~ReparsedBounds();
    ReparsedBounds(const ReparsedBounds&) = delete;
    ReparsedBounds& operator=(const ReparsedBounds&) = delete;
    void keep() { made_.clear(); }

private:
    friend void setIfaceBound(const ast::Expr* callSite, const TypeRef* bound);
    std::vector<const ast::Expr*> made_;
    ReparsedBounds* outer_;
};

}  // namespace sema
}  // namespace bezel

#endif  // BEZEL_SEMA_IFACE_BOUND_HPP
