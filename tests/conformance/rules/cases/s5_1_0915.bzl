//! case: s5_1_0915
//! doc: spec
//! section: 5.1
//! title: a generic body whose phase-2 lambda yields a T cannot return it at a string
//! rule: a type parameter to an interface or class its constraints guarantee
//! cites: 14.5, 14.2
//! expect: reject
//! diagnostic: convert
//! notes: Harvested from rev-m93b (#10159). Rejecting control for the binding's static type.
module Conf;
// trace: a is Array<T>, a[0] is a T, so R := T and the call has type T. Go declares string as its return type; a T converts only to Object and to what its constraints guarantee (5.1), and T has no constraint, so T -> string is not an implicit conversion and the return is rejected.
public class Util
  public static method Wrap2<U, R>(v: U, f: (U) -> R): R
    return f(v);
  end Wrap2;
end Util;

public class Program
  public static method Go<T>(xs: Array<T>): string
    return Util.Wrap2(xs, lambda(a) => a[0]);
  end Go;

end Program;
