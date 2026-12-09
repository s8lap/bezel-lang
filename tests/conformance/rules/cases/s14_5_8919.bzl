//! case: s14_5_8919
//! doc: spec
//! section: 14.5
//! title: a two-parameter lambda is rejected when only one of its two
//!   positions is closed
//! rule: If a lambda's parameter positions are still open after this phase,
//!   inference fails: annotate the lambda's parameters or supply explicit
//!   type arguments.
//! cites: 14.5, 27.4
//! expect: reject
//! diagnostic: still open
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_reject_two_param_lambda). Pins #10073's lambda-inference
//!   order; the fix is on r30-c1. Accepting twin: s14_5_8920. Verdict rests
//!   on the 2026-12-02 ruling recorded on #10073 (phase 2 is one
//!   left-to-right pass; a lambda whose position is open at its own turn is
//!   never revisited), which reads the quoted sentences; the clarifying
//!   sentence in section 14.5 is still queued for a docs session.
module Conf;
// trace: x := 3 binds T := int, so the first position of (T, R) is closed, but R has no binding at the lambda's turn, so its second position is open and the lambda cannot be typed: one error at the first lambda's parameter list. Verdict rests on the 2026-12-02 ruling recorded on #10073 (phase 2 is one left-to-right pass; a lambda whose position is open at its own turn is never revisited), which reads the quoted sentences; the clarifying sentence in section 14.5 is still queued for a docs session.

public class G
  public static method Run<T, R>(g: (T, R) -> string, f: (T) -> R, x: T): string
    return g(x, f(x));
  end Run;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Run(lambda(t, r) => (t + r).ToString(), lambda(v) => v * 10, 3));
  end Main;
end Program;
