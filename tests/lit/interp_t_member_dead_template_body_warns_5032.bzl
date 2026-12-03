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
// The (c) branch is still REACHABLE because §14.2 admits a bound that names
// ANOTHER TYPE PARAMETER ("another type parameter — of the same
// declaration, or of the enclosing type"), and it is that bound's own
// constraints that put `Area` on `T`'s surface.  So `where T: U` with
// `U: IShapeN` (on the ENCLOSING type) is a bound CHAIN: the erased
// template's `T` is still the i32 placeholder, `v.Area()` still has no
// receiver to dispatch on, and the interpolation-part site still takes the
// (c) branch — the Warning below is the one #5032 introduced, unchanged in
// wording and severity.
//
// MEASURED: with the DIRECT bound the shape is silent (#10103's row pins
// it); with the TYPE-PARAMETER bound the Warning is byte-for-byte the one
// this row has always pinned.
//
// ⚠ THE SHAPE MOVED AGAIN (fix #10134, §14.2, v0.361).  #10134 taught the
// erased template to walk a TYPE-PARAMETER bound chain to the INTERFACE
// bounds at its end, so `where T: U` with `U: IShapeN` no longer degrades
// either (its silence is pinned by
// tests/lit/generic_tparam_bound_chain_member_no_degrade_10134.bzl).  The
// (c) branch is still reached by a chain that ends in a CLASS bound
// (`where T: U` with `U: ShapeB`, `ShapeB` a class): #10134's predicate
// admits interface bounds only, and the class-bound chain's erased `T` is
// still the i32 placeholder, so `v.Area()` still has no receiver to dispatch
// on (tracked as #10172).  The pinned TEXT below is byte-for-byte unchanged.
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
public class ShapeB
  public constructor() end constructor;
  public virtual method Area(): int return 1; end Area;
end ShapeB;
public class SqN: ShapeB
  public constructor() end constructor;
  public override method Area(): int return 7; end Area;
end SqN;
public static class GN<U> where U: ShapeB
  public static method Interp<T>(v: T): string where T: U
    return $"{v.Area()}xy";
  end Interp;
end GN;
public class Program
  public static method Main()
    Console.WriteLine(GN<SqN>.Interp(new SqN()));
  end Main;
end Program;

// CHECK: :{{[0-9]+}}:{{[0-9]+}}:{{ ?warning: ?}} internal: lowerExpr returned null for interpolated-string expression part (degraded to a placeholder rendering) — #1386
