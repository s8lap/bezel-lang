#pragma once

// Names and keys that identify a type. The mangled spellings go into symbol
// names and are the same in every run. The identity keys and the token are
// built from declaration addresses, so they may only key tables inside one
// compilation. Two related spellings live elsewhere:
// `Emitter::mangleTypeArgName` and the member signature key in
// sema/MemberSignatureKey.hpp.

#include <string>
#include <vector>

#include "sema/Symbol.hpp"

namespace bezel::codegen::type_identity {

// ---- Symbol-name spellings ----

// The module-qualified name of a declared type, as every "bz$", "vt$" and
// "td$" symbol spells it: `<module>.<enclosing path><name>.<arity>`. It carries
// the whole §2.8.3 rule 3 identity of a declaration, and an exporter and every
// importer compute the same string from their own TypeSymbol.
//
// A type declared in a body (§21.10) has the identity of its declaration, not
// of its name, so it is spelled after the place of that declaration:
// `<declaring type>#<TypeSymbol::localPlace>+<name>`. The place is made from
// the member's name and signature and a count, so it too is the same in every
// run and in an importer that compiles the body again.
//
// The separators are chosen so that the parts can be told apart:
//  * '+' joins an enclosing type to a nested one. A '.' there would let class
//    `Ord` of module `M.Outer1` collide with `Outer1.Ord` of module `M`.
//  * ".<digits>" at the end is the type's own generic arity, present only when
//    it is generic, so `Box` and `Box<T>` in one module differ.
//  * '#' occurs only in the place of a local type.
//  * '$' never occurs: the symbol names use it to separate their fields.
//
// This is a linker spelling. For the source spelling of a nested type see
// `TypeSymbol::qualifiedTypeName()`. Null gives the empty string.
std::string mangledTypeName(const sema::TypeSymbol* ts);

// The name of a declared type as part of a runtime type identity (§2.8.3 rules
// 3 and 4), which every module of a program must spell alike. It is
// `mangledTypeName`, except that a synthesized prelude type, which each module
// carries under its own name, is "%p.<name>[.<arity>]".
std::string identityTypeName(const sema::TypeSymbol* ts);

// A readable symbol-name fragment for a resolved type, arguments included
// (§2.8.3 rule 3). It is the same in every run. It is NOT injective: `Q?` and a
// record named `Qn` both give "Qn". Where two types must never share a name,
// use `typeIdentitySpelling`.
std::string mangleTypeRefForSymbol(const sema::TypeRef* t);

// The injective spelling of a type inside a linkonce_odr symbol name (§2.8.3
// rules 3 and 4): two different types never give the same string, so the linker
// cannot merge the box vtables or itab keys of two instantiations. The grammar
// is at the definition.
std::string typeIdentitySpelling(const sema::TypeRef* t);

// The symbol name of the itab key of `iface` at `args` (§11.1, §11.2). The key
// is a global whose address identifies the instantiation to
// `bz_itable_lookup_inst`; its contents are never read. It is linkonce_odr, so
// exporter and importer agree on one address.
std::string ifaceInstItabKeyName(
    const sema::TypeSymbol* iface,
    const std::vector<const sema::TypeRef*>& args);

// ---- Keys for tables inside one compilation ----

// The key of the instantiation of `ts` at `args` in the descriptor tables.
// Equal keys mean the same type as `is` and `as` see it (§12.7). A function
// type is erased there, so all function-typed arguments give one key.
std::string descIdentityKey(const sema::TypeSymbol* ts,
                            const std::vector<const sema::TypeRef*>& args);

// The same key for one constructed type, nested arguments included, so
// `Wrap<int>` and `Wrap<Wrap<int>>` differ.
std::string typeRefIdentityKey(const sema::TypeRef* t);

// A token for the head of a type, for specialization keys that already carry
// the lowered LLVM types (§14.2). It separates two classes that both lower to
// `ptr`:
//  * a declared type gives its TypeSymbol's address;
//  * a primitive gives a small tag, which no TypeSymbol address can equal;
//  * anything else gives null, because its LLVM type already tells it apart.
// Arguments and nullability are not part of the token.
const void* typeRefIdentityToken(const sema::TypeRef* rt);

// ---- Is a type argument concrete enough to be keyed? ----

// Can `a` be told apart from every other type by `descIdentityKey`? False for a
// name with neither declaration nor arguments (a type parameter), a function
// type, an inline array of unknown size, and any type that contains one; the
// caller then uses the shared descriptor.
bool descTypeArgConcrete(const sema::TypeRef* a);

// `descTypeArgConcrete` for every argument.
bool descArgsConcrete(const std::vector<const sema::TypeRef*>& args);

// Can the instantiation at `args` have an itab key of its own? This is weaker
// than `descArgsConcrete`: a function type counts, because it names one static
// type even though the runtime erases it (§12.7). Only a type parameter or an
// inline array of unknown size, anywhere in an argument, makes this false.
bool ifaceInstArgsConcrete(const std::vector<const sema::TypeRef*>& args);

}  // namespace bezel::codegen::type_identity
