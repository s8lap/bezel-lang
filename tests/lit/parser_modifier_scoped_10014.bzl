// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10014 (§22.3, Appendix A.3 ParamModifiers / B.2, v0.361) -- the
// contextual modifier `scoped` in a positional-field slot is ONE diagnostic
// AT the modifier.
module M;
record R(
  scoped x: int
  // CHECK: :[[@LINE-1]]:3: `scoped` is a parameter modifier and a positional field takes no modifier (§22.3, Appendix A.3); drop it
  // CHECK-NOT: expected ':' after positional field name
  // CHECK-NOT: expected member visibility
);
