#pragma once

// The BUILT-IN `Task`-FAMILY type predicate — the ONE sema and codegen ask,
// because one side ADMITS a program and the other LOWERS it.
//
// WHY THIS HEADER EXISTS. The `Task` family — `Task`, `Task<T>` and
// `OwningTask<T>` — is a built-in runtime type (§30.3, §6.7), but §2.3's
// *Always-available names* table (v0.377) lists it in the **Shadowable?**
// column as **Yes**, and §2.7 rule 2 (v0.377) resolves a qualified name
// against the module's own public declarations. So a USER class named `Task`
// is an ORDINARY type: the shadowable name is the user's, and the built-in
// stays reachable under its module's qualified name (`System.Threading.Task`).
//
// The compiler told the two apart by asking "does this type's declaration
// carry a user `ast::TypeDecl`?" — the pre-#2997 test. That test is TRUE for
// a built-in (a `builtinClassSym` has no `decl`) and FALSE for a USER type
// declared in the SAME module (it has one) — but it is ALSO false for an
// IMPORTED user class, because ModuleLoader never assigns `Symbol::decl` for
// a type across the module boundary (#3141). So `L.Task<T>` was taken for the
// built-in runtime task: the `Result` read blocked forever on a frame that
// would never complete, and the scope-end disposal freed a user class
// instance as a task frame.
//
// §2.8.2 (v0.377) is the rule that settles it: "an imported class has the
// rules of a local one, so the two modules must agree" — and the same
// program with the class declared in the USING module already agreed.
//
// THE DISCRIMINATOR. `isUserDeclaredTypeSym` (sema/Symbol.hpp) is the house
// discriminator for "does this name a built-in, or did a user declaration
// take the spelling?" (#5272): a built-in's `TypeSymbol` has no
// `ast::TypeDecl` AND no originating module, so a user's `TypeSymbol` is
// its exact complement — a real `ast::TypeDecl` in-module, or a populated
// `moduleName` when imported. `Emitter::builtinTypeName` (codegen) already
// reads the same split for the same reason (#2997).
//
// THE SHAPES a task type reaches a program in (the shapes
// `isStdlibGuidType` in sema/BuiltinValueTypes.hpp enumerates for the
// built-in value records — the same house rule):
//
//   (a) the synthetic `builtinClassSym("Task")` — a `TypeSymbol` with no
//       `decl` and no `moduleName`;
//   (b) the DECLARATION-LESS Named ref a written `Task` / `Task<T>` /
//       `OwningTask<T>` produces.
//
// Shape (c) — the metadata spelling (`importedName`) of a type reconstructed
// from another module's metadata — is deliberately NOT admitted here: a
// declaration-less ref with only a name cannot say whether the name is the
// built-in's or a USER type the loader could not resolve (the degradation
// #1487 describes), and admitting it would take the USER class for the
// built-in all over again. A reader that must recognise the built-in in that
// shape reads it itself and says so (codegen's
// `isAsyncDisposableDisposeAsyncSignature` does).

#include <string_view>

#include "sema/Symbol.hpp"
#include "sema/TypeRef.hpp"

namespace bezel::sema {

// The head name of `rt` when `rt` names the BUILT-IN `Task` / `Task<T>` /
// `OwningTask<T>`; empty for every other type — a user class of that name
// (declared here or imported), any other built-in, and every non-Named ref.
//
// The head is "Task" or "OwningTask" — §2.3's own spelling of the family.
inline std::string_view builtinTaskFamilyHeadName(const TypeRef* rt) {
    if (!rt || rt->kind != TypeRef::Kind::Named) return {};
    std::string_view name;
    if (rt->declaration) {
        // A USER type is never the built-in, however it is spelled and
        // wherever it was declared (§2.3's Task-family row: Shadowable=Yes).
        if (isUserDeclaredTypeSym(rt->declaration)) return {};
        name = rt->declaration->name;
    } else if (rt->astNode && rt->astNode->name &&
               !rt->astNode->name->parts.empty()) {
        // The DECLARATION-LESS written shape: the head rides the syntactic
        // node (`aliasResolvedHead` first, so a type alias to the built-in
        // is seen through, #1462).
        name = rt->headName();
    }
    if (name == "Task" || name == "OwningTask") return name;
    return {};
}

}  // namespace bezel::sema
