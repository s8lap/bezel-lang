//! case: s14_5_8913
//! doc: spec
//! section: 14.5
//! title: an extension method's lambda written before the lambda that binds
//!   R is rejected
//! rule: If a lambda's parameter positions are still open after this phase,
//!   inference fails: annotate the lambda's parameters or supply explicit
//!   type arguments.
//! cites: 14.5, 27.4
//! expect: reject
//! diagnostic: still open
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_reject_extension_reverse). Pins #10073's
//!   lambda-inference order; the fix is on r30-c1. Accepting twin:
//!   s14_5_8906. Verdict rests on the 2026-12-02 ruling recorded on #10073
//!   (phase 2 is one left-to-right pass; a lambda whose position is open at
//!   its own turn is never revisited), which reads the quoted sentences;
//!   the clarifying sentence in section 14.5 is still queued for a docs
//!   session.
module Conf;
// trace: The extension head int binds nothing for R. At the first lambda's turn R has no binding (the second lambda, which would bind it, is visited later), so r's position is still open: one error at the first lambda's parameter. The second lambda is fine (position int). Verdict rests on the 2026-12-02 ruling recorded on #10073 (phase 2 is one left-to-right pass; a lambda whose position is open at its own turn is never revisited), which reads the quoted sentences; the clarifying sentence in section 14.5 is still queued for a docs session.

extension int
  public method Two<R>(g: (R) -> string, f: (int) -> R): string
    return g(f(this));
  end Two;
end;

public class Program
  public static method Main()
    var n := 3;
    Console.WriteLine(n.Two(lambda(r) => (r + 1).ToString(), lambda(v) => v * 10));
  end Main;
end Program;
