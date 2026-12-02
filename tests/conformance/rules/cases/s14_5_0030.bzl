//! case: s14_5_0030
//! doc: spec
//! section: 14.5
//! title: a callee parameter V that no argument binds leaves the lambda's parameters open
//! rule: if every parameter position of the lambda is then closed, the lambda's parameters take those types
//! cites: 14.5
//! expect: reject
//! diagnostic: cannot infer
//! notes: Harvested from rev-m93b (#10159). Rejecting boundary: closure needs every position.
module Conf;
// trace: Three<U,V,R>(u: U, f: (U, V) -> R): phase 1 binds U := Array<T>; V appears only in f's parameter list and in no ordinary argument, so the lambda's second parameter position stays open: the lambda's parameters take no types and R is not bound, a cannot-infer failure (14.5 failure diagnostics).
public class Util
  public static method Wrap2<U, R>(v: U, f: (U) -> R): R
    return f(v);
  end Wrap2;

  public static method Three<U, V, R>(u: U, f: (U, V) -> R): R
    return f(u, default(V));
  end Three;
end Util;

public class Program
  public static method Go<T>(xs: Array<T>): T
    return Util.Three(xs, lambda(a, b) => a[0]);
  end Go;

end Program;
