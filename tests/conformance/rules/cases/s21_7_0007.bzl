//! case: s21_7_0007
//! doc: spec
//! section: 21.7
//! title: a two-arm trailing try/catch with one falling-through catch arm is rejected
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
//! notes: Harvested from the #2341 review (r44-n09-parser-lit's s21_7_0007).
//!   The rejecting twin of s21_7_0006: the second arm falls through, so one
//!   path through the compound statement completes normally and the every-exit-
//!   path rule is not satisfied.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The second catch arm's body is a `do … end` block that neither returns
// nor throws, so a path through the compound statement completes normally.
// §21.7's compound-statement clause is therefore not satisfied and the
// callable needs a trailing `return`, which it does not have.

public class Program
  public static method F(): int
    try
      return 1;
    catch
      ArgumentException => do return 2; end,
      InvalidOperationException => do var z: int := 5; end
    end try;
  end F;
end Program;
