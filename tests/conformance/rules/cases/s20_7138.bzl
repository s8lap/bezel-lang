//! case: s20_7138
//! doc: spec
//! section: 20
//! title: at run time an untaken if-expression branch's overflow does not run
//! rule: Conditions are evaluated in textual order; the first `true` condition selects its
//!   branch, the `else` branch is selected when none holds, and only the selected
//!   branch is evaluated
//! cites: 20, 6.1
//! expect: run
//! stdout: 0
//! issue: 11445
//! notes: Harvested from the #11445 review's corpus-candidates
//!   (s17_14_11445_runtime_context_untaken_shift, at the addition). The
//!   expression here is NOT a constant expression — it is a run-time `if`
//!   expression — so §17.14 is not what decides this row; §20's Evaluation
//!   is: only the selected branch is evaluated, so the `else` branch's
//!   `y + 2147483647`, whose result is not representable in the result type
//!   (§6.1), never runs and raises no OverflowException. The count is a
//!   run-time value, so the compiler cannot decide the fault where it is
//!   written.
module Conf;
import System;

public class Program
  public static method Main(): int
    var y: int := 5;
    var x: int := (if true then 0 else y + 2147483647);
    Console.WriteLine(x);
    return 0;
  end Main;
end Program;
