//! case: s14_5_8906
//! doc: spec
//! section: 14.5
//! title: an extension method's earlier lambda closes the later lambda's
//!   position
//! rule: A later function-typed argument may use bindings an earlier one
//!   produced.
//! cites: 14.5, 26.5
//! expect: run
//! output: 31
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_extension_inorder). Pins #10073's lambda-inference
//!   order; the fix is on r30-c1. Accepting twin of s14_5_8913 (same method
//!   with the lambdas swapped).
module Conf;
// trace: The extension head int has no type parameter, so R is the method-level parameter and is bound by the first lambda's return (v * 10 : int, v := int from the head). The second lambda's position R is then closed. Two returns g(f(3)): f(3) = 30, g(30) = "31".

extension int
  public method Two<R>(f: (int) -> R, g: (R) -> string): string
    return g(f(this));
  end Two;
end;

public class Program
  public static method Main()
    var n := 3;
    Console.WriteLine(n.Two(lambda(v) => v * 10, lambda(r) => (r + 1).ToString()));
  end Main;
end Program;
