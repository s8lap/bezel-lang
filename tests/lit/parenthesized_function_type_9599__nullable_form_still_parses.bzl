// fix #9599 — the NULLABLE parenthesized function type `((int) -> bool)?`
// still parses, unchanged by the fix that admits the BARE form.
//
// §27.2 *Nullable function types* (spec v0.360):
//
//     var callback: ((int) -> bool)?;       // nullable function returning bool
//     var nullableReturn: (int) -> bool?;   // non-null function returning a nullable bool
//
// "The parentheses around the function type are required before `?`. Without
// them, the `?` would attach to the return type."
//
// #584 (closed 2026-06-09) admitted this form; #9599 admits the BARE
// `((int) -> bool)` as well — A.5's `TypeNoNullable ::= "(" FunctionType ")"`
// alternative, which §12.7 *Function-typed targets* spells as the type-test
// target `o as ((int) -> int)`. The two spellings denote DIFFERENT types:
// `((int) -> bool)?` is a NULLABLE function type, `(int) -> bool?` is a
// non-null function returning a nullable bool.
//
// This row pins the `?` form: the fix must not have turned the nullable
// function type into the plain one (or into the `?`-on-the-return-type one).
// It is green on the base as well as on the tip — it is a control, not a
// regression pin for the fix.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s
module M;
import System;
public class Program
  public static method Main(): int
    // §27.2's example, verbatim: the NULLABLE function type.
    var callback: ((int) -> bool)? := lambda(a: int) => a > 0;
    // The contrast: `?` on the RETURN type is a different type (§27.2).
    var nullableReturn: (int) -> bool? := lambda(a: int) => a > 0;
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;

// NODIAG-NOT: error
// NODIAG-NOT: §
