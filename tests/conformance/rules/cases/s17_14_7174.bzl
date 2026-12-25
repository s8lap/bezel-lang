//! case: s17_14_7174
//! doc: spec
//! section: 17.14
//! title: a constant if-expression folds to the selected branch's value
//! rule: A constant expression is evaluated at compile time under the same semantics
//!   the expression has at run time … §20's and the boolean operators' short-circuiting
//!   (an operand that would not be evaluated at run time is not evaluated at compile
//!   time and contributes no fault) … Conditions are evaluated in textual order; the
//!   first `true` condition selects its branch, the `else` branch is selected when none
//!   holds, and only the selected branch is evaluated
//! cites: 17.14, 20
//! expect: run
//! stdout: 1
//! issue: 11445
//! notes: Harvested from the #11445 review's corpus-candidates
//!   (s17_14_11445_if_expression_folds_to_the_selected_branch). The constant
//!   is evaluated at compile time under the semantics the expression has at
//!   run time, and the `if` expression's value is the selected branch's
//!   value, so the constant is 5 and the inline array it sizes holds five
//!   elements: the first is 1. The corpus's own rows at the constant
//!   evaluation of this section are s17_14_0015 (an untaken branch carrying an
//!   overflow, in a run-time argument), s17_14_0016 (a short-circuited boolean
//!   operand) and s17_14_7133 (the untaken branch of a const declaration); the
//!   folded VALUE at a COMPILE-TIME use is this row's: the constant sizes an
//!   inline array.
module Conf;
import System;

public class Program
  public static method Main(): int
    const C: int := (if true then 5 else 6);
    var a: [C]int := [1, 2, 3, 4, 5];
    Console.WriteLine(a[0]);
    return 0;
  end Main;
end Program;
