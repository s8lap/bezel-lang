#pragma once

#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace llvm {
class Type;
}  // namespace llvm

namespace bezel::codegen {

// The type arguments that are bound to type parameters while the code of one
// instantiation is generated (§14.1). It is ambient state: lowering a type or a
// call reads what is active. Both maps are empty where no instantiation is
// generated, as in the erased body of a generic template.
//
// Parameters are bound by NAME, so two declarations that use one name share an
// entry. The names are views into the AST or the module symbols.
class TypeSubstitution {
public:
    using LlvmTypes = std::unordered_map<std::string_view, llvm::Type*>;
    using SemaTypes =
        std::unordered_map<std::string_view, const sema::TypeRef*>;

    // One set of bindings, in two forms: the LLVM type of each argument, and
    // its sema type, which still tells a class from a string. A name can be in
    // one map only: `carryCalleeUnitSubst` binds units in `semaTypes` alone.
    struct Bindings {
        LlvmTypes llvmTypes;
        SemaTypes semaTypes;
    };

    class Scope;

    const Bindings& active() const { return active_; }
    const LlvmTypes& llvmTypes() const { return active_.llvmTypes; }
    const SemaTypes& semaTypes() const { return active_.semaTypes; }

    // Does every type parameter that `ts` declares have a sema type? True for
    // a type that is not generic, false for null.
    bool bindsParametersOf(const sema::TypeSymbol* ts) const;

    // The instantiation of generic `ts` that is being generated: the active
    // bindings of the type parameters that `ts` declares, and of no other.
    // No value when `ts` is not generic or one of them is not bound.
    std::optional<Bindings> instantiationOf(const sema::TypeSymbol* ts) const;

    // The active bindings, with each of `names` that is not bound now bound to
    // the placeholder (`llvmType`, `semaType`). The erased body of a generic
    // template has no bindings for the template's own type parameters and
    // reads them as `int`; this spells that reading out, for naming the
    // instantiations such a body uses. No value when every name is bound.
    std::optional<Bindings> withPlaceholders(
        const std::vector<std::string_view>& names, llvm::Type* llvmType,
        const sema::TypeRef* semaType) const;

    // The bindings, for code that still saves, sets and restores them by hand.
    // New code uses a `Scope`.
    Bindings& unscopedWrite() { return active_; }

private:
    Bindings active_;
};

// Replaces the active bindings until the end of the scope, which puts back the
// earlier ones. Without `bindings` it changes nothing.
class TypeSubstitution::Scope {
public:
    Scope(TypeSubstitution& subst, std::optional<Bindings> bindings);
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

    // The bindings that this scope replaced, or null if it changed nothing.
    const Bindings* replaced() const {
        return replaced_ ? &*replaced_ : nullptr;
    }

private:
    TypeSubstitution& subst_;
    std::optional<Bindings> replaced_;
};

}  // namespace bezel::codegen
