//! case: s17_14_7134
//! doc: spec
//! section: 17.14
//! title: the selected if-expression branch's division by zero is a compile error
//! rule: An evaluation fault ... division or `mod` by zero ... is a compile error at the
//!   constant expression, never a deferred runtime fault
//! cites: 17.14, 6.1, 20
//! expect: reject
//! diagnostic: division
//! issue: 11445
//! notes: Harvested from the #11445 review's corpus-candidates
//!   (s17_14_11445_selected_branch_divzero). The branch that IS selected
//!   carries the division by zero, so the fault is a compile error at the
//!   constant expression and never a deferred run-time fault. The corpus's
//!   existing row for this fault (s17_14_0006) writes it as a bare constant
//!   expression; this row writes it inside an `if` expression, where the
//!   branch the compile-time evaluation follows is the decision §20 makes.
module Conf;
import System;

public class Program
  public static method Main(): int
    const C: int := (if true then 5 / 0 else 1);
    Console.WriteLine(C);
    return 0;
  end Main;
end Program;
