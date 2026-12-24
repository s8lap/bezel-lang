#pragma once

// fix #7146 / #10901 (§28.3 *Producers*, §23.5, axiom A4, §31.4, v0.366): which
// member reads are reads of a BUILT-IN property.
//
// §28.3's producers table classifies every property read as a borrow, and
// §23.5 states the principle: "accessor read faces are lend-only; transfer-out
// is a method". A property the program declares resolves to a
// `PropertySymbol`, so a rule about property reads finds it there. A property
// the standard library declares has no symbol: sema types the read by name
// (the registry table, the §31.4 exception surface) and stops. Codegen lowers
// those reads by name too, and takes a `PropertySymbol` to mean "call this
// getter", so the read cannot be given one. This header answers the question
// instead, from the two declaration tables sema already types the reads with,
// so a rule about property reads needs no member name of its own.

#include <string_view>

namespace bezel::ast {
struct Expr;
}
namespace bezel::common {
struct BuiltinPropertyDecl;
}

namespace bezel::sema {

class SemaContext;
struct TypeRef;

// fix #7543 / #7984 (spec §26.5 rule 1, §27.1, §27.7, v0.355): the BUILT-IN
// head a receiver's DECLARED type names — empty when the receiver is a
// USER-declared type (whose own declared surface answers) or a non-builtin.
//
// Two shapes name a built-in head:
//
//   * the DECLARATION-LESS shape (`Array<int>`, `IList<int>`, `StringBuilder`,
//     `OwningBuffer<int>`, ... — a Named TypeRef with no `declaration`, whose
//     head rides the annotation's `astNode` or the `importedName`); and
//   * the built-in CLASS STUB (`Stack`, `Queue`, `FrozenArray` — a Named
//     TypeRef whose `declaration` is the synthetic `builtinClassSym` stub,
//     whose `decl` is null and whose `moduleName` is empty).
//
// #7970's `isUserDeclaredTypeSym` tells the two apart: a USER type that
// reuses a built-in's name carries a non-null `decl` (or a module name) and is
// NOT matched — its own declared surface answers there.
std::string_view builtinPropertyReceiverHead(const TypeRef* t);

// True when `read` is a read of a property the standard library declares:
// `obj.P` / `obj?.P` on a built-in receiver, `T.P` for a static one, and the
// §31.4 members a class or a type parameter inherits from a built-in
// exception (the bare spelling included). A `!` is not looked through. A
// built-in FIELD is not a property (stdlib §4.9's `DrainedEntry.Value` is an
// `owned` field, and `move entry.Value` is legal), nor is a user member.
bool readsBuiltinProperty(const SemaContext& ctx, const ast::Expr& read);

// The registry row of the built-in property `read` names, instance
// (`d.Keys`) or static (`Console.In`), or null: also null for a §31.4
// exception member that has no row. Sema leaves some static reads untyped
// (#7924), and the row is then the only record of their type.
const common::BuiltinPropertyDecl* builtinPropertyRow(
    const SemaContext& ctx, const ast::Expr& read);

// fix #11058 (stdlib §4.8, §9.7, §36.4 *Producers*, v0.376): true when
// `read` reads a component of a record the standard library declares
// (`entry.Value` on a `DictionaryEntry<K, V>`). The component is a field that
// is not `owned`, which a record cannot have, so a class-typed one lends its
// value. Like a built-in property, it carries no symbol. A `!` is not looked
// through.
bool readsBuiltinRecordComponent(const SemaContext& ctx, const ast::Expr& read);

}  // namespace bezel::sema
