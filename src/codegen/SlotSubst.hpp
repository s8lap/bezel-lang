#pragma once

// A type reference read through a chain of generic base classes.

#include <cstddef>
#include <string_view>
#include <vector>

#include "ast/Node.hpp"
#include "sema/TypeRef.hpp"
#include "sema/TypeResolution.hpp"

namespace bezel::codegen {

// fix #6075 (§12.1 / §14.1 / §27.8, v0.338): the type arguments of a generic
// BASE, bound to the base's type-parameter names. `class G<T>` with a virtual
// member over `T` (or over a type CONTAINING `T`: `Array<T>`, `Stack<T?>`),
// overridden in `Dv: G<int>` with the argument spelled out, keyed the base
// member by the declared `T` and the override by `int`, so the override got a
// new slot and a base-typed call dispatched the base body. buildVtable adds
// the base member's key with the arguments substituted, so the override
// reuses the base slot. The substitution is ONE canonical rendering applied
// at any depth of the parameter type: slotGenericArgSuffix and the bare-
// parameter arm of the slot keys both resolve a type-parameter name through
// the frames before spelling it.
//
// `frames[0]` binds the DECLARING class's parameters to arguments written in
// the scope of its derived class; `frames[1]` binds THAT class's parameters
// (`D<U>: G<Stack<U>>` -> U) to the arguments of its own derived class, and
// so on up to the class being built, so a multi-level chain composes.
struct SlotSubst {
    struct Frame {
        std::vector<std::string_view> names;     // declared type-parameter names
        std::vector<const sema::TypeRef*> args;  // arguments, next frame's scope
    };
    std::vector<Frame> frames;
};

// The name `tr` carries when it is shaped like a bare type-parameter
// reference (Named, no declaration, no generic arguments, not an alias, not
// an import-alias-qualified builtin), on the local side (single-part AST
// name) and the imported side (metadata importedName, no AST); else "".
inline std::string_view slotBareParamName(const sema::TypeRef* tr) {
    if (!tr || tr->kind != sema::TypeRef::Kind::Named || tr->declaration ||
        !tr->genericArgs.empty() || tr->isAliasQualifiedBuiltin())
        return {};
    // fix #6323 (§27.8, §12.1, v0.338): an alias of a type parameter
    // (`Id<X>`, `Id2<X>` with `type Id<T> := T`) resolves to that parameter
    // with the use site as `astNode`; the parameter's name is its
    // `aliasResolvedHead`. Read it as that parameter, so the base key is
    // substituted like a bare `X` and an override spelled `Q` (or `Id2<Q>`)
    // shares the base slot. A built-in head (`type E := Exception`) is not
    // a parameter.
    if (!tr->aliasResolvedHead.empty()) {
        if (sema::isBuiltinTypeName(tr->aliasResolvedHead)) return {};
        return tr->aliasResolvedHead;
    }
    if (tr->astNode) {
        if (!tr->astNode->name || tr->astNode->name->parts.size() != 1)
            return {};
        return tr->astNode->name->parts[0];
    }
    return tr->importedName;
}

// A type reached through the substitution: the type itself and the index of
// the frame its own names are bound by.
struct SlotResolved {
    const sema::TypeRef* type;
    std::size_t frame;
};

// Follow `tr` through the frames while it is a bare parameter one of them
// binds (`T` -> `U` -> `int`); otherwise return it unchanged.
inline SlotResolved resolveSlotParam(const sema::TypeRef* tr,
                                     const SlotSubst* s, std::size_t frame) {
    while (s && tr && frame < s->frames.size()) {
        std::string_view name = slotBareParamName(tr);
        if (name.empty()) break;
        const SlotSubst::Frame& f = s->frames[frame];
        const sema::TypeRef* bound = nullptr;
        for (std::size_t i = 0; i < f.names.size() && i < f.args.size(); ++i)
            if (f.names[i] == name) { bound = f.args[i]; break; }
        if (!bound) break;
        tr = bound;
        ++frame;
    }
    return {tr, frame};
}

}  // namespace bezel::codegen
