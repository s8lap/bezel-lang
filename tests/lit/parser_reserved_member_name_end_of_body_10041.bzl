// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10041 (§1.4, Appendix A.4 / B.1, v0.361) — #10025's skip-to-';'
// recovery after a reserved word in a member-name slot still cascaded at
// end-of-body: the skip stopped at the body's `end`, but the member loop's
// own recovery stepped over that `end`, so the closing keyword was eaten and
// the cascade ran on through the end label to end of file.
//
// ONE diagnostic at the reserved word — the "one diagnostic" guarantee of
// #10025 now holds at end-of-body too.
module M;
public class C
  public out := 1
  // CHECK: :[[@LINE-1]]:10: `out` is a reserved word and cannot be a field name (§1.4, Appendix B.1); rename it
  // CHECK-NOT: expected member visibility
  // CHECK-NOT: expected 'end'
end C;
