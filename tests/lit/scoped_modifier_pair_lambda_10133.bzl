// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10133 (§22.3 / A.7, v0.361) — the CONTEXTUAL modifier `scoped` in
// front of ANOTHER modifier word (`lambda(scoped owned x: int)`) is read with
// `scoped` as the NAME, so the rest of the slot cascades.
//
// §22.3: "The combination `out owned` is the only modifier compound; the
// others are mutually exclusive." A.5's
// `FuncParamMods ::= "ref" | "scoped" | "out" "owned"? | "owned"` — the set
// A.7's `LambdaParam ::= FuncParamMods? Identifier (":" Type)?` uses —
// therefore admits ONE modifier, and A.7's name slot admits ONE word — an
// Identifier.
//
// `scoped` is CONTEXTUAL (Appendix B.2): it is the modifier exactly when a
// NAME follows it (issue #10014). A RESERVED word may not be an identifier
// (§1.4), so with `owned` behind it `scoped` cannot be the name — the slot's
// only reading left is the modifier PAIR, which §22.3 rejects.
//
// MEASURED pre-fix (r30-c1): the modifier pair read as the name `scoped`
// with the modifier behind it left over — EIGHT error lines:
//
//   :4:21: expected ')' to close lambda parameter list
//   :4:26: expected '=>' in lambda expression
//   :4:27: expected ';' after local declaration
//   :4:27: expected expression
//   :4:32: expected ';' after expression statement
//   :4:32: expected expression
//   :4:34: expected expression
//
// Post-fix: ONE error, at the pair's FIRST word (line 4, column 21).
module Probe.ScopedOwnedLambda;

public class Program
  public method F(): int
    var g := lambda(scoped owned x: int) => 1;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `scoped owned` is not a valid lambda parameter modifier
    // CHECK-SAME: `out owned` is the only modifier compound
    // CHECK-SAME: the others are mutually exclusive
    // CHECK-SAME: (§22.3); keep one modifier
    // CHECK-NOT: expected ')' to close lambda parameter list
    // CHECK-NOT: expected '=>' in lambda expression
    // CHECK-NOT: expected expression
    return 1;
  end F;
end Program;
