//! case: s14_5_9709
//! doc: spec
//! section: 14.5
//! title: a lone generic method whose lambda parameter stays open after phase 2 is rejected
//! rule: If a lambda's parameter positions are still open after this phase, inference ... fails: annotate
//!   the lambda's parameters or supply explicit type arguments.
//! cites: 14.5
//! expect: reject
//! diagnostic: annotate the lambda
//! notes: Harvested from rev-m114 (c09; review of r45-m114-lambda-infer-xmod-open, #10483 #10487). Reject
//!   twin of the s14_5_9701 drop-out: with no closed overload to fall to, the failed candidate leaves
//!   no applicable candidate. Accepting twin (checked, not committed): the same program with
//!   `lambda(r: int)` binds R := int in phase 1 and compiles.
module Conf;
// trace: Only one candidate. Phase 1 binds T := int from `3` and nothing for R (the first lambda's parameter is unannotated). Phase 2 takes g first: its parameter position R is still free, so inference fails (§14.5: annotate the lambda's parameters or supply explicit type arguments); with the candidate dropped the call has no applicable candidate: compile error at the call.
public class G
  public static method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
    return "open:" + g(f(x));
  end Run;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Run(lambda(r) => r.ToString(), lambda(v) => v * 10, 3));
    return 0;
  end Main;
end Program;
