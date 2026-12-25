//! case: s37_8_6608
//! doc: spec
//! section: 37.8
//! title: a slot written from a parameter keeps the string the caller passed
//! rule: Whatever the mechanism, a runtime-managed value is not
//!   reclaimed while any live location refers to it — a local in
//!   scope, a parameter of a running activation, a field of an
//!   instance not yet disposed, a slot of a collection of either
//!   family or of an inline array whose holder has not released
//!   it, a capture, a frame-resident binding, a temporary before
//!   its [K8](#sec-kernel-k8) boundary, or a static — whatever
//!   that location's declared type.
//! cites: 37.8, 15.1, 22.3
//! expect: run
//! stdout: alpha
module Conf;
// trace: The parameter p is a live location of the running activation; the slot refers to the caller's string, so P returns "alpha".

public class Program
  public static method P(p: string): string
    var v: [2]string := [p, p];
    return v[0];
  end P;
  public static method Main()
    Console.WriteLine(P($"alpha"));
  end Main;
end Program;
