// RUN: %bezelc -c -o %t.lib.o %S/imported_literal_target_false_reject_5328rv__lib.bzl
// RUN: %bezelc -c %s --import %t.lib.o
// RUN: %bezelc -c %s --import %t.lib.o 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s
//
// Review row for issue #5328 / spec §15.4 (v0.313) — FALSE-REJECT PROBE 5 of
// 5: a USER-DECLARED CLASS whose simple name is `IList`, the exact spelling
// of the builtin collection INTERFACE `IList<T>`.
//
// This is the sharpest false-reject the new gate could plausibly introduce,
// and it is the row that separates the predicate's two branches from the
// outside. `isCollectionLiteralInterfaceTarget` matches a BUILTIN collection
// interface by SIMPLE NAME through `callsNamedTypeSimpleName`, which is
// exactly the spelling an imported formal carries. A user class named `IList`
// arrives at that same function from across the module boundary, and a
// name-only implementation of this predicate would call it an interface and
// reject it. It must not: the class below DECLARES the §15.4.1
// sequence-literal protocol, so it is a legitimate literal target, and the
// predicate answers on the SEMANTIC fact (`t->declaration->kind` is Class,
// not Interface) rather than on the spelling.
//
// fix #10780 (§15.4.1 / §2.5, v0.361) — THE REVISIT SIGNAL THIS ROW PINS.
// The row used to assert that the program is REJECTED, by codegen's
// `lowerCallDispatch` imported-argument arm, with "a collection literal
// `[...]` cannot target the imported parameter type here" — and it said
// explicitly: "when the codegen arm admits this target, the `CHECK` will
// fail, which is the intended revisit signal".
//
// That is what happened. #10780 made the IMPORTED user collection-literal
// target RECOGNIZED at all: an imported factory's parameter carries no
// syntactic `ast::Type` (§2.5 — a dependency's source has no AST in this
// compilation), so the parameter type is read from `resolvedDeclType` (the
// loader's reconstruction) and the carrier's head name from `headName()`
// (`importedName` when there is no AST). Before that, NO imported user
// sequence-literal target was recognized and the literal fell through to the
// inline-array GEP path.
//
// So the rejection this row pinned is GONE, and the row now asserts the
// ADMITTED twin — the same shape as its sibling probe 1 (`p1`, an
// `Array<int>` formal, which has always compiled clean): the program
// compiles, and NO §15.4 wording appears in the output. That is the
// load-bearing claim, and it is now STRONGER: the sema gate must not have
// called this class an interface, must not have reached the generic
// out-of-list diagnostic, and — since the compile succeeds — codegen must not
// have refused the target either.
//
// §15.4.1's "Recognition category" makes the target a §15.4.1 sequence-literal
// target by its DECLARED conformance, and sema's own gate
// (`isCollectionLiteralAdmissibleTarget`) recognises a user target by the
// static `FromCollectionLiteral` it declares — the same rule codegen applies.
// So sema admitted this literal all along; only codegen's imported arm
// refused it.
module FRP5;

import FR5328Lib;

public class Program
  public static method Main(): int
    Console.WriteLine(FR5328Lib.FROps.TakesIList([1, 2, 3]));
    return 0;
  end Main;
end Program;

// #7071: the ICE-escape guard must name a marker the CODEGEN layer can
// produce: `internal:` is the codegen-only marker (every `internal:` string
// literal in src/ lives under src/codegen/), so it is the one that could
// fire here. The compile is expected to SUCCEED, so the guard is now a
// negative assertion over the (empty) output — and `--allow-empty` is
// deliberate, so an empty output is a pass rather than a FileCheck error.
//
// #7070: the wording guards say "the §15.4 wording must not appear in this
// output" — a claim about the WHOLE output. Each needle is spelled as a
// `NODIAG-NOT`, so a wrong diagnostic emitted FIRST cannot slip through.
//
// The load-bearing assertions: the gate must NOT have called this class an
// interface, must NOT have reached the generic out-of-list diagnostic, and
// must NOT have refused the imported target.
// NODIAG-NOT: cannot target the interface type
// NODIAG-NOT: cannot target the type
// NODIAG-NOT: cannot target the imported parameter type here
// NODIAG-NOT: internal:
