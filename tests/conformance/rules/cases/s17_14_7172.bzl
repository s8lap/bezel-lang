//! case: s17_14_7172
//! doc: spec
//! section: 17.14
//! title: the SELECTED branch's out-of-domain shift count is a compile error
//! rule: a shift count outside the §6.5 domain — is a compile error at the constant
//!   expression, never a deferred runtime fault
//! cites: 17.14, 6.5
//! expect: reject
//! diagnostic: shift count
//! issue: 11445
//! notes: Harvested from the #11445 review's corpus-candidates
//!   (s17_14_11445_selected_branch_shift). The count 64 is outside the int
//!   width's domain (§6.5) and the branch that carries it is the branch the
//!   condition selects, so it is evaluated at compile time: the fault is a
//!   compile error at the constant expression. The accepting twin
//!   s17_14_7133 is the same expression with the fault in the UNTAKEN branch.
module Conf;
import System;

public class Program
  public static method Main(): int
    const C: int := (if true then 1 << 64 else 0);
    Console.WriteLine(C);
    return 0;
  end Main;
end Program;
