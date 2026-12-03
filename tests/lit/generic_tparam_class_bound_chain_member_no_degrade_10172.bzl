// fix #10172 (codegen, LlvmBackend_Calls2.cpp, §14.2 / §11.8 / §22.6, v0.361):
// a generic body over a TYPE-PARAMETER-bound CHAIN that ends in a CLASS bound
// (`where T: U` with `U: ShapeB` on the enclosing type) lowers each
// bound-member call in its erased template to a value, so neither the
// call-argument position nor the interpolation-hole position reports an
// `internal:` diagnostic.
//
// §14.2 admits a bound naming "another type parameter — of the same
// declaration, or of the enclosing type", and that parameter's own
// constraints put `Area` on `T`'s surface.  A DIRECT class bound is erased to
// a POINTER by #6870 and dispatches for real, but the chain's `T` is still
// the i32 placeholder, so before the fix the bound call reached issue #484's
// non-pointer-receiver guard in `emitMethodCall`: the call-argument position
// STOPPED the compile on the internal #1386 ERROR and the interpolation hole
// degraded with the #5032 warning.  #10103 closed the DIRECT interface bound
// and #10134 the interface CHAIN; this row is the class-CHAIN counterpart.
//
// The placeholder the erased template lowers to stays unobservable: §14.2's
// `where T: SomeClass` arm admits "non-nullable subtypes of `SomeClass` ...
// Class types only", so no PRIMITIVE conforms to the chain's bound, the
// erased `T` (the i32 placeholder) admits no class value, and the
// SPECIALISED body runs and computes the real value.
//
// `runAot` cannot see a warning on a successful compile, so this row owns
// the interpolation half's silence; the gtest sibling
// (tests/codegen/generic_tparam_class_bound_chain_member_erased_template_10172_test.cpp)
// owns the runtime values.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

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
  public static method Take(n: int): int return n; end Take;
  public static method Arg<T>(v: T): int where T: U
    return Take(v.Area());
  end Arg;
  public static method Interp<T>(v: T): string where T: U
    return $"{v.Area()}xy";
  end Interp;
end GN;
public class Program
  public static method Main()
    Console.WriteLine(GN<SqN>.Arg(new SqN()));
    Console.WriteLine(GN<SqN>.Interp(new SqN()));
  end Main;
end Program;

// NODIAG-NOT: internal: lowerExpr returned null for call argument in buildOrderedArgs — #1386
// NODIAG-NOT: internal: lowerExpr returned null for interpolated-string expression part (degraded to a placeholder rendering) — #1386
// NODIAG-NOT: internal:
