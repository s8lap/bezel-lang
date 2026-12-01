// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10041's fix-forward (§1.4, Appendix A.4 / B.1, v0.361) — the
// reserved-word recovery must stop only at a token that CANNOT occur inside a
// field's type or initializer.
//
// `async` is a member modifier, but it also opens an async lambda in an
// initializer, so it is not the next member's start: the recovery owns the
// whole tail, the declaration ends at its own ';', and it draws ONE
// diagnostic. (Before the fix the scan stopped at the `async` and the
// declaration drew 12.)
module M;
public class C
  public out := async lambda(x: int): int => x;
  // CHECK: :[[@LINE-1]]:10: `out` is a reserved word and cannot be a field name (§1.4, Appendix B.1); rename it
  // CHECK-NOT: expected member visibility
  // CHECK-NOT: expected 'end'
  public z: int;
end C;
