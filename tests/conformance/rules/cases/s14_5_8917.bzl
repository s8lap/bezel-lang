//! case: s14_5_8917
//! doc: spec
//! section: 14.5
//! title: arity filtering leaves one overload, and its lambda written
//!   before the R binder is rejected
//! rule: If a lambda's parameter positions are still open after this phase,
//!   inference fails: annotate the lambda's parameters or supply explicit
//!   type arguments.
//! cites: 14.5, 22.6
//! expect: reject
//! diagnostic: still open
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_reject_overload_by_arity). Pins #10073's
//!   lambda-inference order; the fix is on r30-c1. The first call is the
//!   accepting control. Verdict rests on the 2026-12-02 ruling recorded on
//!   #10073 (phase 2 is one left-to-right pass; a lambda whose position is
//!   open at its own turn is never revisited), which reads the quoted
//!   sentences; the clarifying sentence in section 14.5 is still queued for
//!   a docs session.
module Conf;
// trace: Inference runs after arity filtering (the quoted sentence's neighbour in section 14.5: 'Inference runs after arity filtering and named-argument binding'). The first call has three arguments, so only the first overload applies, and it is in order (admitted, the in-program control). The second call has four arguments, so only the second overload applies; its first lambda's R has no binding at its turn: one error at that lambda's parameter r. Verdict rests on the 2026-12-02 ruling recorded on #10073 (phase 2 is one left-to-right pass; a lambda whose position is open at its own turn is never revisited), which reads the quoted sentences; the clarifying sentence in section 14.5 is still queued for a docs session.

public class G
  public static method Run<T, R>(f: (T) -> R, g: (R) -> string, x: T): string
    return "fwd:" + g(f(x));
  end Run;
  public static method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T, y: int): string
    return "rev:" + g(f(x));
  end Run;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Run(lambda(v) => v * 10, lambda(r) => r.ToString(), 3));
    Console.WriteLine(G.Run(lambda(r) => r.ToString(), lambda(v) => v * 10, 3, 0));
  end Main;
end Program;
