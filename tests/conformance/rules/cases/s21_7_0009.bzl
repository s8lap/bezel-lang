//! case: s21_7_0009
//! doc: spec
//! section: 21.7
//! title: a one-arm trailing try/catch whose catch arm falls through is rejected
//! rule: **Compound statements carry no special grant.** A callable may equally end
//!   with an `if`/`elif`/`else`, a `try`/`catch`/`finally`, or any other
//!   compound statement: a compound statement satisfies the every-exit-path
//!   rule by ordinary reachability over its completion edges — it counts as
//!   exiting on every path exactly when no path through it completes normally
//!   (an `if` chain exits when it has an `else` and every branch exits; a `try`
//!   exits when its `finally` block exits on every path — which only a `throw`
//!   or a non-terminating path can realize, `return` being rejected in a
//!   `finally` (below) — or when the `try` body and every `catch` arm do).
//! cites: 21.7
//! expect: reject
//! diagnostic: does not return a value on every path
//! notes: Harvested from the #2341 review (rev-n09's s21_7_0009). The
//!   rejecting twin of s21_7_0008, with the arm body a bare statement rather
//!   than a `do … end` block.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The catch arm's body is a bare statement that neither returns nor
// throws, so a path through the compound statement completes normally and the
// every-exit-path rule is not satisfied. The callable needs a trailing
// `return`, which it does not have.

public class Program
  public static method F(): int
    try
      return 1;
    catch
      ArgumentException => var z: int := 5;
    end try;
  end F;
end Program;
