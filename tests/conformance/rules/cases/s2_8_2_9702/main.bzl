//! case: s2_8_2_9702
//! doc: spec
//! section: 2.8.2
//! title: an imported generic whose first lambda parameter stays open is rejected as in one module
//! rule: Cross-module use of a public generic is not restricted relative to same-module use. ... If a
//!   lambda's parameter positions are still open after this phase, inference ... fails: annotate the
//!   lambda's parameters or supply explicit type arguments.
//! cites: 2.8.2, 14.5
//! expect: reject
//! diagnostic: annotate the lambda
//! notes: Harvested from rev-m114 (c12; review of r45-m114-lambda-infer-xmod-open, #10483 #10487). Reject
//!   twin of s2_8_2_9701 (the same module's Fwd, with the lambdas in parameter order, is the
//!   accepting twin there). Same-module spelling is s14_5_9709.
module App;
// trace: Rev<T, R>(g: (R) -> string, f: (T) -> R, x: T) from Lib. Phase 1 binds T := int from `3`. Phase 2 takes the first lambda (g): R is free, so its parameter position is open and inference fails (§14.5); cross-module use is not restricted relative to same-module use (§2.8.2), and the same-module call is rejected (s14_5_9709), so the call has no applicable candidate: compile error.
import Lib;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Rev(lambda(r) => (r + 1).ToString(), lambda(v) => v * 10, 3));
    return 0;
  end Main;
end Program;
