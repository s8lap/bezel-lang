//! case: s14_5_8916
//! doc: spec
//! section: 14.5
//! title: the rejection fires at the inner call's lambda only; the outer
//!   in-order call is admitted
//! rule: If a lambda's parameter positions are still open after this phase,
//!   inference fails: annotate the lambda's parameters or supply explicit
//!   type arguments.
//! cites: 14.5, 27.4
//! expect: reject
//! diagnostic: still open
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_reject_nested_inner). Pins #10073's lambda-inference
//!   order; the fix is on r30-c1. The outer call is the accepting control.
//!   Verdict rests on the 2026-12-02 ruling recorded on #10073 (phase 2 is
//!   one left-to-right pass; a lambda whose position is open at its own
//!   turn is never revisited), which reads the quoted sentences; the
//!   clarifying sentence in section 14.5 is still queued for a docs
//!   session.
module Conf;
// trace: The outer Run call is in order: x := 3 binds T := int, the first lambda binds R := int, so the second lambda's r : int. Its body is the inner Rev call, with x := r (T := int) and its first lambda q written before the lambda that binds Rev's R: q's position is still open at its turn, one error at q. The outer call is the in-program accepting control. Verdict rests on the 2026-12-02 ruling recorded on #10073 (phase 2 is one left-to-right pass; a lambda whose position is open at its own turn is never revisited), which reads the quoted sentences; the clarifying sentence in section 14.5 is still queued for a docs session.

public class G
  public static method Run<T, R>(f: (T) -> R, g: (R) -> string, x: T): string
    return g(f(x));
  end Run;
  public static method Rev<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
    return g(f(x));
  end Rev;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Run(lambda(v) => v * 10, lambda(r) => G.Rev(lambda(q) => q.ToString(), lambda(w) => w + 1, r), 3));
  end Main;
end Program;
