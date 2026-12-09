//! case: s14_5_8914
//! doc: spec
//! section: 14.5
//! title: a lambda parameter position that merely mentions an unbound R
//!   (Box<R>) is open
//! rule: If a lambda's parameter positions are still open after this phase,
//!   inference fails: annotate the lambda's parameters or supply explicit
//!   type arguments.
//! cites: 14.5, 27.4
//! expect: reject
//! diagnostic: still open
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_reject_generic_arg_position). Pins #10073's
//!   lambda-inference order; the fix is on r30-c1. Accepting twin:
//!   s14_5_8915. Verdict rests on the 2026-12-02 ruling recorded on #10073
//!   (phase 2 is one left-to-right pass; a lambda whose position is open at
//!   its own turn is never revisited), which reads the quoted sentences;
//!   the clarifying sentence in section 14.5 is still queued for a docs
//!   session.
module Conf;
// trace: x := 3 binds T := int; R has no binding at the first lambda's turn, and its parameter position Box<R> mentions the free R, so it is not closed: one error at the first lambda's parameter b. Verdict rests on the 2026-12-02 ruling recorded on #10073 (phase 2 is one left-to-right pass; a lambda whose position is open at its own turn is never revisited), which reads the quoted sentences; the clarifying sentence in section 14.5 is still queued for a docs session.

public class Box<R>
  public val: R;
  public constructor(v: R)
    this.val := v;
  end constructor;
end Box;

public class G
  public static method Run<T, R>(g: (Box<R>) -> string, f: (T) -> R, x: T): string
    var b := new Box<R>(f(x));
    return g(b);
  end Run;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Run(lambda(b) => b.val.ToString(), lambda(v) => v * 10, 3));
  end Main;
end Program;
