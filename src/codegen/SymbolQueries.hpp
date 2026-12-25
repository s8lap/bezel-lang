#pragma once

// Questions about a declaration that its symbol, and what sema resolved for
// the types it writes, answer.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::codegen::symbol_queries {

// The base class of `t`: the first class among its base types, or null.
const sema::TypeSymbol* baseClassOf(const sema::TypeSymbol* t);

// The TypeRef through which `child` names its base `base` (it carries the
// generic arguments); null when none is recorded.
const sema::TypeRef* baseTypeRefOf(const sema::TypeSymbol* child,
                                   const sema::TypeSymbol* base);

// Is `ms` called without a receiver? An operator always is (§25).
bool isStaticMethod(const sema::MethodSymbol* ms);

// The OPERATOR this expression uses (§25), or null, and the METHOD this
// expression calls (a member call, or a use of a user operator), are
// `sema::userOperatorSymbol` / `sema::calleeMethodSymbol` (src/sema/Symbol.hpp)
// — the ONE resolvers for those facts. They live in the SEMA layer because
// `common::isFreshOwnedClassProducer` (the shared ownership-facts core) must
// answer for an operator use too, and `common` sits below `codegen`.

// Is `m` a COMPONENT of its record — a storage member the generated
// `ToString` (§8.5 / §9.2) and the synthesized `Serialize` (§9.8) read?
//
//   an auto-property       → yes
//   a positional field     → yes (§9.1 makes a positional field an
//                            auto-property in §23.1's sense)
//   an EXPLICIT field      → no  (§9.2: the generated `ToString` is "over
//                            its auto-properties (and only its
//                            auto-properties)"; §9.8: "explicit fields were
//                            never serialized components")
//
// The ONE list both packages read, so the two cannot disagree about which
// members a record has.
bool isRecordComponent(const sema::Symbol* m);

// Is the named property `ps` called through a slot when it is read or written
// on an object (§12.1, §12.5)? One declared `virtual`, `override` or
// `abstract` is, and so is every property of an interface (§11.2). Not an
// indexer (`Emitter::isVirtualIndexer`), and not null.
bool isVirtualProperty(const sema::PropertySymbol* ps);
// §9.8 "Constructor selection" (v0.377): the unique constructor of `type`
// whose parameter list binds EXACTLY the components to be bound.
//
// `compNamesLower` holds the lowercased DECLARED identifiers of the
// components to be bound (the match is by name, order-insensitive and
// case-insensitively — §9.8; `serialized "<name>"` renames do not affect it,
// which uses the declared identifiers). The candidates are the type's
// non-static EXPLICIT constructors; the auto-generated primary of a record
// declaring positional fields is not one (it has no declaration) and is
// consulted by the CALLER when no explicit constructor matches (§9.8 step 2).
//
// THE ONE matcher both synthesized-`Deserialize` paths read — the record path
// (emitRecordDeserialize) and the class path (emitClassDeserialize) — so the
// two cannot disagree about which constructor a component set selects. The
// sema check that reports "no constructor has parameter names matching the
// serialized component set" (TypeResolution_Checks.cpp) reads the same rule.
//
// Null when no explicit constructor matches. An AMBIGUOUS match (more than
// one) is a compile error at the conformance declaration (§9.8), reported by
// the sema before codegen runs; the first match is returned here so the
// lowering is never the place that decides an ambiguity.
sema::ConstructorSymbol* selectDeserializeConstructor(
    const sema::TypeSymbol* type,
    const std::vector<std::string>& compNamesLower);

// One constructor: by its declaration, or by its symbol when it is imported
// and has no declaration. Both null: none found.
struct ConstructorChoice {
    const ast::ConstructorDecl* decl = nullptr;
    const sema::ConstructorSymbol* symbol = nullptr;
};

// The only instance constructor of `type`, or its first one that takes
// `argCount` arguments. A declared constructor is preferred to an imported
// one.
ConstructorChoice constructorByArity(const sema::TypeSymbol* type,
                                     std::size_t argCount);

// The class and interface bounds of the type parameter that `name` means in a
// body of `method`, or in an accessor or constructor body of `type`: a
// parameter of the method, or else of the type (§14.2). Either may be null.
// They are in declaration order and as written, so their arguments may name
// other parameters of that scope. A bound that is itself a type parameter
// (`where T: U`) contributes the bounds of `U`. Empty when no such parameter is
// declared.
std::vector<const sema::TypeRef*> typeParameterBounds(
    std::string_view name, const sema::MethodSymbol* method,
    const sema::TypeSymbol* type, const sema::SemaContext& ctx);

// Is `ms` declared `abstract` (§12.2)?
bool isAbstractMethod(const sema::MethodSymbol* ms);

// The first instance method that `t` itself declares as `name` with `arity`
// parameters, or null.
sema::MethodSymbol* declaredInstanceMethod(const sema::TypeSymbol* t,
                                           std::string_view name,
                                           std::size_t arity);

}  // namespace bezel::codegen::symbol_queries
