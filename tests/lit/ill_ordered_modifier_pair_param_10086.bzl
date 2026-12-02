// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10086 (§22.3 / A.4, v0.361) — an ILL-ORDERED parameter MODIFIER PAIR
// followed by a NAME (`ref owned x: int`) is read as the reserved word used
// as the NAME, so the name the author wrote is left over and the parameter
// list CASCADES.
//
// §22.3: "The combination `out owned` is the only modifier compound; the
// others are mutually exclusive." A.4's
// `ParamModifiers ::= "ref" | "out" "owned"? | "owned" | "scoped"` therefore
// admits ONE modifier, and A.4's name slot
// `Param ::= ParamModifiers? Identifier ":" Type` admits ONE word.
//
// A name slot admits ONE word, so with a NAME behind the pair the pair cannot
// be the name slot's content: the author wrote a modifier PAIR the section
// does not admit, and the word behind it is the name.
//
// MEASURED pre-fix (r30-c1): the modifier branch read ONE word, so the
// SECOND word fell into the name slot, was reported as the reserved word the
// author never wrote as a name, and the name behind it was left over — FOUR
// error lines:
//
//   :3:23: reserved keyword `owned` cannot be used as a parameter name
//   :3:29: expected ':' after parameter name
//   :3:30: expected ')' to close parameter list
//   :3:35: expected expression
//
// Post-fix: ONE error, at the pair's FIRST word (line 3, column 19).
module Probe.IllOrderedParam;

public class Program
  public method F(ref owned x: int)
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `ref owned` is not a valid parameter modifier
    // CHECK-SAME: `out owned` is the only modifier compound
    // CHECK-SAME: (§22.3); keep one modifier
    // CHECK-NOT: reserved keyword `owned` cannot be used as a parameter name
    // CHECK-NOT: expected ':' after parameter name
    // CHECK-NOT: expected ')' to close parameter list
    // CHECK-NOT: expected expression
  end F;
end Program;
