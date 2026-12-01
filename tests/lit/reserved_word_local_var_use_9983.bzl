// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9983 (§1.4, Appendix B.1 / A.6, v0.361) — the #2090 LOCAL-VARIABLE
// slot: the declaration's diagnostic was already right, but the name the
// declaration INTRODUCED was not remembered, so a USE of the name in the body
// cascaded behind it.
//
// §1.4: "Reserved words may not be used as identifiers, except for the
// contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out` among the
// unconditionally reserved words.
//
// The "remember the name" mechanism is #9955's (the A.4 parameter slot) and
// #9971's (the A.7 lambda-parameter slot): the name the declaration
// introduced is a real binding, so a later use of the same word in expression
// position reads it instead of cascading "expected expression" at every use.
//
// MEASURED pre-fix (bezelc 0.0.0): the declaration's diagnostic was right
// ("`out` is a reserved keyword and cannot be used as an identifier
// (Appendix B.1); rename it") but FOUR follow-on errors followed the USE
// ("expected expression", "expected ';' after return statement", "expected
// expression", "expected expression"). This file produced FIVE error lines.
//
// Post-fix: ONE error — the declaration's own.
module M;
public class C
  public method F(): int
    var out: int := 0;
    // CHECK: :[[@LINE-1]]:{{[0-9]+}}: `out` is a reserved keyword and cannot be used as an identifier
    // CHECK-SAME: (Appendix B.1); rename it
    // CHECK-NOT: expected expression
    // CHECK-NOT: expected ';' after return statement
    return out;
  end F;
end C;
