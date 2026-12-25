//! case: s37_8_6606
//! doc: spec
//! section: 37.8
//! title: a slot still refers to the string the source local held before it was assigned again
//! rule: Whatever the mechanism, a runtime-managed value is not
//!   reclaimed while any live location refers to it — a local in
//!   scope, a parameter of a running activation, a field of an
//!   instance not yet disposed, a slot of a collection of either
//!   family or of an inline array whose holder has not released
//!   it, a capture, a frame-resident binding, a temporary before
//!   its [K8](#sec-kernel-k8) boundary, or a static — whatever
//!   that location's declared type.
//! cites: 37.8, 15.1
//! expect: run
//! stdout: alpha
module Conf;
// trace: The array's slot 0 refers to the string the local s held when the array was built; the later assignment gives the local a new string, not the slot, so v[0] is "alpha".

public class Program
  public static method Main()
    var s := $"alpha";
    var v: [2]string := [s, "beta"];
    s := "gamma";
    Console.WriteLine(v[0]);
  end Main;
end Program;
