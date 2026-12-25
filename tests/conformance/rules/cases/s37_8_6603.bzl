//! case: s37_8_6603
//! doc: spec
//! section: 37.8
//! title: a slot read out of a call result holds the string the callee put there
//! rule: Whatever the mechanism, a runtime-managed value is not
//!   reclaimed while any live location refers to it — a local in
//!   scope, a parameter of a running activation, a field of an
//!   instance not yet disposed, a slot of a collection of either
//!   family or of an inline array whose holder has not released
//!   it, a capture, a frame-resident binding, a temporary before
//!   its [K8](#sec-kernel-k8) boundary, or a static — whatever
//!   that location's declared type.
//! cites: 37.8, 15.1.2
//! expect: run
//! stdout: a1
module Conf;
// trace: Mk(1) returns the array ["a1","b1"]; the index read is a slot read of that array, and the string read out of the slot is "a1".

public class Program
  public static method Mk(k: int): [2]string
    return [$"a{k}", $"b{k}"];
  end Mk;
  public static method Main()
    var s := Mk(1)[0];
    Console.WriteLine(s);
  end Main;
end Program;
