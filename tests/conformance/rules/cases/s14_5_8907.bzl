//! case: s14_5_8907
//! doc: spec
//! section: 14.5
//! title: named arguments are visited in call-site textual order: f written
//!   before g binds R for g
//! rule: Inference runs after arity filtering and named-argument binding
//!   ([§22.5](#sec-optional-parameters-and-named-arguments)) fix the
//!   argument-to-parameter correspondence
//! cites: 14.5, 22.5
//! expect: run
//! output: 31
//! issue: 10073
//! notes: Harvested from the rev-m21 review (corpus-candidates,
//!   lambda_phase2_admit_named_inorder). Pins #10073's lambda-inference
//!   order; the fix is on r30-c1. Verdict rests on the 2026-12-02 ruling
//!   recorded on #10073 (phase 2 is one left-to-right pass; a lambda whose
//!   position is open at its own turn is never revisited), which reads the
//!   quoted sentences; the clarifying sentence in section 14.5 is still
//!   queued for a docs session.
module Conf;
// trace: Argument order is the written order x, f, g. Phase 1: x := 3 binds T := int. Phase 2 visits f (T closed, returns int, binds R := int) and then g (R closed, r: int). Run computes g(f(3)): f(3) = 30, g(30) = "31". Verdict rests on the 2026-12-02 ruling recorded on #10073 (phase 2 is one left-to-right pass; a lambda whose position is open at its own turn is never revisited), which reads the quoted sentences; the clarifying sentence in section 14.5 is still queued for a docs session.

public class G
  public static method Run<T, R>(f: (T) -> R, g: (R) -> string, x: T): string
    return g(f(x));
  end Run;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Run(x := 3, f := lambda(v) => v * 10, g := lambda(r) => (r + 1).ToString()));
  end Main;
end Program;
