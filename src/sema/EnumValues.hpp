#pragma once

// §10.2 / §5.4 (v0.242): the declared underlying values of an enum type.
//
// Several rules need the enum's *declared value set* rather than just its
// constant names:
//
//   * §5.4's checked cast — `E(n)` succeeds exactly when `n` equals the
//     underlying value of some declared constant of `E`;
//   * §17.11's `default(E)` rule — an enum with no declared constant of
//     underlying value 0 has no well-defined zero;
//   * §19.6/§10.2's exhaustiveness and duplicate-arm analysis, which counts
//     coverage by *value* (two same-valued constants denote one value).
//
// EnumConstantSymbol::value holds the value of an imported constant, and of a
// local one once the expression pass has evaluated it. A rule that runs before
// that pass gets the values re-derived from the AST (§10.2: explicit value,
// else the previous one plus 1), and `complete` tells whether all of them were
// decided.

#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "ast/Node.hpp"
#include "sema/ConstFold.hpp"
#include "sema/Symbol.hpp"

namespace bezel::sema {

// §10.2: one enum's declared constants, in declaration order, with their
// underlying values.
struct EnumDeclaredValues {
    std::vector<std::pair<std::string_view, long long>> constants;
    // False when at least one constant carried an explicit initializer that
    // did NOT fold to a compile-time integer — the value set is then only
    // partially known and no rule may reject on the strength of it (the
    // non-constant initializer has its own diagnostic). Callers that decide
    // *rejection* must bail out when this is false.
    bool complete = true;

    bool contains(long long v) const {
        for (const auto& c : constants)
            if (c.second == v) return true;
        return false;
    }
    // §17.11: does the enum declare a constant of underlying value 0?
    bool hasZero() const { return contains(0); }
    bool empty() const { return constants.empty(); }
};

// §10.2: the declared constants of `e` with their underlying values. Those that
// the expression pass evaluated (EnumConstantSymbol::valueKnown, fix #11351) are
// read from the symbols. Before that pass a LOCAL enum is read from its AST
// (explicit `:= N` initializers, folded through `foldIntConst` with
// sibling-constant resolution, bare or as `E.A` (fix #5402), and auto-increment
// continuation from the previous value); an IMPORTED enum has no AST TypeDecl,
// so its reconstructed EnumConstantSymbol::value carries the answer.
inline EnumDeclaredValues enumDeclaredValues(const TypeSymbol& e) {
    EnumDeclaredValues out;
    if (auto* td = dynamic_cast<const ast::TypeDecl*>(e.decl)) {
        std::vector<const EnumConstantSymbol*> symbols;
        for (const Symbol* m : e.members)
            if (auto* ec = dynamic_cast<const EnumConstantSymbol*>(m))
                symbols.push_back(ec);
        long long running = 0;
        for (std::size_t i = 0; i < td->enumConstants.size(); ++i) {
            const auto& ec = td->enumConstants[i];
            long long val = running;
            if (i < symbols.size() && symbols[i]->name == ec.name &&
                symbols[i]->valueKnown) {
                val = symbols[i]->value;
            } else if (ec.value) {
                auto resolve = [&](std::string_view name, int)
                        -> std::optional<long long> {
                    for (const auto& c : out.constants)
                        if (c.first == name) return c.second;
                    return std::nullopt;
                };
                auto resolveQualified = [&](const ast::Expr& base,
                                            std::string_view member, bool&)
                        -> std::optional<long long> {
                    auto* type = dynamic_cast<const ast::IdentifierExpr*>(&base);
                    if (!type || type->name != e.name) return std::nullopt;
                    return resolve(member, 0);
                };
                if (auto folded = foldIntConst(*ec.value, resolve, 0,
                                               resolveQualified))
                    val = *folded;
                else
                    out.complete = false;  // non-constant initializer
            }
            out.constants.emplace_back(ec.name, val);
            running = val + 1;
        }
        return out;
    }
    for (const Symbol* m : e.members)
        if (auto* ec = dynamic_cast<const EnumConstantSymbol*>(m))
            out.constants.emplace_back(ec->name, ec->value);
    return out;
}

// §5.4 (v0.242): is `v` the underlying value of some declared constant of the
// enum `e`? Returns nullopt when the answer cannot be decided — the enum's
// value set is incomplete (a non-constant initializer, already diagnosed) or it
// declares no constants at all — so a caller never rejects on a guess.
inline std::optional<bool> enumDeclaresValue(const TypeSymbol& e, long long v) {
    EnumDeclaredValues vals = enumDeclaredValues(e);
    if (!vals.complete || vals.empty()) return std::nullopt;
    return vals.contains(v);
}

// §17.11 (v0.242): does `e` declare a constant of underlying value 0 — i.e. is
// `default(E)` well-formed for it? Undecidable (nullopt) under the same two
// conditions as `enumDeclaresValue`.
inline std::optional<bool> enumHasZeroConstant(const TypeSymbol& e) {
    return enumDeclaresValue(e, 0);
}

// §9.8 (v0.252, fix #3140 — family F4 of umbrella #3152): the string §9.8 puts
// on the wire for enum constant `c` — its `serialized "<name>"` rename when
// declared, else its declared name.
//
// Unlike `enumDeclaredValues` above this needs no source switch: `serializedName`
// is populated on BOTH sides (SymbolCollection from the `ast::EnumConstant`,
// ModuleLoader from `MetaMember::enumWireName`), so there is nothing here that
// can answer differently for a local and an imported enum. That is the point —
// the §9.8 emitters previously read the clause off the AST and an imported enum
// has none, so an imported enum component was written as no bytes at all.
inline std::string_view enumConstantWireName(const EnumConstantSymbol& c) {
    return c.serializedName.empty() ? c.name : c.serializedName;
}

// §9.8 (v0.252, fix #3140): an enum's constants in DECLARATION order, each with
// its §9.8 wire name — the list the synthesized Serialize/Deserialize walk.
//
// Declaration order is the member order on the TypeSymbol, which both sides
// build in source order (SymbolCollection walks `td.enumConstants`;
// ModuleMetadataBuilder::appendEnumConstants writes them in the same order and
// ModuleLoader reconstructs them in the order it reads them). §10.2's
// shared-value rule wants the FIRST-declared name for a duplicated value, which
// a first-match chain over this order delivers.
inline std::vector<std::pair<const EnumConstantSymbol*, std::string_view>>
enumConstantWireNames(const TypeSymbol& e) {
    std::vector<std::pair<const EnumConstantSymbol*, std::string_view>> out;
    for (const Symbol* m : e.members)
        if (auto* ec = dynamic_cast<const EnumConstantSymbol*>(m))
            out.emplace_back(ec, enumConstantWireName(*ec));
    return out;
}

}  // namespace bezel::sema
