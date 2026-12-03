// fix #5032 (codegen, LlvmBackend_Exprs.cpp, v0.307): inside a generic
// method's DEAD unspecialized template body (issue #490 — every generic
// method is also emitted once with its type parameter erased to a
// non-pointer placeholder, and that body is never invoked; only the
// per-call-site SPECIALIZED clone runs), a string-interpolation hole whose
// receiver is the erased type parameter (`$"{v.Area()}xy"` where `v: T`)
// used to hit an UNCONDITIONAL #1386 Error, rejecting the whole program
// even though the real, called body never observes the failure. The fix
// gives this site the same three-outcome dispatch #2434/#2491 already use:
// this is the "everything else" (c) branch — degrade to a placeholder value
// and report only a Warning, per issue #2924's "four-way-mirror" discipline.
//
// ⚠ THE SHAPE MOVED (fix #10103, §14.2 / §11.8 / §22.6, v0.361).  This row
// used to pin the (c) branch's text on the DIRECT-interface-bound shape
// (`where T: IShapeN`).  #10103 closed that shape: the erased template now
// lowers a bound-member call to a VALUE (a placeholder of the member's
// declared result), so the interpolation hole no longer degrades and NO
// diagnostic fires for it.  The direct-bound shape's new silence is pinned
// by the #10103 row
// (tests/lit/generic_interface_bound_member_erased_template_no_degrade_10103.bzl),
// and THIS row keeps the (c) branch's TEXT pin on a shape that still
// reaches it.
//
// ⚠ THE SHAPE MOVED AGAIN (fix #10134, §14.2, v0.361).  #10134 taught the
// erased template to walk a TYPE-PARAMETER bound chain to the INTERFACE
// bounds at its end, so `where T: U` with `U: IShapeN` no longer degrades
// either (its silence is pinned by
// tests/lit/generic_tparam_bound_chain_member_no_degrade_10134.bzl).  The
// (c) branch was still reached by a chain that ends in a CLASS bound
// (`where T: U` with `U: ShapeB`, `ShapeB` a class) — #10134's predicate
// admits interface bounds only.
//
// ⚠ THE SHAPE MOVED A THIRD TIME (fix #10172, §14.2, v0.361).  #10172 taught
// the erased template to walk the chain to the CLASS bounds at its end too,
// so the class-bound chain no longer degrades either (its silence is pinned
// by
// tests/lit/generic_tparam_class_bound_chain_member_no_degrade_10172.bzl).
//
// ⇒⇒ THE (c) BRANCH IS STILL REACHABLE — through a PATTERN BINDING.  Every
// member-CALL shape on a TYPE PARAMETER is now closed: the DIRECT interface
// bound (#10103), the interface CHAIN (#10134) and the class CHAIN (#10172)
// each lower their bound-member call to a value.  A `case` type-pattern arm
// over the erased type parameter is a DIFFERENT shape: the arm never matches
// there (the scrutinee is the i32 placeholder), but the arm body is still
// lowered unconditionally to keep the template's IR complete — and the
// binding it introduces (`var q: SqN`) HOLDS the placeholder value, so the
// member call on it has no receiver to dispatch on.  That is the identical
// mechanism the case-arm sibling row pins (the (c) branch's SIBLING sentence:
// tests/lit/case_arm_t_member_dead_template_body_warns_5032.bzl) — here it
// is read through an interpolation hole, so the pinned TEXT below is this
// row's own.
//
// MEASURED: with the member CALL on the type parameter the shape is silent
// (all three rows above pin that silence); with the member CALL on the
// pattern binding the Warning is byte-for-byte the one this row has always
// pinned.
//
// This control pins the new diagnostic text. The gtest sibling
// (tests/codegen/generic_template_tparam_member_5032_test.cpp) owns the
// runtime VALUES on stdout for both this shape and the case-arm sibling fix
// (LlvmBackend_Exprs2.cpp, pinned by the companion
// tests/lit/case_arm_t_member_dead_template_body_warns_5032.bzl); `runAot`
// cannot see diagnostic text on a successful compile (records diagnostics
// only on a compile REJECT), so this file owns the TEXT.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck %s

module M;
public class SqN
  public constructor() end constructor;
  public method Area(): int return 7; end Area;
end SqN;
public static class GN
  public static method Interp<T>(v: T): string
    return (case v of var q: SqN => $"{q.Area()}xy", _ => "z");
  end Interp;
end GN;
public class Program
  public static method Main()
    Console.WriteLine(GN.Interp(new SqN()));
  end Main;
end Program;

// CHECK: :{{[0-9]+}}:{{[0-9]+}}:{{ ?warning: ?}} internal: lowerExpr returned null for interpolated-string expression part (degraded to a placeholder rendering) — #1386
