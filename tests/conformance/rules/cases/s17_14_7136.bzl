//! case: s17_14_7136
//! doc: spec
//! section: 17.14
//! title: a constant expression holds the same value as its run-time twin
//! rule: A constant expression is evaluated at compile time under the same semantics the
//!   expression has at run time
//! cites: 17.14
//! expect: run
//! stdout: -5 -5
//! issue: 11459
//! notes: Harvested from the #11459 review's corpus-candidates
//!   (control_11459_runtime_twin_holds_the_same_value). The class-level
//!   constant R folds `X + 2` at compile time and the local `r` computes the
//!   same expression at run time; the sentence says the constant expression
//!   is evaluated under the same semantics the expression has at run time, so
//!   the two hold the same value, -5. The pair is what makes the row
//!   non-vacuous: the constant is not merely admitted, it holds the twin's
//!   value. The corpus's own search for this sentence ("evaluated at compile
//!   time under the same semantics") found no row that used it.
module Conf;
import System;

public class K
  public const X: int := -7;
  public const R: long := X + 2;
end K;

public class Program
  public static method Main(): int
    var x: int := -7;
    var r: long := x + 2;
    Console.WriteLine($"{K.R} {r}");
    return 0;
  end Main;
end Program;
