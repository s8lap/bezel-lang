//! case: s14_5_8918
//! doc: spec
//! section: 14.5
//! title: a generic method's recursive call that writes the lambda before
//!   the one that binds R is rejected
//! rule: If a lambda's parameter positions are still open after this phase,
//!   inference fails: annotate the lambda's parameters or supply explicit
//!   type arguments.
//! cites: 14.5, 27.4
//! expect: reject
//! diagnostic: still open
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_reject_recursion_open). Pins #10073's lambda-inference
//!   order; the fix is on r30-c1. Accepting twin: s14_5_8910 (in-order
//!   recursion). Main's call uses an explicit type list so the recursive
//!   call is the single error site. Verdict rests on the 2026-12-02 ruling
//!   recorded on #10073 (phase 2 is one left-to-right pass; a lambda whose
//!   position is open at its own turn is never revisited), which reads the
//!   quoted sentences; the clarifying sentence in section 14.5 is still
//!   queued for a docs session.
module Conf;
// trace: The recursive call has x : Run's T, binding the callee's T only; the callee's R has no binding when the first lambda's turn arrives (the second lambda would bind it later). One error at r in the recursive call. The call in Main supplies a full explicit list, so no inference runs there (quoted sentence of section 14.5) and it is admitted. Verdict rests on the 2026-12-02 ruling recorded on #10073 (phase 2 is one left-to-right pass; a lambda whose position is open at its own turn is never revisited), which reads the quoted sentences; the clarifying sentence in section 14.5 is still queued for a docs session.

public class G
  public static method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T, n: int): string
    if n = 0 then
      return g(f(x));
    end if;
    return Run(lambda(r) => "k", lambda(v) => f(v), x, n - 1);
  end Run;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Run<int, int>(lambda(r) => "z", lambda(v) => v * 10, 3, 2));
  end Main;
end Program;
