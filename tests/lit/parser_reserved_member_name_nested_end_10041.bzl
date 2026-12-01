// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #10041's fix-forward (§1.4, Appendix A.4 / B.1, v0.361) — a nested
// `end` closes the construct it opens, not the class body that holds the
// member.
//
// The recovery tracks the nested `end`-terminated constructs, so the `case`
// expression's own `end` closes the case and the declaration ends at its
// own ';': the class body still closes at the class's `end`, and the
// declaration draws ONE diagnostic. (Before the fix the nested `end` closed
// the class body and the declaration drew 8.)
module M;
public class C
  public out := case x when 1 => 2 else 3 end;
  // CHECK: :[[@LINE-1]]:10: `out` is a reserved word and cannot be a field name (§1.4, Appendix B.1); rename it
  // CHECK-NOT: expected member visibility
  // CHECK-NOT: expected 'end'
  public z: int;
end C;
