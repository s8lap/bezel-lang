// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10132 (§22.3 / A.5, v0.361) — an ILL-ORDERED modifier PAIR followed by
// a NAME in a FUNCTION TYPE's parameter list (`(ref owned x: int) -> void`)
// is read as the reserved word `owned` used as the NAME, so the name the
// author wrote is left over and the list CASCADES.
//
// §22.3: "The combination `out owned` is the only modifier compound; the
// others are mutually exclusive." A.5's
// `FuncParamMods ::= "ref" | "scoped" | "out" "owned"? | "owned"` therefore
// admits ONE modifier.
//
// A.5's name slot is OPTIONAL and may be a bare NamedType (A.5's
// `FuncParamType ::= FuncParamMods? (Identifier ":")? Type`), so the test
// "a NAME follows the run" is this slot's: an IDENTIFIER behind the pair is
// the same mistake — it is either the name (`x: int`) or a NamedType
// (`Holder`) — while a bare type behind it (`int`) is not.
//
// MEASURED pre-fix (r30-c1): the modifier branch read ONE word, so the
// SECOND word fell into the type slot and the name behind it was left over —
// EIGHT error lines:
//
//   :4:17: expected type name
//   :4:17: expected ')' to close function-type parameter list
//   :4:17: expected '->' after function-type parameter list
//   :4:21: expected ';' after local declaration
//   :4:21: expected expression
//   :4:26: expected ';' after expression statement
//   :4:26: expected expression
//   :4:28: expected expression
//
// Post-fix: ONE error, at the pair's FIRST word (line 4, column 13) — and the
// message is the one #10086's two slots give for a reserved-word pair (the
// contextual `scoped` pair quotes §22.3 in full instead, issue #10133).
module Probe.IllOrderedFuncType;

public class Program
  public method F(): void
    var g: (ref owned x: int) -> void := lambda(a: int) => ();
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `ref owned` is not a valid function-type parameter modifier
    // CHECK-SAME: `out owned` is the only modifier compound
    // CHECK-SAME: (§22.3); keep one modifier
    // CHECK-NOT: expected type name
    // CHECK-NOT: expected ')' to close function-type parameter list
    // CHECK-NOT: expected '->' after function-type parameter list
    // CHECK-NOT: expected expression
  end F;
end Program;
