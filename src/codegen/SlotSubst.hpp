#pragma once

// A type reference read through a chain of generic base classes.

#include <cstddef>
#include <string_view>
#include <vector>

#include "ast/Node.hpp"
#include "sema/TypeRef.hpp"
#include "sema/TypeResolution.hpp"

namespace bezel::codegen {

// The type arguments of a chain of generic base classes, as seen from one
// ancestor (§14.1). `frames[0]` binds the ancestor's own parameters to the
// arguments its derived class writes, `frames[1]` binds the parameters of that
// derived class, and so on up to the class the chain starts at. A member that
// an ancestor declares over `T` is compared with an override that spells out
// the argument by reading `T` through these frames (§12.1).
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
    // An alias of a type parameter (`Id<X>` with `type Id<T> := T`) reads as
    // the parameter it resolves to (§27.8). A built-in head is not a parameter.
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
