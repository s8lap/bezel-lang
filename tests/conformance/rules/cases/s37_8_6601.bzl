//! case: s37_8_6601
//! doc: spec
//! section: 37.8
//! title: a captured inline-array parameter's slot still holds the string the closure reads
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
// trace: Cap's parameter a is a live location (a parameter of a running activation) and the closure captures it; the array's slot 0 still refers to the string "alpha" while the closure reads it, so f() prints alpha.

public class Program
  public static method Cap(a: [2]string): () -> string => lambda(): string => a[0];
  public static method Main()
    var f := Cap([$"alpha", "beta"]);
    Console.WriteLine(f());
  end Main;
end Program;
