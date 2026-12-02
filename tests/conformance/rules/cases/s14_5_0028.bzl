//! case: s14_5_0028
//! doc: spec
//! section: 14.5
//! title: a phase-2 lambda in a generic body cannot add values of an unconstrained T
//! rule: A generic type parameter declares no operators of its own
//! cites: 14.5, 25.2
//! expect: reject
//! diagnostic: operator
//! notes: Harvested from rev-m93b (#10159). Rejecting control: the binding must be typed, not erased to a permissive type.
module Conf;
// trace: Phase 2 types a as Array<T>, so a[0] and a[1] have the unconstrained static type T. T declares no operators and has no INumber constraint, so + has no candidate and the body is rejected, whatever Go is later instantiated at. The admitting twin s14_5_0025 shows the same call shape without an operator.
public class Util
  public static method Wrap2<U, R>(v: U, f: (U) -> R): R
    return f(v);
  end Wrap2;
end Util;

public class Program
  public static method Go<T>(xs: Array<T>): T
    return Util.Wrap2(xs, lambda(a) => a[0] + a[1]);
  end Go;

end Program;
