#pragma once

// fix #8415 (§31.2.1, §31.4, v0.376): the READ-site recognizer for a
// built-in exception RECEIVER.
//
// WHY A FREE FUNCTION AND NOT AN Emitter MEMBER. The ratchet
// `check_emitter_member_count` refuses a rise in `class Emitter`'s member
// count, and this predicate needs nothing but the built-in exception vtable
// table — so it TAKES that table as an argument and lives here, once, for
// every READ site. (The repair under review carried two template copies of
// it plus a third copy inlined at a call site; one copy here answers for all
// of them, and none of them grows the Emitter.)
//
// WHAT IT ANSWERS. A TypeRef carries a type name in TWO places — the AST
// node (the spelling in the source) and the `importedName` (the name a
// resolution recorded when the type came from another module, or the
// headless ref sema mints for a catch-arm binding, §31.2.1's
// nearest-common-base rule). The AST-node carrier alone
// (`Emitter::isBuiltinExceptionTypeRef`) answers no for a ref that carries
// only the `importedName` — and the §31.4 surface on such a receiver then
// fell through to the ordinary member-access path and read a vtable slot
// that does not exist (MEASURED, a SIGSEGV on `catch var ex:
// ArgumentException | InvalidOperationException => ex.StackTrace`).
//
// The two carriers are indistinguishable (a TypeRef has no "synthetic" flag),
// so this predicate answers yes for BOTH the headless catch-arm ref and an
// IMPORTED module's built-in exception type. That is why it is confined to
// the READ sites (§31.4's surface, `ToString`): the LAYOUT and DISPOSAL
// paths keep `isBuiltinExceptionTypeRef`, whose AST-node form does not
// reach an imported built-in exception type — treating that type as the
// built-in exception there made the CALLER release an instance the HOLDER
// releases again (a double free: #8415's F1).

#include <string>
#include <unordered_map>

#include "ast/Node.hpp"
#include "sema/TypeRef.hpp"

namespace llvm {
class GlobalVariable;
}  // namespace llvm

namespace bezel::codegen {

// Does `t` name one of the §31.4 built-in exception types, by EITHER of the
// two name carriers? `builtinVtables` is the Emitter's built-in vtable table
// (`builtinVtable_`): its KEYS are the built-in types that carry a
// compiler-built vtable — the §31.4 exception set, plus `Object` — and the
// NAME membership is what decides whether a receiver has the §31.4
// exception-instance layout (the message at offset 8, the cause chain at
// offset 24).
inline bool isBuiltinExceptionReceiver(
    const sema::TypeRef* t,
    const std::unordered_map<std::string, llvm::GlobalVariable*>&
        builtinVtables) {
    if (!t || t->kind != sema::TypeRef::Kind::Named) return false;
    if (t->declaration != nullptr) return false;  // built-ins have none
    const ast::Type* ty = t->astNode;
    if (ty) {
        // The AST node is the source spelling: it names the type outright.
        if (!ty->name || ty->name->parts.empty()) return false;
        return builtinVtables.find(std::string(ty->name->parts.back())) !=
               builtinVtables.end();
    }
    // No AST node: the recorded name is the only carrier left — the
    // synthetic `Exception` sema mints for a catch-arm binding (§31.2.1)
    // and an imported module's built-in exception type both come this way.
    if (t->importedName.empty()) return false;
    return builtinVtables.find(std::string(t->importedName)) !=
           builtinVtables.end();
}

}  // namespace bezel::codegen
