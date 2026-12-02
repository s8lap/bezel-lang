// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10148 (§11.8, Appendix A.4, v0.361) — a malformed INTERFACE member is
// ONE mistake and owes ONE report, not one per token.
module M;
public interface I
  q int;
  // CHECK: :[[@LINE-1]]:3: expected 'method', 'property', 'event'
  // CHECK-SAME: in interface body
  // CHECK-NOT: in interface body
end I;
