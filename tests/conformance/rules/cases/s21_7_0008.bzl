//! case: s21_7_0008
//! doc: spec
//! section: 21.7
//! title: a one-arm trailing try/catch whose body and arm exit needs no trailing return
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
//! expect: accept
//! notes: Harvested from the #2341 review (rev-n09's s21_7_0008). The single-
//!   arm form of s21_7_0006: the clause turns on the `try` body and EVERY
//!   `catch` arm exiting, and with one arm that is the same test.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The callable ends with a `try`/`catch` whose body returns and whose
// one catch arm returns, so no path through the compound statement completes
// normally and no trailing `return` is required.

public class Program
  public static method F(): int
    try
      return 1;
    catch
      ArgumentException => return 2;
    end try;
  end F;
end Program;
