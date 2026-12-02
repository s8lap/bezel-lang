// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10086 (§22.3 / A.7, v0.361) — an ILL-ORDERED parameter MODIFIER PAIR
// followed by a NAME (`lambda(ref owned x: int)`) is read as the reserved word
// used as the NAME, so the name the author wrote is left over and the lambda
// parameter list CASCADES.
//
// §22.3: "The combination `out owned` is the only modifier compound; the
// others are mutually exclusive." A.5's
// `FuncParamMods ::= "ref" | "scoped" | "out" "owned"? | "owned"` — the set
// A.7's `LambdaParam ::= FuncParamMods? Identifier (":" Type)?` uses —
// therefore admits ONE modifier, and A.7's name slot admits ONE word.
//
// MEASURED pre-fix (r30-c1): the modifier branch read ONE word, so the
// SECOND word fell into the name slot, was reported as the reserved word the
// author never wrote as a name, and the name behind it was left over — EIGHT
// error lines:
//
//   :4:25: `owned` is a reserved word and cannot be a lambda parameter name
//   :4:31: expected ')' to close lambda parameter list
//   :4:31: expected '=>' in lambda expression
//   :4:32: expected ';' after local declaration
//   :4:32: expected expression
//   :4:37: expected ';' after expression statement
//   :4:37: expected expression
//   :4:39: expected expression
//
// Post-fix: ONE error, at the pair's FIRST word (line 4, column 21).
module Probe.IllOrderedLambda;

public class Program
  public method F(): int
    var g := lambda(ref owned x: int) => 1;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `ref owned` is not a valid lambda parameter modifier
    // CHECK-SAME: `out owned` is the only modifier compound
    // CHECK-SAME: (§22.3); keep one modifier
    // CHECK-NOT: is a reserved word and cannot be a lambda parameter name
    // CHECK-NOT: expected ')' to close lambda parameter list
    // CHECK-NOT: expected '=>' in lambda expression
    // CHECK-NOT: expected expression
    return 1;
  end F;
end Program;
