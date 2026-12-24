#pragma once

// §33 Program Entry Point — resolution of the executable's `Main` method.
//
// This check runs only for *executable* builds (the driver invokes it when an
// output executable is requested). It verifies §33.5: exactly one method in
// the program qualifies as the entry point. Zero qualifying `Main` methods or
// more than one qualifying `Main` is a compile error. The eligibility rule is
// §33.2 (the eight accepted signatures); a method named `Main` that does not
// match a qualifying signature is an ordinary method and is ignored here.
//
// The check is deliberately *not* part of the shared sema pipeline
// (collectSymbols / resolveTypes / typecheckExpressions): library compilation
// and the test harnesses run that pipeline on snippets that legitimately omit
// `Main`, and they must not be failed by an entry-point requirement (§33.6:
// "A library module has no entry point"). Scoping the check to the driver's
// executable path keeps those callers unaffected.

#include "ast/Node.hpp"
#include "sema/SemaContext.hpp"

namespace bezel::sema {

// per §33.5: verify the program has exactly one qualifying entry point.
// Reports a diagnostic (and returns false) when zero or more than one
// qualifying `Main` is found; returns true when exactly one is found.
// Intended to be called by the driver for executable builds only.
bool checkEntryPoint(const ast::SourceFile& src, SemaContext& ctx);

// per §33.2: does `ms` match one of the EIGHT accepted entry-point
// signatures? public + static + a parameter list that is empty or a single
// `Array<string>` + a matching return type (none / `int` for the sync
// forms, `Task` / `Task<int>` for the async ones). A method named `Main`
// that fails any of these is an ORDINARY method (§33.2) and is not an
// entry point.
//
// This is the ONE predicate that decides the entry point: `checkEntryPoint`
// selects the candidate set with it, and codegen asks it the SAME question
// (fix #10631, §33.2 / §33.5, v0.361) — so the process C ABI and the
// `main` symbol belong to the qualifying entry point and to nothing else.
// A name test cannot stand in for it: a static method named `Main` whose
// signature is not one of the eight is an ordinary method, and lowering it
// with the process ABI both miscompiles it and lets it take over the
// program's entry point.
bool isQualifyingMain(const MethodSymbol& ms);

// per §33.2: the DECLARATION-level form of the same predicate, for a reader
// that holds the `ast::MethodDecl` rather than the symbol — the expression
// typechecker's `currentMethodDecl_`, which is what the §33.3 exit-code
// check asks (fix #10640, §33.2 / §33.3, v0.376).
//
// It is the SAME rule, not a second list of the eight signatures: the
// symbol-level form above copies the declaration's `visibility` and
// `modifiers` verbatim (`SymbolCollection::collectMember`), so the two
// answer identically for every declaration both can see. The symbol form
// keeps the two symbol-only facts (an operator is never an entry point; an
// imported method has no `ast::MethodDecl`).
bool isQualifyingMain(const ast::MethodDecl& md);

}  // namespace bezel::sema
