#pragma once

// Names and keys that identify a type. The mangled spellings go into symbol
// names and are the same in every run. The identity keys and the token are
// built from declaration addresses, so they may only key tables inside one
// compilation. Two related spellings live elsewhere: `Emitter::mangleTypeArgName`
// and the member signature key in LlvmBackend_SignatureKey.hpp.

#include <string>
#include <vector>

#include "sema/Symbol.hpp"

namespace bezel::codegen::type_identity {

// ---- Symbol-name spellings ----

// #1488 / §2.8.3 rule 3: the module-qualified mangling name for a type —
// "<declaring-module>.<TypeName>" — used as the `<Class>` component
// everywhere a "bz$"/"vt$"/"td$"/... symbol name is built from a
// sema::TypeSymbol. Two modules exporting a same-named public type (e.g.
// both declaring `public class Tx`) previously mangled identically
// ("bz$Tx$Hello" from both), which the linker rejected as a multiple
// definition (issue #1488) and which — even before the link step — made
// one compilation's OWN two external declarations of the same bare name
// collide (LLVM auto-uniquifying the second as "bz$Tx$Hello.1", a symbol
// that exists nowhere). Qualifying by the declaring module — carried on
// every TypeSymbol as `moduleName`, populated identically for a local
// declaration (SymbolCollection) and an imported one (ModuleLoader) so
// the exporter's definition and every importer's external declaration
// agree — makes every such symbol program-wide unique, matching
// §2.8.3 rule 3's identity ("declaring module name, ... qualified type
// name, and generic arity"). `ts` is never null at a genuine call site;
// the guard only covers a defensive/degenerate caller.
//
// fix #3529 (§11.6 / §2.8.3 rule 3, v0.283): the CLASS component is the
// type's QUALIFIED name, not its simple one — rule 3's identity is "its
// declaring module name, its qualified type name (including any
// enclosing-type path, §11.6), and its generic arity", and #1488 supplied
// only the module half. Two nested types with the same simple name in one
// module ("Outer1.Ord" and "Outer2.Ord") both produced "M.Ord": ONE
// `bz$classcmp$M.Ord` thunk answered for both (the second type sorted by
// the first's `CompareTo`), and their remaining symbols were
// auto-uniquified into names no other TU can name.
// `TypeSymbol::enclosingTypePath` carries the missing half, populated
// identically for a local declaration (SymbolCollection) and an imported
// one (ModuleLoader) so the two sides agree. A top-level type has an empty
// enclosing path, so its mangled name is byte-identical to pre-#3529.
//
// ⚠ THE NESTING SEPARATOR IS '+', NOT '.', AND THAT IS LOAD-BEARING.
// Rule 3's identity is a TUPLE — (module name, qualified type name, arity)
// — and a mangled symbol is one flat string, so the separator has to make
// the tuple boundary recoverable. A dotted join does not: a module name is
// itself dotted, so `module M.Outer1;` + `class Ord` and `module M;` +
// `class Outer1` + nested `class Ord` would BOTH render "M.Outer1.Ord".
// That is not hypothetical — it was MEASURED while developing this fix, as
// six `multiple definition of bz$M.Outer1.Ord$ctor` / `…$Dispose` /
// `…$init` / `vt$…` / `td$…` link errors on a two-library build that links
// and runs cleanly with the dotted spelling absent. '+' cannot appear in a
// Bezel identifier or in a dotted module name (Appendix A.1 Lexical:
// `Identifier ::= Letter IdentCont*`, `IdentCont ::= IdentStart | Digit`;
// A.2 carries only the dotted-module half), so it can
// only ever mean "the enclosing-type path starts here", and it never
// collides with the '$' this scheme already uses as its FIELD separator
// (reusing '$' would have made `bz$<cls>$<member>` unparseable for the
// tooling that splits on it). The §11.6 surface spelling stays dotted where
// it belongs — `TypeSymbol::qualifiedTypeName()`, whose only two callers
// today are this fix's own population sites (an earlier revision of this
// comment called it the spelling "for diagnostics"; it has no diagnostic
// caller), and
// `spec85QualifiedTypeName` below for observable §8.5 output; this is the
// LINKER spelling and is deliberately not the same string, for the same
// reason that helper is deliberately a separate function.
// fix #10445 (§2.8.3 rule 3, v0.361): the type's OWN generic arity is the
// LAST component of rule 3's identity ("its declaring module name, its
// qualified type name (including any enclosing-type path, §11.6, each
// enclosing type in it keyed with its own generic arity, ...), and its
// generic arity"), so it belongs in the LINKER name too. The ENCLOSING
// types' arities are already carried by `enclosingTypePath`
// (`TypeSymbol::arityEnclosingPath()`, §11.6 / #3574); the type's OWN was
// missing, and a module may declare a non-generic `Box` and a generic
// `Box<T>` — TWO DISTINCT types under rule 3 — whose symbols were then
// emitted under ONE name.
//
// MEASURED on the issue's own repro (before this fix): a module declaring
// ONLY `public class Box<T>` and a module declaring ONLY
// `public class Box` emitted BYTE-IDENTICAL mangled symbol sets
// (`bz$M.Box$Dispose`, `vt$M.Box`, `td$M.Box`, `itmap$M.Box`,
// `bz$eq$M.Box`, `bz$hash$M.Box`, `bz$tostr$M.Box`), so a module
// declaring BOTH twins emitted two definitions of `bz$M.Box$Dispose` and
// two of `vt$M.Box` / `td$M.Box` — the linker sees a duplicate-symbol
// collision.
//
// The spelling is ".<arity>", the same convention
// `TypeSymbol::arityEnclosingPath()` uses for an ENCLOSING type's arity
// ("Outer+1+Inner"), and it is unambiguous: a type name is an identifier
// (never a number), so a trailing ".<digits>" can only be the arity, and
// a module name is dotted but can never end in a numeric component. It is
// NOT '$': '$' is this scheme's FIELD separator, and the tooling splits
// symbol names on it (see the '+' note above).
//
// The component is added for EVERY generic type, so a generic-only
// program's mangled names DO move (".<arity>" appears on each). That is
// accepted: the coordinator ruling on #10445 waives the issue's second
// constraint ("a generic-only program's pinned names must not move"),
// because the spec fixes no linker spelling and §2.8.5 disclaims ABI
// stability (https://github.com/s8lap/bezel-lang/issues/10445#issuecomment-7537393641).
//
// The arity is a property of the TYPE, not of the module's other
// declarations, so an exporter and every importer compute the same name
// from the same `TypeSymbol` — the §2.8.2 clause-3 agreement requirement
// holds without any metadata change beyond the importer-visible ABI
// stamp (`kProducerContentRevision`).
std::string mangledTypeName(const sema::TypeSymbol* ts);

// fix #3548 (§2.8.3 rule 3, v0.286): a deterministic, ASLR-independent
// mangling of a resolved sema::TypeRef* for embedding in an emitted LLVM
// symbol name. Companion to mangledTypeName(TypeSymbol*) above — that one
// alone is not enough here because a constructed generic type's §2.8.3
// rule-3 identity is "its generic's identity plus the identities of its
// ARGUMENTS", and mangledTypeName(ts) only ever sees the head declaration:
// `OwningArray<Task<int>>` and `OwningArray<Task<string>>` would both
// mangle to "OwningArray" and collide. This walks genericArgs recursively,
// mirroring the shape of the local `mangleTy` lambda in
// LlvmBackend_Setup.cpp's genericSubst path (#738) but as a shared
// function so callers outside that TU (the disposal-thunk and
// imported-member-wrapper namers fixed by #3548) can share it. Every
// branch bottoms out in the type's own name/enum tag or a literal — never
// a pointer value, which is what made the old names change between two
// runs of the same compiler (ASLR reassigns heap addresses per process).
std::string mangleTypeRefForSymbol(const sema::TypeRef* t);

// fix #10833 (§11.1 / §11.2, §2.8.3 rule 3): the injective spelling of one
// type argument inside a linkonce_odr symbol name (box vtable, itab key).
std::string typeIdentitySpelling(const sema::TypeRef* t);

// fix #10561 (§11.1 / §11.2, v0.361): the ITAB KEY of a generic
// interface's instantiation — the pointer `bz_itable_lookup_inst`
// compares. A DEDICATED global per (interface, instantiation): its
// ADDRESS is the identity (its contents are never read), it is
// LinkOnceODR under a deterministic name (so an importer and an exporter
// agree on one address — the device the `td$` descriptors and
// `asyncDisposableItabKey` use), and its NAME spells the
// instantiation's arguments STRUCTURALLY, so two function-typed
// arguments are two keys.
std::string ifaceInstItabKeyName(
    const sema::TypeSymbol* iface,
    const std::vector<const sema::TypeRef*>& args);

// ---- Keys for tables inside one compilation ----

// #1843: a structural, pointer-based cache key + a readable LLVM global-name
// fragment for a constructed generic type. The key disambiguates distinct
// declarations that share a name; the name is only cosmetic (LLVM
// uniquifies). Both recurse through the argument list.
std::string descIdentityKey(const sema::TypeSymbol* ts,
                            const std::vector<const sema::TypeRef*>& args);

// #1947: the structural, RECURSIVE identity key of a single (concrete)
// constructed type — the per-argument counterpart of descIdentityKey. Encodes
// the top-level declaration AND every nested type argument, so a self-nested
// instantiation (`Wrap<int>` vs `Wrap<Wrap<int>>`) yields DISTINCT keys. Used
// by buildSpecializedMethodFn's monomorphization cache, where the old
// per-declaration `typeRefIdentityToken` collapsed them onto one specialized
// body (first-seen-wins mis-dispatch). Delegates to appendDescKey.
std::string typeRefIdentityKey(const sema::TypeRef* t);

// per §14.2: a stable identity token for a resolved concrete type, used to
// make the generic-specialization cache key TYPE-AWARE. Two concrete types
// that erase to the same LLVM type (every class/interface erases to `ptr`)
// must still map to DIFFERENT tokens so their specializations don't collide.
//  * Named (class/interface/record/enum): the TypeSymbol* declaration — a
//    stable per-type pointer; nullable variants share a token (the LLVM type
//    is identical and class-typed bodies don't branch on a subst's
//    nullability).
//  * Primitive: a small tagged integer cast to a pointer, distinct from any
//    real heap pointer (low values are never valid TypeSymbol addresses).
//  * anything else (Unit/Function/InlineArray/Error or an unresolved param):
//    nullptr — these are already distinguished by the LLVM type vector that
//    sits alongside this token in the key.
const void* typeRefIdentityToken(const sema::TypeRef* rt);

// ---- Is a type argument concrete enough to be keyed? ----

// May `a` be an argument of a per-instantiation runtime descriptor?
bool descTypeArgConcrete(const sema::TypeRef* a);

// #1843: are all of `args` concrete (fully-resolved) types — i.e. carry a
// real identity token, not an unbound generic parameter placeholder?
bool descArgsConcrete(const std::vector<const sema::TypeRef*>& args);

// fix #10561 (§11.1 / §11.2, v0.361): the ITAB-level concreteness
// predicate — the weaker one the PER-INSTANTIATION itab mechanism reads.
// A FUNCTION-typed argument names a STATIC type (`(string) -> int` and
// `(int) -> int` are two instantiations, each with its own witness
// overload), so it is concrete for the itab even though the runtime
// erases it for TYPE IDENTITY (§12.7) and `descTypeArgConcrete` refuses
// it. The rule: the argument must name no type PARAMETER — a bare
// declaration-less placeholder anywhere inside it (a function type's
// parameters and return type included) leaves the itab key ambiguous.
bool ifaceInstArgsConcrete(const std::vector<const sema::TypeRef*>& args);

}  // namespace bezel::codegen::type_identity
