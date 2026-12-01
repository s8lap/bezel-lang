// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10015 (§22.3, Appendix A.3 CaseField, v0.361) -- a parameter MODIFIER
// in a choice payload slot is ONE diagnostic AT the modifier.
module M;
public choice F
  A(ref body: int),
  // CHECK: :[[@LINE-1]]:5: `ref` is a parameter modifier and a choice payload field takes no modifier (§22.3, Appendix A.3); drop it
  // CHECK-NOT: reserved word
  // CHECK-NOT: expected ':' after case payload field name
  // CHECK-NOT: expected member visibility
  B;
end F;
