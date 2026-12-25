//! case: s17_14_7133
//! doc: spec
//! section: 17.14
//! title: an untaken if-expression branch's out-of-domain shift count contributes no fault
//! rule: an operand that would not be evaluated at run time is not evaluated at compile time and contributes no fault
//! cites: 17.14, 20, 6.5
//! expect: run
//! stdout: 0
//! issue: 11445
//! notes: Harvested from the #11445 review's corpus-candidates
//!   (s17_14_11445_untaken_branch_shift). The count 64 is outside the int
//!   width's domain (§6.5), but the branch that carries it is not the
//!   selected one, so the count is not evaluated at compile time and
//!   contributes no fault; the constant holds the selected branch's value 0.
//!   The corpus's own search for this sentence ("an operand that would not
//!   be evaluated at run time is not evaluated at compile time") found the
//!   rows s17_14_0015 (an untaken branch carrying an overflow) and
//!   s17_14_0016 (a short-circuited boolean operand); this row is the
//!   shift-count shape neither of them carries.
module Conf;
import System;

public class Program
  public static method Main(): int
    const C: int := (if true then 0 else 1 << 64);
    Console.WriteLine(C);
    return 0;
  end Main;
end Program;
