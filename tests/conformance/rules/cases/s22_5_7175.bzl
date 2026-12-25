//! case: s22_5_7175
//! doc: spec
//! section: 22.5
//! title: a parameter default value's untaken branch contributes no constant-evaluation fault
//! rule: be a literal, constant, or `default(T)` … an operand that would not be
//!   evaluated at run time is not evaluated at compile time and contributes no fault
//!   … only the selected branch is evaluated
//! cites: 22.5, 17.14, 20
//! expect: run
//! stdout: 6
//! issue: 11445
//! notes: Harvested from the #11445 review's corpus-candidates
//!   (s17_14_11445_default_value_untaken_branch). A default-value expression
//!   may be a constant, and the `if` expression is one (§17.14), so the
//!   default is admitted; the branch the condition does not select is not
//!   evaluated at compile time, so its division by zero contributes no
//!   fault, and the selected branch's value is the default the call receives.
module Conf;
import System;

public class Program
  public static method Take(x: int := (if true then 6 else 5 / 0)): int
    Console.WriteLine(x);
    return 0;
  end Take;
  public static method Main(): int
    return Take();
  end Main;
end Program;
