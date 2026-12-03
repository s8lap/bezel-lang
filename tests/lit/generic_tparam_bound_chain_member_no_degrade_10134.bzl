// fix #10134 (codegen, LlvmBackend_Calls2.cpp, §14.2 / §11.8 / §22.6, v0.361):
// a generic body over a TYPE-PARAMETER-bound CHAIN (`where T: U` with
// `U: IShapeN` on the enclosing type) lowers each bound-member call in its
// erased template to a value, so neither the call-argument position nor the
// interpolation-hole position reports an `internal:` diagnostic.
//
// §14.2 admits a bound naming "another type parameter — of the same
// declaration, or of the enclosing type", and that parameter's own
// constraints put `Area` on `T`'s surface.  Before the fix the erased
// template's `T` was the i32 placeholder with no receiver to dispatch on:
// the call-argument position STOPPED the compile on the internal #1386
// ERROR and the interpolation hole degraded with the #5032 warning.  #10103
// closed the DIRECT interface bound; this row is its chain counterpart.
//
// `runAot` cannot see a warning on a successful compile, so this row owns
// the interpolation half's silence; the gtest sibling
// (tests/codegen/generic_tparam_bound_chain_member_erased_template_10134_test.cpp)
// owns the runtime values.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=NODIAG --allow-empty %s

module M;
public interface IShapeN
  method Area(): int;
end IShapeN;
public class SqN: IShapeN
  public constructor() end constructor;
  public method Area(): int return 7; end Area;
end SqN;
public static class GN<U> where U: IShapeN
  public static method Take(n: int): int
    return n;
  end Take;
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
