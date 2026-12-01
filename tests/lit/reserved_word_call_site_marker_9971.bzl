// RUN: %not %bezelc -c %s 2>&1 | FileCheck %s
//
// fix #9971 (§1.4, Appendix B.1 / A.4, v0.361) — the call-site MARKER keeps
// its reading inside a declaration whose parameter is named `out`: A.4's
// ArgModifiers are `ref | out var? | out using var | scoped`, so `G(out a)` is
// the marker followed by the argument's expression — a LEGAL spelling.
//
// MEASURED pre-fix (on the #9955 tip): the reserved word the declaration
// introduced was read as the NAME in argument position, so the legal marker
// `out a` was read as the name `out` followed by a stray `a`: the call's
// closer was then missing and FIVE follow-on errors followed ("expected ')' to
// close call argument list", "expected ';' …", "expected expression" ×3).
// This file produced SIX error lines.
//
// Post-fix: ONE error — the declaration's own.
module P.X;
public class Program
  public static method F(out: int, ref y: int)
    var a: int := 0;
    G(out a);
    // CHECK: :[[@LINE-3]]:{{[0-9]+}}: `out` is a reserved word and cannot be a parameter name
    // CHECK-SAME: (§1.4, Appendix B.1); rename it
    // CHECK-NOT: expected ')' to close call argument list
    // CHECK-NOT: expected ';'
    // CHECK-NOT: expected expression
  end F;
  public static method G(out x: int)
    x := 1;
  end G;
  public static method Main()
  end Main;
end Program;
