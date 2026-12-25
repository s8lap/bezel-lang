//! case: s37_8_6614
//! doc: spec
//! section: 37.8
//! title: a choice built from a parameter under another type-parameter name may be lent to a call
//! rule: Whatever the mechanism, a runtime-managed value is not
//!   reclaimed while any live location refers to it — a local in
//!   scope, a parameter of a running activation, a field of an
//!   instance not yet disposed, a slot of a collection of either
//!   family or of an inline array whose holder has not released
//!   it, a capture, a frame-resident binding, a temporary before
//!   its [K8](#sec-kernel-k8) boundary, or a static — whatever
//!   that location's declared type.
//! cites: 37.8, 35.3, 36.6
//! expect: run
//! stdout: q
//! issue: 11170
module Conf;
// trace: The choice G<U>.A(x) is built from the parameter x, a live location of the running activation; the call borrows the choice, whose payload still refers to the caller's string, so the program prints q.

public choice G<T>
  A(X: T),
  None;
end G;

public class F
  public static method Sh<Q>(c: G<Q>): string => (case c of A(a) => $"{a}", None => "n");
  public static method Mk<U>(x: U): string => Sh<U>(G<U>.A(x));
end F;

public class Program
  public static method Main()
    Console.WriteLine(F.Mk<string>("q"));
  end Main;
end Program;
