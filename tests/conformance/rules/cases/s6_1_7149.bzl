//! case: s6_1_7149
//! doc: spec
//! section: 6.1
//! title: the negation of the long minimum raises OverflowException at run time
//! rule: Operators `+`, `-`, `*`, `/`, `mod`, unary `-`, `++`, and `--` on integer types are
//!   checked for overflow. An operation whose mathematical result is not representable
//!   in the result type raises `OverflowException`.
//! cites: 6.1, 4.2, 17.14
//! expect: run
//! stdout: overflow
//! issue: 11461
//! notes: Harvested from the #11461 review's corpus-candidates
//!   (control_11461_runtime_div_by_neg_one_overflows, at the negation). The
//!   long minimum is the value §4.2's boundary carve-out admits; negating it
//!   has no representable result in the result type, so §6.1 makes the
//!   operation raise. The value is a run-time one here — the corpus's
//!   constant-expression twin is s17_14_0017 — so the fault is the run-time
//!   one and not a compile error at a constant expression.
module Conf;
import System;

public class Program
  public static method Main(): int
    try
      var x: long := 0 - 9223372036854775807L - 1;
      var y := -x;
      Console.WriteLine(y);
    catch
      var ex: OverflowException => Console.WriteLine("overflow");
    end;
    return 0;
  end Main;
end Program;
