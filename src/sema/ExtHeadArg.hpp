#pragma once

// §26.4 *Generic extensions* — *Type-parameter binding* (v0.363): the ONE
// decision "is this extension-head ARGUMENT a BINDING position, or a CONCRETE
// instantiation?" — read by the two places that must agree about it.
//
// THE RULE. §26.4 (v0.363): "In the extended type's argument positions, each
// bare single-segment non-nullable identifier introduces a fresh block-level
// type parameter — always, shadowing any same-named type in scope […] a
// concrete instantiation is written with keyword/primitive types, qualified
// names, or generic instantiations (`extension IEnumerable<int>`,
// `extension IEnumerable<Array<byte>>`), **none of which are bare
// single-segment identifiers**."
//
// So a head argument is a CONCRETE instantiation when it is
//
//   * a KEYWORD type name — the LOWERCASE keyword spellings of §3.4's
//     dual-form table (`int`, `string`, `bool`, `byte`, …;
//     `common::isKeywordAliasBuiltinName` is the compiler's own list of the
//     fourteen keyword spellings), or
//   * a QUALIFIED name (more than one name part), or
//   * a GENERIC INSTANTIATION that binds nothing of its own
//     (`Array<byte>` — but NOT `Array<T>`, whose `T` binds at a nested depth,
//     §26.4: "The binding rule applies at any nesting depth of the extended
//     type's argument positions").
//
// and a BINDING position when it is a bare single-segment non-nullable
// identifier that is not a keyword.
//
// ⚠ NOT THE §3.4 PASCALCASE ALIASES, AND NOT `Object`. §26.4's OWN
// PARENTHETICAL (the very paragraph this file cites) says: "each bare
// single-segment non-nullable identifier introduces a fresh block-level type
// parameter — always, shadowing any same-named type in scope (the compiler
// warns on such shadowing; **a §3.4 reserved name there — `extension
// IEnumerable<String>` — declares a type parameter that §3.4 rejects at the
// declaration**, so write the keyword, `extension IEnumerable<string>`)". A
// §3.4 PascalCase alias (`String`, `Int32`, …) is therefore a BARE IDENTIFIER
// in a head argument position: it BINDS (and §3.4 rejects the declaration it
// creates — a gap of its own, #8115's family, that this predicate does not
// decide).
//
// `Object` binds for the RESOLVER's own reason: it is the root and has no
// lowercase keyword alias (§3.4: "there is no `object` spelling"), and a
// type parameter named `Object` SHADOWS the root (§8.1 / §2.7, fix #8008) —
// so a bare `Object` in a type position is that type parameter, not the root
// primitive. MEASURED: the resolver resolves the head's `Object` to the
// block's type parameter, so the head's own `Object` position is a BINDING
// position — the two readers must agree on that (fix-forward #10152).
//
// WHY THE KEYWORD TEST IS NOT OPTIONAL. The head's own resolver
// (`Resolver::bindExtensionTargetTypeParams`, TypeResolution_Names.cpp) records
// EVERY single-part argument as a scope name, so the head's `int` sits in the
// block's scope under the name `int`. What the SCOPE does not decide is the
// head's TYPE: the resolver resolves `int` to the primitive (§3.4), so the
// head's resolved argument is the primitive and the block applies only to
// receivers whose argument at that position IS an `int`. MEASURED on
// r30-c1 @ 860efdcc8: `extension Array<int>` is refused on an `Array<string>`
// receiver ("no member `F` on `Array`") and admitted on an `Array<int>` one,
// while `extension Array<int> { F(): int; var x: int := 42; return x; end F; }`
// compiles — the block's own `int` is the primitive, not a parameter.
//
// ⚠ ONE ANSWER, TWO READERS. The reader that DECIDES a member's type
// (`ExprTC::substituteMemberType`, ExprTypecheck_Calls.cpp) and the reader
// that decides a type-parameter spelling's IDENTITY
// (`ExprTC::typeParamIdentity`, ExprTypecheck.cpp) must not disagree about
// which head positions are concrete: the first substitutes the extended type's
// parameter at a concrete position by the head's concrete argument, and the
// second must read that same position as "the head binds a CONCRETE type
// here" (its `x<i>` token) rather than "the head binds a parameter named
// `int` here".

#include <string_view>

#include "ast/Node.hpp"
#include "common/BuiltinRegistry.hpp"  // isKeywordAliasBuiltinName — §3.4's keyword spellings
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// §26.4 (v0.363): does this head argument introduce a block-level type
// parameter AT THIS POSITION — a bare single-segment non-nullable identifier
// that is not a keyword type name (§3.4's lowercase spellings)?
//
// The generic-instantiation and nullable cases bind NOTHING here: §26.4 binds
// "each bare single-segment non-nullable identifier", and a generic
// instantiation's own head (`Array`) is "a concrete instantiation"
// ("its head name (`Array`) is therefore NEVER a free type parameter" —
// Resolver::bindExtensionTargetTypeParams, #1599). A nullable-marked
// identifier "binds nothing and is a compile error naming this rule"
// (§26.4).
inline bool extHeadArgBindsTopLevelParam(const ast::Type& arg) {
    if (arg.kind != ast::TypeKind::Named || !arg.name) return false;
    if (arg.name->parts.size() != 1) return false;  // a qualified name
    if (!arg.genericArgs.empty()) return false;      // a generic instantiation
    if (arg.nullable) return false;                  // `T?` binds nothing
    // A KEYWORD type name is a CONCRETE instantiation (§26.4) and binds
    // NOTHING. §3.4's PascalCase aliases (`String`, `Int32`, …) and the root
    // `Object` are NOT keyword spellings: §26.4's parenthetical says a §3.4
    // reserved name in a head argument position DECLARES A TYPE PARAMETER
    // (§3.4 then rejects that declaration), and a type parameter named
    // `Object` shadows the root (§8.1 / §2.7, fix #8008) — so both BIND
    // here, exactly as the RESOLVER reads them.
    return !common::isKeywordAliasBuiltinName(arg.name->parts[0]);
}

// §26.4 (v0.363): does this head argument bind a block-level type parameter
// at ANY depth — at the top level, or inside a generic instantiation
// ("The binding rule applies at any nesting depth of the extended type's
// argument positions: `extension IEnumerable<Array<T>>` binds `T`")?
inline bool extHeadArgBindsTypeParam(const ast::Type& arg) {
    if (extHeadArgBindsTopLevelParam(arg)) return true;
    if (arg.kind != ast::TypeKind::Named || !arg.name) return false;
    if (arg.name->parts.size() != 1) return false;
    if (arg.genericArgs.empty()) return false;
    for (const auto& ga : arg.genericArgs)
        if (ga && extHeadArgBindsTypeParam(*ga)) return true;
    return false;
}

}  // namespace bezel::sema
