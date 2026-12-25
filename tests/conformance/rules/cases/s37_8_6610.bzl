//! case: s37_8_6610
//! doc: spec
//! section: 37.8
//! title: the string read out of a slot outlives the array when a field refers to it
//! rule: Whatever the mechanism, a runtime-managed value is not
//!   reclaimed while any live location refers to it — a local in
//!   scope, a parameter of a running activation, a field of an
//!   instance not yet disposed, a slot of a collection of either
//!   family or of an inline array whose holder has not released
//!   it, a capture, a frame-resident binding, a temporary before
//!   its [K8](#sec-kernel-k8) boundary, or a static — whatever
//!   that location's declared type.
//! cites: 37.8, 9.4
//! expect: run
//! stdout: alpha
module Conf;
// trace: The string read out of the slot is assigned into the field h.X, which is then a live location referring to it; the array is gone, the string is not, so h.X is "alpha".

public class H
  public X: string;
  public constructor(x: string) X := x; end constructor;
end H;

public class Program
  public static method Put(h: H)
    var v: [2]string := [$"alpha", "beta"];
    h.X := v[0];
  end Put;
  public static method Main()
    var h := new H("z");
    Put(h);
    Console.WriteLine(h.X);
  end Main;
end Program;
