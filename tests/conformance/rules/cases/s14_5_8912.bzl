//! case: s14_5_8912
//! doc: spec
//! section: 14.5
//! title: a caller's own R does not bind the callee's R, so the lambda
//!   written before the binder is rejected
//! rule: If a lambda's parameter positions are still open after this phase,
//!   inference fails: annotate the lambda's parameters or supply explicit
//!   type arguments.
//! cites: 14.5, 27.4
//! expect: reject
//! diagnostic: still open
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_reject_collision_but_open). Pins #10073's
//!   lambda-inference order; the fix is on r30-c1. Accepting twin:
//!   s14_5_8908. Verdict rests on the 2026-12-02 ruling recorded on #10073
//!   (phase 2 is one left-to-right pass; a lambda whose position is open at
//!   its own turn is never revisited), which reads the quoted sentences;
//!   the clarifying sentence in section 14.5 is still queued for a docs
//!   session.
module Conf;
// trace: In Outer, x : Outer's T binds Run's T only. No argument binds Run's R before the first lambda's turn (the caller's R is a different type parameter that merely shares the name, and the second lambda's return is visited later), so r's position is still open at its turn: one error at the first lambda's parameter. The second lambda (T closed) and the call in Main (annotated lambda) are fine. Verdict rests on the 2026-12-02 ruling recorded on #10073 (phase 2 is one left-to-right pass; a lambda whose position is open at its own turn is never revisited), which reads the quoted sentences; the clarifying sentence in section 14.5 is still queued for a docs session.

public class G
  public static method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
    return g(f(x));
  end Run;
  public static method Outer<T, R>(f: (T) -> R, x: T): string
    return Run(lambda(r) => "k", lambda(v) => f(v), x);
  end Outer;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Outer(lambda(v: int) => v + 1, 3));
  end Main;
end Program;
