//! case: s37_8_6609
//! doc: spec
//! section: 37.8
//! title: a string read out of a slot outlives the array it was read from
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
//! stdout: alpha
module Conf;
// trace: The string read out of the slot is a live location of its own; the array dies with First, but the string it referred to is still referred to by the returned value, so the caller prints "alpha".

public class Program
  public static method First(): string
    var v: [2]string := [$"alpha", "beta"];
    return v[0];
  end First;
  public static method Main()
    var x := First();
    Console.WriteLine(x);
  end Main;
end Program;
